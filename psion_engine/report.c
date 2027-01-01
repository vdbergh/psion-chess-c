/* What the search reports to the adapter (struct psion_reports in
 * psion_engine.h): an iteration or a root move begun, a new best line, a
 * fail low or high; the node count; and the host's calls (struct
 * psion_host).
 *
 * Written for this project; contains nothing from Psion Chess.
 */
#include "psion_engine.h"
#include "search.h"
#include "vars_engine.h"
#include "words.h"
#include <stddef.h>
#include <stdlib.h>

void engine_fault(struct psion_engine *eng, const char *what)
{
    const struct psion_host *host = eng->sr.host;
    if (host && host->fault)
        host->fault(eng->sr.host_ctx, what);
    abort();
}

/* Every searcher is an engine's, and every position a searcher's. */
void searcher_fault(struct psion_searcher *sr, const char *what)
{
    engine_fault((struct psion_engine *)((char *)sr - offsetof(struct psion_engine, sr)), what);
}

void position_fault(struct psion_position *pos, const char *what)
{
    searcher_fault((struct psion_searcher *)((char *)pos - offsetof(struct psion_searcher, pos)), what);
}

void plain_fault(const char *what)
{
    (void)what;
    abort();
}

void psion_set_reports(struct psion_engine *eng, const struct psion_reports *a, void *ctx)
{
    eng->sr.reports = a;
    eng->sr.reports_ctx = ctx;
}

/* Only in a search (the clock on): not for the game's moves, nor Psion's
 * scoring of the user's moves while it waits (strict). */
__attribute__((noinline)) void host_make(struct psion_searcher *sr, uint16_t move)
{
    if (sr->host && sr->host->make && VARS(sr)->clock_on)
        sr->host->make(sr->host_ctx, move);
}

void psion_set_host(struct psion_engine *eng, const struct psion_host *host, void *ctx)
{
    eng->sr.host = host;
    eng->sr.host_ctx = ctx;
    eng->clock_known = 0;               /* a new clock: its first reading */
    read_clock(eng);
}

unsigned long long psion_board_zero_writes(struct psion_engine *eng)
{
    return psion_board_zeros(eng);
}

/* An iteration begins, its step and window set. */
void iteration_begins(struct psion_searcher *sr)
{
    if (sr->reports && sr->reports->iteration)
        sr->reports->iteration(sr->reports_ctx, STATE(sr)->step, VARS(sr)->window_low, (uint16_t)-BOUND(sr, 2));
}

/* A root move, made last (its entry), is to be searched. */
void root_move_begins(struct psion_searcher *sr, uint16_t entry)
{
    if (sr->reports && sr->reports->root_move) {
        struct psion_move m;
        psion_word_move(sr->root, entry_move(sr, entry), &m);
        sr->reports->root_move(sr->reports_ctx, &m);
    }
}

/* No root move got above the window's lower end. */
void failed_low(struct psion_searcher *sr)
{
    if (sr->reports && sr->reports->fail_low)
        sr->reports->fail_low(sr->reports_ctx, VARS(sr)->window_low);
}

/* The root move at `entry` reached the window's upper end. */
void failed_high(struct psion_searcher *sr, uint16_t entry)
{
    if (sr->reports && sr->reports->fail_high) {
        struct psion_move m;
        psion_word_move(sr->root, entry_move(sr, entry), &m);
        sr->reports->fail_high(sr->reports_ctx, (uint16_t)-BOUND(sr, 2), &m);
    }
}

/* A line kept for psion_game_think()'s ponder move: per first move, the
 * second move of its last line that had one. */
static void result_line(struct psion_searcher *sr, const struct psion_move *moves, int n)
{
    int i = 0;
    while (i < sr->n_lines && !(sr->lines[i].first.from == moves[0].from &&
                                sr->lines[i].first.to == moves[0].to &&
                                sr->lines[i].first.promotion == moves[0].promotion))
        i++;
    if (i == sr->n_lines) {
        if (i == (int)(sizeof sr->lines / sizeof sr->lines[0]))
            return;
        sr->n_lines++;
        sr->lines[i].first = moves[0];
        sr->lines[i].second = PSION_MOVE_NONE;
    }
    if (n > 1)
        sr->lines[i].second = moves[1];
    sr->last_line = i;
    sr->last_has_second = n > 1;
}

/* A new best line at the root: the root's line and its score. */
void line_found(struct psion_searcher *sr)
{
    /* The line's words, ending in 0, followed from the root. */
    const uint16_t *words = sr->strict ? LINE(sr, 2) : LONG_LINE(sr, 2);
    struct psion_move moves[PSION_LINE_MAX];
    char board[64];
    int n = 0;
    for (int k = 0; k < 64; k++)
        board[k] = sr->root[k];
    while (n < PSION_LINE_MAX && words[n]) {
        psion_word_move(board, words[n], &moves[n]);
        psion_apply_move(board, &moves[n]);
        n++;
    }
    if (n > 0)
        result_line(sr, moves, n);
    if (sr->reports && sr->reports->line)
        sr->reports->line(sr->reports_ctx, SCORE(sr), moves, n);
}
