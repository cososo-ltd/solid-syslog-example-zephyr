"""Run a built mps2/an385 image under QEMU and check its page and the records
it sends, across a restart.

    python check_under_qemu.py <build-directory>

It starts the image as "west build -t run" does, runs check_page.py against
it and keeps the session cookie, and stops QEMU as a power cut would. Then it
starts the image again on the same flash and checks that the kept cookie is
still a session, which shows that the session key outlasted the restart. A
session outlasts a restart only on a device that knows the time of day, so
each start is given a while to learn it from its SNTP server. Each start's
console goes to a file in the build directory, and is printed.

While it runs, the script is the device's collector as well: it listens for
syslog over mutual TLS as collector/collector.py does, with the certificates
certificates/make_certificates.py made, on the port the image sends to. At
each start it checks that a record reached it for each event the console
shows: the start, each login and each sign-out. A collector already running
on this PC has the port, so stop it first.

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
SECONDS_BETWEEN_LOOKS = 0.5

# The console's lines that the device also sends as records.
EVENT = re.compile(r"started on |login accepted: |login refused: |logout from ")


def main():
    if len(sys.argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    build = pathlib.Path(sys.argv[1]).resolve()
    cookie = build / "session-cookie.txt"
    # The console may hold a byte this shell's encoding has no character for.
    sys.stdout.reconfigure(errors="replace")
    _answer_the_time()
    try:
        collecting = _collect()
    except OSError as error:
        print(f"not collecting on this PC: {error}", file=sys.stderr)
        return 1

    # The second start has a cookie to check only if the first one passed.
    try:
        status = _run_and_check(build, 1, ["--keep-session", str(cookie)], collecting)
        if status == 0:
            status = _run_and_check(build, 2, ["--with-session", str(cookie)], collecting)
    finally:
        collecting.stop()
    return status


def _answer_the_time():
    """Answers SNTP questions on this PC for as long as the script runs."""
    try:
        answering = sntp_responder.listen()
    except OSError as error:
        print(f"not answering SNTP on this PC: {error}", file=sys.stderr)
    else:
        threading.Thread(target=sntp_responder.serve, args=(answering,), daemon=True).start()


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


def _run_and_check(build, start, check_arguments, collecting):
    """One start of the image: 0 if it came up and the checks passed."""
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
            status = _check_page(check_arguments) if started else 1
            if started and not _records_arrived(console, collecting):
                status = 1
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


def _records_arrived(console, collecting):
    """Whether the collector received, over mutual TLS, a record for each
    event the console shows. A record's text is the console's line."""
    lines = console.read_text(encoding="utf-8", errors="replace").splitlines()
    events = [line.strip() for line in lines if EVENT.match(line)]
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
        print(f"{'PASS' if arrived else 'FAIL'}  the collector received: {event}", flush=True)
        all_arrived = all_arrived and arrived
    return all_arrived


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
