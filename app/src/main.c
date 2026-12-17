/* The application before SolidSyslog is added: it says which board it is
 * running on, once a second. */
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

int main(void)
{
    for (;;)
    {
        printk("running on %s, up %lld ms\n", CONFIG_BOARD_TARGET, k_uptime_get());
        k_sleep(K_SECONDS(1));
    }
    return 0;
}
