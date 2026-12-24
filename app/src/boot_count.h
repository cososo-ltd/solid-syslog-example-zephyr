/* How many times the device has started, kept across a restart. */
#ifndef BOOT_COUNT_H
#define BOOT_COUNT_H

#include <stdint.h>

/* Counts this start and keeps the new count. Called once, from main(). */
void boot_count_advance(void);

/* The count, this start included. */
uint32_t boot_count(void);

#endif /* BOOT_COUNT_H */
