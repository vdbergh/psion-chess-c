/* The adapter's host functions (see host.c). Written for this project. */
#ifndef PSION_HOST_H
#define PSION_HOST_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The engine (host_start() makes it). */
extern struct psion_engine *host_engine;

/* Makes the engine and starts a new game (psion_game_...() go on from
 * there). Returns 0 on failure. */
int host_start(void);

/* Called at each poll of the search (if set): the place to stop it, with
 * psion_game_move_now(). */
extern void (*host_poll_hook)(void);

/* Called at each move made (make) and each move recorded in the game, the
 * user's or Psion's (if set), with the move. */
extern void (*host_make_hook)(uint16_t move);
extern void (*host_move_hook)(uint16_t move);

/* Called from psion_notice() (if set). */
extern void (*host_notice_hook)(const char *what);

#ifdef __cplusplus
}
#endif

#endif
