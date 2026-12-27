"""Check a running device from the PC: fetch its page and try its login.

It checks the device's certificate against the example's authority, as a
browser given certificates/ca.pem would, and then that:

  - the page names the device and offers the login form
  - a wrong password is refused
  - the right password is answered with a session cookie, and sends the
    browser back to the page
  - the page fetched with that cookie says the browser is signed in
  - the page fetched with a cookie the device did not sign offers the form
  - a setting sent without a session is refused, and changes nothing
  - a setting sent with the session is changed, and the page shows what was
    typed as text, whatever characters it has
  - a setting too long to take is refused, and changes nothing
  - a form with a zero byte in it is refused, and changes nothing
  - restoring the settings is refused without a session, and with it
    returns them to the build's values
  - the collector's settings are shown only to a browser that is signed in
  - a collector port that is not a port, or a host with a character no name
    has, is refused, and no setting sent with it is changed
  - signing out without a session ends nobody's
  - signing out tells the browser to drop the cookie, and the page fetched
    with that cookie afterwards offers the form
  - a login after signing out is answered with a session cookie
  - three browsers arriving at once each get the page, which is as many as
    the device's server takes

Under QEMU the device's page is at https://localhost:8443/, which is this
script's default. For a board, give its address and the name its certificate
is for:

    python check_page.py
    python check_page.py --address 192.0.2.10 --port 443 --name zephyr-nucleo

--keep-session writes the cookie of that last login to a file, since signing
out ended the session of the one before, and leaves the location changed.
--with-session checks only that the page fetched with the cookie in that file
is signed in and shows that location, and then restores the settings, which
is how to see that a session and a setting outlast a restart of the device.
A session does so only where the device knew the time of day when the session
was made and knows it again after the restart: --wait-for-time gives the
device some seconds to learn it, and checks that it has.

--wait gives a device that has only just started some seconds to begin
answering before the checks are made.

No check here moves the collector: the device's records would follow it.
check_under_qemu.py does, with a second collector for them to go to.
"""

import argparse
import collections
import html
import http.client
import pathlib
import re
import socket
import ssl
import sys
import threading
import time
import urllib.parse

import app_version

HERE = pathlib.Path(__file__).resolve().parent
AUTHORITY = HERE.parent / "certificates" / "ca.pem"
# CONFIG_NET_HOSTNAME in app/boards/mps2_an385.conf, which the device's
# certificate is for.
DEVICE_NAME = "zephyr-qemu"
# The example's one user, from app/src/login.c.
USER = "admin"
PASSWORD = "example-only"
UNSIGNED_SESSION = "session=t7fffffff00000001." + "0" * 64
# What the page shows for the time until the device knows it, from
# app/src/wall_clock.c.
TIME_NOT_KNOWN = "not yet known"
SECONDS_TO_WAIT = 20
SECONDS_BETWEEN_TRIES = 0.5
# The row of the page that shows the time, from app/src/page.c.
TIME_ROW = re.compile(r"<th>Time</th><td>([^<]*)</td>")
# The row that shows the application's version, from the same file.
VERSION_ROW = re.compile(r"<th>Version</th><td>([^<]*)</td>")
# The row that shows where the device is installed, which is its setting.
LOCATION_ROW = re.compile(r"<th>Location</th><td>([^<]*)</td>")
# What CONFIG_EXAMPLE_LOCATION in app/Kconfig gives the location until it is
# changed, and the most characters app/src/device_settings.c lets it have.
LOCATION_BUILT = "not set"
LOCATION_LONGEST = 32
# A location with the characters a form encodes and the ones HTML reads as
# its own, and the one left for a restart to keep.
LOCATION_TYPED = "Plant room 2 <west> & 'up'"
LOCATION_TO_KEEP = "Kept through a restart"
# The fields of the settings form that say where the collector is, from the
# same file, and ports and a host it does not take.
COLLECTOR_HOST = "collector-host"
COLLECTOR_PORT = "collector-port"
NOT_PORTS = ("0", "65536", "syslog", "")
NOT_A_HOST = "collector example"
# The login form, and what the page says in its place to a browser that is
# signed in, from the same file.
LOGIN_FORM = 'action="/login"'
SIGNED_IN = "Signed in"
# The clients Zephyr's HTTP server takes at once, which app/prj.conf leaves
# at the default of CONFIG_HTTP_SERVER_MAX_CLIENTS.
BROWSERS_AT_ONCE = 3

Answer = collections.namedtuple("Answer", "status cookie location page")


