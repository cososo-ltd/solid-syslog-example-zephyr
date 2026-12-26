/* The device's own certificate and private key, and the certificate of the
 * authority that issued the collector's, built into the application from
 * certificates/ and given to Zephyr's TLS. */
#include "credentials.h"

#include <stddef.h>

#include <zephyr/net/tls_credentials.h>
#include <zephyr/sys/printk.h>
#include <zephyr/toolchain.h>

/* The logger is told its tags in prj.conf, and they are these. */
BUILD_ASSERT(CONFIG_SOLIDSYSLOG_ZEPHYR_LOGGER_TLS_CLIENT_TAG == CREDENTIALS_DEVICE_TAG);
BUILD_ASSERT(CONFIG_SOLIDSYSLOG_ZEPHYR_LOGGER_TLS_TRUST_TAG == CREDENTIALS_AUTHORITY_TAG);

/* Each array is a file's bytes, which the build writes out as an .inc, and
 * the terminator that marks them as PEM to the parser. Zephyr keeps the
 * pointer it is given and makes no copy, so the arrays are static.
 *
 * An example's shortcut. Every device built from one run of
 * make_certificates.py has this one identity, and its private key is in the
 * image for whoever has the image to read. A product gives each device a key
 * of its own, kept where it cannot be read out. */
static const unsigned char device_certificate[] = {
#include "device.pem.inc"
    0x00,
};

static const unsigned char device_key[] = {
#include "device-key.pem.inc"
    0x00,
};

static const unsigned char authority_certificate[] = {
#include "ca.pem.inc"
    0x00,
};

static void add(sec_tag_t tag, enum tls_credential_type type, const unsigned char* pem, size_t size, const char* what);

void credentials_register(void)
{
    add(CREDENTIALS_DEVICE_TAG, TLS_CREDENTIAL_PUBLIC_CERTIFICATE, device_certificate, sizeof(device_certificate),
        "the device's certificate");
    add(CREDENTIALS_DEVICE_TAG, TLS_CREDENTIAL_PRIVATE_KEY, device_key, sizeof(device_key),
        "the device's private key");
    add(CREDENTIALS_AUTHORITY_TAG, TLS_CREDENTIAL_CA_CERTIFICATE, authority_certificate,
        sizeof(authority_certificate), "the authority's certificate");
}

static void add(sec_tag_t tag, enum tls_credential_type type, const unsigned char* pem, size_t size, const char* what)
{
    int result = tls_credential_add(tag, type, pem, size);

    if (result != 0)
    {
        printk("%s was not registered: %d\n", what, result);
    }
}
