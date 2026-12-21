/* The moves: the move generator, make and unmake, the replies to a
 * check, the history, repetitions and the random number. The numbers
 * are the addresses of Lang's routines in Psion's code (segment 0259).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_MOVES_H
#define PSION_MOVES_H

#include "psion_engine.h"
struct psion_searcher;

/* engine/movegen.c */
/* 30B4: the moves of the side to move but skip1 and skip2 into the ply's
 * list (from LIST_BASE(PLY2)); returns the top of the list. */
uint16_t gen_moves_except(struct psion_searcher *sr, uint16_t skip1, uint16_t skip2);

/* engine/makemove.c: make and unmake. */
/* 1C5C: make the move at `entry` in the move list (`move` its word):
 * 0 if illegal (taken back), 2, or FF02h/0002h for a move back (see
 * makemove.c); *bx what Lang's code leaves in BX. */
uint16_t make_move(struct psion_searcher *sr, uint16_t entry, uint16_t move, uint16_t *bx);
/* 1FB8: unmake the last move made; returns what Lang's code leaves in
 * BX. */
uint16_t unmake_move(struct psion_searcher *sr);
/* Called by the game loop where it sets SP (the game loop starting
 * again with an empty stack: 2420, 26EB, 2818): the stacks that the
 * engine keeps in C are emptied as well. */
void psion_stack_reset(struct psion_engine *eng);

/* engine/escape.c: whether a side in check has a reply. */
uint16_t check_reply(struct psion_searcher *sr, uint16_t entry);                     /* 206B */

/* engine/helpers.c: the move at entry into the history, the ply counted
 * on. */
uint16_t next_ply(struct psion_searcher *sr, uint16_t entry);                       /* 28D2 */

/* engine/repeat.c: random numbers, repetitions. */
int psion_repeats(struct psion_engine *eng);                                 /* 41B5 */
void psion_random_next(struct psion_engine *eng);                            /* 4186 */
int repeated_twice(struct psion_searcher *sr);                                /* 41A1 */

#endif
