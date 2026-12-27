"""Run a built mps2/an385 image under QEMU and check its page and the records
it sends, across a restart.

    python check_under_qemu.py <build-directory>

It starts the image as "west build -t run" does, runs check_page.py against
it and keeps the session cookie, and stops QEMU as a power cut would. Then it
starts the image again on the same flash and checks that the kept cookie is
still a session, which shows that the session key outlasted the restart. A
session outlasts a restart only on a device that knows the time of day, so
each start is given a while to learn it from its SNTP server. check_page.py
leaves the location changed at the first start, finds the change kept at the
second, and restores it. Each start's console goes to a file in the build
directory, and is printed.

The script is the device's collector as well, at the second start only. The
first start has no collector to send to, so its records wait in the logger's
store on the flash: one for each event the console shows, which are the
start, each login, each change of a setting and each sign-out. After the
power cut the script reads the flash, a file in the build directory, and
checks that it shows none of those events' text, which shows that the records
wait there encrypted. It checks too that the first start's console shows, in
Zephyr's log, SolidSyslog's report that no collector answered. At the second
start it listens for syslog over mutual TLS as collector/collector.py does,
with the certificates certificates/make_certificates.py made, on the port the
image sends to, and checks that a record reaches it for each event of both
starts. A collector already running on this PC has the port, and would be sent
the first start's records, so stop it first.

While it runs, the script answers SNTP questions itself with this PC's time,
as sntp_responder.py does. An image built to ask the PC for the time, with
CONFIG_NET_CONFIG_SNTP_INIT_SERVER set to "10.0.2.2:12300", then needs no
server beyond the PC. An image that asks another server is left to it.

Run it from a shell in which west is on the path.
"""

import os
import pathlib
import re
import signal
import subprocess
import sys
import threading
import time

import app_version
import sntp_responder

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "collector"))
from collector import Collector  # noqa: E402

CERTIFICATES = HERE.parent / "certificates"
STARTED = "https server started on port"
SECONDS_TO_START = 120
SECONDS_TO_LISTEN = 30
SECONDS_TO_LEARN_THE_TIME = 60
SECONDS_TO_REACH_THE_COLLECTOR = 30
SECONDS_TO_REACH_THE_STORE = 30
SECONDS_THE_FLASH_IS_STILL = 5
SECONDS_BETWEEN_LOOKS = 0.5

# The flash the image keeps its settings and the logger's store on.
FLASH = "example-flash.img"

# The console's lines that the device also sends as records.
EVENT = re.compile(r"started on |login accepted: |login refused: |logout from |setting changed by ")

# What Zephyr's log shows when the logger's connection to a collector fails.
UNANSWERED = "solidsyslog: ZephyrStream: STREAM_CONNECT_FAILED"


