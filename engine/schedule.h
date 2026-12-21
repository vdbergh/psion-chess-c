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

/* engine/schedule.c: the time per move and the iterations' steps,
 * called from the search's driver. */
void psion_time_for_move(struct psion_engine *eng, uint16_t first);
int psion_next_iteration(struct psion_engine *eng);
void psion_iteration_window(struct psion_engine *eng);
/* The time used, by the level's schedule. */
void time_used(struct psion_searcher *sr);

#endif
