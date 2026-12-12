/* Playing games with the engine: Lang's game loop, driven through its
 * stop points (see docs/harness.md). Written for this project. */
#ifndef PSION_GAME_H
#define PSION_GAME_H

#include <stdint.h>

/* A move as the engine writes it: the to-square in the low byte, the
 * from-square in the high byte, each an offset on the search board,
 * (row * 16 + file) * 2 with row 0 = rank 8, plus flag bits (0x11). */
typedef uint16_t psion_move;

/* Starts Psion afresh from its files and sets it up as the adapter
 * uses it: easy mode (no pondering), two-player mode (moves are
 * entered for both sides), level Infinite. Returns 0 on failure. */
int game_new(void);

/* Plays a move in UCI notation (e2e4, e7e8q) for the side to move, in
 * two-player mode. Returns 0 if it is not one of Psion's legal moves. */
int game_move(const char *uci);

/* Takes back the last move (T), as psion-uci does when a position
 * does not extend the game. Returns 0 on failure. */
int game_takeback(void);

/* What stops a search (game_go): called at every keyboard poll and
 * every make; return 1 to stop (MOVE-NOW). */
struct psion_regs;
struct game_stop {
    int (*at_poll)(unsigned long poll, const struct psion_regs *r, void *ctx);
    int (*at_make)(unsigned long make, uint16_t move, void *ctx);
    void *ctx;
};

/* Psion thinks for the side to move and plays its move (C), stopped
 * as `stop` decides. Writes the move played in UCI notation to move
 * (at least 6 bytes), "" if none. Returns 0 on failure. */
int game_go(const struct game_stop *stop, char *move);

/* game_go in three steps: game_go_begin presses C and stops at the
 * call of the search (244A); game_go_search runs the search, up to its
 * return (244D); game_go_end lets Psion play its move and go back to
 * the input loop, and gives the move as game_go does. */
int game_go_begin(void);
int game_go_search(const struct game_stop *stop);
int game_go_end(char *move);

/* The number of makes since game_go started. */
extern unsigned long game_makes;

/* During game_go: called for the traced addresses other than make
 * (1C5C) and the recording of a move (0C26), when the engine is lifted
 * with more trace points (tools/lift.py --trace). */
extern void (*game_debug_hook)(uint16_t addr, const struct psion_regs *r);

/* The engine's registers between calls (at a stop point). */
extern struct psion_regs game_regs;

#endif
