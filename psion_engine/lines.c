/* Richard Lang's tables of the killer moves and of the lines found by the
 * search (Psion Chess 2.13).
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * `ply` is the ply counter: the ply times two. A ply has a killer
 * (KILLER(): a quiet move) and a line (LINE(): 9 words, the moves, ending
 * in 0; the next ply's line follows it). From the counter 11h on only the
 * killer is kept.
 *
 * store_line() keeps the move as the ply's killer, and as the first move of
 * its line, followed by the next ply's line; store_move() the same, with
 * the move alone as the line.
 *
 * The long lines (LONG_LINE(), written for this project) get the same writes
 * to the deepest ply, for the adapter: Lang's lines feed the search (the
 * killers of the next iteration, the move expected), so that they stay as
 * they are. The first 8 moves of a long line are Lang's line.
 */
#include "psion_engine.h"
#include "search.h"
#include "vars_searcher.h"

/* The killer, for a quiet move. */
static void killer(struct psion_searcher *sr, uint16_t ply, uint16_t entry)
{
    if ((ENTRY(sr, entry)->flags & 0x03) == 0)
        KILLER(sr, ply) = entry_move(sr, entry);
}

/* From the counter 11h on: the killer alone. */
static int deep(uint16_t ply) { return !((uint8_t)((uint8_t)ply - 0x11) & 0x80); }

/* The long line of the ply: the move, then the next ply's line. */
static void long_line_store(struct psion_searcher *sr, uint16_t ply, uint16_t move)
{
    uint16_t *line = LONG_LINE(sr, ply);
    const uint16_t *next = LONG_LINE(sr, ply + 2);
    line[0] = move;
    int k = 0;
    if (ply < MAX_PLY2)
        for (; k < PSION_LINE_MAX - 1 && next[k]; k++)
            line[k + 1] = next[k];
    line[k + 1] = 0;
}

void long_line_bound(struct psion_searcher *sr, uint16_t ply, uint16_t move)
{
    LONG_LINE(sr, ply)[0] = move;
    LONG_LINE(sr, ply)[1] = 0;
    LONG_LINE(sr, ply + 2)[0] = 0;
}

void store_line(struct psion_searcher *sr, uint16_t ply, uint16_t entry)
{
    killer(sr, ply, entry);
    long_line_store(sr, ply, entry_move(sr, entry));
    if (deep(ply))
        return;
    /* The move, then the next ply's line (9 words on). */
    uint16_t *at = LINE(sr, ply);
    *at++ = entry_move(sr, entry);
    if ((uint8_t)ply == 0x10)
        return;
    uint16_t w;
    do {
        w = at[8];
        *at++ = w;
    } while (w != 0);
}

void store_move(struct psion_searcher *sr, uint16_t ply, uint16_t entry)
{
    killer(sr, ply, entry);
    LONG_LINE(sr, ply)[0] = entry_move(sr, entry);
    if (deep(ply))
        return;
    LINE(sr, ply)[0] = entry_move(sr, entry);
}
