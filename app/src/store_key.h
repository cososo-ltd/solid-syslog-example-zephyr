/* The key the logger's store encrypts its records under. */
#ifndef STORE_KEY_H
#define STORE_KEY_H

/* Makes the key the first time the device starts and finds it there every
 * time after. The logger asks whether its store may be used, and is told no
 * until the key is there: it keeps what is logged in its buffer and sends
 * nothing. */
void store_key_provide(void);

#endif /* STORE_KEY_H */
