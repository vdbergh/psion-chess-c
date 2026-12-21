/* What the engine tells the adapter's analysis (struct psion_analysis in
 * psion_engine.h), at the places where Lang's code writes the variables the
 * analysis follows. The engine reports them with their values, so that the
 * adapter does not depend on where they are kept.
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#include "psion_engine.h"
#include "search.h"
#include "vars_engine.h"

void psion_set_analysis(struct psion_engine *eng, const struct psion_analysis *a)
{
    eng->sr.an = a;
}

unsigned long long psion_board_zero_writes(struct psion_engine *eng)
{
    return psion_board_zeros(eng);
}

/* An iteration begins, its step and window set. */
void iteration_begins(struct psion_searcher *sr)
{
    if (sr->an && sr->an->iteration)
        sr->an->iteration(STATE(sr)->step, VARS(sr)->window_low, (uint16_t)-BOUND(sr, 2));
}

/* A root move, made last, is to be searched. */
void root_move_begins(struct psion_searcher *sr)
{
    if (sr->an && sr->an->root_move)
        sr->an->root_move();
}

/* No root move got above the window's lower end. */
void failed_low(struct psion_searcher *sr)
{
    if (sr->an && sr->an->fail_low)
        sr->an->fail_low(VARS(sr)->window_low);
}

/* The root move at `entry` reached the window's upper end. */
void failed_high(struct psion_searcher *sr, uint16_t entry)
{
    if (sr->an && sr->an->fail_high)
        sr->an->fail_high((uint16_t)-BOUND(sr, 2), entry_move(sr, entry));
}

void set_time_normal(struct psion_searcher *sr, uint16_t v)
{
    STATE(sr)->time_normal = (uint16_t)(sr->an && sr->an->time_target ? sr->an->time_target(v) : v);
}

void set_time_most(struct psion_searcher *sr, uint16_t v)
{
    STATE(sr)->time_most = (uint16_t)(sr->an && sr->an->time_limit ? sr->an->time_limit(v) : v);
}

void set_search_time(struct psion_searcher *sr, uint16_t v)
{
    STATE(sr)->search_time = (uint16_t)(sr->an && sr->an->search_time ? sr->an->search_time(v) : v);
}

/* A new best line at the root: the root's line and its score. */
void line_found(struct psion_searcher *sr)
{
    if (sr->an && sr->an->line)
        sr->an->line(SCORE(sr), LINE(sr, 2));
}
