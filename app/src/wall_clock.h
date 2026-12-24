/* The time of day, which Zephyr sets from an SNTP server. */
#ifndef WALL_CLOCK_H
#define WALL_CLOCK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Seconds since the start of 1970, UTC. Until the SNTP server has answered
 * they count from the device's start. */
int64_t wall_clock_seconds(void);

/* Whether the SNTP server has answered since the device started. */
bool wall_clock_is_set(void);

/* Writes the time as 2009-03-23T12:34:56Z, or says that it is not yet known. */
void wall_clock_text(char* text, size_t size);

#endif /* WALL_CLOCK_H */
