/* What the device proves itself with over TLS, and what it checks a collector
 * by. */
#ifndef CREDENTIALS_H
#define CREDENTIALS_H

/* The tag Zephyr's TLS knows the device's certificate and key by. */
#define CREDENTIALS_DEVICE_TAG 2

/* The tag Zephyr's TLS knows the certificate of the example's authority by,
 * which issued the collector's. */
#define CREDENTIALS_AUTHORITY_TAG 1

/* Gives Zephyr's TLS the device's certificate and private key under
 * CREDENTIALS_DEVICE_TAG, and the authority's certificate under
 * CREDENTIALS_AUTHORITY_TAG. Called once, before anything opens a TLS socket. */
void credentials_register(void);

#endif /* CREDENTIALS_H */
