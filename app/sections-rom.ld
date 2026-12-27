/* Where the resources of the HTTP service named example_service are gathered,
 * for Zephyr's HTTP server to find. */
#include <zephyr/linker/iterable_sections.h>

ITERABLE_SECTION_ROM(http_resource_desc_example_service, Z_LINK_ITERABLE_SUBALIGN)
