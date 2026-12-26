/* The collector, as the logger asks for it. The logger holds no copy of the
 * application's settings: it calls the two functions below from its own
 * thread, the second before each record it sends, and the first before the
 * first of them and whenever the number the second answers has moved. */
#include "collector.h"

#include <stdint.h>
#include <stdlib.h>

#include <zephyr/sys/atomic.h>
#include <zephyr/sys/printk.h>

#include "SolidSyslogZephyrLoggerApplication.h"

#include "device_settings.h"

static atomic_t collector_is_named;
static atomic_t moves;

void collector_make_known(void)
{
    atomic_set(&collector_is_named, 1);
}

void collector_moved(void)
{
    (void)atomic_inc(&moves);
}

/* The logger hands over a collector holding the transport Kconfig names and
 * nothing else. The host and the port are the device's settings, read
 * together so that one is never the old collector's and the other the new
 * one's. A host left empty says there is nowhere to send, and the records
 * wait. The name on the collector's certificate is left for Kconfig to
 * give. */
void SolidSyslogZephyrLogger_GetCollector(struct SolidSyslogZephyrLoggerCollector* collector)
{
    struct device_setting_view settings[DEVICE_SETTING_COUNT];

    if (atomic_get(&collector_is_named) != 0)
    {
        device_settings_read_all(settings);
        snprintk(collector->Host, sizeof(collector->Host), "%s", settings[DEVICE_SETTING_COLLECTOR_HOST].value);
        collector->Port = (uint16_t)strtoul(settings[DEVICE_SETTING_COLLECTOR_PORT].value, NULL, 10);
    }
}

/* Zero until the collector is named, and a number that moves with each
 * change to its settings from then on. */
uint32_t SolidSyslogZephyrLogger_GetCollectorVersion(void)
{
    return (atomic_get(&collector_is_named) != 0) ? ((uint32_t)atomic_get(&moves) + 1U) : 0U;
}
