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
};

int psion_viewed(uint16_t a)
{
    for (unsigned k = 0; k < sizeof views / sizeof views[0]; k++)
        if (a >= views[k].lo && a <= views[k].hi)
            return 1;
    return 0;
}
