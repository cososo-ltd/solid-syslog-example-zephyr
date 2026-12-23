"""A small syslog collector for the example.

It listens on UDP, TCP and TLS and prints each message it receives. It is a
stand-in for a real collector while the example runs on a desk, and nothing
more: run by hand it keeps nothing, and it checks nothing about a message.

By hand:

    python collector.py
    python collector.py --tls-certificate server.pem --tls-key server.key
    python collector.py --tls-certificate server.pem --tls-key server.key --client-ca ca.pem

A test imports Collector, starts the listeners it needs and waits for a
message with wait_for(). A Collector a test makes keeps what it receives,
which is what wait_for() looks through.
"""

import argparse
import socketserver
import ssl
import sys
import threading

DEFAULT_PORT = 5514
DEFAULT_TLS_PORT = 6514
LONGEST_DATAGRAM = 65535
LONGEST_OCTET_COUNT = 5
SECONDS_BETWEEN_LOOKS_AT_STOP = 0.2
SECONDS_TO_WAIT_FOR_HANDLERS = 5.0


class Collector:
    """Listeners on one address, and the messages they have received."""

    def __init__(self, bind="127.0.0.1", on_message=None, keep_messages=True):
        self.bind = bind
        self.messages = []
        self._on_message = on_message
        self._keep_messages = keep_messages
        self._arrived = threading.Condition()
        self._listeners = []
        self._serving = []
        # What stop() waits for: the handlers that are running.
        self._work = threading.Condition()
        self._handlers = 0
        self._stopping = False

    def listen_udp(self, port=DEFAULT_PORT):
        """One message in each datagram. Returns the port bound."""
        return self._add(_DatagramListener((self.bind, port), self))

    def listen_tcp(self, port=DEFAULT_PORT):
        """Messages framed by octet counting, RFC 6587. Returns the port bound."""
        return self._add(_StreamListener((self.bind, port), self, "tcp"))

    def listen_tls(self, certificate, key, port=DEFAULT_TLS_PORT, client_ca=None):
        """As TCP, inside TLS. With client_ca, a client must present a
        certificate that authority signed. Returns the port bound."""
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(certificate, key)
        if client_ca is not None:
            context.verify_mode = ssl.CERT_REQUIRED
            context.load_verify_locations(client_ca)
        transport = "tls" if client_ca is None else "mtls"
        return self._add(_StreamListener((self.bind, port), self, transport, context))

    def start(self):
        """Serve every listener added since the last start()."""
        serving = [listener for listener, _ in self._serving]
        for listener in self._listeners:
            if listener not in serving:
                thread = threading.Thread(target=listener.serve_forever, daemon=True)
                thread.start()
                self._serving.append((listener, thread))

    def stop(self):
        """Close every listener and every connection, and wait for the
        handlers that are running to finish. Nothing more is received once it
        returns, with one exception: it waits no longer than
        SECONDS_TO_WAIT_FOR_HANDLERS, so an on_message callback still running
        after that is left to finish by itself. Safe on a Collector that was
        never started. A stopped Collector is finished with: make another to
        listen again."""
        # shutdown() waits for serve_forever() to finish, and would wait for
        # ever on a listener that start() never served.
        for listener, thread in self._serving:
            listener.shutdown()
            thread.join()
        for listener in self._listeners:
            listener.server_close()
        self._serving = []
        self._listeners = []
        # A handler reading a connection looks at this between reads.
        with self._work:
            self._stopping = True
            self._work.wait_for(lambda: self._handlers == 0, SECONDS_TO_WAIT_FOR_HANDLERS)

    def wait_for(self, predicate, timeout):
        """True once a received message satisfies predicate(transport, text)."""
        with self._arrived:
            return self._arrived.wait_for(
                lambda: any(predicate(transport, text) for transport, text in self.messages), timeout
            )

    def received(self, transport, data):
        text = data.decode("utf-8", errors="replace")
        if self._keep_messages:
            with self._arrived:
                self.messages.append((transport, text))
                self._arrived.notify_all()
        if self._on_message is not None:
            self._on_message(transport, text)

    def handler_began(self):
        """Called on the listener's thread, before the handler's own starts,
        so that stop() cannot miss a request that was already taken."""
        with self._work:
            self._handlers += 1

    def handler_ended(self):
        with self._work:
            self._handlers -= 1
            self._work.notify_all()

    @property
    def stopping(self):
        return self._stopping

    def _add(self, listener):
        self._listeners.append(listener)
        return listener.server_address[1]


class _Listener(socketserver.ThreadingMixIn):
    daemon_threads = True

    def process_request(self, request, client_address):
        self.collector.handler_began()
        super().process_request(request, client_address)


class _DatagramListener(_Listener, socketserver.UDPServer):
    max_packet_size = LONGEST_DATAGRAM

    def __init__(self, address, collector):
        self.collector = collector
        self.transport = "udp"
        super().__init__(address, _DatagramHandler)


class _StreamListener(_Listener, socketserver.TCPServer):
    allow_reuse_address = True

    def __init__(self, address, collector, transport, context=None):
        self.collector = collector
        self.transport = transport
        self.context = context
        super().__init__(address, _StreamHandler)


