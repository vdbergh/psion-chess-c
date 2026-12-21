/* What the search reports to the adapter (struct psion_reports in
 * psion_engine.h): an iteration or a root move begun, a new best line, a
 * fail low or high; and the node count.
 *
 * Written for this project; contains nothing from Psion Chess.
 */
#include <stdio.h>
#include <stdlib.h>
#include "psion_engine.h"
#include "search.h"
#include "vars_engine.h"

void psion_set_reports(struct psion_engine *eng, const struct psion_reports *a)
{
    eng->sr.reports = a;
}

unsigned long long psion_board_zero_writes(struct psion_engine *eng)
{
    return psion_board_zeros(eng);
}

/* An iteration begins, its step and window set. */
void iteration_begins(struct psion_searcher *sr)
{
    if (sr->reports && sr->reports->iteration)
        sr->reports->iteration(STATE(sr)->step, VARS(sr)->window_low, (uint16_t)-BOUND(sr, 2));
}

/* A root move, made last, is to be searched. */
void root_move_begins(struct psion_searcher *sr)
{
    if (sr->reports && sr->reports->root_move)
        sr->reports->root_move();
}

/* No root move got above the window's lower end. */
void failed_low(struct psion_searcher *sr)
{
    if (sr->reports && sr->reports->fail_low)
        sr->reports->fail_low(VARS(sr)->window_low);
}

/* The root move at `entry` reached the window's upper end. */
void failed_high(struct psion_searcher *sr, uint16_t entry)
{
    if (sr->reports && sr->reports->fail_high)
        sr->reports->fail_high((uint16_t)-BOUND(sr, 2), entry_move(sr, entry));
}

/* A new best line at the root: the root's line and its score. */
void line_found(struct psion_searcher *sr)
{
#ifdef PSION_CHECK_LINES
    /* The long line is Lang's, longer only where his ends at 8 moves. */
    for (int k = 0; k < 9; k++) {
        uint16_t lang = LINE(sr, 2)[k];
        if (LONG_LINE(sr, 2)[k] != lang && !(k == 8 && lang == 0)) {
            fprintf(stderr, "the long line differs at move %d\n", k);
            abort();
        }
        if (lang == 0)
            break;
    }
#endif
    if (sr->reports && sr->reports->line)
        sr->reports->line(SCORE(sr), sr->long_lines_on ? LONG_LINE(sr, 2) : LINE(sr, 2));
}
