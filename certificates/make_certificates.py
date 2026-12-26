"""Make the certificates the example uses.

It makes a certificate authority and, signed by it, a certificate for the
device and one for the collector, and writes five files beside this script:

    ca.pem              the authority's certificate, which a browser or curl
                        is given to check the device by, and which the
                        collector checks a device by
    device.pem          the device's certificate, which the application is
                        built with: it serves its page with it
    device-key.pem      the device's private key, likewise
    collector.pem       the collector's certificate
    collector-key.pem   the collector's private key

The device's certificate is for the name each board's file in app/boards gives
the device, so one certificate serves both boards. It is also for localhost
and 127.0.0.1, which is where QEMU puts the device's page.

The authority's private key is used to sign and then thrown away, so nothing
else can be signed by this authority. They are an example's certificates, good
for a desk and for nothing else: a product's come from its own authority.

It needs the Python package "cryptography", which the environment Zephyr's
Getting Started guide sets up already has.

    python make_certificates.py
    python make_certificates.py --force
"""

import argparse
import datetime
import ipaddress
import os
import pathlib
import sys

from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.x509.oid import ExtendedKeyUsageOID, NameOID

DEFAULT_COLLECTOR_NAME = "collector.example"
# CONFIG_NET_HOSTNAME in each board's file in app/boards.
DEFAULT_DEVICE_NAMES = ["zephyr-qemu", "zephyr-nucleo"]
DEFAULT_DAYS = 30
# A device whose clock is a little behind must not find a new certificate not
# yet valid.
ALLOWANCE_FOR_A_SLOW_CLOCK = datetime.timedelta(hours=1)

HERE = pathlib.Path(__file__).resolve().parent
AUTHORITY_CERTIFICATE = HERE / "ca.pem"
COLLECTOR_CERTIFICATE = HERE / "collector.pem"
COLLECTOR_KEY = HERE / "collector-key.pem"
DEVICE_CERTIFICATE = HERE / "device.pem"
DEVICE_KEY = HERE / "device-key.pem"
EVERY_FILE = (AUTHORITY_CERTIFICATE, COLLECTOR_CERTIFICATE, COLLECTOR_KEY, DEVICE_CERTIFICATE, DEVICE_KEY)


def main():
    parser = argparse.ArgumentParser(description="Make the certificates the example uses.")
    parser.add_argument(
        "--device-name",
        action="append",
        metavar="NAME",
        help="a name the device's certificate is for, which a browser checks. Give it once "
        f"for each name (default: {' and '.join(DEFAULT_DEVICE_NAMES)})",
    )
    parser.add_argument(
        "--collector-name",
        default=DEFAULT_COLLECTOR_NAME,
        help="the name the collector's certificate is for, which the application checks (default: %(default)s)",
    )
    parser.add_argument(
        "--days", type=int, default=DEFAULT_DAYS, help="how long the certificates are valid (default: %(default)s)"
    )
    parser.add_argument("--force", action="store_true", help="replace certificates that are already there")
    arguments = parser.parse_args()

    device_names = arguments.device_name or DEFAULT_DEVICE_NAMES
    already_there = [path.name for path in EVERY_FILE if path.exists()]
    if already_there and not arguments.force:
        print(
            f"{', '.join(already_there)} already there. --force replaces them, "
            "and an application built with the old ones then has to be built again.",
            file=sys.stderr,
        )
        return 1

    starts = datetime.datetime.now(datetime.timezone.utc) - ALLOWANCE_FOR_A_SLOW_CLOCK
    ends = starts + ALLOWANCE_FOR_A_SLOW_CLOCK + datetime.timedelta(days=arguments.days)

    authority_key = ec.generate_private_key(ec.SECP256R1())
    authority = _authority_certificate(authority_key, starts, ends)
    collector_key = ec.generate_private_key(ec.SECP256R1())
    collector = _collector_certificate(arguments.collector_name, collector_key, authority, authority_key, starts, ends)
    device_key = ec.generate_private_key(ec.SECP256R1())
    device = _device_certificate(device_names, device_key, authority, authority_key, starts, ends)

    AUTHORITY_CERTIFICATE.write_bytes(authority.public_bytes(serialization.Encoding.PEM))
    COLLECTOR_CERTIFICATE.write_bytes(collector.public_bytes(serialization.Encoding.PEM))
    _write_private_key(COLLECTOR_KEY, collector_key)
    DEVICE_CERTIFICATE.write_bytes(device.public_bytes(serialization.Encoding.PEM))
    _write_private_key(DEVICE_KEY, device_key)

    print(f"made {', '.join(path.name for path in EVERY_FILE)} in {HERE}")
    print(f"the device's certificate is for {', '.join(device_names)}, localhost and 127.0.0.1")
    print(f"the collector's certificate is for {arguments.collector_name}")
    print(f"valid until {ends:%Y-%m-%d %H:%M} UTC")
    return 0


