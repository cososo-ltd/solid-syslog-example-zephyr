/* A small networked device. It serves one page over HTTPS that says which
 * device it is and how it is doing, and takes a login.
 *
 * Zephyr has set the address and asked for the time before main() runs. main()
 * starts what is the application's own and returns: the server's thread and
 * the login's thread carry on. */
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include "boot_count.h"
#include "credentials.h"
#include "device_settings.h"
#include "reset_cause.h"
#include "session.h"
#include "web_server.h"

int main(void)
{
    boot_count_advance();
    device_settings_load();
    printk("started on %s: start %u, reset cause: %s\n", CONFIG_BOARD_TARGET, (unsigned int)boot_count(),
           reset_cause_name());

    credentials_register();
    session_start();
    web_server_start();
    return 0;
}
