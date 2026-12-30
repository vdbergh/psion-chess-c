/* The moves: the move generator, make and unmake, the replies to a check,
 * the history, repetitions and the random number.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_MOVES_H
#define PSION_MOVES_H

#include "psion_engine.h"
struct psion_searcher;

/* psion_engine/movegen.c */
/* The moves of the side to move but skip1 and skip2 into the ply's
 * list (from LIST_BASE(PLY2)); returns the top of the list. */
uint16_t gen_moves_except(struct psion_searcher *sr, uint16_t skip1, uint16_t skip2);

/* psion_engine/makemove.c: make and unmake. */
/* Make the move at `entry` in the move list (`move` its word): 0 if illegal
 * (taken back), 2, or FF02h/0002h for a move back (see makemove.c);
 * *tried_left what it leaves behind for the search (struct left, makemove.c). */
uint16_t make_move(struct psion_searcher *sr, uint16_t entry, uint16_t move, uint16_t *tried_left);
/* Whether the move is legal: Lang's make, then unmake; no host call, no
 * count, not even of the board's writes. */
int legal_move(struct psion_searcher *sr, uint16_t entry, uint16_t move);
/* Unmake the last move made; returns what it leaves behind. */
uint16_t unmake_move(struct psion_searcher *sr);
/* The undo stack emptied, once a move of the game is made. */
void psion_stack_reset(struct psion_engine *eng);

/* psion_engine/escape.c: whether a side in check has a reply. */
uint16_t check_reply(struct psion_searcher *sr, uint16_t entry);

/* psion_engine/helpers.c: the move at entry into the history, the ply counted
 * on. */
uint16_t next_ply(struct psion_searcher *sr, uint16_t entry);

/* psion_engine/repeat.c: random numbers, repetitions. */
int psion_repeats(struct psion_engine *eng);
void psion_random_next(struct psion_engine *eng);
int repeated_twice(struct psion_searcher *sr);
/* The position the third time, among the history's positions from `floor`
 * on (0: all, Psion's test); no 50 moves. */
int repeated_since(struct psion_searcher *sr, uint16_t floor);

#endif
