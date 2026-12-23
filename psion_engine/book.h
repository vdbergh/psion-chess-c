/* The opening book, for the search's driver and the game.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_BOOK_H
#define PSION_BOOK_H

#include "psion_engine.h"

/* psion_engine/book.c: the opening book, for the list of legal moves
 * ending at list_end: its move put last in the list. Whether a book
 * move was chosen. */
int book_move(struct psion_engine *eng, uint16_t list_end);

#endif
