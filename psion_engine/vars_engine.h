/* The engine's data, by name (3 of 3): the engine's part (struct
 * psion_engine), which holds the search (vars_searcher.h): the book's
 * variables, the game's board.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_VARS_ENGINE_H
#define PSION_VARS_ENGINE_H

#include "vars_searcher.h"

/* The book's choice (0 none; 4 a move, the walk going on; bit 7: a move, the
 * walk ended) and the end of the list of legal moves it chooses from. */
struct book_vars {
    uint8_t choice;
    uint16_t list_end;
};
#define BOOK_VARS(eng) (&psion_book(eng))

#define BOOK_PATH_WORDS 0x20

/* All the engine's data (docs/engine.md, "The globals"). */
struct psion_engine {
    struct psion_searcher sr;
    uint16_t book_path[BOOK_PATH_WORDS];
    struct book_vars book;
    uint8_t o_game_board[0x42] __attribute__((aligned(16)));
    uint8_t o_start_position[0x40] __attribute__((aligned(16)));
    /* psion_engine/game.c: the entry of the move Psion's search found (0:
     * none), and whether the game is drawn. */
    uint16_t found;
    int drawn;
    /* Whether the move found is the book's (psion_game_book_reply()). */
    int from_book;
    /* The root moves to choose among (psion_game_search_moves()), as the
     * root list's words: from-square high, to-square low, the bits 11h of
     * the from-square a promotion's piece; 0 moves: all. */
    uint16_t search_moves[PSION_SEARCH_MOVES_MAX];
    int search_n;
    /* The book off for the search (psion_game_set_book()). */
    int no_book;
};

PSION_ACCESS struct psion_position *psion_pos_of_(struct psion_engine *eng) { return &eng->sr.pos; }
PSION_ACCESS struct psion_searcher *psion_search_of_(struct psion_engine *eng) { return &eng->sr; }
#undef PSION_POS
#define PSION_POS(x) (_Generic((x), struct psion_engine *: psion_pos_of_, \
                                     struct psion_searcher *: psion_pos_of_search_, \
                                     struct psion_position *: psion_pos_self_)(x))
#undef PSION_SEARCH
#define PSION_SEARCH(x) (_Generic((x), struct psion_engine *: psion_search_of_, \
                                        struct psion_searcher *: psion_search_self_)(x))
PSION_ACCESS uint16_t *psion_book_path_(struct psion_engine *eng) { return eng->book_path; }
PSION_ACCESS struct book_vars *psion_book_(struct psion_engine *eng) { return &eng->book; }
PSION_ACCESS uint8_t *psion_o_game_board_(struct psion_engine *eng) { return eng->o_game_board; }
PSION_ACCESS uint8_t *psion_o_start_position_(struct psion_engine *eng) { return eng->o_start_position; }
#define psion_book_path(eng) (psion_book_path_(eng))
#define psion_book(eng) (*psion_book_(eng))
#define psion_o_game_board(eng) (psion_o_game_board_(eng))
#define psion_o_start_position(eng) (psion_o_start_position_(eng))

/* The game's board: a byte a square, 0 = a8 .. 63 = h1, then the end mark
 * (FFh). */
#define GAME_BOARD(eng, i) (psion_o_game_board(eng)[i])

/* The book's path: its start mark FFFFh at 0, then a move per depth from 1,
 * the book stopping at ply 18h. Its index j goes with the history's j + 1. */
static inline uint16_t *path_word(struct psion_engine *eng, unsigned j)
{
    if (j >= BOOK_PATH_WORDS)
        psion_fault("past the book's path");
    return &psion_book_path(eng)[j];
}
#define BOOK_PATH(eng, j) (*path_word(eng, j))

#endif
