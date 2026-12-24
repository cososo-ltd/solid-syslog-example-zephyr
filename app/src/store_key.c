/* The key the store's records are sealed under: one the device makes for
 * itself, which PSA Crypto holds under the id Kconfig names to the logger and
 * keeps across a restart. The key is never in the source or the build, and
 * the application never reads it. Built only at a posture that seals the
 * store. */
#include "store_key.h"

#include <stdbool.h>

#include <psa/crypto.h>
#include <zephyr/sys/printk.h>

#include "SolidSyslogZephyrLogger.h"

#define STORE_KEY_ID ((psa_key_id_t)CONFIG_SOLIDSYSLOG_ZEPHYR_LOGGER_STORE_KEY_ID)
#define STORE_KEY_BITS 256

/* What the key is, and the one thing it may do, which the posture's policy
 * decides: encrypt and decrypt with AES-GCM, or make and check an HMAC-SHA256. */
#if defined(CONFIG_SOLIDSYSLOG_ZEPHYR_LOGGER_STORE_POLICY_AES_GCM)
#define STORE_KEY_TYPE PSA_KEY_TYPE_AES
#define STORE_KEY_ALGORITHM PSA_ALG_GCM
#define STORE_KEY_USAGE (PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT)
#else
#define STORE_KEY_TYPE PSA_KEY_TYPE_HMAC
#define STORE_KEY_ALGORITHM PSA_ALG_HMAC(PSA_ALG_SHA_256)
#define STORE_KEY_USAGE (PSA_KEY_USAGE_SIGN_MESSAGE | PSA_KEY_USAGE_VERIFY_MESSAGE)
#endif

static bool is_held(void);
static void generate(void);

void store_key_provide(void)
{
    psa_status_t status = psa_crypto_init();

    if (status != PSA_SUCCESS)
    {
        printk("PSA Crypto did not start: %d\n", (int)status);
    }

    if (!is_held())
    {
        generate();
    }

    /* Without its key the store stays not ready, and records wait. */
    SolidSyslogZephyrLogger_SetStoreReady(is_held());
}

static bool is_held(void)
{
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    bool held = psa_get_key_attributes(STORE_KEY_ID, &attributes) == PSA_SUCCESS;

    psa_reset_key_attributes(&attributes);
    return held;
}

/* A persistent key, which PSA keeps in Zephyr's secure storage, and which may
 * do what the store's policy asks of it and nothing else. */
static void generate(void)
{
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_key_id_t key = PSA_KEY_ID_NULL;
    psa_status_t status;

    psa_set_key_lifetime(&attributes, PSA_KEY_LIFETIME_PERSISTENT);
    psa_set_key_id(&attributes, STORE_KEY_ID);
    psa_set_key_type(&attributes, STORE_KEY_TYPE);
    psa_set_key_bits(&attributes, STORE_KEY_BITS);
    psa_set_key_algorithm(&attributes, STORE_KEY_ALGORITHM);
    psa_set_key_usage_flags(&attributes, STORE_KEY_USAGE);

    status = psa_generate_key(&attributes, &key);
    if (status == PSA_SUCCESS)
    {
        printk("made the store's key\n");
    }
    else
    {
        printk("the store's key was not made: %d\n", (int)status);
    }
}
