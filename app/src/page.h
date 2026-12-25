/* The device's one page. */
#ifndef PAGE_H
#define PAGE_H

#include <stdbool.h>
#include <stddef.h>

/* Room for the page, with its terminator. */
#define PAGE_SIZE 1024

/* Writes the page as HTML: which device this is and how it is doing, and the
 * login form, or in its place that the browser is signed in and a button to
 * sign out. Returns the page's length. */
size_t page_render(char* html, size_t size, bool signed_in);

/* What a browser is shown when its login is refused. */
extern const char page_login_refused[];
size_t page_login_refused_length(void);

#endif /* PAGE_H */
