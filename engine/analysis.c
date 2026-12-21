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

void set_iteration(struct psion_searcher *sr, uint8_t v)
{
    STATE(sr)->step = (uint8_t)(v);
    if (sr->an && sr->an->iteration)
        sr->an->iteration(v);
}

void set_window_low(struct psion_searcher *sr, uint16_t v)
{
    VARS(sr)->window_low = (uint16_t)(v);
    if (sr->an && sr->an->window_low)
        sr->an->window_low(v);
}

void set_window_high(struct psion_searcher *sr, uint16_t minus_beta)
{
    BOUND(sr, 2) = minus_beta;               /* 704C */
    if (sr->an && sr->an->window_high)
        sr->an->window_high(minus_beta);
}

void set_ply(struct psion_searcher *sr, uint8_t ply2)
{
    set_ply2(sr, ply2);
    if (sr->an && sr->an->ply)
        sr->an->ply(ply2, emove(&STATE(sr)->last));
}

void set_ply_word(struct psion_searcher *sr, uint16_t ply2)
{
    LIST_BASE(sr, 0) = ply2;            /* the counter, as a word */
    if (sr->an && sr->an->ply)
        sr->an->ply((uint8_t)ply2, emove(&STATE(sr)->last));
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

void line_shown(struct psion_searcher *sr)
{
    if (!sr->an || !sr->an->line)
        return;
    uint16_t moves[8];
    for (int k = 0; k < 8; k++)
        moves[k] = VARS(sr)->shown_line[k];
    sr->an->line(VARS(sr)->shown_score, moves);
}

/* 043E: the line found, for the analysis: the root's line (70A2..70B1)
 * and its score kept at 7150 (the analysis display, 0453, is not
 * supported); 0AEF: the same during Psion's search. */
static void show_line(struct psion_engine *eng, uint16_t score)
{
    if (!GAME(eng)->level)
        return;
    VARS(eng)->shown_score = (uint16_t)(score);
    for (unsigned k = 0; k < 8; k++)
        VARS(eng)->shown_line[k] = LINE(eng, 2)[k];  /* the root's line (70A2) */
    line_shown(PSION_SEARCH(eng));
    if (LOOPV(eng)->analysis && VARS(eng)->shown_score && VARS(eng)->shown_line[0])
        psion_fault(0x046C, "the analysis display is not supported");
}

void show_search_line(struct psion_engine *eng)
{
    if (STATE(eng)->own_search & 0x80)
        show_line(eng, SCORE(eng));
}
