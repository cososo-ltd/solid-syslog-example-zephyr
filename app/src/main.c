/* A small networked device. It serves one page over HTTPS that says which
 * device it is and how it is doing, and takes a login.
 *
 * Zephyr has set the address and asked for the time before main() runs. main()
 * starts what is the application's own and returns: the server's thread and
 * the login's thread carry on. */
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include "SolidSyslog.h"
#include "SolidSyslogZephyrLogger.h"

#include "boot_count.h"
#include "collector.h"
#include "credentials.h"
#include "device_settings.h"
#include "login.h"
#include "reset_cause.h"
#include "session.h"
#include "store_key.h"
#include "web_server.h"

#define START_TEXT_SIZE 96

static void log_the_start(const char* text);

int main(void)
{
    char start[START_TEXT_SIZE];

    boot_count_advance();
    device_settings_load();
    snprintk(start, sizeof(start), "started on %s: start %u, reset cause: %s", CONFIG_BOARD_TARGET,
             (unsigned int)boot_count(), reset_cause_name());
    printk("%s\n", start);

    /* The logger reads its credentials at each connection, so it is told
     * where its collector is, which the settings say, once they are
     * registered. Its store waits for its key. */
    credentials_register();
    store_key_provide();
    collector_make_known();
    log_the_start(start);

    session_start();
    login_start();
    web_server_start();
    return 0;
}

/* The logger copies what it is given and returns: its own thread sends the
 * record, so main() does not wait on the collector. */
static void log_the_start(const char* text)
{
    const struct SolidSyslogMessage message = {
        .Facility = SOLIDSYSLOG_FACILITY_DAEMON,
        .Severity = SOLIDSYSLOG_SEVERITY_NOTICE,
        .MessageId = "START",
        .Msg = text,
    };

    SolidSyslog_Log(SolidSyslogZephyrLogger_Get(), &message);
}
