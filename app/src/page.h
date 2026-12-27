/* The device's one page. */
#ifndef PAGE_H
#define PAGE_H

#include <stdbool.h>
#include <stddef.h>

/* Room for the page, with its terminator. */
#define PAGE_SIZE 2048

/* Writes the page as HTML: which device this is and how it is doing, and the
 * login form. A browser that is signed in gets in the form's place a button
 * to sign out and the device's settings to change. Returns the page's
 * length. */
size_t page_render(char* html, size_t size, bool signed_in);

/* What a browser is shown when its login is refused. */
extern const char page_login_refused[];
size_t page_login_refused_length(void);

/* What it is shown when a setting it sent is not one the device takes. */
extern const char page_setting_refused[];
size_t page_setting_refused_length(void);

/* What it is shown when it asks to change the settings and is not signed in. */
extern const char page_not_signed_in[];
size_t page_not_signed_in_length(void);

#endif /* PAGE_H */