def _authority_certificate(key, starts, ends):
    name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, "SolidSyslog example authority")])
    return (
        x509.CertificateBuilder()
        .subject_name(name)
        .issuer_name(name)
        .public_key(key.public_key())
        .serial_number(x509.random_serial_number())
        .not_valid_before(starts)
        .not_valid_after(ends)
        .add_extension(x509.BasicConstraints(ca=True, path_length=0), critical=True)
        .add_extension(_key_usage(signs_certificates=True), critical=True)
        .add_extension(x509.SubjectKeyIdentifier.from_public_key(key.public_key()), critical=False)
        .sign(key, hashes.SHA256())
    )


def _collector_certificate(collector_name, key, authority, authority_key, starts, ends):
    purposes = [ExtendedKeyUsageOID.SERVER_AUTH]
    return (
        _to_be_signed(collector_name, key, purposes, authority, authority_key, starts, ends)
        .add_extension(x509.SubjectAlternativeName([x509.DNSName(collector_name)]), critical=False)
        .sign(authority_key, hashes.SHA256())
    )


def _device_certificate(device_names, key, authority, authority_key, starts, ends):
    """The device is a server to a browser and a client to a collector, and
    proves itself to both with this one certificate."""
    purposes = [ExtendedKeyUsageOID.SERVER_AUTH, ExtendedKeyUsageOID.CLIENT_AUTH]
    names = [x509.DNSName(name) for name in device_names] + [
        x509.DNSName("localhost"),
        x509.IPAddress(ipaddress.ip_address("127.0.0.1")),
    ]
    return (
        _to_be_signed(device_names[0], key, purposes, authority, authority_key, starts, ends)
        .add_extension(x509.SubjectAlternativeName(names), critical=False)
        .sign(authority_key, hashes.SHA256())
    )


def _to_be_signed(name, key, purposes, authority, authority_key, starts, ends):
    """What the collector's certificate and the device's share: a name, a key,
    and the purposes the authority signs it for."""
    return (
        x509.CertificateBuilder()
        .subject_name(x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, name)]))
        .issuer_name(authority.subject)
        .public_key(key.public_key())
        .serial_number(x509.random_serial_number())
        .not_valid_before(starts)
        .not_valid_after(ends)
        .add_extension(x509.BasicConstraints(ca=False, path_length=None), critical=True)
        .add_extension(_key_usage(signs_certificates=False), critical=True)
        .add_extension(x509.ExtendedKeyUsage(purposes), critical=False)
        .add_extension(x509.SubjectKeyIdentifier.from_public_key(key.public_key()), critical=False)
        .add_extension(
            x509.AuthorityKeyIdentifier.from_issuer_public_key(authority_key.public_key()), critical=False
        )
    )


def _key_usage(signs_certificates):
    return x509.KeyUsage(
        digital_signature=not signs_certificates,
        content_commitment=False,
        key_encipherment=False,
        data_encipherment=False,
        key_agreement=False,
        key_cert_sign=signs_certificates,
        crl_sign=signs_certificates,
        encipher_only=False,
        decipher_only=False,
    )


def _write_private_key(path, key):
    pem = key.private_bytes(
        serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()
    )
    # Made readable by its owner alone where the system has such a thing; on
    # Windows the mode is ignored and the file takes its folder's permissions.
    # A file already there would keep the mode it has, so it is removed and
    # the key goes into a new one.
    path.unlink(missing_ok=True)
    binary = getattr(os, "O_BINARY", 0)
    descriptor = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL | binary, 0o600)
    with os.fdopen(descriptor, "wb") as file:
        file.write(pem)


if __name__ == "__main__":
    sys.exit(main())
