/* Psion in-process: the engine's calls into Psion's user interface (the
 * keyboard poll of the search, the messages), around Lang's game loop
 * (engine/game.c, see docs/uci.md). Written for this project. */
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
    /* A keyboard poll by the search (0632): the place to stop it, with
     * psion_game_move_now(). */
    void (*poll)(unsigned long poll, void *ctx);
    /* A make (1C5C), with the move. */
    void (*make)(uint16_t move, void *ctx);
    /* A move recorded in the game (0C26): the user's or Psion's. */
    void (*move)(uint16_t move, void *ctx);
    /* Psion shows message `index` (stub 35C0; see psion_io_message()). */
    void (*message)(int index, void *ctx);
    void *ctx;
};

/* Starts Psion (from the data the port carries, see psionmem.h) and runs
 * its game loop to the input (psion_game_...() go on from there). Returns
 * 0 on failure. */
int psion_io_start(const struct psion_io_events *events);

/* The text of Psion's message `index` (from Chess7.ovl), without
 * trailing spaces; "" if unknown. */
const char *psion_io_message(int index);

/* Psion's clock: calls the clock routine (0B7B) as the timer interrupt
 * would, once per Psion's second (psion_game_clock_tick(), without the
 * trace events). To be called from the poll event. */
void psion_io_clock_tick(void);

#ifdef __cplusplus
}
#endif

#endif
