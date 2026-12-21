/* The game loop's helpers: the game's board and the opening book. The
 * numbers are the addresses of Lang's routines in Psion's code (segment
 * 0259).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_GAME_H
#define PSION_GAME_H

#include "psion_engine.h"

/* engine/book.c: the opening book (4249), for the list of legal moves
 * ending at list_end: its move put last in the list. Whether a book
 * move was chosen. */
int book_move(struct psion_engine *eng, uint16_t list_end);

#endif
