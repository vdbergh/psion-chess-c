/* The adapter's host functions (see host.c). Written for this project. */
#ifndef PSION_HOST_H
#define PSION_HOST_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Keyboard polls of the search (psion_host_poll()) so far. */
extern unsigned long host_polls;

/* Called at each keyboard poll of the search (if set); returns the key
 * to give the engine (as Psion's code maps it: upper case, e.g. 'M' for
 * MOVE-NOW), or 0 for none. */
extern int (*host_poll_hook)(unsigned long poll);

/* Called at each move made (make) and each move recorded in the game
 * (if set), with the move. */
extern void (*host_make_hook)(uint16_t move);
extern void (*host_move_hook)(uint16_t move);

/* Called for each message Psion shows (if set), with its number. */
extern void (*host_message_hook)(uint8_t m);

/* Called from psion_notice() (if set). */
extern void (*host_notice_hook)(const char *what);

#ifdef __cplusplus
}
#endif

#endif
