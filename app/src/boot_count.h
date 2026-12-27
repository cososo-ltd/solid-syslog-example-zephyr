/* How many times the device has started, kept across a restart. */
#ifndef BOOT_COUNT_H
#define BOOT_COUNT_H

#include <stdint.h>

/* Counts this start and keeps the new count. Called once, from main(). Where
 * the count kept cannot be read, it is left as it is and this start's count
 * is zero. */
void boot_count_advance(void);

/* The count, this start included. */
uint32_t boot_count(void);

#endif /* BOOT_COUNT_H */
