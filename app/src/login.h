/* The login: checks the user name and password a browser sent. */
#ifndef LOGIN_H
#define LOGIN_H

#include <stdbool.h>
#include <stddef.h>

/* The longest login form taken, as a browser sends it:
 * user=...&password=... */
#define LOGIN_FORM_SIZE 128

/* Room for the peer's address as text, with its port. */
#define LOGIN_PEER_SIZE 24

/* The device's one user. */
#define LOGIN_USER "admin"

/* Lets the login's thread log. Called once, before the server starts. */
void login_start(void);

/* Whether the form names the user and gives the password. The form is
 * whatever the peer sent, and need not be terminated. It is handed to the
 * login's own thread, which runs in user mode, and the caller waits for the
 * answer: a form that is too long, or one that is not answered in time, is
 * refused. */
bool login_check(const char* form, size_t length, const char* peer);

#endif /* LOGIN_H */
