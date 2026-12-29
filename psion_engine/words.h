/* Psion's move words as the interface's moves (struct psion_move), on a
 * board of FEN letters by square number (0 = a8, 0: empty).
 *
 * Written for this project; contains nothing from Psion Chess.
 */
#ifndef PSION_WORDS_H
#define PSION_WORDS_H

#include <stdint.h>
#include "psion_engine.h"

/* The move of the word w in the position `board`: its squares, and for a
 * pawn reaching the last rank the piece in the bits 11h of the
 * from-square (none: Q, 01h: R, 10h: B, 11h: N). */
void psion_word_move(const char board[64], uint16_t w, struct psion_move *m);
/* The move m made on `board`, with castling, en passant and promotion; a
 * move from an empty square changes nothing. */
void psion_apply_move(char board[64], const struct psion_move *m);

#endif
