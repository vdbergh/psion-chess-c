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

void store_line(struct psion_searcher *sr, uint16_t ply, uint16_t entry)
{
    killer(sr, ply, entry);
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
    if (deep(ply))
        return;
    LINE(sr, ply)[0] = entry_move(sr, entry);
}
