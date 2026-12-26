/* The device's settings, kept in Zephyr's settings beside the count of starts.
 * A setting is kept only once it has been changed, so a device nobody has
 * configured follows the values of whichever image it runs. */
#include "device_settings.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

#include <zephyr/kernel.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#include "SolidSyslog.h"
#include "SolidSyslogZephyrLogger.h"

#include "collector.h"
#include "form.h"

#define KEY_PREFIX "example/setting/"
#define KEY_SIZE (sizeof(KEY_PREFIX) + 16)
#define LOCATION_LONGEST 32
#define PORT_DIGITS 5
#define HIGHEST_PORT 65535

/* Room for the record of a change: who made it, the setting's name, and its
 * value before and after. */
#define CHANGE_TEXT_SIZE (96 + (2 * DEVICE_SETTING_VALUE_SIZE))

struct setting
{
    const char* label;
    /* Its field in the form, and its key among the settings kept. */
    const char* name;
    /* The value the build gives it. */
    const char* built;
    size_t longest;
    bool (*takes)(const char* value);
    /* Called once a change to the setting is in place, where something has
     * to hear of it. */
    void (*changed)(void);
};

static void load_one(size_t setting);
static const char* key_of(size_t setting, char* key, size_t size);
static bool is_taken(size_t setting, const char* value);
static bool read_wanted(const char* form, size_t setting, char* wanted);
static enum device_settings_answer change_to(char wanted[][DEVICE_SETTING_VALUE_SIZE], const char* by);
static bool keep(size_t setting, const char* value);
static void set(size_t setting, const char* value, const char* by);
static void log_the_change(const char* text);
static bool forget(size_t setting);
static bool is_printable(const char* value);
static bool is_host(const char* value);
static bool is_port(const char* value);

static const struct setting settings[DEVICE_SETTING_COUNT] = {
    [DEVICE_SETTING_LOCATION] =
        {
            .label = "Location",
            .name = "location",
            .built = CONFIG_EXAMPLE_LOCATION,
            .longest = LOCATION_LONGEST,
            .takes = is_printable,
        },
    [DEVICE_SETTING_COLLECTOR_HOST] =
        {
            .label = "Collector host",
            .name = "collector-host",
            .built = CONFIG_EXAMPLE_COLLECTOR_HOST,
            .longest = DEVICE_SETTING_VALUE_SIZE - 1,
            .takes = is_host,
            .changed = collector_moved,
        },
    [DEVICE_SETTING_COLLECTOR_PORT] =
        {
            .label = "Collector port",
            .name = "collector-port",
            .built = STRINGIFY(CONFIG_SOLIDSYSLOG_ZEPHYR_LOGGER_TLS_PORT),
            .longest = PORT_DIGITS,
            .takes = is_port,
            .changed = collector_moved,
        },
};

BUILD_ASSERT(sizeof(CONFIG_EXAMPLE_LOCATION) <= (LOCATION_LONGEST + 1),
             "CONFIG_EXAMPLE_LOCATION is longer than the location may be");
BUILD_ASSERT(sizeof(CONFIG_EXAMPLE_COLLECTOR_HOST) <= DEVICE_SETTING_VALUE_SIZE,
             "CONFIG_EXAMPLE_COLLECTOR_HOST is longer than a setting may be");

/* The page reads the settings on the server's thread and the logger reads
 * its collector on its own, so each reader and each change takes the lock. */
K_MUTEX_DEFINE(device_settings_lock);
static char values[DEVICE_SETTING_COUNT][DEVICE_SETTING_VALUE_SIZE];

void device_settings_load(void)
{
    (void)k_mutex_lock(&device_settings_lock, K_FOREVER);
    for (size_t i = 0; i < DEVICE_SETTING_COUNT; i++)
    {
        load_one(i);
    }
    (void)k_mutex_unlock(&device_settings_lock);
}

/* A setting nobody has changed has nothing kept, and takes the build's value.
 * So does one whose kept value this image's setting does not take, as a value
 * an earlier image kept might be: one longer than the room for it is reported
 * at its full length. A value is kept with its terminator, so that an empty
 * one is still something kept. */
static void load_one(size_t setting)
{
    char key[KEY_SIZE];
    char kept[DEVICE_SETTING_VALUE_SIZE];
    ssize_t length = settings_load_one(key_of(setting, key, sizeof(key)), kept, sizeof(kept));
    bool is_whole = (length > 0) && ((size_t)length <= sizeof(kept)) && (kept[length - 1] == '\0');
    bool is_kept = is_whole && is_taken(setting, kept);

    snprintk(values[setting], sizeof(values[setting]), "%s", is_kept ? kept : settings[setting].built);
}

static const char* key_of(size_t setting, char* key, size_t size)
{
    snprintk(key, size, KEY_PREFIX "%s", settings[setting].name);
    return key;
}

static bool is_taken(size_t setting, const char* value)
{
    return (strlen(value) <= settings[setting].longest) && settings[setting].takes(value);
}

void device_setting_read(enum device_setting setting, struct device_setting_view* view)
{
    view->label = settings[setting].label;
    view->name = settings[setting].name;
    view->longest = settings[setting].longest;

    (void)k_mutex_lock(&device_settings_lock, K_FOREVER);
    snprintk(view->value, sizeof(view->value), "%s", values[setting]);
    (void)k_mutex_unlock(&device_settings_lock);
}

void device_settings_read_all(struct device_setting_view* views)
{
    (void)k_mutex_lock(&device_settings_lock, K_FOREVER);
    for (int i = 0; i < DEVICE_SETTING_COUNT; i++)
    {
        device_setting_read((enum device_setting)i, &views[i]);
    }
    (void)k_mutex_unlock(&device_settings_lock);
}

