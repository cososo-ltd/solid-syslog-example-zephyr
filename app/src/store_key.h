/* The key the store's records are sealed under, at a posture that seals them. */
#ifndef STORE_KEY_H
#define STORE_KEY_H

/* Makes the key the first time the device starts and finds it there every
 * time after, then tells the logger that its store may be used. Until then
 * the logger keeps what is logged in its buffer and sends nothing. */
void store_key_provide(void);

#endif /* STORE_KEY_H */