class Device:
    """The device's HTTPS server, reached at an address and checked by name."""

    def __init__(self, address, port, name, authority):
        self._address = address
        self._port = port
        self._name = name
        self._context = ssl.create_default_context(cafile=authority)

    def get(self, cookie=None):
        return self._request("GET", "/", None, cookie)

    def post_login(self, user, password):
        return self._request("POST", "/login", f"user={user}&password={password}", None)

    def post_logout(self, cookie):
        return self._request("POST", "/logout", None, cookie)

    def post_settings(self, settings, cookie):
        return self._request("POST", "/settings", urllib.parse.urlencode(settings), cookie)

    def post_settings_as_sent(self, form, cookie):
        """The form goes as it is given, with nothing in it encoded."""
        return self._request("POST", "/settings", form, cookie)

    def post_restore(self, cookie):
        return self._request("POST", "/settings/restore", None, cookie)

    def hold(self):
        """A connection that has fetched the page and is left open, as a
        browser leaves its own, and the status the page came with."""
        connection = _ConnectionByName(self._address, self._port, self._name, self._context)
        try:
            connection.request("GET", "/", None, {"Host": self._name})
            response = connection.getresponse()
            response.read()
        except (OSError, http.client.HTTPException):
            connection.close()
            raise
        return connection, response.status

    def _request(self, method, path, body, cookie):
        headers = {"Host": self._name}
        if cookie:
            headers["Cookie"] = cookie
        if body:
            headers["Content-Type"] = "application/x-www-form-urlencoded"
        connection = _ConnectionByName(self._address, self._port, self._name, self._context)
        try:
            connection.request(method, path, body, headers)
            response = connection.getresponse()
            return Answer(
                response.status,
                response.getheader("Set-Cookie"),
                response.getheader("Location"),
                response.read().decode("utf-8"),
            )
        finally:
            connection.close()


class _ConnectionByName(http.client.HTTPSConnection):
    """Connects to an address and checks the certificate for a name, since a
    device on a desk has no entry in DNS."""

    def __init__(self, address, port, name, context):
        super().__init__(address, port, timeout=SECONDS_TO_WAIT, context=context)
        self._name = name
        self._tls = context

    def connect(self):
        plain = socket.create_connection((self.host, self.port), self.timeout)
        self.sock = self._tls.wrap_socket(plain, server_hostname=self._name)


def main():
    parser = argparse.ArgumentParser(description="Fetch a running device's page and try its login.")
    parser.add_argument("--address", default="127.0.0.1", help="where the device is (default: %(default)s)")
    parser.add_argument("--port", type=int, default=8443, help="the port its page is on (default: %(default)s)")
    parser.add_argument("--name", default=DEVICE_NAME, help="the name its certificate is for (default: %(default)s)")
    parser.add_argument("--ca", default=AUTHORITY, help="the authority's certificate (default: %(default)s)")
    parser.add_argument(
        "--keep-session",
        metavar="FILE",
        help="write the last login's session cookie to FILE, and leave the location changed",
    )
    parser.add_argument(
        "--with-session",
        metavar="FILE",
        help="check only that the cookie in FILE is still a session and the location kept, then restore the settings",
    )
    parser.add_argument(
        "--wait", type=float, default=0, metavar="SECONDS", help="how long to give a device that is still starting"
    )
    parser.add_argument(
        "--wait-for-time",
        type=float,
        default=0,
        metavar="SECONDS",
        help="check that the device knows the time of day, giving it this long to learn it",
    )
    arguments = parser.parse_args()

    device = Device(arguments.address, arguments.port, arguments.name, arguments.ca)
    wait_until_it_answers(device, arguments.wait)
    checks = []
    if arguments.wait_for_time > 0:
        knows = wait_until_it_knows_the_time(device, arguments.wait_for_time)
        checks.append((knows, "the device knows the time of day"))
    if arguments.with_session:
        cookie = pathlib.Path(arguments.with_session).read_text(encoding="ascii").strip()
        # Before the settings are restored, which moves the logger to another
        # collector: here it still has its connection to this one.
        checks += _checks_of_browsers_at_once(device)
        checks += _checks_of_a_kept_session(device, cookie)
    else:
        login_checks, cookie = _checks_of_the_login(device, arguments.name)
        checks += login_checks
        if arguments.keep_session and cookie:
            pathlib.Path(arguments.keep_session).write_text(cookie + "\n", encoding="ascii")
            checks += _checks_of_leaving_a_setting(device, cookie)
        # Last, by when the logger has its own connection to its collector,
        # which the device holds beside the browsers'.
        checks += _checks_of_browsers_at_once(device)

    for passed, what in checks:
        print(f"{'PASS' if passed else 'FAIL'}  {what}")
    return 0 if all(passed for passed, _ in checks) else 1


