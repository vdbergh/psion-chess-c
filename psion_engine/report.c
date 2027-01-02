/* The host's callbacks (struct psion_callbacks in psion_engine.h): what
 * the search reports (an iteration or a root move begun, a new best line,
 * a fail low or high), and the engine's calls out; the node count.
 *
 * Written for this project; contains nothing from Psion Chess.
 */
#include "psion_engine.h"
#include "search.h"
#include "vars_engine.h"
#include "words.h"
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

void engine_fault(struct psion_engine *eng, const char *what)
{
    if (eng->sr.cb.fault)
        eng->sr.cb.fault(eng->sr.ctx, what);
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

struct psion_callbacks *psion_engine_callbacks(struct psion_engine *eng) { return &eng->sr.cb; }

void psion_engine_callbacks_reset(struct psion_engine *eng)
{
    memset(&eng->sr.cb, 0, sizeof eng->sr.cb);
}

/* Only in a search (the clock on): not for the game's moves, nor Psion's
 * scoring of the user's moves while it waits (strict). */
__attribute__((noinline)) void host_make(struct psion_searcher *sr, uint16_t move)
{
    if (sr->cb.make && VARS(sr)->clock_on)
        sr->cb.make(sr->ctx, move);
}


unsigned long long psion_board_zero_writes(struct psion_engine *eng)
{
    return psion_board_zeros(eng);
}

/* An iteration begins, its step and window set. */
void iteration_begins(struct psion_searcher *sr)
{
    if (sr->cb.iteration)
        sr->cb.iteration(sr->ctx, STATE(sr)->step, VARS(sr)->window_low, (uint16_t)-BOUND(sr, 2));
}

/* A root move, made last (its entry), is to be searched. */
void root_move_begins(struct psion_searcher *sr, uint16_t entry)
{
    if (sr->cb.root_move) {
        struct psion_move m;
        psion_word_move(sr->root, entry_move(sr, entry), &m);
        sr->cb.root_move(sr->ctx, &m);
    }
}

/* No root move got above the window's lower end. */
void failed_low(struct psion_searcher *sr)
{
    if (sr->cb.fail_low)
        sr->cb.fail_low(sr->ctx, VARS(sr)->window_low);
}

/* The root move at `entry` reached the window's upper end. */
void failed_high(struct psion_searcher *sr, uint16_t entry)
{
    if (sr->cb.fail_high) {
        struct psion_move m;
        psion_word_move(sr->root, entry_move(sr, entry), &m);
        sr->cb.fail_high(sr->ctx, (uint16_t)-BOUND(sr, 2), &m);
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
    if (sr->cb.line)
        sr->cb.line(sr->ctx, SCORE(sr), moves, n);
}
