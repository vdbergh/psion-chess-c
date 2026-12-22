/* The board and the attacks: the attack tables' updates, the test whether a
 * square is attacked, the squares' numbering, the search board from the
 * game's.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_BOARD_H
#define PSION_BOARD_H

#include "psion_engine.h"
struct psion_position; struct psion_searcher;

/* psion_engine/attacks.c: the updates of the attack tables for a piece that
 * appears on or leaves a square. */
uint16_t psion_attacks_add(struct psion_position *pos, uint8_t square, uint8_t kind);
uint16_t psion_attacks_remove(struct psion_position *pos, uint8_t square, uint8_t kind);

/* psion_engine/attacked.c: the walk of the test whether a square is attacked:
 * whether a piece attacks, its slot, and where the walk stopped, so that
 * it can go on. */
struct walk {
    int found;          /* a piece attacks the square */
    uint8_t slot;       /* its slot's byte */
    uint16_t next;      /* where the walk stopped, for attacked_more() */
    uint16_t cx;        /* low byte: the piece's code (also an input:
                           attacked_by_side() ors the attack count into it),
                           high byte: its kinds */
};
int attacked_by_list(struct psion_position *pos, int black, int n, uint16_t target, struct walk *w);
int attacked_more(struct psion_position *pos, uint16_t target, struct walk *w);
int attacked_by_side(struct psion_position *pos, uint16_t target, int white, struct walk *w);
int attacked_square(struct psion_position *pos, uint16_t sq, struct walk *w);
/* Whether the move at entry gives check, in its entry's flags. */
void gives_check(struct psion_searcher *sr, uint16_t entry);

/* psion_engine/helpers.c: the squares' numbering (the game's board, 0 = a8 ..
 * 63 = h1, and Lang's square bytes), the search board copied to the
 * game's. */
int square_index(uint8_t sq);
uint8_t index_square(uint8_t i);
void copy_board(struct psion_position *pos, uint8_t *dst);

/* psion_engine/board.c: the search board from the game's board; a new game's board,
 * then the same. 0 if the position cannot be set up (ILLEGAL POSITION in
 * Psion). */
int setup_board(struct psion_engine *eng);
int new_board(struct psion_engine *eng);

#endif
