/* Where the device sends its records. */
#ifndef COLLECTOR_H
#define COLLECTOR_H

/* From now on the logger is told where its collector is, when it asks. Until
 * then it is told there is none, and it keeps what is logged. */
void collector_make_known(void);

/* Has the logger ask again: the collector's host or its port has changed. */
void collector_moved(void);

#endif /* COLLECTOR_H */
