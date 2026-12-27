/* Added to the configuration Zephyr builds Mbed TLS and PSA Crypto with, which
 * has no locking in it. An application with one thread in TLS needs none. One
 * with two does, since each can interrupt the other inside the library: these
 * turn its locking on, and say the application supplies the locks.
 * threading_alt.h has their types, and src/crypto_locks.c hands them over.
 *
 * Zephyr is to supply the locks itself, and these files go when it does:
 * https://github.com/zephyrproject-rtos/zephyr/pull/124684 */
#ifndef TF_PSA_CRYPTO_USER_CONFIG_H
#define TF_PSA_CRYPTO_USER_CONFIG_H

#define MBEDTLS_THREADING_C
#define MBEDTLS_THREADING_ALT

#endif /* TF_PSA_CRYPTO_USER_CONFIG_H */
