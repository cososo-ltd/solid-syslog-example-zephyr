/* The device's own certificate and private key, which it proves itself with
 * over TLS. */
#ifndef CREDENTIALS_H
#define CREDENTIALS_H

/* The tag Zephyr's TLS knows the device's certificate and key by. */
#define CREDENTIALS_DEVICE_TAG 2

/* Gives Zephyr's TLS the device's certificate and private key under
 * CREDENTIALS_DEVICE_TAG. Called once, before anything opens a TLS socket. */
void credentials_register(void);

#endif /* CREDENTIALS_H */
