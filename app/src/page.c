/* The device's one page, written out afresh for each request. */
#include "page.h"

#include <zephyr/app_version.h>
#include <zephyr/kernel.h>
#include <zephyr/net/hostname.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#include "boot_count.h"
#include "wall_clock.h"

#define TIME_TEXT_SIZE 24

#define PAGE_HEAD "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\"><title>%s</title></head><body>"
#define PAGE_STATUS                                                                                                    \
    "<h1>%s</h1><table>"                                                                                               \
    "<tr><th>Version</th><td>%s</td></tr>"                                                                             \
    "<tr><th>Board</th><td>%s</td></tr>"                                                                               \
    "<tr><th>Time</th><td>%s</td></tr>"                                                                                \
    "<tr><th>Up for</th><td>%lld s</td></tr>"                                                                          \
    "<tr><th>Starts</th><td>%u</td></tr>"                                                                              \
    "</table>"
#define PAGE_TAIL "</body></html>"

static const char signed_in_part[] = "<p>Signed in.</p>"
                                     "<form method=\"post\" action=\"/logout\"><button>Sign out</button></form>";
static const char login_form_part[] = "<form method=\"post\" action=\"/login\">"
                                      "<label>User <input name=\"user\"></label> "
                                      "<label>Password <input name=\"password\" type=\"password\"></label> "
                                      "<button>Sign in</button></form>";

const char page_login_refused[] =
    "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\"><title>Login refused</title></head><body>"
    "<p>Login refused.</p><p><a href=\"/\">Back</a></p></body></html>";

size_t page_render(char* html, size_t size, bool signed_in)
{
    char time_text[TIME_TEXT_SIZE];
    const char* hostname = net_hostname_get();
    int length;

    wall_clock_text(time_text, sizeof(time_text));
    length = snprintk(html, size, PAGE_HEAD PAGE_STATUS "%s" PAGE_TAIL, hostname, hostname, APP_VERSION_STRING,
                      CONFIG_BOARD_TARGET,
                      time_text, k_uptime_get() / MSEC_PER_SEC, (unsigned int)boot_count(),
                      signed_in ? signed_in_part : login_form_part);

    /* snprintk reports the length the page would have had, were there room. */
    return (size_t)CLAMP(length, 0, (int)size - 1);
}

size_t page_login_refused_length(void)
{
    return sizeof(page_login_refused) - 1;
}
