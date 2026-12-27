/* The device's settings: what the person who installs it decides. Each starts
 * at the value the build gives it. A signed-in user changes them on the page,
 * and a changed setting is kept across a restart. */
#ifndef DEVICE_SETTINGS_H
#define DEVICE_SETTINGS_H

#include <stddef.h>

enum device_setting
{
    /* Where the device is installed, as its page shows it. */
    DEVICE_SETTING_LOCATION,
    /* The syslog collector's name or numeric address. Empty says there is
     * none, and the device keeps its records. */
    DEVICE_SETTING_COLLECTOR_HOST,
    /* The port the collector listens on, as decimal text. */
    DEVICE_SETTING_COLLECTOR_PORT,
    DEVICE_SETTING_COUNT
};

/* Room for the longest setting's value, with its terminator. */
#define DEVICE_SETTING_VALUE_SIZE 64

/* Room for the form that changes the settings, as a browser sends it with
 * every character of every value encoded. */
#define DEVICE_SETTINGS_FORM_SIZE 384

struct device_setting_view
{
    /* What the page calls the setting. */
    const char* label;
    /* The setting's field in the form. */
    const char* name;
    /* The most characters its value may have. */
    size_t longest;
    char value[DEVICE_SETTING_VALUE_SIZE];
};

enum device_settings_answer
{
    /* Each setting is as was asked, and what changed is kept. */
    DEVICE_SETTINGS_CHANGED,
    /* A value was not one its setting takes, and nothing was changed. */
    DEVICE_SETTINGS_REFUSED,
    /* A value could not be kept, so it was not changed either. */
    DEVICE_SETTINGS_NOT_KEPT
};

/* Reads what is kept. Called once, from main(), after the count of starts,
 * which is what starts Zephyr's settings. */
void device_settings_load(void);

/* A setting as it is now, from any thread. */
void device_setting_read(enum device_setting setting, struct device_setting_view* view);

/* Every setting as it is now, from any thread, into as many views as there
 * are settings. No change comes between one and the next, so settings that
 * belong together are read together. */
void device_settings_read_all(struct device_setting_view* views);

/* Changes the settings to what a posted form asks, which is terminated. A
 * setting the form does not name stays as it is, and one it gives the value
 * it already has is not kept anew. Every value is checked before any setting
 * is changed. "by" says who asked, for the record of each change. */
enum device_settings_answer device_settings_change(const char* form, const char* by);

/* Returns every setting to the value the build gives it, and keeps none: a
 * new image's values then apply. */
enum device_settings_answer device_settings_restore(const char* by);

#endif /* DEVICE_SETTINGS_H */
