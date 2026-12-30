/* Richard Lang's opening book (Psion Chess 2.13).
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The book is a tree of moves, depth first: each entry a word, the move
 * (from-square high, to-square low) with flags in the bits 1111h:
 *
 *   1000h  another alternative follows (clear on the last of a list:
 *          the walk goes back up there)
 *   0100h  the entry has no subtree (it is not followed down); without
 *          it, the entry's subtree follows it, and the next alternative
 *          comes after the subtree
 *   0001h  the move is not to be played (it is in the book for the
 *          position after it)
 *   0010h  a move to be played more often
 *
 * The walk follows the moves of the game: an entry's move found among the
 * game's moves (any order: transpositions count) is followed down (its path
 * kept by depth, BOOK_PATH), until the depth is the game's ply. The entries
 * there are the candidates. A candidate is passed over unless the game
 * reached the position as the book's path did (same_path()). Otherwise its
 * move, if it is in the list of legal moves, is put last in the list (where
 * the search looks first), and chosen; at random (by the random number and
 * the flags) that ends the walk, else the next candidate taken goes last
 * instead. A random number is drawn for each candidate taken.
 *
 * Only for the first 24 plies of a game from the start position.
 */
#include "psion_engine.h"
#include "moves.h"
#include "words.h"
#include "book.h"
#include "vars_engine.h"

/* The square followed back through the moves before index `at` of
 * a line of moves (the history, or the book's path: a word each, to-square low, from-square high) to the start mark FFFFh:
 * a move from the square gives its to-square. */
static uint8_t origin(uint8_t square, const uint16_t *line, int at)
{
    uint8_t s = square & 0xEE;
    for (;;) {
        uint16_t m = line[--at];
        uint8_t from = (uint8_t)(m >> 8);
        if (from == 0xFF)
            return s;
        if ((from & 0xEE) == s)
            s = (uint8_t)m & 0xEE;
    }
}

/* Whether the game reached the candidate's position as the book's path did
 * (index j of the path with index j + 1 of the history): 1 if all the game's
 * moves are the book's, in order; else 2 if for each move of the game the
 * piece on its to-square came from the same square through the game and
 * through the book; else 0. */
static int same_path(struct psion_engine *eng)
{
    int at = GAME(eng)->history_end;
    for (;;) {
        uint16_t m = HIST(eng, --at);
        if (m == 0xFFFF)
            return 1;
        if ((m & 0xEEEE) != BOOK_PATH(eng, at - 1))
            break;
    }
    at = GAME(eng)->history_end;
    for (;;) {
        uint8_t to = (uint8_t)HIST(eng, --at);
        if (to == 0xFF)
            return 2;
        if (origin(to, psion_history(eng), at) != origin(to, psion_book_path(eng), at - 1))
            return 0;
    }
}

/* The candidate at `entry`: its move put last in the list of legal moves (if
 * there), and the choice. `played`: 0 or FFh, by same_path(). */
static void candidate(struct psion_engine *eng, uint16_t entry, uint8_t played)
{
    uint16_t book = data_word(data_book, entry);
    uint8_t flags = played;
    if (book & 0x10)
        flags = (uint8_t)(flags + 2);
    uint16_t move = book & 0xEEEE;
    uint16_t list = BOOK_VARS(eng)->list_end;
    for (;;) {
        list = (uint16_t)(list - 4);
        uint16_t m = entry_move(eng, list) & 0xEEEE;
        if (!m) {
            psion_random_next(eng);
            return;
        }
        if (m == move)
            break;
    }
    /* The move's entry (4 bytes) to the end of the list, the others
     * moved down. */
    uint16_t w0 = entry_move(eng, list), w1 = entry_info(eng, list);
    uint16_t to = list, from = (uint16_t)(list + 4);
    for (;;) {
        uint16_t w = ml16(PSION_SEARCH(eng), from);
        from = (uint16_t)(from + 2);
        if (!w)
            break;
        set_ml16(PSION_SEARCH(eng), to, w);
        set_ml16(PSION_SEARCH(eng), (uint16_t)(to + 2), ml16(PSION_SEARCH(eng), from));
        to = (uint16_t)(to + 4);
        from = (uint16_t)(from + 2);
    }
    set_ml16(PSION_SEARCH(eng), to, w0);
    set_ml16(PSION_SEARCH(eng), (uint16_t)(to + 2), w1);
    BOOK_VARS(eng)->choice = 4;
    /* At random, by the flags: FFh to stop there. */
    uint8_t d = (uint8_t)(flags + 1);
    if (d == 0 || d == 2)
        d = 5;
    d &= (uint8_t)VARS(eng)->random;
    if (d && !(d & 4) && (d & 3))
        BOOK_VARS(eng)->choice = 0xFF;
    psion_random_next(eng);
}