class _DatagramHandler(socketserver.BaseRequestHandler):
    def handle(self):
        data, _ = self.request
        self.server.collector.received(self.server.transport, data)

    def finish(self):
        self.server.collector.handler_ended()


class _StreamHandler(socketserver.BaseRequestHandler):
    def handle(self):
        collector = self.server.collector
        context = self.server.context
        connection = self.request
        try:
            if context is not None:
                connection = context.wrap_socket(connection, server_side=True, do_handshake_on_connect=False)
            stream = _Stream(connection, collector)
            if context is not None:
                stream.handshake()
            frame = _read_frame(stream)
            while frame is not None:
                collector.received(self.server.transport, frame)
                frame = _read_frame(stream)
        except _Stopped:
            pass
        except (OSError, ValueError) as error:
            # A refused handshake, a reset connection or a frame that is not
            # octet counted ends this connection and no other.
            print(f"{self.server.transport} connection closed: {error}", file=sys.stderr)
        finally:
            connection.close()

    def finish(self):
        self.server.collector.handler_ended()


class _Stopped(Exception):
    """The collector stopped while a handler was waiting on its connection."""


class _Stream:
    """Reads a connection so that a handler with nothing to read notices
    stop(). A read that blocked until octets came could not be woken the same
    way on every host, so each wait is a short one, tried again until the
    collector stops."""

    def __init__(self, connection, collector):
        self._connection = connection
        self._collector = collector
        self._unread = b""
        connection.settimeout(SECONDS_BETWEEN_LOOKS_AT_STOP)

    def handshake(self):
        self._until_stopped(self._connection.do_handshake)

    def read(self, count):
        """count octets, or fewer where the connection ended first."""
        while len(self._unread) < count:
            octets = self._until_stopped(lambda: self._connection.recv(4096))
            if not octets:
                break
            self._unread += octets
        taken, self._unread = self._unread[:count], self._unread[count:]
        return taken

    def _until_stopped(self, wait):
        while not self._collector.stopping:
            try:
                return wait()
            except TimeoutError:
                pass
        raise _Stopped()


def _read_frame(stream):
    """The next octet-counted frame, "LENGTH SP MESSAGE", or None at the end."""
    digits = b""
    octet = stream.read(1)
    while octet not in (b"", b" "):
        if not octet.isdigit() or len(digits) == LONGEST_OCTET_COUNT:
            raise ValueError(f"not an octet count: {digits + octet!r}")
        digits += octet
        octet = stream.read(1)
    if octet == b"":
        if digits:
            raise ValueError("connection ended inside an octet count")
        return None
    if not digits:
        raise ValueError("a frame with no octet count")
    length = int(digits)
    frame = stream.read(length)
    if len(frame) != length:
        raise ValueError("connection ended inside a message")
    return frame


def main():
    parser = argparse.ArgumentParser(description="Print the syslog messages a device sends.")
    parser.add_argument("--bind", default="127.0.0.1", help="address to listen on (default: %(default)s)")
    parser.add_argument("--port", type=int, default=DEFAULT_PORT, help="UDP and TCP port (default: %(default)s)")
    parser.add_argument("--tls-port", type=int, default=DEFAULT_TLS_PORT, help="TLS port (default: %(default)s)")
    parser.add_argument("--tls-certificate", help="the collector's certificate, PEM; with --tls-key, turns TLS on")
    parser.add_argument("--tls-key", help="the collector's private key, PEM")
    parser.add_argument("--client-ca", help="require a client certificate this authority signed, PEM")
    arguments = parser.parse_args()
    if (arguments.tls_certificate is None) != (arguments.tls_key is None):
        parser.error("--tls-certificate and --tls-key go together")
    if arguments.client_ca is not None and arguments.tls_certificate is None:
        parser.error("--client-ca needs --tls-certificate and --tls-key")

    # A message can hold a character the output cannot encode. RFC 5424
    # section 6.4 starts a message's text with a byte order mark where that
    # text is UTF-8, and output sent to a file or a pipe on Windows is in a
    # code page that has none. Print such a character as an escape, where the
    # default is to raise.
    sys.stdout.reconfigure(errors="backslashreplace")
    collector = Collector(
        arguments.bind,
        on_message=lambda transport, text: print(f"{transport}: {text}", flush=True),
        keep_messages=False,
    )
    try:
        listening = [f"udp {collector.listen_udp(arguments.port)}", f"tcp {collector.listen_tcp(arguments.port)}"]
        if arguments.tls_certificate is not None:
            port = collector.listen_tls(
                arguments.tls_certificate, arguments.tls_key, arguments.tls_port, arguments.client_ca
            )
            listening.append(f"{'tls' if arguments.client_ca is None else 'mtls'} {port}")
        collector.start()
        print(f"listening on {arguments.bind}: {', '.join(listening)}. Ctrl+C stops it.", file=sys.stderr, flush=True)
        # A wait with no timeout is not interrupted by Ctrl+C on Windows
        # before Python 3.14, so wait a second at a time.
        stopped = threading.Event()
        while not stopped.wait(1.0):
            pass
    except KeyboardInterrupt:
        pass
    finally:
        collector.stop()
    return 0


if __name__ == "__main__":
    sys.exit(main())
