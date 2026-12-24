/* Why the device last restarted. */
#ifndef RESET_CAUSE_H
#define RESET_CAUSE_H

/* The cause in a word or two, or "not known" on a board that cannot say.
 * Called once, from main(): the board forgets the cause once it is read, so
 * that the next restart reports its own. */
const char* reset_cause_name(void);

#endif /* RESET_CAUSE_H */
