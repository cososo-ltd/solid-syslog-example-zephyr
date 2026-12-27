/* The device's one page, written out afresh for each request. */
#include "page.h"

#include <stdarg.h>

#include <zephyr/app_version.h>
#include <zephyr/kernel.h>
#include <zephyr/net/hostname.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#include "boot_count.h"
#include "device_settings.h"
#include "wall_clock.h"

#define TIME_TEXT_SIZE 24

#define PAGE_HEAD "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\"><title>%s</title></head><body>"
#define PAGE_STATUS                                                                                                    \
    "<h1>%s</h1><table>"                                                                                               \
    "<tr><th>Version</th><td>%s</td></tr>"                                                                             \
    "<tr><th>Board</th><td>%s</td></tr>"                                                                               \
    "<tr><th>Time</th><td>%s</td></tr>"                                                                                \
    "<tr><th>Up for</th><td>%lld s</td></tr>"                                                                          \
    "<tr><th>Starts</th><td>%u</td></tr>"
#define PAGE_TAIL "</body></html>"

/* A page that says one thing and offers the way back. */
#define SMALL_PAGE(title, text)                                                                                        \
    "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\"><title>" title "</title></head><body>"            \
    "<p>" text "</p><p><a href=\"/\">Back</a></p></body></html>"

/* The page as it is written: where it goes and how much of it there is. */
struct page
{
    char* html;
    size_t size;
    size_t length;
};

static void append_status(struct page* page);
static void append(struct page* page, const char* format, ...) __printf_like(2, 3);
static void append_escaped(struct page* page, const char* text);
static const char* entity_for(char character);
static void append_settings(struct page* page);

static const char signed_in_part[] = "<p>Signed in.</p>"
                                     "<form method=\"post\" action=\"/logout\"><button>Sign out</button></form>";
static const char login_form_part[] = "<form method=\"post\" action=\"/login\">"
                                      "<label>User <input name=\"user\"></label> "
                                      "<label>Password <input name=\"password\" type=\"password\"></label> "
                                      "<button>Sign in</button></form>";
static const char restore_part[] = "<form method=\"post\" action=\"/settings/restore\">"
                                   "<button>Restore the build's values</button></form>";

const char page_login_refused[] = SMALL_PAGE("Login refused", "Login refused.");
const char page_setting_refused[] = SMALL_PAGE("Setting refused", "A setting was not one the device takes.");
const char page_not_signed_in[] = SMALL_PAGE("Not signed in", "Sign in to change the device's settings.");

size_t page_render(char* html, size_t size, bool signed_in)
{
    struct page page = {.html = html, .size = size};

    append_status(&page);
    if (signed_in)
    {
        append(&page, "%s", signed_in_part);
        append_settings(&page);
    }
    else
    {
        append(&page, "%s", login_form_part);
    }
    append(&page, PAGE_TAIL);
    return page.length;
}

/* Which device this is and how it is doing, for anyone who asks. */
static void append_status(struct page* page)
{
    char time_text[TIME_TEXT_SIZE];
    const char* hostname = net_hostname_get();
    struct device_setting_view location;

    wall_clock_text(time_text, sizeof(time_text));
    device_setting_read(DEVICE_SETTING_LOCATION, &location);

    append(page, PAGE_HEAD PAGE_STATUS, hostname, hostname, APP_VERSION_STRING, CONFIG_BOARD_TARGET, time_text,
           k_uptime_get() / MSEC_PER_SEC, (unsigned int)boot_count());
    append(page, "<tr><th>%s</th><td>", location.label);
    append_escaped(page, location.value);
    append(page, "</td></tr></table>");
}

/* Writes as much as there is room for, and leaves the page terminated. */
static void append(struct page* page, const char* format, ...)
{
    size_t room = page->size - page->length;
    va_list arguments;
    int written;

    va_start(arguments, format);
    written = vsnprintk(&page->html[page->length], room, format, arguments);
    va_end(arguments);

    /* vsnprintk reports the length the text would have had, were there room. */
    page->length += (size_t)CLAMP(written, 0, (int)room - 1);
}

/* A setting's value is whatever was typed, so the characters HTML reads as
 * its own are written as their entities. */
static void append_escaped(struct page* page, const char* text)
{
    for (const char* character = text; *character != '\0'; character++)
    {
        const char* entity = entity_for(*character);

        if (entity != NULL)
        {
            append(page, "%s", entity);
        }
        else
        {
            append(page, "%c", *character);
        }
    }
}

static const char* entity_for(char character)
{
    const char* entity = NULL;

    switch (character)
    {
        case '&':
            entity = "&amp;";
            break;
        case '<':
            entity = "&lt;";
            break;
        case '>':
            entity = "&gt;";
            break;
        case '"':
            entity = "&quot;";
            break;
        case '\'':
            entity = "&#39;";
            break;
        default:
            break;
    }
    return entity;
}

/* The form a signed-in user changes the settings with, each field holding
 * the setting as it is now, and the button that restores them. */
static void append_settings(struct page* page)
{
    struct device_setting_view setting;

    append(page, "<h2>Settings</h2><form method=\"post\" action=\"/settings\">");
    for (int i = 0; i < DEVICE_SETTING_COUNT; i++)
    {
        device_setting_read((enum device_setting)i, &setting);
        append(page, "<p><label>%s <input name=\"%s\" maxlength=\"%u\" value=\"", setting.label, setting.name,
               (unsigned int)setting.longest);
        append_escaped(page, setting.value);
        append(page, "\"></label></p>");
    }
    append(page, "<button>Save</button></form>%s", restore_part);
}

size_t page_login_refused_length(void)
{
    return sizeof(page_login_refused) - 1;
}

size_t page_setting_refused_length(void)
{
    return sizeof(page_setting_refused) - 1;
}

size_t page_not_signed_in_length(void)
{
    return sizeof(page_not_signed_in) - 1;
}
