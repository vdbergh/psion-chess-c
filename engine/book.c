/* Richard Lang's opening book (Psion Chess 2.13, 0259:4249..4372, with
 * 423F..4248), rewritten by hand from the lifted code (tools/lift.py).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The book is a tree of moves at 095C, depth first: each entry a word,
 * the move (from-square high, to-square low, as offsets on the search
 * board) with flags in the bits 1111h:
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
 * The walk follows the moves of the game: an entry's move found among
 * the game's moves (the history from its first move on, any order:
 * transpositions count) is followed down (its path kept by depth,
 * BOOK_PATH; Lang's 887A), until the depth is
 * the game's ply. The entries there are the candidates. A candidate is
 * passed over unless the game reached the position as the book's path
 * (887A) did (same_path()). Otherwise its move, if it is in the list of
 * legal moves (from SI down), is put last in the list (where the search
 * looks first), and chosen: 2640 = 4, and FFh at random (by the bits of
 * 714E and the flags), which ends the walk; the next candidate taken
 * goes last instead. A random number is drawn (4186) for each candidate
 * taken.
 *
 * Only for the first 24 plies of a game from the start position (7256
 * = 0). Returns whether a book move was chosen (2640 not 0): Lang's code
 * returns it in ZF (clear), with SI kept.
 */
#include "psion_engine.h"
#include "moves.h"
#include "game.h"
#include "vars_engine.h"

#define BOOK 0x095C

/* 4373: the square followed back through the moves before index `at` of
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

/* 42CD..4312: whether the game reached the candidate's position as the
 * book's path did (index j of the path with index j + 1 of the history):
 * 1 if all the game's moves are the book's, in order (Lang's AL then 0);
 * else 2 if for each move of the game the piece on its to-square came
 * from the same square through the game and through the book (AL FFh);
 * else 0. */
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

/* 4313..4370: the candidate at `entry`: its move put last in the list of
 * legal moves (if there), and the choice. `played`: AL as Lang's code
 * leaves it (0 or FFh, from same_path()). */
static void candidate(struct psion_engine *eng, uint16_t entry, uint8_t played)
{
    uint16_t book = data16(entry);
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
    /* At random (714E), by the flags: FFh to stop there. */
    uint8_t d = (uint8_t)(flags + 1);
    if (d == 0 || d == 2)
        d = 5;
    d &= (uint8_t)VARS(eng)->random;
    if (d && !(d & 4) && (d & 3))
        BOOK_VARS(eng)->choice = 0xFF;
    psion_random_next(eng);
}

int book_move(struct psion_engine *eng, uint16_t list_end)
{
    BOOK_VARS(eng)->choice = 0;
    if (GAME(eng)->ply > 0x18 || GAME(eng)->start_ply != 0)
        return BOOK_VARS(eng)->choice != 0;
    BOOK_VARS(eng)->list_end = list_end;
    BOOK_PATH(eng, 0) = 0xFFFF;
    uint16_t up[0x20];      /* the entries followed down (Lang's stack) */
    int depth = 0;          /* BX */
    uint16_t at = BOOK;     /* DI */
    uint16_t ply = GAME(eng)->ply;
    goto entry;
next:
    /* 4272: the end of a list: back up. */
    for (;;) {
        uint16_t w = data16(at);
        if (!(w & 0x1000) || (BOOK_VARS(eng)->choice & 0x80)) {
            if (--depth < 0) {
                return BOOK_VARS(eng)->choice != 0;
            }
            at = up[depth];
            continue;
        }
        if (!(w & 0x0100)) {
            /* 4285: past the subtree after this entry: the entries with
             * 1000h set and 0100h clear open a level, those with 0100h
             * set and 1000h clear close one. */
            unsigned open = 1;
            for (;;) {
                at = (uint16_t)(at + 2);
                uint8_t f = (uint8_t)(data16(at) >> 8) & 0x11;
                if (psion_parity[f])
                    continue;           /* 00 or 11 */
                if (!(f & 0x01)) {
                    open++;             /* 10 */
                    continue;
                }
                if (!--open)            /* 01 */
                    break;
            }
        }
        break;
    }
    at = (uint16_t)(at + 2);
entry:
    /* 4299: the entry at `at`. */
    for (;;) {
        uint16_t m = data16(at);
        if (ply == (uint16_t)depth) {
            /* 42CD: a candidate. */
            if (m & 0x0001)
                goto next;
            int same = same_path(eng);
            if (same)
                candidate(eng, at, same == 1 ? 0x00 : 0xFF);
            goto next;
        }
        if (m & 0x0100)
            goto next;
        m &= 0xEEEE;
        BOOK_PATH(eng, 1 + depth) = m;
        int found = 0;
        for (uint16_t k = 0; k < ply; k++)
            if ((HIST(eng, HISTORY_FIRST + k) & 0xEEEE) == m) {
                found = 1;
                break;
            }
        if (!found)
            goto next;
        if (depth >= (int)(sizeof up / sizeof up[0]))
            psion_fault(0x42CA, "book too deep");
        up[depth++] = at;
        at = (uint16_t)(at + 2);
    }
}
