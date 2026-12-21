/* The search: its driver, the per-ply routines and their helpers, the root
 * moves and their lines, the killers, and the writes the analysis follows.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_SEARCH_H
#define PSION_SEARCH_H

#include "psion_engine.h"
struct psion_searcher;

/* engine/search.c: the search. */
int root_scores(struct psion_searcher *sr, uint16_t list, uint16_t *best);
int search_driver(struct psion_engine *eng, uint16_t *entry);

/* engine/helpers.c: the start of a search. */
void search_start(struct psion_engine *eng);

/* engine/game.c: the keyboard poll of the search: MOVE-NOW. */
void search_keyboard(void);

/* engine/plies.c: the per-ply routines (PLY_ROUTINE()). What they read: the
 * move's entry and the evaluation's results, the ply's bound (the one below)
 * and where its own is kept. Their decision: the move is done, to be searched
 * deeper, or a cutoff; or (engine/search.c) a mate: at the root, or below. */
struct ply_eval {
    uint16_t entry;     /* the move's entry in its list */
    uint16_t score;     /* the evaluation, for the side that moved */
    uint16_t before;    /* the score before the threats */
    uint16_t threats;   /* the score with the threats */
    uint16_t bound;     /* the bound below the ply */
    uint16_t bound_p2;  /* the ply's own bound: BOUND(bound_p2) */
};
enum ply_decision { PLY_DONE, PLY_DEEPER, PLY_CUTOFF, PLY_MATE_ROOT, PLY_MATE };
int ply_decide(struct psion_searcher *sr, uint16_t at, struct ply_eval *p, enum ply_decision *d);

/* engine/ply.c: per-ply helpers of the search. */
uint16_t new_bound(struct psion_searcher *sr, uint16_t score, uint16_t bound_p2, uint16_t entry);
void ply_schedule(struct psion_searcher *sr);
int move_possible(struct psion_searcher *sr, uint16_t move);

/* engine/rootlist.c: the root moves and their lines. */
void keep_line(struct psion_searcher *sr, uint16_t entry);
int best_first(struct psion_searcher *sr, uint16_t entry);
void keep_lines(struct psion_searcher *sr, uint16_t entry);

/* engine/lines.c: the killer moves and the lines of the search. */
void store_line(struct psion_searcher *sr, uint16_t ply, uint16_t entry);
void store_move(struct psion_searcher *sr, uint16_t ply, uint16_t entry);

/* engine/analysis.c: the writes the adapter's analysis follows (see
 * struct psion_analysis): each writes the variable and reports it. */
void set_iteration(struct psion_searcher *sr, uint8_t v);
void set_window_low(struct psion_searcher *sr, uint16_t v);
void set_window_high(struct psion_searcher *sr, uint16_t minus_beta);
void set_ply(struct psion_searcher *sr, uint8_t ply2);
void set_ply_word(struct psion_searcher *sr, uint16_t ply2);       /* the counter as a word (a
                                                                      new game) */
void set_time_normal(struct psion_searcher *sr, uint16_t v);       /* the adapter may replace it */
void set_time_most(struct psion_searcher *sr, uint16_t v);         /* the same */
void set_search_time(struct psion_searcher *sr, uint16_t v);       /* the adapter may cap it */
void line_shown(struct psion_searcher *sr);                  /* after the line shown is
                                                                written */
void show_search_line(struct psion_engine *eng);            /* the line found */

#endif
