/* The game loop's helpers: the game's board, the opening book, and what
 * the engine shows (the drawing itself is gone). The numbers are the
 * addresses of Lang's routines in Psion's code (segment 0259).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_GAME_H
#define PSION_GAME_H

#include "psion_engine.h"
struct psion_searcher;

/* engine/helpers.c: a square of the game's board cleared (0D49). */
void game_board_clear(struct psion_engine *eng, uint8_t sq);

/* engine/book.c: the opening book (4249), for the list of legal moves
 * ending at list_end: its move put last in the list. Whether a book
 * move was chosen. */
int book_move(struct psion_engine *eng, uint16_t list_end);

/* engine/display.c: what the engine shows, by Lang's routines: */
void show_board(struct psion_engine *eng);                  /* 0416 */
void show_search_line(struct psion_engine *eng);            /* 0AEF */
void clear_line(struct psion_engine *eng);                  /* 0494 */
void clear_text(struct psion_engine *eng);                  /* 0499 */
void show_message(struct psion_engine *eng, uint8_t m);           /* 04BA */
void show_status(struct psion_engine *eng);                 /* 04CD */
void show_thinking(struct psion_engine *eng);               /* 0974 */
void show_message_0C(void);             /* 0B01 */
void unselect(struct psion_searcher *sr);                    /* 0BC3 */
void move_typed(struct psion_searcher *sr);                  /* 0987 */
void record_move(struct psion_engine *eng, uint16_t entry, uint16_t move);  /* 0C26 */

#endif
