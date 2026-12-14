/* Richard Lang's opening book (Psion Chess 2.13, 0259:4249..4372, with
 * 423F..4248), rewritten by hand from the lifted code (engine/lifted.c).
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
 * the game's moves (7276 on, any order: transpositions count) is
 * followed down (its path kept at 887A, by depth), until the depth is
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
#include "handwritten.h"
#include "psion_vars.h"

#define BOOK 0x095C
#define CHOICE 0x2640
#define LIST_END 0x2642
#define PATH 0x887A     /* the book's moves followed, by depth (also 8878) */
#define GAME_MOVES 0x7276

/* 4373: the square followed back through the moves before `at` (words:
 * to-square low, from-square high) to the end mark FFFFh: a move from
 * the square gives its to-square. */
/* A byte of the game's moves (the history) or of the book's path, 1604h
 * above them in the move lists' memory. */
static uint8_t path8(uint16_t a)
{
    return a < 0x7B00 ? hist8(a) : *book_path_at(a);
}

static uint16_t path16(uint16_t a)
{
    return (uint16_t)(*book_path_at(a) | *book_path_at((uint16_t)(a + 1)) << 8);
}

static void set_path16(uint16_t a, uint16_t v)
{
    *book_path_at(a) = (uint8_t)v;
    *book_path_at((uint16_t)(a + 1)) = (uint8_t)(v >> 8);
}

static uint8_t origin(uint8_t square, uint16_t at)
{
    uint8_t s = square & 0xEE;
    for (;;) {
        at--;
        uint8_t from = path8(at);
        if (from == 0xFF)
            return s;
        at--;
        if ((from & 0xEE) == s)
            s = path8(at) & 0xEE;
    }
}

/* 42CD..4312: whether the game reached the candidate's position as the
 * book's path did (PATH, 1604h above the game's moves): 1 if all the
 * game's moves are the book's, in order (Lang's AL then 0); else 2 if
 * for each move of the game the piece on its to-square came from the
 * same square through the game and through the book (AL FFh); else 0. */
static int same_path(void)
{
    uint16_t at = GAME->history_end;
    for (;;) {
        at = (uint16_t)(at - 2);
        uint16_t m = hist16(at);
        if (m == 0xFFFF)
            return 1;
        if ((m & 0xEEEE) != path16((uint16_t)(at + 0x1604)))
            break;
    }
    at = GAME->history_end;
    for (;;) {
        at = (uint16_t)(at - 2);
        uint8_t to = path8(at);
        if (to == 0xFF)
            return 2;
        if (origin(to, at) != origin(to, (uint16_t)(at + 0x1604)))
            return 0;
    }
}

/* 4313..4370: the candidate at `entry`: its move put last in the list of
 * legal moves (if there), and the choice. `played`: AL as Lang's code
 * leaves it (0 or FFh, from same_origins()). */
static void candidate(uint16_t entry, uint8_t played)
{
    uint16_t book = data16(entry);
    uint8_t flags = played;
    if (book & 0x10)
        flags = (uint8_t)(flags + 2);
    uint16_t move = book & 0xEEEE;
    uint16_t list = mem16(LIST_END);
    for (;;) {
        list = (uint16_t)(list - 4);
        uint16_t m = ENTRY(list)->move & 0xEEEE;
        if (!m) {
            psion_random_next();
            return;
        }
        if (m == move)
            break;
    }
    /* The move's entry (4 bytes) to the end of the list, the others
     * moved down. */
    uint16_t w0 = ENTRY(list)->move, w1 = ENTRY(list)->info;
    uint16_t to = list, from = (uint16_t)(list + 4);
    for (;;) {
        uint16_t w = ml16(from);
        from = (uint16_t)(from + 2);
        if (!w)
            break;
        set_ml16(to, w);
        set_ml16((uint16_t)(to + 2), ml16(from));
        to = (uint16_t)(to + 4);
        from = (uint16_t)(from + 2);
    }
    set_ml16(to, w0);
    set_ml16((uint16_t)(to + 2), w1);
    set_mem8(CHOICE, 4);
    /* At random (714E), by the flags: FFh to stop there. */
    uint8_t d = (uint8_t)(flags + 1);
    if (d == 0 || d == 2)
        d = 5;
    d &= var8(0x714E);
    if (d && !(d & 4) && (d & 3))
        set_mem8(CHOICE, 0xFF);
    psion_random_next();
}

int book_move(uint16_t list_end)
{
    set_mem8(CHOICE, 0);
    if (GAME->ply > 0x18 || GAME->start_ply != 0)
        return mem8(CHOICE) != 0;
    set_mem16(LIST_END, list_end);
    set_path16(0x8878, 0xFFFF);
    uint16_t up[0x20];      /* the entries followed down (Lang's stack) */
    int depth = 0;          /* BX */
    uint16_t at = BOOK;     /* DI */
    uint16_t ply = GAME->ply;
    goto entry;
next:
    /* 4272: the end of a list: back up. */
    for (;;) {
        uint16_t w = data16(at);
        if (!(w & 0x1000) || (mem8(CHOICE) & 0x80)) {
            if (--depth < 0) {
                return mem8(CHOICE) != 0;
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
            int same = same_path();
            if (same)
                candidate(at, same == 1 ? 0x00 : 0xFF);
            goto next;
        }
        if (m & 0x0100)
            goto next;
        m &= 0xEEEE;
        set_path16((uint16_t)(PATH + 2 * depth), m);
        int found = 0;
        for (uint16_t k = 0; k < ply; k++)
            if ((hist16((uint16_t)(GAME_MOVES + 2 * k)) & 0xEEEE) == m) {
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
