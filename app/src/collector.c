/* The collector, as the logger asks for it. The logger holds no copy of the
 * application's settings: it calls the two functions below from its own
 * thread, the second before each record it sends, and the first before the
 * first of them and whenever the number the second answers has moved. */
#include "collector.h"

#include <stdint.h>

#include <zephyr/sys/atomic.h>
#include <zephyr/sys/printk.h>

#include "SolidSyslogZephyrLoggerApplication.h"

static atomic_t collector_is_named;

void collector_make_known(void)
{
    atomic_set(&collector_is_named, 1);
}

/* The logger hands over a collector holding the transport Kconfig names and
 * nothing else. A host left empty says there is nowhere to send yet. The port
 * and the name on the collector's certificate are left for Kconfig to give. */
void SolidSyslogZephyrLogger_GetCollector(struct SolidSyslogZephyrLoggerCollector* collector)
{
    if (atomic_get(&collector_is_named) != 0)
    {
        snprintk(collector->Host, sizeof(collector->Host), "%s", CONFIG_EXAMPLE_COLLECTOR_HOST);
    }
}

uint32_t SolidSyslogZephyrLogger_GetCollectorVersion(void)
{
    return (uint32_t)atomic_get(&collector_is_named);
}
