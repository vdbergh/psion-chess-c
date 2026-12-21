/* The search: its driver, the per-ply routines and their helpers, the
 * root moves and their lines, the killers, and the writes the
 * analysis follows. The numbers are the addresses of Lang's routines in
 * Psion's code (segment 0259).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_SEARCH_H
#define PSION_SEARCH_H

#include "psion_engine.h"
struct psion_searcher;

/* engine/search.c: the search. */
int root_scores(struct psion_searcher *sr, uint16_t list, uint16_t *best); /* 0D8C, 0D92 */
int search_driver(struct psion_engine *eng, uint16_t *entry);      /* 0FFD */
/* The search's frames emptied (by psion_stack_reset). */
void psion_search_reset(struct psion_engine *eng);

/* engine/helpers.c: the start of a search (2937). */
void search_start(struct psion_engine *eng);

/* engine/game.c: the keyboard poll of the search (0632): MOVE-NOW. */
void search_keyboard(void);

/* engine/plies.c: the per-ply routines (the table at 5A92+ply). What
 * they read: the move's entry and the evaluation's results as 2974
 * leaves them, the ply's bound (the one below) and where its own is
 * kept. Their decision: the move is done, to be searched deeper, or a
 * cutoff; or (1799, engine/search.c) a mate: at the root, or below. */
struct ply_eval {
    uint16_t entry;     /* SI: the move's entry in its list */
    uint16_t score;     /* BP: the evaluation, for the side that moved */
    uint16_t before;    /* CX: the score before the threats */
    uint16_t threats;   /* DI: the score with the threats */
    uint16_t bound;     /* DX: the bound below the ply */
    uint16_t bound_p2;  /* the ply's own bound: BOUND(bound_p2) (Lang's BX:
                           its address) */
};
enum ply_decision { PLY_DONE, PLY_DEEPER, PLY_CUTOFF, PLY_MATE_ROOT, PLY_MATE };
int ply_decide(struct psion_searcher *sr, uint16_t at, struct ply_eval *p, enum ply_decision *d);

/* engine/ply.c: per-ply helpers of the search. */
uint16_t new_bound(struct psion_searcher *sr, uint16_t score, uint16_t bound_p2, uint16_t entry); /* 17BC */
void ply_schedule(struct psion_searcher *sr);                                 /* 195B */
int move_possible(struct psion_searcher *sr, uint16_t move);                         /* 1A51 */

/* engine/rootlist.c: the root moves and their lines. */
void keep_line(struct psion_searcher *sr, uint16_t entry);                          /* 1166 */
int best_first(struct psion_searcher *sr, uint16_t entry);                          /* 11A6 */
void keep_lines(struct psion_searcher *sr, uint16_t entry);                         /* 1213 */

/* engine/lines.c: the killer moves and the lines of the search. */
void store_line(struct psion_searcher *sr, uint16_t ply, uint16_t entry);           /* 15CE */
void store_move(struct psion_searcher *sr, uint16_t ply, uint16_t entry);           /* 15FF */

/* engine/analysis.c: the writes the adapter's analysis follows (see
 * struct psion_analysis): each writes the variable and reports it. */
void set_iteration(struct psion_searcher *sr, uint8_t v);          /* 5A67 */
void set_window_low(struct psion_searcher *sr, uint16_t v);        /* 713A */
void set_window_high(struct psion_searcher *sr, uint16_t minus_beta);  /* 704C */
void set_ply(struct psion_searcher *sr, uint8_t ply2);             /* 7076 */
void set_ply_word(struct psion_searcher *sr, uint16_t ply2);       /* 7076, a word (the game loop) */
void set_time_normal(struct psion_searcher *sr, uint16_t v);       /* 5A78: the adapter may replace it */
void set_time_most(struct psion_searcher *sr, uint16_t v);         /* 5A7A: the same */
void set_search_time(struct psion_searcher *sr, uint16_t v);       /* 5A7C: the adapter may cap it */
void line_shown(struct psion_searcher *sr);                  /* after 7150..7161 are written */
void show_search_line(struct psion_engine *eng);            /* 0AEF: the line found */

#endif
