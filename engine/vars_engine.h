/* The engine's data, by name (3 of 3): the engine's part (struct
 * psion_engine), which holds the search (vars_searcher.h): the game
 * loop's, the display's and the book's, the game's board.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_VARS_ENGINE_H
#define PSION_VARS_ENGINE_H

#include "vars_searcher.h"

/* The book's choice (2640: 4 while it looks, FFh none, 0 ...) and the
 * end of the list of legal moves it chooses from (2642). */
struct book_vars {
    uint8_t choice;         /* 2640 */
    uint8_t unused_2641;
    uint16_t list_end;      /* 2642 */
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
    /* engine/game.c: the entry of the move Psion's search found (0:
     * none), and whether the game is drawn. */
    uint16_t found;
    int drawn;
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

#define PSION_REGIONS_ENGINE(eng, X) \
    X(psion_o_game_board(eng), 0x5A00, 0x5A00, 0x5A41) \
    X(psion_o_start_position(eng), 0x7216, 0x7216, 0x7255)
static inline __attribute__((always_inline)) uint8_t *psion_place_engine_(struct psion_engine *eng, uint16_t a)
{
    PSION_REGIONS_SEARCHER(eng, PSION_PLACE_X)
    PSION_REGIONS_POSITION(eng, PSION_PLACE_X)
    PSION_REGIONS_ENGINE(eng, PSION_PLACE_X)
    psion_place_fault(a);
}
#undef psion_place
#define psion_place(x, a) (_Generic((x), struct psion_engine *: psion_place_engine_, \
                                         struct psion_searcher *: psion_place_searcher_, \
                                         struct psion_position *: psion_place_position_)((x), (a)))

/* The game's board (5A00..5A41): a byte a square, 0 = a8 .. 63 = h1,
 * then the end mark (FFh). The game loop still reaches it by Lang's
 * addresses (mem8()). */
#define GAME_BOARD(eng, i) (psion_o_game_board(eng)[i])

/* The book's path (Lang's 8878..88B7, in his code the memory of the
 * deepest move lists): its start mark FFFFh at 0, then a move per depth
 * from 1, the book stopping at ply 18h. Its index j goes with the
 * history's j + 1 (1604h apart in Lang's memory). */
static inline uint16_t *path_word(struct psion_engine *eng, unsigned j)
{
    if (j >= BOOK_PATH_WORDS)
        psion_fault((uint16_t)(0x8878 + 2 * j), "past the book's path");
    return &psion_book_path(eng)[j];
}
#define BOOK_PATH(eng, j) (*path_word(eng, j))

#endif
