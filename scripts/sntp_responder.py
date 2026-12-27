r"""Answer SNTP questions with this PC's time.

    python sntp_responder.py [--address ADDRESS] [--port PORT]

It is for a check, or a desk with no NTP server in reach, and is not a time
server for anything else: it answers every question with the PC's clock as it
stands and claims nothing about how good that is.

Under QEMU the guest reaches the PC that runs QEMU at 10.0.2.2, so an image
built with

    -DCONFIG_NET_CONFIG_SNTP_INIT_SERVER=\"10.0.2.2:12300\"

sets its clock from this script as it starts. Zephyr honours the port in that
option for the question it asks as it starts and not for the ones it asks
later, so the script has to be running first.
"""

import argparse
import socket
import struct
import sys
import time

DEFAULT_ADDRESS = "127.0.0.1"
# Not 123, which a PC keeps for its own time service and for administrators.
DEFAULT_PORT = 12300
# NTP counts seconds from 1900, and the PC from 1970.
SECONDS_FROM_1900_TO_1970 = 2208988800
QUESTION_SIZE = 48
SERVER_MODE = 4
STRATUM_OF_A_PRIMARY_SERVER = 1
PRECISION_OF_A_MICROSECOND = -20
REFERENCE_IS_LOCAL = 0x4C4F434C  # "LOCL"


def main():
    parser = argparse.ArgumentParser(description="Answer SNTP questions with this PC's time.")
    parser.add_argument("--address", default=DEFAULT_ADDRESS, help="the address to answer on (default: %(default)s)")
    parser.add_argument("--port", type=int, default=DEFAULT_PORT, help="the port to answer on (default: %(default)s)")
    arguments = parser.parse_args()

    answering = listen(arguments.address, arguments.port)
    print(f"answering SNTP on {arguments.address}:{arguments.port}", flush=True)
    try:
        serve(answering, report=lambda line: print(line, flush=True))
    except KeyboardInterrupt:
        pass
    return 0


def listen(address=DEFAULT_ADDRESS, port=DEFAULT_PORT):
    """The socket questions arrive on. OSError if the port is taken."""
    answering = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    answering.bind((address, port))
    return answering


def serve(answering, report=None):
    """Answers each question as it comes, for as long as the socket is open."""
    while True:
        try:
            question, asker = answering.recvfrom(512)
        except OSError:
            break
        if len(question) >= QUESTION_SIZE:
            now = time.time()
            answering.sendto(_answer(question, now), asker)
            if report:
                report(f"told {asker[0]}:{asker[1]} it is {time.strftime('%H:%M:%S', time.gmtime(now))} UTC")


def _answer(question, now):
    """The question's version and transmit time are returned in the answer,
    which is how the asker knows the answer is to its question."""
    version = (question[0] >> 3) & 0x7
    seconds = int(now) + SECONDS_FROM_1900_TO_1970
    fraction = int((now - int(now)) * (1 << 32))
    asked_at = struct.unpack("!II", question[40:48])
    return struct.pack(
        "!BBBb11I",
        (version << 3) | SERVER_MODE,
        STRATUM_OF_A_PRIMARY_SERVER,
        question[2],
        PRECISION_OF_A_MICROSECOND,
        0,
        0,
        REFERENCE_IS_LOCAL,
        seconds,
        fraction,
        *asked_at,
        seconds,
        fraction,
        seconds,
        fraction,
    )


if __name__ == "__main__":
    sys.exit(main())
