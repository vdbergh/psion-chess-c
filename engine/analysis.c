/* What the engine tells the adapter's analysis (struct psion_analysis in
 * psion_engine.h), at the places where Lang's code writes the variables
 * the analysis follows. Until 2026-12-14 the adapter watched these
 * writes itself (the machine model's write watch over 5A67..7161); now
 * the engine reports them, with the values, so that the adapter does not
 * depend on where they are kept.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

static const struct psion_analysis *an;

void psion_set_analysis(const struct psion_analysis *a)
{
    an = a;
}

unsigned long long psion_board_zero_writes(void)
{
    return psion_board_zeros;
}

void set_iteration(uint8_t v)
{
    STATE->step = (uint8_t)(v);
    if (an && an->iteration)
        an->iteration(v);
}

void set_window_low(uint16_t v)
{
    VARS->window_low = (uint16_t)(v);
    if (an && an->window_low)
        an->window_low(v);
}

void set_window_high(uint16_t minus_beta)
{
    BOUND(2) = minus_beta;               /* 704C */
    if (an && an->window_high)
        an->window_high(minus_beta);
}

void set_ply(uint8_t ply2)
{
    set_ply2(ply2);
    if (an && an->ply)
        an->ply(ply2, emove(&STATE->last));
}

void set_ply_word(uint16_t ply2)
{
    LIST_BASE(0) = ply2;            /* the counter, as a word */
    if (an && an->ply)
        an->ply((uint8_t)ply2, emove(&STATE->last));
}

void set_time_normal(uint16_t v)
{
    STATE->time_normal = (uint16_t)(an && an->time_target ? an->time_target(v) : v);
}

void set_time_most(uint16_t v)
{
    STATE->time_most = (uint16_t)(an && an->time_limit ? an->time_limit(v) : v);
}

void set_search_time(uint16_t v)
{
    STATE->search_time = (uint16_t)(an && an->search_time ? an->search_time(v) : v);
}

void line_shown(void)
{
    if (!an || !an->line)
        return;
    uint16_t moves[8];
    for (int k = 0; k < 8; k++)
        moves[k] = VARS->shown_line[k];
    an->line(VARS->shown_score, moves);
}
