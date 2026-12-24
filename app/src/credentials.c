/* The certificate of the example's own authority, certificates/ca.pem, built
 * into the application and given to Zephyr's TLS. Built only at a posture
 * over TLS. */
#include "credentials.h"

#include <zephyr/net/tls_credentials.h>
#include <zephyr/sys/printk.h>

/* The file's bytes, which the build writes out as ca.pem.inc, and the
 * terminator that marks them as PEM to the parser. Zephyr keeps the pointer
 * it is given and makes no copy, so the array is static. */
static const unsigned char authority[] = {
#include "ca.pem.inc"
    0x00,
};

void credentials_register(void)
{
    int result = tls_credential_add(
        CONFIG_SOLIDSYSLOG_ZEPHYR_LOGGER_TLS_TRUST_TAG, TLS_CREDENTIAL_CA_CERTIFICATE, authority, sizeof(authority));

    if (result != 0)
    {
        printk("the authority's certificate was not registered: %d\n", result);
    }
}
