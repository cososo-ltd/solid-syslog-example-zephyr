/* Where the device sends its records. */
#ifndef COLLECTOR_H
#define COLLECTOR_H

/* Has the logger told where its collector is, the next time it asks. Until
 * then it is told there is none, and it keeps what is logged. */
void collector_name(void);

/* Has the logger ask again: the collector's host or its port has changed. */
void collector_moved(void);

#endif /* COLLECTOR_H */
