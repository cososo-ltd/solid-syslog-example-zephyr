"""A small syslog collector for the example.

It listens on UDP, TCP and TLS and prints each message it receives. It is a
stand-in for a real collector while the example runs on a desk, and nothing
more: it keeps nothing and checks nothing about a message.

By hand:

    python collector.py
    python collector.py --tls-certificate server.pem --tls-key server.key
    python collector.py --tls-certificate server.pem --tls-key server.key --client-ca ca.pem

A test imports Collector, starts the listeners it needs and waits for a
message with wait_for().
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


class Collector:
    """Listeners on one address, and the messages they have received."""

    def __init__(self, bind="127.0.0.1", on_message=None):
        self.bind = bind
        self.messages = []
        self._on_message = on_message
        self._arrived = threading.Condition()
        self._servers = []
        self._threads = []

    def listen_udp(self, port=DEFAULT_PORT):
        """One message in each datagram. Returns the port bound."""
        return self._add(_DatagramServer((self.bind, port), self))

    def listen_tcp(self, port=DEFAULT_PORT):
        """Messages framed by octet counting, RFC 6587. Returns the port bound."""
        return self._add(_StreamServer((self.bind, port), self, "tcp"))

    def listen_tls(self, certificate, key, port=DEFAULT_TLS_PORT, client_ca=None):
        """As TCP, inside TLS. With client_ca, a client must present a
        certificate that authority signed. Returns the port bound."""
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(certificate, key)
        if client_ca is not None:
            context.verify_mode = ssl.CERT_REQUIRED
            context.load_verify_locations(client_ca)
        transport = "tls" if client_ca is None else "mtls"
        return self._add(_StreamServer((self.bind, port), self, transport, context))

    def start(self):
        for server in self._servers:
            thread = threading.Thread(target=server.serve_forever, daemon=True)
            thread.start()
            self._threads.append(thread)

    def stop(self):
        for server in self._servers:
            server.shutdown()
            server.server_close()
        for thread in self._threads:
            thread.join()
        self._servers = []
        self._threads = []

    def wait_for(self, predicate, timeout):
        """True once a received message satisfies predicate(transport, text)."""
        with self._arrived:
            return self._arrived.wait_for(
                lambda: any(predicate(transport, text) for transport, text in self.messages), timeout
            )

    def received(self, transport, data):
        text = data.decode("utf-8", errors="replace")
        with self._arrived:
            self.messages.append((transport, text))
            self._arrived.notify_all()
        if self._on_message is not None:
            self._on_message(transport, text)

    def _add(self, server):
        self._servers.append(server)
        return server.server_address[1]


class _DatagramServer(socketserver.ThreadingMixIn, socketserver.UDPServer):
    daemon_threads = True
    max_packet_size = LONGEST_DATAGRAM

    def __init__(self, address, collector):
        self.collector = collector
        self.transport = "udp"
        super().__init__(address, _DatagramHandler)


class _StreamServer(socketserver.ThreadingMixIn, socketserver.TCPServer):
    allow_reuse_address = True
    daemon_threads = True

    def __init__(self, address, collector, transport, context=None):
        self.collector = collector
        self.transport = transport
        self.context = context
        super().__init__(address, _StreamHandler)


class _DatagramHandler(socketserver.BaseRequestHandler):
    def handle(self):
        data, _ = self.request
        self.server.collector.received(self.server.transport, data)


class _StreamHandler(socketserver.BaseRequestHandler):
    def handle(self):
        connection = self.request
        try:
            if self.server.context is not None:
                connection = self.server.context.wrap_socket(connection, server_side=True)
            with connection.makefile("rb") as stream:
                frame = _read_frame(stream)
                while frame is not None:
                    self.server.collector.received(self.server.transport, frame)
                    frame = _read_frame(stream)
        except (OSError, ValueError) as error:
            # A refused handshake, a reset connection or a frame that is not
            # octet counted ends this connection and no other.
            print(f"{self.server.transport} connection closed: {error}", file=sys.stderr)
        finally:
            connection.close()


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

    collector = Collector(arguments.bind, on_message=lambda transport, text: print(f"{transport}: {text}", flush=True))
    listening = [f"udp {collector.listen_udp(arguments.port)}", f"tcp {collector.listen_tcp(arguments.port)}"]
    if arguments.tls_certificate is not None:
        port = collector.listen_tls(arguments.tls_certificate, arguments.tls_key, arguments.tls_port, arguments.client_ca)
        listening.append(f"{'tls' if arguments.client_ca is None else 'mtls'} {port}")
    collector.start()
    print(f"listening on {arguments.bind}: {', '.join(listening)}. Ctrl+C stops it.", file=sys.stderr, flush=True)
    try:
        threading.Event().wait()
    except KeyboardInterrupt:
        pass
    finally:
        collector.stop()
    return 0


if __name__ == "__main__":
    sys.exit(main())
