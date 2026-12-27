/* Why the device last restarted, as Zephyr's hardware information driver for
 * the board reports it. */
#include "reset_cause.h"

#include <stddef.h>
#include <stdint.h>

#include <zephyr/drivers/hwinfo.h>
#include <zephyr/sys/util.h>

#define RESET_CAUSE_NOT_KNOWN "not known"

struct named_cause
{
    uint32_t flag;
    const char* name;
};

/* A board may report several causes at once: on some parts a watchdog reset
 * also shows as the reset pin, and power coming on also shows as a brownout.
 * The first of these that is set is the one named, so a cause that brings
 * others with it comes before them. */
static const struct named_cause causes[] = {
    {RESET_WATCHDOG, "watchdog"}, {RESET_CPU_LOCKUP, "processor lockup"}, {RESET_LOW_POWER_WAKE, "wake from low power"},
    {RESET_SOFTWARE, "software"}, {RESET_DEBUG, "debugger"},              {RESET_POR, "power on"},
    {RESET_BROWNOUT, "brownout"}, {RESET_PIN, "reset pin"},
};

static const char* name_of(uint32_t flags);

const char* reset_cause_name(void)
{
    uint32_t flags = 0;
    const char* name = RESET_CAUSE_NOT_KNOWN;

    if (hwinfo_get_reset_cause(&flags) == 0)
    {
        name = name_of(flags);
        (void)hwinfo_clear_reset_cause();
    }
    return name;
}

static const char* name_of(uint32_t flags)
{
    const char* name = NULL;

    for (size_t i = 0; (i < ARRAY_SIZE(causes)) && (name == NULL); i++)
    {
        if ((flags & causes[i].flag) != 0)
        {
            name = causes[i].name;
        }
    }
    return (name != NULL) ? name : RESET_CAUSE_NOT_KNOWN;
}
