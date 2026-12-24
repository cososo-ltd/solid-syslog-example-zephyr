/* Says which board it is running on, once a second: on the console, and as a
 * syslog record sent to the collector through SolidSyslog. */
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include "SolidSyslog.h"
#include "SolidSyslogZephyrLogger.h"

#include "credentials.h"
#include "store_key.h"

int main(void)
{
    char text[80];
    const struct SolidSyslogMessage message = {
        .Facility = SOLIDSYSLOG_FACILITY_LOCAL0,
        .Severity = SOLIDSYSLOG_SEVERITY_INFORMATIONAL,
        .MessageId = "UPTIME",
        .Msg = text,
    };

    /* At a posture over TLS, what the logger will trust a collector by, and
     * what it will prove itself with where the collector asks. */
    if (IS_ENABLED(CONFIG_SOLIDSYSLOG_ZEPHYR_LOGGER_TLS))
    {
        credentials_register();
    }

    /* The logger was created before main(), as Kconfig says. It holds what is
     * logged until it is told where the collector is. */
    SolidSyslogZephyrLogger_SetHost(CONFIG_EXAMPLE_COLLECTOR_HOST);

    /* At a posture that seals the store, the logger also waits for the key. */
    if (IS_ENABLED(CONFIG_SOLIDSYSLOG_ZEPHYR_LOGGER_STORE_POLICY_HMAC_SHA256) ||
        IS_ENABLED(CONFIG_SOLIDSYSLOG_ZEPHYR_LOGGER_STORE_POLICY_AES_GCM))
    {
        store_key_provide();
    }

    for (;;)
    {
        snprintk(text, sizeof(text), "running on %s, up %lld ms", CONFIG_BOARD_TARGET, k_uptime_get());
        printk("%s\n", text);
        SolidSyslog_Log(SolidSyslogZephyrLogger_Get(), &message);
        k_sleep(K_SECONDS(1));
    }
    return 0;
}
