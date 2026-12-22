/* Psion in-process: the engine's calls out (the polls of the search,
 * the moves made and played), around its game (psion_engine/game.c, see
 * docs/uci.md). Written for this project. */
#ifndef PSION_IO_H
#define PSION_IO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The engine (psion_io_start() makes and loads it). */
extern struct psion_engine *psion_io_engine;

/* What the controller is told while the engine runs. All are optional. */
struct psion_io_events {
    /* A poll of the search: the place to stop it, with
     * psion_game_move_now(). */
    void (*poll)(unsigned long poll, void *ctx);
    /* A make, with the move. */
    void (*make)(uint16_t move, void *ctx);
    /* A move recorded in the game: the user's or Psion's. */
    void (*move)(uint16_t move, void *ctx);
    void *ctx;
};

/* Starts Psion and a new game (psion_game_...() go on from there). Returns 0 on failure. */
int psion_io_start(const struct psion_io_events *events);


#ifdef __cplusplus
}
#endif

#endif
