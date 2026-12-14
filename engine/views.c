/* The ranges of the data segment the engine reads and writes through
 * typed views (engine/psion_vars.h, docs/data.md). Written for this
 * project's check of the routines rewritten by hand (tools/lift.py): a
 * view's accesses bypass the access hook, so for these bytes the check
 * compares the values left, not how each byte was first accessed.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#include "psion_engine.h"
#include "handwritten.h"

static const struct { uint16_t lo, hi; } views[] = {
    { 0x7256, 0x7269 },     /* struct game_vars */
    { 0x5A62, 0x5A85 },     /* struct state */
    { 0x5A92, 0x5AB9 },     /* PLY_ROUTINE */
    { 0x6FFE, 0x7027 },     /* KILLER */
    { 0x704A, 0x7075 },     /* BOUND */
    { 0x7076, 0x708F },     /* PLY2, LIST_BASE */
    { 0x7090, 0x7123 },     /* LINE */
    { 0x7136, 0x7161 },     /* struct vars7136 */
    { 0x6100, 0x66FF },     /* the evaluation's tables (eval8() ...) */
    { 0x6800, 0x6DFF },
    { 0x7272, 0x7AFF },     /* the history (hist16() ...) */
    { 0x7B00, 0x7C37 },     /* the move lists (ENTRY) */
    { 0x7C78, 0x7E77 },
    { 0x8878, 0x9077 },
    { 0x5A42, 0x5A61 },     /* the position: its variables (POSV) */
    { 0x5ABA, 0x60FF },     /* the board (CELL), the attack tables
                               (ATTACKS, RAYS) and what is between */
    { 0x6700, 0x67FF },     /* the piece lists (PIECES) */
};

int psion_viewed(uint16_t a)
{
    for (unsigned k = 0; k < sizeof views / sizeof views[0]; k++)
        if (a >= views[k].lo && a <= views[k].hi)
            return 1;
    return 0;
}