def wait_until_it_answers(device, seconds):
    """The device says its server has started a moment before the server is
    listening. A device that never answers is left for the checks to report."""
    deadline = time.monotonic() + seconds
    answered = False
    while not answered and time.monotonic() < deadline:
        try:
            device.get()
            answered = True
        except (OSError, http.client.HTTPException):
            time.sleep(SECONDS_BETWEEN_TRIES)


def wait_until_it_knows_the_time(device, seconds):
    """The device asks its SNTP server as it starts, and again every few
    seconds until the server answers."""
    deadline = time.monotonic() + seconds
    knows = False
    while not knows and time.monotonic() < deadline:
        try:
            answer = device.get()
            knows = answer.status == 200 and _time_shown(answer.page) not in ("", TIME_NOT_KNOWN)
        except (OSError, http.client.HTTPException):
            pass
        if not knows:
            time.sleep(SECONDS_BETWEEN_TRIES)
    return knows


def _time_shown(page):
    """What the page's Time row holds, or nothing where the page has no such
    row."""
    row = TIME_ROW.search(page)
    return row.group(1).strip() if row else ""


def _version_shown(page):
    """What the page's Version row holds, or nothing where the page has no
    such row."""
    row = VERSION_ROW.search(page)
    return row.group(1).strip() if row else ""


def _location_shown(page):
    """What the page's Location row holds, as the browser would show it, or
    nothing where the page has no such row."""
    row = LOCATION_ROW.search(page)
    return html.unescape(row.group(1)) if row else ""


def _setting_shown(page, name):
    """What the settings form holds for the named setting, or None where the
    page has no such field."""
    field = re.search(rf'<input name="{name}"[^>]*value="([^"]*)"', page)
    return html.unescape(field.group(1)) if field else None


def _checks_of_browsers_at_once(device):
    """A browser opens more than one connection to a page. Each of these
    arrives while the others do, and is held until all have been answered."""
    held = [None] * BROWSERS_AT_ONCE
    threads = [threading.Thread(target=_arrive, args=(device, held, place)) for place in range(BROWSERS_AT_ONCE)]
    for thread in threads:
        thread.start()
    for thread in threads:
        thread.join()
    served = 0
    for arrival in held:
        if arrival:
            connection, status = arrival
            connection.close()
            served += 1 if status == 200 else 0
    return [(served == BROWSERS_AT_ONCE, "three browsers arriving at once each get the page")]


def _arrive(device, held, place):
    try:
        held[place] = device.hold()
    except (OSError, http.client.HTTPException) as error:
        print(f"browser {place + 1} of the {BROWSERS_AT_ONCE} at once: {error!r}", file=sys.stderr)


def _checks_of_the_login(device, name):
    answer = device.get()
    checks = [
        (answer.status == 200 and name in answer.page, "the page names the device"),
        (_version_shown(answer.page) == app_version.stated(), "the page shows the version app/VERSION states"),
        (LOGIN_FORM in answer.page, "the page offers the login form"),
    ]

    answer = device.post_login(USER, "not-the-password")
    checks.append((answer.status == 401 and answer.cookie is None, "a wrong password is refused"))

    answer = device.post_login(USER, PASSWORD)
    session = _session_given(answer)
    answered = answer.status == 303 and session is not None
    checks.append((answered, "the right password is answered with a session cookie"))
    checks.append((answer.location == "/", "and sends the browser back to the page"))

    answer = device.get(session)
    checks.append((session is not None and SIGNED_IN in answer.page, "the page fetched with the cookie is signed in"))

    answer = device.get(UNSIGNED_SESSION)
    checks.append((LOGIN_FORM in answer.page, "a cookie the device did not sign is not a session"))
    checks += _checks_of_the_settings(device, session)
    signing_out_checks, session = _checks_of_signing_out(device, session)
    return checks + signing_out_checks, session


