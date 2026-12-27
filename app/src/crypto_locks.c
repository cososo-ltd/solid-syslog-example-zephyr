/* Gives Mbed TLS and PSA Crypto the locks they take around what their threads
 * share: the heap, the table of keys and the random number generator. Zephyr
 * builds them without locking, which is sound while one thread makes every
 * TLS connection. The HTTP server's is the only thread of the application's
 * own that makes any, so by itself it needs no locks. A product of this kind
 * soon has a second thread in TLS, a logger, an MQTT client or an update
 * client, and either can then interrupt the other part-way through an
 * allocation. So the locks are here from the start.
 *
 * mbedtls/tf_psa_crypto_user_config.h turns the locking on. This file is all
 * the application has to supply: Zephyr's mutex and condition variable behind
 * the functions Mbed TLS calls. Zephyr is to supply the same itself, and this
 * file goes when it does:
 * https://github.com/zephyrproject-rtos/zephyr/pull/124684 */
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/toolchain.h>

#include <mbedtls/threading.h>

/* Zephyr sets Mbed TLS up, heap and all, at the default priority of the
 * POST_KERNEL level. The locks have to be there first. */
#define CRYPTO_LOCKS_INIT_PRIORITY 0
BUILD_ASSERT(CRYPTO_LOCKS_INIT_PRIORITY < CONFIG_KERNEL_INIT_PRIORITY_DEFAULT);

static int hand_over(void);
static int mutex_init(mbedtls_platform_mutex_t* mutex);
static void mutex_destroy(mbedtls_platform_mutex_t* mutex);
static int mutex_lock(mbedtls_platform_mutex_t* mutex);
static int mutex_unlock(mbedtls_platform_mutex_t* mutex);
static int condition_init(mbedtls_platform_condition_variable_t* condition);
static void condition_destroy(mbedtls_platform_condition_variable_t* condition);
static int condition_signal(mbedtls_platform_condition_variable_t* condition);
static int condition_broadcast(mbedtls_platform_condition_variable_t* condition);
static int condition_wait(mbedtls_platform_condition_variable_t* condition, mbedtls_platform_mutex_t* mutex);

SYS_INIT(hand_over, POST_KERNEL, CRYPTO_LOCKS_INIT_PRIORITY);

static int hand_over(void)
{
    mbedtls_threading_set_alt(mutex_init, mutex_destroy, mutex_lock, mutex_unlock, condition_init, condition_destroy,
                              condition_signal, condition_broadcast, condition_wait);
    return 0;
}

static int mutex_init(mbedtls_platform_mutex_t* mutex)
{
    return k_mutex_init(mutex);
}

/* A Zephyr mutex holds nothing to give back. */
static void mutex_destroy(mbedtls_platform_mutex_t* mutex)
{
    ARG_UNUSED(mutex);
}

static int mutex_lock(mbedtls_platform_mutex_t* mutex)
{
    return k_mutex_lock(mutex, K_FOREVER);
}

static int mutex_unlock(mbedtls_platform_mutex_t* mutex)
{
    return k_mutex_unlock(mutex);
}

static int condition_init(mbedtls_platform_condition_variable_t* condition)
{
    return k_condvar_init(condition);
}

/* Nor does a condition variable. */
static void condition_destroy(mbedtls_platform_condition_variable_t* condition)
{
    ARG_UNUSED(condition);
}

static int condition_signal(mbedtls_platform_condition_variable_t* condition)
{
    return k_condvar_signal(condition);
}

/* Zephyr answers with how many threads it woke, and Mbed TLS takes anything
 * but zero as a failure. */
static int condition_broadcast(mbedtls_platform_condition_variable_t* condition)
{
    int woken = k_condvar_broadcast(condition);

    return (woken < 0) ? woken : 0;
}

static int condition_wait(mbedtls_platform_condition_variable_t* condition, mbedtls_platform_mutex_t* mutex)
{
    return k_condvar_wait(condition, mutex, K_FOREVER);
}