enum device_settings_answer device_settings_change(const char* form, const char* by)
{
    char wanted[DEVICE_SETTING_COUNT][DEVICE_SETTING_VALUE_SIZE];
    enum device_settings_answer answer = DEVICE_SETTINGS_CHANGED;

    (void)k_mutex_lock(&device_settings_lock, K_FOREVER);
    for (size_t i = 0; i < DEVICE_SETTING_COUNT; i++)
    {
        if (!read_wanted(form, i, wanted[i]))
        {
            answer = DEVICE_SETTINGS_REFUSED;
        }
    }

    if (answer == DEVICE_SETTINGS_CHANGED)
    {
        answer = change_to(wanted, by);
    }
    (void)k_mutex_unlock(&device_settings_lock);
    return answer;
}

/* A setting the form does not name is wanted as it is. */
static bool read_wanted(const char* form, size_t setting, char* wanted)
{
    bool read = true;

    if (form_field(form, settings[setting].name) == NULL)
    {
        snprintk(wanted, DEVICE_SETTING_VALUE_SIZE, "%s", values[setting]);
    }
    else
    {
        read = form_read_text(form, settings[setting].name, wanted, DEVICE_SETTING_VALUE_SIZE) &&
               is_taken(setting, wanted);
    }
    return read;
}

/* A value is kept before it is used, so that what the device does and what
 * it would do after a restart stay the same. The first that cannot be kept
 * ends the change. */
static enum device_settings_answer change_to(char wanted[][DEVICE_SETTING_VALUE_SIZE], const char* by)
{
    enum device_settings_answer answer = DEVICE_SETTINGS_CHANGED;

    for (size_t i = 0; (i < DEVICE_SETTING_COUNT) && (answer == DEVICE_SETTINGS_CHANGED); i++)
    {
        if (strcmp(wanted[i], values[i]) != 0)
        {
            if (keep(i, wanted[i]))
            {
                set(i, wanted[i], by);
            }
            else
            {
                answer = DEVICE_SETTINGS_NOT_KEPT;
            }
        }
    }
    return answer;
}

static bool keep(size_t setting, const char* value)
{
    char key[KEY_SIZE];
    int result = settings_save_one(key_of(setting, key, sizeof(key)), value, strlen(value) + 1);

    if (result != 0)
    {
        printk("the setting %s was not kept: %d\n", settings[setting].name, result);
    }
    return result == 0;
}

/* The one place a setting changes, so the one place a change is recorded:
 * what changed, from what to what, and who changed it. The record is logged
 * once the change is in place and whoever follows the setting has heard, so
 * the record of a collector that moved goes to the collector it moved to. */
static void set(size_t setting, const char* value, const char* by)
{
    char text[CHANGE_TEXT_SIZE];

    snprintk(text, sizeof(text), "setting changed by %s: %s \"%s\" to \"%s\"", by, settings[setting].name,
             values[setting], value);
    printk("%s\n", text);

    snprintk(values[setting], sizeof(values[setting]), "%s", value);
    if (settings[setting].changed != NULL)
    {
        settings[setting].changed();
    }
    log_the_change(text);
}

static void log_the_change(const char* text)
{
    const struct SolidSyslogMessage message = {
        .Facility = SOLIDSYSLOG_FACILITY_AUDIT,
        .Severity = SOLIDSYSLOG_SEVERITY_NOTICE,
        .MessageId = "SETTING_CHANGED",
        .Msg = text,
    };

    SolidSyslog_Log(SolidSyslogZephyrLogger_Get(), &message);
}

enum device_settings_answer device_settings_restore(const char* by)
{
    enum device_settings_answer answer = DEVICE_SETTINGS_CHANGED;

    (void)k_mutex_lock(&device_settings_lock, K_FOREVER);
    for (size_t i = 0; (i < DEVICE_SETTING_COUNT) && (answer == DEVICE_SETTINGS_CHANGED); i++)
    {
        if (!forget(i))
        {
            answer = DEVICE_SETTINGS_NOT_KEPT;
        }
        else if (strcmp(values[i], settings[i].built) != 0)
        {
            set(i, settings[i].built, by);
        }
        else
        {
            /* It was kept at the value the build gives, or not kept at all. */
        }
    }
    (void)k_mutex_unlock(&device_settings_lock);
    return answer;
}

/* Zephyr's settings take the removal of a key that was never kept as done. */
static bool forget(size_t setting)
{
    char key[KEY_SIZE];
    int result = settings_delete(key_of(setting, key, sizeof(key)));

    if (result != 0)
    {
        printk("the setting %s was not restored: %d\n", settings[setting].name, result);
    }
    return result == 0;
}

/* Characters that print, and the space: what the page and the console can
 * show as it is. */
static bool is_printable(const char* value)
{
    bool printable = true;

    for (const char* character = value; *character != '\0'; character++)
    {
        printable = printable && (*character >= ' ') && (*character <= '~');
    }
    return printable;
}

/* A name or a numeric address: letters, digits, dots and hyphens. An empty
 * one is taken, and says the device has no collector. */
static bool is_host(const char* value)
{
    bool host = true;

    for (const char* character = value; *character != '\0'; character++)
    {
        host = host && ((isalnum((unsigned char)*character) != 0) || (*character == '.') || (*character == '-'));
    }
    return host;
}

/* A port a collector can listen on: digits alone, and from 1 to 65535. */
static bool is_port(const char* value)
{
    bool digits = (value[0] != '\0');

    for (const char* character = value; *character != '\0'; character++)
    {
        digits = digits && (isdigit((unsigned char)*character) != 0);
    }
    return digits && (strtoul(value, NULL, 10) >= 1) && (strtoul(value, NULL, 10) <= HIGHEST_PORT);
}
