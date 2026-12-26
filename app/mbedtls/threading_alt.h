/* The locks Mbed TLS and PSA Crypto take, which are Zephyr's. Mbed TLS
 * includes this file by this name when it is built with
 * MBEDTLS_THREADING_ALT. */
#ifndef THREADING_ALT_H
#define THREADING_ALT_H

#include <zephyr/kernel.h>

typedef struct k_mutex mbedtls_platform_mutex_t;
typedef struct k_condvar mbedtls_platform_condition_variable_t;

#endif /* THREADING_ALT_H */
