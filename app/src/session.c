/* A login's session. The token is the time the session ends and an
 * HMAC-SHA256 over it, so the device keeps no list of sessions: it believes a
 * token it can check. The key is one the device makes for itself, which PSA
 * Crypto holds and keeps across a restart, so a session outlasts one too. The
 * key is never in the source or the build, and the application never reads
 * it. */
#include "session.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <psa/crypto.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#include "wall_clock.h"

/* The first of the range of key ids Zephyr leaves to an application. */
#define SESSION_KEY_ID ((psa_key_id_t)0x30000000)
#define SESSION_KEY_BITS 256
#define SESSION_ALGORITHM PSA_ALG_HMAC(PSA_ALG_SHA_256)
#define SESSION_SECONDS (15 * 60)

#define END_DIGITS 8
#define MAC_BYTES 32
#define MAC_DIGITS (2 * MAC_BYTES)
#define SEPARATOR '.'

static bool key_is_held(void);
static void make_key(void);
static bool has_token_shape(const char* text);
static bool is_signed_by_this_device(const char* text);
static bool has_ended(const char* text);

void session_start(void)
{
    psa_status_t status = psa_crypto_init();

    if (status != PSA_SUCCESS)
    {
        printk("PSA Crypto did not start: %d\n", (int)status);
    }

    if (!key_is_held())
    {
        make_key();
    }
}

static bool key_is_held(void)
{
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    bool held = psa_get_key_attributes(SESSION_KEY_ID, &attributes) == PSA_SUCCESS;

    psa_reset_key_attributes(&attributes);
    return held;
}

/* A persistent key, which PSA keeps in Zephyr's secure storage, and which may
 * make and check an HMAC-SHA256 and nothing else. */
static void make_key(void)
{
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_key_id_t key = PSA_KEY_ID_NULL;
    psa_status_t status;

    psa_set_key_lifetime(&attributes, PSA_KEY_LIFETIME_PERSISTENT);
    psa_set_key_id(&attributes, SESSION_KEY_ID);
    psa_set_key_type(&attributes, PSA_KEY_TYPE_HMAC);
    psa_set_key_bits(&attributes, SESSION_KEY_BITS);
    psa_set_key_algorithm(&attributes, SESSION_ALGORITHM);
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_SIGN_MESSAGE | PSA_KEY_USAGE_VERIFY_MESSAGE);

    status = psa_generate_key(&attributes, &key);
    if (status == PSA_SUCCESS)
    {
        printk("made the session key\n");
    }
    else
    {
        printk("the session key was not made: %d\n", (int)status);
    }
}

bool session_issue(char* token, size_t size)
{
    uint8_t mac[MAC_BYTES];
    size_t mac_length = 0;
    bool issued = false;

    if (size >= SESSION_TOKEN_SIZE)
    {
        snprintk(token, size, "%08x%c", (unsigned int)(wall_clock_seconds() + SESSION_SECONDS), SEPARATOR);
        issued = psa_mac_compute(SESSION_KEY_ID, SESSION_ALGORITHM, (const uint8_t*) token, END_DIGITS, mac,
                                 sizeof(mac), &mac_length) == PSA_SUCCESS;
        (void)bin2hex(mac, mac_length, &token[END_DIGITS + 1], size - (END_DIGITS + 1));
    }

    if (!issued && (size > 0))
    {
        token[0] = '\0';
    }
    return issued;
}

bool session_is_valid(const char* text)
{
    return has_token_shape(text) && is_signed_by_this_device(text) && !has_ended(text);
}

static bool has_token_shape(const char* text)
{
    return (strnlen(text, SESSION_TOKEN_SIZE) >= (SESSION_TOKEN_SIZE - 1)) && (text[END_DIGITS] == SEPARATOR);
}

static bool is_signed_by_this_device(const char* text)
{
    uint8_t mac[MAC_BYTES];
    bool is_signed = false;

    if (hex2bin(&text[END_DIGITS + 1], MAC_DIGITS, mac, sizeof(mac)) == sizeof(mac))
    {
        is_signed = psa_mac_verify(SESSION_KEY_ID, SESSION_ALGORITHM, (const uint8_t*) text, END_DIGITS, mac,
                                   sizeof(mac)) == PSA_SUCCESS;
    }
    return is_signed;
}

/* Read only once the signature has been checked, so the digits are the
 * device's own. */
static bool has_ended(const char* text)
{
    char digits[END_DIGITS + 1] = {0};

    memcpy(digits, text, END_DIGITS);
    return (int64_t)strtoul(digits, NULL, 16) <= wall_clock_seconds();
}
