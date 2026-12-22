/* The time: the time per move, the iterations' steps and window, the time
 * used.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_SCHEDULE_H
#define PSION_SCHEDULE_H

#include "psion_engine.h"
struct psion_searcher;

/* psion_engine/schedule.c: the time per move and the iterations' steps,
 * called from the search's driver. */
void psion_time_for_move(struct psion_engine *eng, uint16_t first);
int psion_next_iteration(struct psion_engine *eng);
void psion_iteration_window(struct psion_engine *eng);
/* The time used, by the level's schedule. */
void time_used(struct psion_searcher *sr);

/* The levels' times are Psion's seconds (1.044 s), here 300 times as fast,
 * as the UCI program played them (about 3.48 ms each); the search's time is
 * in ms. */
#define LEVEL_SECOND_US 3479u
static inline uint32_t level_ms(uint32_t seconds) { return seconds * LEVEL_SECOND_US / 1000u; }
static inline uint16_t level_seconds(uint32_t ms)
{
    uint32_t s = (uint32_t)((uint64_t)ms * 1000u / LEVEL_SECOND_US);
    return (uint16_t)(s > 0xFFFF ? 0xFFFF : s);
}

#endif
