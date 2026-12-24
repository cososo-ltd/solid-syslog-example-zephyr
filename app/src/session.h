/* A login's session: a token the device signs and a browser returns with each
 * request, as a cookie. */
#ifndef SESSION_H
#define SESSION_H

#include <stdbool.h>
#include <stddef.h>

/* The longest token, with its terminator: the time the session ends as eight
 * hexadecimal digits, a full stop, and an HMAC-SHA256 as sixty-four. */
#define SESSION_TOKEN_SIZE (8 + 1 + 64 + 1)

/* Makes the key tokens are signed under, on a device that has none yet.
 * Called once, from main(). */
void session_start(void);

/* Writes a token for a session that starts now. False, and an empty token,
 * where it could not be signed. */
bool session_issue(char* token, size_t size);

/* Whether the text begins with a token this device signed, for a session
 * that has not ended. */
bool session_is_valid(const char* text);

#endif /* SESSION_H */
