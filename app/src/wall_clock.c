/* The time of day, read from Zephyr's real-time clock. */
#include "wall_clock.h"

#include <time.h>

#include <zephyr/sys/clock.h>
#include <zephyr/sys/printk.h>

#include "SolidSyslogTimeQuality.h"
#include "SolidSyslogZephyrLoggerApplication.h"

/* The clock starts at zero and is set forward by half a century when the
 * SNTP server answers. A time after the start of 2025 can only have been set. */
#define WALL_CLOCK_SET_AFTER 1735689600

static bool is_a_set_time(int64_t seconds);

int64_t wall_clock_seconds(void)
{
    struct timespec now = {0};

    (void)sys_clock_gettime(SYS_CLOCK_REALTIME, &now);
    return (int64_t)now.tv_sec;
}

bool wall_clock_is_set(void)
{
    return is_a_set_time(wall_clock_seconds());
}

static bool is_a_set_time(int64_t seconds)
{
    return seconds > WALL_CLOCK_SET_AFTER;
}

void wall_clock_text(char* text, size_t size)
{
    int64_t now = wall_clock_seconds();
    time_t seconds = (time_t)now;
    struct tm parts = {0};

    /* The one reading is both judged and shown: the clock may be set between
     * two. */
    if (is_a_set_time(now) && (gmtime_r(&seconds, &parts) != NULL))
    {
        snprintk(text, size, "%04d-%02d-%02dT%02d:%02d:%02dZ", parts.tm_year + 1900, parts.tm_mon + 1, parts.tm_mday,
                 parts.tm_hour, parts.tm_min, parts.tm_sec);
    }
    else
    {
        snprintk(text, size, "not yet known");
    }
}

/* The logger asks this for each record, and the record's timeQuality element
 * carries the answer: how far its timestamp is to be trusted. The clock keeps
 * UTC, so the time zone is known, and it is synchronised once the SNTP server
 * has answered. How closely is not known, and is left out. */
void SolidSyslogZephyrLogger_GetTimeQuality(struct SolidSyslogTimeQuality* timeQuality)
{
    timeQuality->TzKnown = true;
    timeQuality->IsSynced = wall_clock_is_set();
    timeQuality->SyncAccuracyMicroseconds = SOLIDSYSLOG_SYNC_ACCURACY_OMIT;
}