/* The entries followed down from the book's start (Lang's stack). */
struct book_walk {
    uint16_t at;            /* the entry reached */
    int depth;              /* the moves before it */
    uint16_t up[0x20];      /* their entries */
};

/* From the entry at `at`, past the subtree after it, to the entry
 * that closes it: the entries with 1000h set and 0100h clear open a
 * level, those with 0100h set and 1000h clear close one. */
static uint16_t past_subtree(uint16_t at)
{
    unsigned open = 1;
    while (open) {
        at = (uint16_t)(at + 2);
        switch (data_word(data_book, at) & 0x1100) {
        case 0x1000:
            open++;
            break;
        case 0x0100:
            open--;
            break;
        }
    }
    return at;
}

/* The next entry (an alternative to the one at w->at, or to one
 * before it), unless the choice says to stop (80h). Returns 0 at the end
 * of the book. */
static int next_entry(struct psion_engine *eng, struct book_walk *w)
{
    while (!(data_word(data_book, w->at) & 0x1000) || (BOOK_VARS(eng)->choice & 0x80)) {
        if (w->depth == 0)
            return 0;
        w->at = w->up[--w->depth];      /* the end of a list: back up */
    }
    if (!(data_word(data_book, w->at) & 0x0100))
        w->at = past_subtree(w->at);
    w->at = (uint16_t)(w->at + 2);
    return 1;
}

/* Whether the move was played in the game, at any ply. */
static int was_played(struct psion_engine *eng, uint16_t move)
{
    for (int k = 0; k < GAME(eng)->ply; k++)
        if ((HIST(eng, HISTORY_FIRST + k) & 0xEEEE) == move)
            return 1;
    return 0;
}

int book_move(struct psion_engine *eng, uint16_t list_end)
{
    BOOK_VARS(eng)->choice = 0;
    if (GAME(eng)->ply > 0x18 || GAME(eng)->start_ply != 0)
        return 0;
    BOOK_VARS(eng)->list_end = list_end;
    BOOK_PATH(eng, 0) = 0xFFFF;
    struct book_walk w = { .at = DATA_BOOK, .depth = 0 };
    do {
        /* Down from the entry while its moves were played. */
        uint16_t m = data_word(data_book, w.at);
        while (w.depth != GAME(eng)->ply && !(m & 0x0100)) {
            BOOK_PATH(eng, 1 + w.depth) = m & 0xEEEE;
            if (!was_played(eng, m & 0xEEEE))
                break;
            if (w.depth >= (int)(sizeof w.up / sizeof w.up[0]))
                engine_fault(eng, "book too deep");
            w.up[w.depth++] = w.at;
            w.at = (uint16_t)(w.at + 2);
            m = data_word(data_book, w.at);
        }
        if (w.depth == GAME(eng)->ply && !(m & 0x0001)) {
            /* A candidate. */
            int same = same_path(eng);
            if (same)
                candidate(eng, w.at, same == 1 ? 0x00 : 0xFF);
        }
    } while (next_entry(eng, &w));
    return BOOK_VARS(eng)->choice != 0;
}

/* The entries of the list at *at (a word each, its subtree after an entry
 * without 0100h, 1000h on all but the last), and their subtrees, depth
 * first; *at past them. Not Psion's: for psion_book_walk(). */
static int walk_list(uint16_t *at, struct psion_move *path, const char *board, int depth,
                     int (*visit)(const struct psion_move *, int, int, void *), void *ctx)
{
    for (;;) {
        uint16_t m = data_word(data_book, *at);
        if (depth >= PSION_BOOK_DEPTH_MAX)
            plain_fault("book too deep");
        psion_word_move(board, m & 0xEEEE, &path[depth]);
        *at = (uint16_t)(*at + 2);
        int subtree = !(m & 0x0100);
        if (visit(path, depth + 1, subtree, ctx))
            return 1;
        if (subtree) {
            char after[64];
            for (int k = 0; k < 64; k++)
                after[k] = board[k];
            psion_apply_move(after, &path[depth]);
            if (walk_list(at, path, after, depth + 1, visit, ctx))
                return 1;
        }
        if (!(m & 0x1000))
            return 0;
    }
}

int psion_book_walk(int (*visit)(const struct psion_move *path, int n, int subtree, void *ctx), void *ctx)
{
    static const char start[64] = "rnbqkbnrpppppppp\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0"
                                  "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0PPPPPPPPRNBQKBNR";
    uint16_t at = DATA_BOOK;
    struct psion_move path[PSION_BOOK_DEPTH_MAX];
    return walk_list(&at, path, start, 0, visit, ctx);
}
