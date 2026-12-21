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

/* The game loop's part of Lang's state and game variables (the same). */
struct loop_vars {
    uint8_t mode;           /* 5A6A: the game loop's mode: 0 playing, 1
                               and 3 set-up, 80h.. the game over */
    uint16_t takeback_end;  /* 5A74: where a takeback stops (history) */
    uint8_t analysis;       /* 7259: the analysis display on (A key) */
    uint8_t user;           /* 725B: the user's side (xor 5A72: whose turn) */
    uint8_t shown;          /* 725C: what the status line shows */
    uint8_t two_player;     /* 7262: 80h two-player mode; 0 Psion plays */
};
#define LOOPV(eng) (&psion_loopv(eng))

/* What the engine keeps of Psion's display: the cursor's square (0352:
 * 0 = a8 .. 63 = h1), the flag that the board is to be shown again
 * (0357), the text line (039B..03DA) and whether it is in use (71A3). */
struct display_vars {
    uint8_t cursor;         /* 0352 */
    uint8_t unused_0353[4];
    uint8_t redraw;         /* 0357 */
};
#define DISPLAY(eng) (&psion_display(eng))

/* The book's choice (2640: 4 while it looks, FFh none, 0 ...) and the
 * end of the list of legal moves it chooses from (2642). */
struct book_vars {
    uint8_t choice;         /* 2640 */
    uint8_t unused_2641;
    uint16_t list_end;      /* 2642 */
};
#define BOOK_VARS(eng) (&psion_book(eng))

/* What the promotion prompt keeps (engine/game.c). */
struct prompt {
    uint16_t first;
    uint16_t search_time;
    int to;
    uint8_t piece;
};
#define BOOK_PATH_WORDS 0x20

/* All the engine's data (docs/engine.md, "The globals"). */
struct psion_engine {
    struct psion_searcher sr;
    struct loop_vars loopv;
    uint16_t book_path[BOOK_PATH_WORDS];
    struct display_vars display;
    uint8_t text[0x40];
    struct book_vars book;
    uint8_t o_game_board[0x42] __attribute__((aligned(16)));
    uint8_t text_in_use;
    uint8_t o_start_position[0x40] __attribute__((aligned(16)));
    /* engine/views.c: the bytes of Psion's interface the game loop reads. */
    const uint8_t *image;     /* the start-up image the engine was loaded
                                 from (constant): 0358..036F, 0682..06EF,
                                 4038..405F are read from it */
    /* engine/game.c: the game loop's state, the move typed, Psion's move
     * and whether the search found one, the promotion prompt's. */
    int loop_state;
    uint16_t typed;
    uint16_t entry;
    int found;
    struct prompt prompt;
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
PSION_ACCESS struct loop_vars *psion_loopv_(struct psion_engine *eng) { return &eng->loopv; }
PSION_ACCESS uint16_t *psion_book_path_(struct psion_engine *eng) { return eng->book_path; }
PSION_ACCESS struct display_vars *psion_display_(struct psion_engine *eng) { return &eng->display; }
PSION_ACCESS uint8_t *psion_text_(struct psion_engine *eng) { return eng->text; }
PSION_ACCESS struct book_vars *psion_book_(struct psion_engine *eng) { return &eng->book; }
PSION_ACCESS uint8_t *psion_o_game_board_(struct psion_engine *eng) { return eng->o_game_board; }
PSION_ACCESS uint8_t *psion_text_in_use_(struct psion_engine *eng) { return &eng->text_in_use; }
PSION_ACCESS uint8_t *psion_o_start_position_(struct psion_engine *eng) { return eng->o_start_position; }
#define psion_loopv(eng) (*psion_loopv_(eng))
#define psion_book_path(eng) (psion_book_path_(eng))
#define psion_display(eng) (*psion_display_(eng))
#define psion_text(eng) (psion_text_(eng))
#define psion_book(eng) (*psion_book_(eng))
#define psion_o_game_board(eng) (psion_o_game_board_(eng))
#define psion_text_in_use(eng) (*psion_text_in_use_(eng))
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

/* The bytes of Psion's interface the game loop reads, by their address
 * in its data segment: the set-up and promotion letters (0358..036F),
 * the key tables (0682..06EF) and the key letters (4038..405F). */
uint8_t psion_ui8(struct psion_engine *eng, uint16_t a);
static inline uint16_t psion_ui16(struct psion_engine *eng, uint16_t a)
{
    return (uint16_t)(psion_ui8(eng, a) | psion_ui8(eng, (uint16_t)(a + 1)) << 8);
}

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
