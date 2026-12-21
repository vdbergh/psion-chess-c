/* Richard Lang's bookkeeping of the root moves and their lines (Psion
 * Chess 2.13, 0259:1166..1243: the entries 1166, 1192, 11A6 and 1213),
 * rewritten by hand from the lifted code (tools/lift.py).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The root list runs down from 7078 (4 bytes a move: the move and its
 * flags, ending in 0); the table at 6E00 keeps a line for each root
 * move, 12 bytes each.
 *
 *   1166  keep the current line (70B4..) in the table at 6E02, at the
 *         place of the root move `entry`
 *   1192  copy a line (up to 5 moves, ending in 0) into the killers
 *         of plies 2 to 6 (7002..)
 *   11A6  put the root move `entry` first in the root list, with its
 *         line; in the iterations whose counter (5A67) has its low two
 *         bits clear, rotate the list instead (then it returns 1: ZF)
 *   1213  1166 and 1192 (from where 1166 ended), then a correction of
 *         the balance at 5A42
 *
 * Only the search and its driver call these.
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

/* 1166: returns where it ended in the table (DI). */
static int keep_line_at(struct psion_searcher *sr, uint16_t entry)
{
    uint16_t d = (uint16_t)(LIST_BASE(sr, 2) - entry - 8);
    if (d & 0x8000)
        return 0;                       /* not a root move */
    if (d > 0xA4)
        return 0;                       /* beyond the table */
    if (d & 3)
        psion_fault(entry, "not a root move's entry");
    int row = d / 4;
    uint16_t w = LINE(sr, 4)[0];
    if (w == 0)
        return row + 1;
    ROOTS(sr, 6 * row + 1) = w;
    for (int k = 1; k < 5; k++)
        ROOTS(sr, 6 * row + 1 + k) = LINE(sr, 4)[k];
    return row + 1;
}

void keep_line(struct psion_searcher *sr, uint16_t entry)
{
    keep_line_at(sr, entry);
}

/* 1192: the line of the root move in the table's row (up to 5 moves,
 * ending in 0) as the killers of plies 2 to 6 (7002..): the next
 * iteration tries them first (Lang's move ordering, psion-uci's
 * docs/search-internals.md). */
static void copy_line(struct psion_searcher *sr, int row)
{
    for (int k = 0; k < 5; k++) {
        uint16_t w = ROOTS(sr, 6 * row + 1 + k);
        if (w == 0)
            return;
        KILLER(sr, 4 + 2 * k) = w;     /* ply 2 + k */
    }
}

/* 11A6 */
int best_first(struct psion_searcher *sr, uint16_t entry)
{
    if (STATE(sr)->step & 0x03) {
        ENTRY(sr, entry)->flags &= 0xFB;
        uint16_t move = entry_move(sr, entry), flags = entry_info(sr, entry);
        uint16_t to = entry, from = (uint16_t)(entry + 4);
        uint16_t words = 0;
        uint16_t w = entry_move(sr, from);
        if (w != 0) {
            /* The moves after it one place on, counting their lines'
             * words; it in front of them. */
            do {
                words = (uint16_t)(words + 6);
                set_entry_move(sr, to, w);
                set_entry_info(sr, to, entry_info(sr, from));
                to = (uint16_t)(to + 4);
                from = (uint16_t)(from + 4);
                w = entry_move(sr, from);
            } while (w != 0);
            set_entry_move(sr, to, move);
            set_entry_info(sr, to, flags);
            if (words > 0xF6)
                words = 0xF6;
            /* Their lines one place on too (backwards). */
            for (int k = words - 1; k >= 0; k--)
                ROOTS(sr, k + 6) = ROOTS(sr, k);
        }
        /* The best line first. */
        LINE(sr, 4)[0] = 0;
        for (int k = 0; k < 6; k++)
            ROOTS(sr, k) = LINE(sr, 2)[k];
        return 0;
    }
    /* 11F8: find the end of the list, then move the entries one place
     * on from the end, backwards. */
    uint16_t at = (uint16_t)(entry + 4);
    for (;;) {
        uint16_t w = ml16(sr, at);
        at = (uint16_t)(at + 2);
        if (w == 0)
            break;
        at = (uint16_t)(at + 2);
    }
    uint16_t to = (uint16_t)(at - 4), from = (uint16_t)(entry + 2);
    uint16_t w;
    do {
        set_ml16(sr, to, ml16(sr, from));
        to = (uint16_t)(to - 2);
        from = (uint16_t)(from - 2);
        w = ml16(sr, from);
        from = (uint16_t)(from - 2);
        set_ml16(sr, to, w);
        to = (uint16_t)(to - 2);
    } while (w != 0);
    return 1;
}

/* 1213 */
void keep_lines(struct psion_searcher *sr, uint16_t entry)
{
    copy_line(sr, keep_line_at(sr, entry));
    uint16_t h = GAME(sr)->history_end;
    if (HIST(sr, h) & 0x10) {
        uint8_t side = PSTATE(sr)->side;
        if ((side & 0x20) && (SCORE(sr) & 0x8000)) {
            uint16_t b = (uint16_t)(POSV(sr)->balance + 2);
            POSV(sr)->balance = b;
            if (side & 0x80)
                POSV(sr)->balance = (uint16_t)(b - 4);
        }
    }
}
