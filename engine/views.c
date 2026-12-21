/* The engine's memory: made, with what Lang's data gives it at the start
 * (engine/vars_*.h; docs/porting/data.md).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#include "psion_engine.h"
#include "vars_engine.h"
#include <string.h>
#include <stdlib.h>

/* The bytes of Lang's data (engine/data.c) at his address `a`. */
static void load(void *to, uint16_t a, size_t n)
{
    memcpy(to, psion_engine_data + (a - psion_engine_data_offset), n);
}

/* All 0, as Psion's start-up leaves the engine's memory, but for these
 * (bytes, or words of FFFFh, so that the byte order does not matter). */
struct psion_engine *psion_engine_new(void)
{
    struct psion_engine *eng = calloc(1, sizeof(struct psion_engine));
    if (!eng)
        return 0;
    load(psion_sorted(eng), 0x03DC, sizeof eng->sr.sorted);     /* the sub-search's
                                       sorted list, with its stop word */
    load(&psion_scratch(eng), 0x06FC, sizeof psion_scratch(eng));
    GAME_BOARD(eng, 0x40) = GAME_BOARD(eng, 0x41) = 0xFF;       /* its end mark */
    return eng;
}

void psion_engine_free(struct psion_engine *eng)
{
    free(eng);
}

void psion_place_fault(uint16_t a)
{
    psion_fault(a, "not an address of the engine's structures");
}

