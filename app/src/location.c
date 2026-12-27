/* Where the device is installed, in every record it sends, as structured
 * data: [location@32473 site="Plant room 2"]. app/prj.conf says the
 * application adds one element to every record, and the logger asks for it
 * here as it is created, before main() runs. */
#include <stddef.h>

#include <zephyr/sys/util.h>

#include "SolidSyslogSdElement.h"
#include "SolidSyslogSdValue.h"
#include "SolidSyslogStructuredDataDefinition.h"
#include "SolidSyslogZephyrLoggerApplication.h"

#include "device_settings.h"
#include "structured_data.h"

static void write_location(struct SolidSyslogStructuredData* self, struct SolidSyslogSdElement* element);

static struct SolidSyslogStructuredData location = {write_location};

struct SolidSyslogStructuredData* SolidSyslogZephyrLogger_GetStructuredData(size_t index)
{
    ARG_UNUSED(index);
    return &location;
}

/* The logger calls this as it makes each record, so a record says where the
 * device was when it was made. A record is made on the thread that logs it,
 * and one of the logger's own on the logger's thread. */
static void write_location(struct SolidSyslogStructuredData* self, struct SolidSyslogSdElement* element)
{
    struct device_setting_view site;

    ARG_UNUSED(self);
    device_setting_read(DEVICE_SETTING_LOCATION, &site);
    SolidSyslogSdElement_Begin(element, "location", EXAMPLE_ENTERPRISE_NUMBER);
    SolidSyslogSdValue_String(SolidSyslogSdElement_Param(element, "site"), site.value);
    SolidSyslogSdElement_End(element);
}
