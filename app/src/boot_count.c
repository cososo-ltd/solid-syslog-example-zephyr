/* How many times the device has started, kept in Zephyr's settings, which the
 * board keeps on its flash. */
#include "boot_count.h"

#include <errno.h>

#include <zephyr/settings/settings.h>
#include <zephyr/sys/printk.h>

#define BOOT_COUNT_SETTING "example/starts"

static int read_count(void);

static uint32_t count;

void boot_count_advance(void)
{
    int result = settings_subsys_init();

    if (result == 0)
    {
        result = read_count();
    }

    /* A count that could not be read is not written over. */
    if (result == 0)
    {
        count++;
        result = settings_save_one(BOOT_COUNT_SETTING, &count, sizeof(count));
    }

    if (result != 0)
    {
        printk("the count of starts was not kept: %d\n", result);
    }
}

/* A device that has never started has no count kept: the read finds nothing
 * and leaves the count at zero. */
static int read_count(void)
{
    ssize_t length = settings_load_one(BOOT_COUNT_SETTING, &count, sizeof(count));
    int result = 0;

    if ((length != 0) && (length != (ssize_t)sizeof(count)))
    {
        count = 0;
        result = (length < 0) ? (int)length : -EIO;
    }
    return result;
}

uint32_t boot_count(void)
{
    return count;
}
