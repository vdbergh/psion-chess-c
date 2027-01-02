/* The engine's memory: made, with what it holds at the start
 * (psion_engine/vars_*.h; docs/porting/data.md).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#include "psion_engine.h"
#include "vars_engine.h"
#include <string.h>
#include <stdlib.h>

/* All 0, as Psion's start-up leaves the engine's memory, but for these
 * (words of FFFFh, or bytes). */
struct psion_engine *psion_engine_new(void *ctx)
{
    struct psion_engine *eng = calloc(1, sizeof(struct psion_engine));
    if (!eng)
        return NULL;
    eng->sr.ctx = ctx;                  /* for every callback; none set yet */
    psion_sorted(eng)[0] = 0xFFFF;      /* stops the sub-search's sort */
    eng->sr.time_cap = PSION_NO_CAP;
    eng->sr.mode_level = 0x0D;          /* infinite (psion_game_time_infinite()) */
    /* The default mode (the fixes): strict is asked for. */
    GAME_BOARD(eng, 0x40) = GAME_BOARD(eng, 0x41) = 0xFF;       /* its end mark */
    game_start(eng);
    return eng;
}

void psion_engine_free(struct psion_engine *eng)
{
    free(eng);
}