def main():
    if len(sys.argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    build = pathlib.Path(sys.argv[1]).resolve()
    cookie = build / "session-cookie.txt"
    # The console may hold a byte this shell's encoding has no character for.
    sys.stdout.reconfigure(errors="replace")
    _answer_the_time()

    # The second start has a cookie to check, and records that waited for
    # it, only if the first one passed.
    status, waiting = _start_with_no_collector(build, cookie)
    if status == 0:
        status = _start_with_the_collector(build, cookie, waiting)
    return status


def _answer_the_time():
    """Answers SNTP questions on this PC for as long as the script runs."""
    try:
        answering = sntp_responder.listen()
    except OSError as error:
        print(f"not answering SNTP on this PC: {error}", file=sys.stderr)
    else:
        threading.Thread(target=sntp_responder.serve, args=(answering,), daemon=True).start()


def _start_with_no_collector(build, cookie):
    """The first start, and the events whose records it left waiting in the
    store."""

    def checks(console):
        # Before the page is driven: a printk can land in the middle of a
        # line of Zephyr's log, and nothing prints while this only waits.
        if not _console_shows_no_collector_answered(console):
            return 1
        status = _check_page(["--keep-session", str(cookie)])
        _wait_for_the_store(build)
        return status

    status = _run_and_check(build, 1, checks)
    console = build / "console-start-1.txt"
    waiting = _events(console)
    if status == 0 and not _flash_hides(build, waiting):
        status = 1
    return status, waiting


def _wait_for_the_store(build):
    """Waits for the records to be on the flash. With no collector to reach,
    a record can wait a few seconds in RAM for the logger's thread to end its
    try at reaching one. The flash has them once it has stopped changing."""
    flash = build / FLASH
    deadline = time.monotonic() + SECONDS_TO_REACH_THE_STORE
    last = flash.read_bytes()
    still_since = time.monotonic()
    while time.monotonic() - still_since < SECONDS_THE_FLASH_IS_STILL and time.monotonic() < deadline:
        time.sleep(SECONDS_BETWEEN_LOOKS)
        now = flash.read_bytes()
        if now != last:
            last = now
            still_since = time.monotonic()


def _flash_hides(build, events):
    """Whether the flash shows none of the events' text. A record that was
    not encrypted would show its event's."""
    flash = (build / FLASH).read_bytes()
    hidden = bool(events) and not any(event.encode() in flash for event in events)
    print(f"{'PASS' if hidden else 'FAIL'}  the flash shows none of the waiting records' text", flush=True)
    return hidden


def _console_shows_no_collector_answered(console):
    """Whether the console comes to show SolidSyslog's report of a connection
    that failed. The logger writes what the library reports to Zephyr's log."""
    deadline = time.monotonic() + SECONDS_TO_REACH_THE_COLLECTOR
    shown = False
    while not shown and time.monotonic() < deadline:
        time.sleep(SECONDS_BETWEEN_LOOKS)
        shown = UNANSWERED in console.read_text(encoding="utf-8", errors="replace")
    print(f"{'PASS' if shown else 'FAIL'}  the console shows that no collector answered", flush=True)
    return shown


def _start_with_the_collector(build, cookie, waiting):
    """The second start: 0 if the cookie is still a session, and the
    collector received the records that waited and this start's own."""
    try:
        collecting = _collect()
    except OSError as error:
        print(f"not collecting on this PC: {error}", file=sys.stderr)
        return 1

    def checks(console):
        status = _check_page(["--with-session", str(cookie)])
        kept = _records_arrived(waiting, collecting, ", kept through the restart")
        sent = _records_arrived(_events(console), collecting, "")
        versioned = _records_carry_the_version(collecting)
        return status if kept and sent and versioned else 1

    try:
        status = _run_and_check(build, 2, checks)
    finally:
        collecting.stop()
    return status


def _collect():
    """A collector on this PC that takes syslog over mutual TLS, and keeps
    what it receives."""
    collecting = Collector()
    collecting.listen_tls(
        str(CERTIFICATES / "collector.pem"),
        str(CERTIFICATES / "collector-key.pem"),
        client_ca=str(CERTIFICATES / "ca.pem"),
    )
    collecting.start()
    return collecting


def _run_and_check(build, start, checks):
    """One start of the image: 0 if it came up and its checks passed. The
    checks are given the file the console goes to."""
    console = build / f"console-start-{start}.txt"
    print(f"--- start {start}", flush=True)
    _forget_process_id(build)
    with open(console, "wb") as output:
        # QEMU's console is its standard input and output. It is given a pipe
        # that is never written to, which stays open until QEMU is stopped.
        west = subprocess.Popen(
            ["west", "build", "-d", str(build), "-t", "run"],
            stdin=subprocess.PIPE,
            stdout=output,
            stderr=subprocess.STDOUT,
        )
        try:
            started = _wait_for(west, console, STARTED)
            status = checks(console) if started else 1
        finally:
            _stop(build, west)
    print(console.read_text(encoding="utf-8", errors="replace"), flush=True)
    if not started:
        print(f"the image did not say '{STARTED}': west ended, or {SECONDS_TO_START} s passed", file=sys.stderr)
    return status


def _forget_process_id(build):
    """QEMU stopped as it is here leaves its process id file behind, and the
    id in it may by now be another program's."""
    (build / "qemu.pid").unlink(missing_ok=True)


def _wait_for(west, console, phrase):
    """Whether the console came to say the phrase, before west ended or the
    time ran out."""
    deadline = time.monotonic() + SECONDS_TO_START
    found = False
    while not found and west.poll() is None and time.monotonic() < deadline:
        time.sleep(SECONDS_BETWEEN_LOOKS)
        found = phrase in console.read_text(encoding="utf-8", errors="replace")
    return found


def _check_page(arguments):
    command = [sys.executable, str(HERE / "check_page.py"), "--wait", str(SECONDS_TO_LISTEN)]
    command += ["--wait-for-time", str(SECONDS_TO_LEARN_THE_TIME), *arguments]
    return subprocess.call(command)


def _events(console):
    """The console's lines that the device also sends as records."""
    lines = console.read_text(encoding="utf-8", errors="replace").splitlines()
    return [line.strip() for line in lines if EVENT.match(line)]


def _records_arrived(events, collecting, which):
    """Whether the collector received, over mutual TLS, a record for each of
    the events. A record's text is the console's line."""
    if not events:
        print("FAIL  the console shows the device's start", flush=True)
    all_arrived = bool(events)
    # One wait for them all: what has not arrived by its end is not coming.
    deadline = time.monotonic() + SECONDS_TO_REACH_THE_COLLECTOR
    for event in events:
        arrived = collecting.wait_for(
            lambda transport, text, event=event: transport == "mtls" and text.endswith(event),
            max(0.0, deadline - time.monotonic()),
        )
        print(f"{'PASS' if arrived else 'FAIL'}  the collector received{which}: {event}", flush=True)
        all_arrived = all_arrived and arrived
    return all_arrived


def _records_carry_the_version(collecting):
    """Whether every record the collector has says, in its origin element,
    the version app/VERSION states. Nothing tells the logger that version: it
    reads the file the page's version comes from."""
    version = f'swVersion="{app_version.stated()}"'
    records = [text for _, text in list(collecting.messages)]
    carried = bool(records) and all(version in text for text in records)
    print(f"{'PASS' if carried else 'FAIL'}  the records carry the version app/VERSION states", flush=True)
    return carried


def _stop(build, west):
    """Stops QEMU by the process id it wrote, then west, which ends with it."""
    pid_file = build / "qemu.pid"
    if pid_file.exists():
        try:
            os.kill(int(pid_file.read_text().strip()), signal.SIGTERM)
        except (OSError, ValueError):
            pass
    try:
        west.wait(timeout=15)
    except subprocess.TimeoutExpired:
        west.kill()
        west.wait()
    _forget_process_id(build)


if __name__ == "__main__":
    sys.exit(main())
