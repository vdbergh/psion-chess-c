/* Psion in-process: the keyboard, the cursor and the messages of Psion's
 * user interface, which the port provides itself, around Lang's game
 * loop running in the lifted engine (see docs/uci.md). Written for
 * this project. */
#ifndef PSION_IO_H
#define PSION_IO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Keys as the engine gets them from the poll (Psion's code maps them:
 * letters to upper case, F3 to 14, Enter to 1E; the cursor keys come as
 * 00 and only move the cursor, see psion_io_cursor()). */
#define PSION_KEY_F3 0x14
#define PSION_KEY_ENTER 0x1E

/* What the controller is told while the engine runs. All are optional. */
struct psion_io_events {
    /* A keyboard poll by the search (0632) or by the input (055C) while
     * a key is still to come: return a key to give the engine, or 0. */
    int (*poll)(unsigned long poll, void *ctx);
    /* A make (1C5C), with the move in DX. */
    void (*make)(uint16_t move, void *ctx);
    /* A move recorded in the game (0C26): the user's or Psion's. */
    void (*move)(uint16_t move, void *ctx);
    /* Psion shows message `index` (stub 35C0; see psion_io_message()). */
    void (*message)(int index, void *ctx);
    void *ctx;
};

/* Starts Psion (from the data the port carries, see psionmem.h) and runs
 * it to the input loop. Returns 0 on failure. */
int psion_io_start(const struct psion_io_events *events);

/* Where the engine has stopped: */
#define PSION_IO_IDLE 1      /* waiting for a key (055C, or 075C at a promotion) */
#define PSION_IO_SEARCH 2    /* about to search for its move (244A) */
#define PSION_IO_SEARCHED 3  /* the search has returned (244D) */

/* Gives a key at the next input poll and runs the engine until it waits
 * for the next key or is about to search. Returns PSION_IO_IDLE or
 * PSION_IO_SEARCH. */
int psion_io_key(uint8_t key);

/* Runs the search (from PSION_IO_SEARCH) until it returns, or plays the
 * move searched (from PSION_IO_SEARCHED) until the engine waits for a
 * key again. Returns the new state. */
int psion_io_run(void);

/* The state the engine stopped in. */
int psion_io_state(void);

/* Puts the cursor (kept by Psion's code at DS:0352: 0 = a8, 7 = h8,
 * 8 = a7, ..., 63 = h1) on a square: file 0..7 = a..h, rank 0..7 = 1..8. */
void psion_io_cursor(int file, int rank);

/* The text of Psion's message `index` (from Chess7.ovl), without
 * trailing spaces; "" if unknown. */
const char *psion_io_message(int index);

/* Keyboard polls since the last psion_io_key() or psion_io_run(). */
extern unsigned long psion_io_polls;

/* Psion's clock: calls the clock routine (0B7B) as the timer interrupt
 * would, once per Psion's second. To be called from the poll event. */
void psion_io_clock_tick(void);

#ifdef __cplusplus
}
#endif

#endif
