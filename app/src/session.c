/* A login's session. The token says when the session ends and carries an
 * HMAC-SHA256 over that, so the device keeps no list of sessions: it believes
 * a token it can check. The key is one the device makes for itself, which PSA
 * Crypto holds and keeps across a restart. It is never in the source or the
 * build, and the application never reads it.
 *
 * A device that knows the time of day ends a session by it, and such a
 * session outlasts a restart, since the key does. A device that does not yet
 * know the time ends the session by how long it has been up, and that session
 * belongs to the start it was made in, which the token names.
 *
 * With no list of sessions there is no striking one off it. Signing out
 * replaces the key instead, which ends every session at once: the device has
 * one user, so they are all that user's. */
#include "session.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <psa/crypto.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#include "boot_count.h"
#include "wall_clock.h"

/* The first of the range of key ids Zephyr leaves to an application. */
#define SESSION_KEY_ID ((psa_key_id_t)0x30000000)
#define SESSION_KEY_BITS 256
#define SESSION_ALGORITHM PSA_ALG_HMAC(PSA_ALG_SHA_256)
#define SESSION_SECONDS (15 * 60)

/* What is signed: which clock the session ends by, when it ends, and the
 * start it was made in. */
#define ENDS_BY_TIME_OF_DAY 't'
#define ENDS_BY_UPTIME 'u'
#define FIELD_DIGITS 8
#define END_AT 1
#define START_AT (END_AT + FIELD_DIGITS)
#define CLAIM_LENGTH (START_AT + FIELD_DIGITS)
#define MAC_AT (CLAIM_LENGTH + 1)
#define MAC_BYTES 32
#define MAC_DIGITS (2 * MAC_BYTES)
#define SEPARATOR '.'

static bool key_is_held(void);
static psa_status_t make_key(void);
static void write_claim(char* token, size_t size);
static bool has_token_shape(const char* text);
static bool is_signed_by_this_device(const char* text);
static bool has_ended(const char* text);
static uint32_t read_digits(const char* digits);

void session_start(void)
{
    psa_status_t status = psa_crypto_init();

    if (status != PSA_SUCCESS)
    {
        printk("PSA Crypto did not start: %d\n", (int)status);
    }

    if (!key_is_held())
    {
        status = make_key();
        if (status == PSA_SUCCESS)
        {
            printk("made the session key\n");
        }
        else
        {
            printk("the session key was not made: %d\n", (int)status);
        }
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
static psa_status_t make_key(void)
{
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_key_id_t key = PSA_KEY_ID_NULL;

    psa_set_key_lifetime(&attributes, PSA_KEY_LIFETIME_PERSISTENT);
    psa_set_key_id(&attributes, SESSION_KEY_ID);
    psa_set_key_type(&attributes, PSA_KEY_TYPE_HMAC);
    psa_set_key_bits(&attributes, SESSION_KEY_BITS);
    psa_set_key_algorithm(&attributes, SESSION_ALGORITHM);
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_SIGN_MESSAGE | PSA_KEY_USAGE_VERIFY_MESSAGE);

    return psa_generate_key(&attributes, &key);
}

bool session_issue(char* token, size_t size)
{
    uint8_t mac[MAC_BYTES];
    size_t mac_length = 0;
    bool issued = false;

    if (size >= SESSION_TOKEN_SIZE)
    {
        write_claim(token, size);
        issued = psa_mac_compute(SESSION_KEY_ID, SESSION_ALGORITHM, (const uint8_t*) token, CLAIM_LENGTH, mac,
                                 sizeof(mac), &mac_length) == PSA_SUCCESS;
        (void)bin2hex(mac, mac_length, &token[MAC_AT], size - MAC_AT);
    }

    if (!issued && (size > 0))
    {
        token[0] = '\0';
    }
    return issued;
}

static void write_claim(char* token, size_t size)
{
    bool knows_the_time = wall_clock_is_set();
    int64_t now = knows_the_time ? wall_clock_seconds() : (int64_t)k_uptime_seconds();

    snprintk(token, size, "%c%08x%08x%c", knows_the_time ? ENDS_BY_TIME_OF_DAY : ENDS_BY_UPTIME,
             (unsigned int)(now + SESSION_SECONDS), (unsigned int)boot_count(), SEPARATOR);
}

bool session_is_valid(const char* text)
{
    return has_token_shape(text) && is_signed_by_this_device(text) && !has_ended(text);
}

static bool has_token_shape(const char* text)
{
    return (strnlen(text, SESSION_TOKEN_SIZE) >= (SESSION_TOKEN_SIZE - 1)) && (text[CLAIM_LENGTH] == SEPARATOR);
}

static bool is_signed_by_this_device(const char* text)
{
    uint8_t mac[MAC_BYTES];
    bool is_signed = false;

    if (hex2bin(&text[MAC_AT], MAC_DIGITS, mac, sizeof(mac)) == sizeof(mac))
    {
        is_signed = psa_mac_verify(SESSION_KEY_ID, SESSION_ALGORITHM, (const uint8_t*) text, CLAIM_LENGTH, mac,
                                   sizeof(mac)) == PSA_SUCCESS;
    }
    return is_signed;
}

/* Read only once the signature has been checked, so the claim is the
 * device's own. A session that ends by the time of day cannot be judged by a
 * device that does not know it, and is taken as ended until it does. One that
 * ends by uptime ended with the start it was made in. */
static bool has_ended(const char* text)
{
    int64_t end = (int64_t)read_digits(&text[END_AT]);
    bool ended = true;

    if (text[0] == ENDS_BY_TIME_OF_DAY)
    {
        ended = !wall_clock_is_set() || (end <= wall_clock_seconds());
    }
    else if ((text[0] == ENDS_BY_UPTIME) && (read_digits(&text[START_AT]) == boot_count()))
    {
        ended = end <= (int64_t)k_uptime_seconds();
    }
    else
    {
        /* A session of another start. */
    }
    return ended;
}

static uint32_t read_digits(const char* digits)
{
    char text[FIELD_DIGITS + 1] = {0};

    memcpy(text, digits, FIELD_DIGITS);
    return (uint32_t)strtoul(text, NULL, 16);
}

/* The sessions end with the key they were signed under, so they have ended
 * once it is destroyed, whether or not another is then made. Without
 * another no session can be signed, and every login is refused until the
 * device restarts and makes one. */
bool session_end_all(void)
{
    psa_status_t status = psa_destroy_key(SESSION_KEY_ID);
    bool ended = status == PSA_SUCCESS;

    if (ended)
    {
        status = make_key();
    }

    if (status != PSA_SUCCESS)
    {
        printk("the session key was not replaced: %d\n", (int)status);
    }
    return ended;
}
