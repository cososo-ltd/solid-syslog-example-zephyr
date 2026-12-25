/* A login's session: a token the device signs and a browser returns with each
 * request, as a cookie. */
#ifndef SESSION_H
#define SESSION_H

#include <stdbool.h>
#include <stddef.h>

/* A token, with its terminator: a letter for the clock the session ends by,
 * when it ends and the start it was made in as eight hexadecimal digits each,
 * a full stop, and an HMAC-SHA256 as sixty-four. */
#define SESSION_TOKEN_SIZE (1 + 8 + 8 + 1 + 64 + 1)

/* Makes the key tokens are signed under, on a device that has none yet.
 * Called once, from main(). */
void session_start(void);

/* Writes a token for a session that starts now. False, and an empty token,
 * where it could not be signed. */
bool session_issue(char* token, size_t size);

/* Whether the text begins with a token this device signed, for a session
 * that has not ended. A session made while the device knew the time of day
 * ends by it, and is not valid while the device does not know the time. One
 * made before then ends by uptime, and with the start it was made in. */
bool session_is_valid(const char* text);

/* Ends every session there is, by replacing the key they were signed under.
 * The device has one user, so every session is that user's. False where they
 * were not ended. */
bool session_end_all(void);

#endif /* SESSION_H */
