/* What the application trusts a collector by, at a posture over TLS. */
#ifndef CREDENTIALS_H
#define CREDENTIALS_H

/* Gives Zephyr's TLS the certificate of the example's own authority, under the
 * tag Kconfig names to the logger. Called once, before the logger is told
 * where the collector is. */
void credentials_register(void);

#endif /* CREDENTIALS_H */