def _checks_of_the_settings(device, session):
    before = _location_shown(device.get().page)
    answer = device.post_settings({"location": LOCATION_TYPED}, UNSIGNED_SESSION)
    untouched = answer.status == 403 and _location_shown(device.get().page) == before
    checks = [(untouched, "a setting sent without a session is refused, and changes nothing")]

    answer = device.post_settings({"location": LOCATION_TYPED}, session)
    page = device.get().page
    changed = answer.status == 303 and answer.location == "/" and _location_shown(page) == LOCATION_TYPED
    checks.append((changed, "a setting sent with the session is changed"))
    checks.append(("<west>" not in page, "and the page shows what was typed as text"))

    answer = device.post_settings({"location": "x" * (LOCATION_LONGEST + 1)}, session)
    untouched = answer.status == 400 and _location_shown(device.get().page) == LOCATION_TYPED
    checks.append((untouched, "a setting too long to take is refused, and changes nothing"))

    answer = device.post_settings_as_sent("location=Plant\x00room", session)
    untouched = answer.status == 400 and _location_shown(device.get().page) == LOCATION_TYPED
    checks.append((untouched, "a form with a zero byte in it is refused, and changes nothing"))

    answer = device.post_restore(UNSIGNED_SESSION)
    untouched = answer.status == 403 and _location_shown(device.get().page) == LOCATION_TYPED
    checks.append((untouched, "restoring the settings without a session is refused"))

    answer = device.post_restore(session)
    restored = answer.status == 303 and _location_shown(device.get().page) == LOCATION_BUILT
    checks.append((restored, "restoring the settings returns them to the build's values"))
    return checks + _checks_of_the_collector_settings(device, session)


def _checks_of_the_collector_settings(device, session):
    """What the device refuses, with the location at the build's value. Each
    refused form asks for a new location as well, which must not be taken."""
    before = _collector_shown(device.get(session).page)
    shown = None not in before and _collector_shown(device.get().page) == (None, None)
    checks = [(shown, "the collector's settings are shown only to a browser that is signed in")]

    refused = True
    for port in NOT_PORTS:
        answer = device.post_settings({"location": LOCATION_TYPED, COLLECTOR_PORT: port}, session)
        refused = refused and answer.status == 400 and _settings_are(device, session, before)
    checks.append((refused, "a collector port that is not a port is refused, and no setting sent with it is changed"))

    answer = device.post_settings({"location": LOCATION_TYPED, COLLECTOR_HOST: NOT_A_HOST}, session)
    refused = answer.status == 400 and _settings_are(device, session, before)
    checks.append((refused, "a collector host with a character no name has is refused, and changes nothing"))
    return checks


def _collector_shown(page):
    return _setting_shown(page, COLLECTOR_HOST), _setting_shown(page, COLLECTOR_PORT)


def _settings_are(device, session, collector):
    """Whether the collector is as given, and the location the build's."""
    page = device.get(session).page
    return _collector_shown(page) == collector and _location_shown(page) == LOCATION_BUILT


def _checks_of_leaving_a_setting(device, session):
    answer = device.post_settings({"location": LOCATION_TO_KEEP}, session)
    left = answer.status == 303 and _location_shown(device.get().page) == LOCATION_TO_KEEP
    return [(left, "the location is left changed, for a restart to keep")]


def _session_given(answer):
    """The cookie a login was answered with, as a browser returns it, or
    nothing where it was answered with none."""
    return answer.cookie.split(";")[0] if answer.cookie else None


def _checks_of_signing_out(device, session):
    answer = device.post_logout(UNSIGNED_SESSION)
    page = device.get(session).page
    untouched = answer.status == 303 and answer.cookie is None and SIGNED_IN in page
    checks = [(untouched, "signing out without a session ends nobody's")]

    answer = device.post_logout(session)
    dropped = answer.status == 303 and answer.cookie is not None and "Max-Age=0" in answer.cookie
    checks.append((dropped, "signing out tells the browser to drop the cookie"))

    answer = device.get(session)
    checks.append((LOGIN_FORM in answer.page, "and the session it ended is not signed in"))

    answer = device.post_login(USER, PASSWORD)
    session = _session_given(answer)
    answered = answer.status == 303 and session is not None
    checks.append((answered, "a login after signing out is answered with a session cookie"))
    return checks, session


def _checks_of_a_kept_session(device, cookie):
    answer = device.get(cookie)
    checks = [
        (SIGNED_IN in answer.page, "the page fetched with the kept cookie is signed in"),
        (_location_shown(answer.page) == LOCATION_TO_KEEP, "the location changed before the restart was kept"),
    ]

    answer = device.post_restore(cookie)
    restored = answer.status == 303 and _location_shown(device.get().page) == LOCATION_BUILT
    checks.append((restored, "restoring the settings returns them to the build's values"))
    return checks


if __name__ == "__main__":
    sys.exit(main())
