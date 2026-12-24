/* How many times the device has started, kept in Zephyr's settings, which the
 * board keeps on its flash. */
#include "boot_count.h"

#include <zephyr/settings/settings.h>
#include <zephyr/sys/printk.h>

#define BOOT_COUNT_SETTING "example/starts"

static uint32_t count;

void boot_count_advance(void)
{
    int result = settings_subsys_init();

    if (result == 0)
    {
        /* A device that has never started has no count kept, and the read
         * leaves it at zero. */
        (void)settings_load_one(BOOT_COUNT_SETTING, &count, sizeof(count));
        count++;
        result = settings_save_one(BOOT_COUNT_SETTING, &count, sizeof(count));
    }

    if (result != 0)
    {
        printk("the count of starts was not kept: %d\n", result);
    }
}

uint32_t boot_count(void)
{
    return count;
}
