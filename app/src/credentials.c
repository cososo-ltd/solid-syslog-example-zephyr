/* The device's own certificate and private key, built into the application
 * from certificates/ and given to Zephyr's TLS. */
#include "credentials.h"

#include <stddef.h>

#include <zephyr/net/tls_credentials.h>
#include <zephyr/sys/printk.h>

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

static void add(sec_tag_t tag, enum tls_credential_type type, const unsigned char* pem, size_t size, const char* what);

void credentials_register(void)
{
    add(CREDENTIALS_DEVICE_TAG, TLS_CREDENTIAL_PUBLIC_CERTIFICATE, device_certificate, sizeof(device_certificate),
        "the device's certificate");
    add(CREDENTIALS_DEVICE_TAG, TLS_CREDENTIAL_PRIVATE_KEY, device_key, sizeof(device_key),
        "the device's private key");
}

static void add(sec_tag_t tag, enum tls_credential_type type, const unsigned char* pem, size_t size, const char* what)
{
    int result = tls_credential_add(tag, type, pem, size);

    if (result != 0)
    {
        printk("%s was not registered: %d\n", what, result);
    }
}
