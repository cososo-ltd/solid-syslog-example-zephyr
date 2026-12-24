/* What the application checks a collector by and proves itself with, at a
 * posture over TLS. */
#ifndef CREDENTIALS_H
#define CREDENTIALS_H

/* Gives Zephyr's TLS the certificate of the example's own authority and, at a
 * posture whose fragment names a tag for them, the device's own certificate
 * and private key, each under the tag Kconfig names to the logger. Called
 * once, before the logger is told where the collector is. */
void credentials_register(void);

#endif /* CREDENTIALS_H */
