/* The key the logger's store encrypts its records under: one the device makes
 * for itself, which PSA Crypto holds under the id app/prj.conf names to the
 * logger, and keeps across a restart. The key is never in the source or the
 * build, and the application never reads it. */
#include "store_key.h"

#include <stdbool.h>

#include <psa/crypto.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/printk.h>

#include "SolidSyslogZephyrLoggerApplication.h"

#define STORE_KEY_ID ((psa_key_id_t)CONFIG_SOLIDSYSLOG_LOGGER_STORE_KEY_ID)
#define STORE_KEY_BITS 256

static atomic_t store_key_is_there;

static bool key_is_held(void);
static psa_status_t make_key(void);

void store_key_provide(void)
{
    psa_status_t status = psa_crypto_init();

    if (status != PSA_SUCCESS)
    {
        printk("PSA Crypto did not start: %d\n", (int)status);
    }
    else if (!key_is_held())
    {
        status = make_key();
        if (status == PSA_SUCCESS)
        {
            printk("made the store's key\n");
        }
        else
        {
            printk("the store's key was not made: %d\n", (int)status);
        }
    }

    atomic_set(&store_key_is_there, (status == PSA_SUCCESS) ? 1 : 0);
}

/* The logger asks this at each pass of its thread. Without its key the store
 * stays not ready, and records wait in the logger's buffer. */
bool SolidSyslogZephyrLogger_IsStoreReady(void)
{
    return atomic_get(&store_key_is_there) != 0;
}

static bool key_is_held(void)
{
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    bool held = psa_get_key_attributes(STORE_KEY_ID, &attributes) == PSA_SUCCESS;

    psa_reset_key_attributes(&attributes);
    return held;
}

/* A persistent key, which PSA keeps in Zephyr's secure storage. It may
 * encrypt and decrypt with AES-GCM and do nothing else. */
static psa_status_t make_key(void)
{
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_key_id_t key = PSA_KEY_ID_NULL;

    psa_set_key_lifetime(&attributes, PSA_KEY_LIFETIME_PERSISTENT);
    psa_set_key_id(&attributes, STORE_KEY_ID);
    psa_set_key_type(&attributes, PSA_KEY_TYPE_AES);
    psa_set_key_bits(&attributes, STORE_KEY_BITS);
    psa_set_key_algorithm(&attributes, PSA_ALG_GCM);
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT);

    return psa_generate_key(&attributes, &key);
}
