"""Run a built mps2/an385 image under QEMU and check its page, across a restart.

    python check_under_qemu.py <build-directory>

It starts the image as "west build -t run" does, runs check_page.py against
it and keeps the session cookie, and stops QEMU as a power cut would. Then it
starts the image again on the same flash and checks that the kept cookie is
still a session, which shows that the session key outlasted the restart. Each
start's console goes to a file in the build directory, and is printed.

Run it from a shell in which west is on the path.
"""

import os
import pathlib
import signal
import subprocess
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent
STARTED = "https server started on port"
SECONDS_TO_START = 120
SECONDS_TO_LISTEN = 30
SECONDS_BETWEEN_LOOKS = 0.5


def main():
    if len(sys.argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    build = pathlib.Path(sys.argv[1]).resolve()
    cookie = build / "session-cookie.txt"

    # The second start has a cookie to check only if the first one passed.
    status = _run_and_check(build, 1, ["--keep-session", str(cookie)])
    if status == 0:
        status = _run_and_check(build, 2, ["--with-session", str(cookie)])
    return status


def _run_and_check(build, start, check_arguments):
    """One start of the image: 0 if it came up and the check passed."""
    console = build / f"console-start-{start}.txt"
    print(f"--- start {start}", flush=True)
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
            started = _wait_for(console, STARTED)
            status = _check_page(check_arguments) if started else 1
        finally:
            _stop(build, west)
    print(console.read_text(encoding="utf-8", errors="replace"), flush=True)
    if not started:
        print(f"the image did not say '{STARTED}' within {SECONDS_TO_START} s", file=sys.stderr)
    return status


def _wait_for(console, phrase):
    deadline = time.monotonic() + SECONDS_TO_START
    found = False
    while not found and time.monotonic() < deadline:
        time.sleep(SECONDS_BETWEEN_LOOKS)
        found = phrase in console.read_text(encoding="utf-8", errors="replace")
    return found


def _check_page(arguments):
    command = [sys.executable, str(HERE / "check_page.py"), "--wait", str(SECONDS_TO_LISTEN), *arguments]
    return subprocess.call(command)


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


if __name__ == "__main__":
    sys.exit(main())
