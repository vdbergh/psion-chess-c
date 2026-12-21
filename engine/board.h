/* The board and the attacks: the attack tables' updates, the test
 * whether a square is attacked, the squares' numbering, the search
 * board from the game's. The numbers are the addresses of Lang's
 * routines in Psion's code (segment 0259).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_BOARD_H
#define PSION_BOARD_H

#include "psion_engine.h"
struct psion_position; struct psion_searcher;

/* engine/attacks.c: the updates of the attack tables for a piece that
 * appears on or leaves a square. */
uint16_t psion_attacks_add(struct psion_position *pos, uint8_t square, uint8_t kind);    /* 1F16 */
uint16_t psion_attacks_remove(struct psion_position *pos, uint8_t square, uint8_t kind); /* 1F4A */

/* engine/attacked.c: the walk of the test whether a square is attacked:
 * whether a piece attacks, its slot, and where the walk stopped, so that
 * it can go on (1B6F). */
struct walk {
    int found;          /* a piece attacks the square */
    uint8_t slot;       /* its slot's byte (Lang's DL) */
    uint16_t next;      /* where the walk stopped (AX, for 1B6F) */
    uint16_t cx;        /* CL the piece's code (also an input: 1B4B ors
                           the attack count into it), CH */
};
int attacked_by_list(struct psion_position *pos, int black, int n, uint16_t target, struct walk *w); /* 1B69 */
int attacked_more(struct psion_position *pos, uint16_t target, struct walk *w);                   /* 1B6F */
int attacked_by_side(struct psion_position *pos, uint16_t target, int white, struct walk *w);     /* 1B4B */
int attacked_square(struct psion_position *pos, uint16_t sq, struct walk *w);                     /* 1B46 */
/* Whether the move at entry gives check, in its entry's flags. */
void gives_check(struct psion_searcher *sr, uint16_t entry);                        /* 1B1D */

/* engine/helpers.c: the squares' numbering (the game's board, 0 = a8 ..
 * 63 = h1, and Lang's square bytes), the search board copied to the
 * game's. */
int square_index(uint8_t sq);                            /* 0D80 */
uint8_t index_square(uint8_t i);                         /* 0D74 */
void copy_board(struct psion_position *pos, uint8_t *dst);                           /* 2956 */

/* engine/board.c: the search board from the game's board (3407); a new
 * game's board, then the same (33D9). 0 if the position cannot be set up
 * (Lang's code goes to 26E0, ILLEGAL POSITION). */
int setup_board(struct psion_engine *eng);
int new_board(struct psion_engine *eng);

#endif
