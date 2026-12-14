/* Richard Lang's bookkeeping of the root moves and their lines (Psion
 * Chess 2.13, 0259:1166..1243: the entries 1166, 1192, 11A6 and 1213),
 * rewritten by hand from the lifted code (engine/lifted.c).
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
 * Only the search and its driver call these, and they read none of the
 * registers Lang's code leaves (AX = 2 after 1213, which they set).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

/* 1166: returns where it ended in the table (DI). */
static uint16_t keep_line_at(uint16_t entry)
{
    uint16_t at = 0x6E02;
    uint16_t d = (uint16_t)(LIST_BASE(2) - entry - 8);
    if (d & 0x8000)
        return at;                      /* not a root move */
    if (d > 0xA4)
        return at;                      /* beyond the table */
    at = (uint16_t)(at + 3 * d);
    uint16_t w = var16(0x70B4);
    if (w == 0)
        return (uint16_t)(at + 0x0C);
    set_mem16(at, w);
    for (int k = 1; k < 5; k++)
        set_mem16((uint16_t)(at + 2 * k), var16((uint16_t)(0x70B4 + 2 * k)));
    return (uint16_t)(at + 0x0C);
}

void keep_line(uint16_t entry)
{
    keep_line_at(entry);
}

/* 1192: the line at `at` (up to 5 moves, ending in 0) as the killers of
 * plies 2 to 6 (7002..): the next iteration tries them first (Lang's
 * move ordering, psion-uci's docs/search-internals.md). */
static void copy_line(uint16_t at)
{
    for (int k = 0; k < 5; k++) {
        uint16_t w = mem16((uint16_t)(at + 2 * k));
        if (w == 0)
            return;
        KILLER(4 + 2 * k) = w;     /* ply 2 + k */
    }
}

/* 11A6 */
int best_first(uint16_t entry)
{
    if (STATE->step & 0x03) {
        ENTRY(entry)->flags &= 0xFB;
        uint16_t move = ENTRY(entry)->move, flags = ENTRY(entry)->info;
        uint16_t to = entry, from = (uint16_t)(entry + 4);
        uint16_t words = 0;
        uint16_t w = ENTRY(from)->move;
        if (w != 0) {
            /* The moves after it one place on, counting their lines'
             * words; it in front of them. */
            do {
                words = (uint16_t)(words + 6);
                ENTRY(to)->move = w;
                ENTRY(to)->info = ENTRY(from)->info;
                to = (uint16_t)(to + 4);
                from = (uint16_t)(from + 4);
                w = ENTRY(from)->move;
            } while (w != 0);
            ENTRY(to)->move = move;
            ENTRY(to)->info = flags;
            if (words > 0xF6)
                words = 0xF6;
            /* Their lines one place on too (backwards). */
            uint16_t src = (uint16_t)(0x6DFE + 2 * words);
            for (uint16_t k = 0; k < words; k++)
                set_mem16((uint16_t)(src + 0x0C - 2 * k), mem16((uint16_t)(src - 2 * k)));
        }
        /* The best line first. */
        set_var16(0x70B4, 0);
        for (int k = 0; k < 6; k++)
            set_mem16((uint16_t)(0x6E00 + 2 * k), var16((uint16_t)(0x70A2 + 2 * k)));
        return 0;
    }
    /* 11F8: find the end of the list, then move the entries one place
     * on from the end, backwards. */
    uint16_t at = (uint16_t)(entry + 4);
    for (;;) {
        uint16_t w = ml16(at);
        at = (uint16_t)(at + 2);
        if (w == 0)
            break;
        at = (uint16_t)(at + 2);
    }
    uint16_t to = (uint16_t)(at - 4), from = (uint16_t)(entry + 2);
    uint16_t w;
    do {
        set_ml16(to, ml16(from));
        to = (uint16_t)(to - 2);
        from = (uint16_t)(from - 2);
        w = ml16(from);
        from = (uint16_t)(from - 2);
        set_ml16(to, w);
        to = (uint16_t)(to - 2);
    } while (w != 0);
    return 1;
}

/* 1213 */
void keep_lines(uint16_t entry)
{
    copy_line(keep_line_at(entry));
    uint16_t h = GAME->history_end;
    if (hist8(h) & 0x10) {
        uint8_t side = STATE->side;
        if ((side & 0x20) && (bound8(0x704F) & 0x80)) {
            uint16_t b = (uint16_t)(POSV->balance + 2);
            POSV->balance = b;
            if (side & 0x80)
                POSV->balance = (uint16_t)(b - 4);
        }
    }
}
