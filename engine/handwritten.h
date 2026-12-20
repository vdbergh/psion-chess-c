/* Routines of Lang's engine rewritten by hand (phases 6 to 8, see
 * docs/porting/plan.md), called across the engine's files. The numbers are the
 * addresses of Lang's routines in Psion's code (segment 0259).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_HANDWRITTEN_H
#define PSION_HANDWRITTEN_H

#include "psion_engine.h"
struct psion_position;   /* the position's part of the engine (psion_vars.h) */
struct psion_searcher;   /* the search's part, with the position (psion_vars.h) */

/* engine/movegen.c */
/* 30B4: the moves of the side to move but skip1 and skip2 into the ply's
 * list (from LIST_BASE(PLY2)); returns the top of the list. */
uint16_t gen_moves_except(struct psion_searcher *eng, uint16_t skip1, uint16_t skip2);

/* The evaluation (engine/evaluate.c, sliders.c, evalend.c): its state
 * and its results (named after the registers Lang's code left them in
 * at the return of 2974). */
#define EVAL_ITEMS 128
struct eval {
    uint16_t entry;             /* SI: the move's entry in the move list */
    uint16_t score;             /* BP: the score so far; at the end the
                                   score for the side that moved */
    uint16_t items[EVAL_ITEMS]; /* the pins the sliders found (the first
                                   piece's square, high byte, and the
                                   step): Lang's stack, above a 0 */
    int nitems;
    uint16_t threats;           /* DI: the score with the threats */
    uint16_t before;            /* CX: the score before the threats */
    uint16_t bound_p2;          /* the ply's own bound: BOUND(bound_p2),
                                   the ply counter + 2 (Lang's BX: its
                                   address, 704C + the ply) */
    uint16_t bound;             /* DX: the bound below the ply */
};

/* engine/sliders.c: the sliding pieces' handlers (2E2E.. white,
 * 2F6F.. black), for the piece in slot n of its side's list. */
enum slider { BISHOP, ROOK, QUEEN };
void scan_slider(struct psion_position *eng, struct eval *e, int n, int black, enum slider kind);

/* engine/evalend.c: the end of the evaluation (2A3B, the black king's
 * handler): the king's safety, the pins, the pawns, the exchanges. */
void eval_finish(struct psion_searcher *eng, struct eval *e);

/* engine/evaluate.c: the evaluation of the position after the move at
 * `entry`. */
void evaluation(struct psion_searcher *eng, uint16_t entry, struct eval *e);

/* engine/attacks.c: the updates of the attack tables for a piece that
 * appears on or leaves a square. */
uint16_t psion_attacks_add(struct psion_position *eng, uint8_t square, uint8_t kind);    /* 1F16 */
uint16_t psion_attacks_remove(struct psion_position *eng, uint8_t square, uint8_t kind); /* 1F4A */

/* engine/attacked.c: the walk of the test whether a square is attacked:
 * whether a piece attacks, its slot, and where the walk stopped, so that
 * it can go on (1B6F). */
struct walk {
    int found;          /* a piece attacks the square */
    uint8_t slot;       /* its slot's byte (Lang's DL) */
    uint16_t next;      /* where the walk stopped (AX, for 1B6F) */
    uint16_t cx;        /* CL the piece's code (also an input: 1B4B ors
                           the attack count into it), CH */
};
int attacked_by_list(struct psion_position *eng, int black, int n, uint16_t target, struct walk *w); /* 1B69 */
int attacked_more(struct psion_position *eng, uint16_t target, struct walk *w);                   /* 1B6F */
int attacked_by_side(struct psion_position *eng, uint16_t target, int white, struct walk *w);     /* 1B4B */
int attacked_square(struct psion_position *eng, uint16_t sq, struct walk *w);                     /* 1B46 */

/* engine/attacked.c: whether a square is attacked. */

/* engine/escape.c: whether a side in check has a reply. */
uint16_t check_reply(struct psion_searcher *eng, uint16_t entry);                     /* 206B */

/* engine/rootlist.c: the root moves and their lines. */
void keep_line(struct psion_searcher *eng, uint16_t entry);                          /* 1166 */
int best_first(struct psion_searcher *eng, uint16_t entry);                          /* 11A6 */
void keep_lines(struct psion_searcher *eng, uint16_t entry);                         /* 1213 */

/* engine/helpers.c: small helpers of the search. */

/* engine/schedule.c: the time per move and the iterations' steps. */
/* Readable C, called from the hand-written driver only: */
void psion_time_for_move(struct psion_engine *eng, uint16_t first);                /* 0EB1 */
int psion_next_iteration(struct psion_engine *eng);                          /* 0F46 */
void psion_iteration_window(struct psion_engine *eng);                       /* 0FD8 */

/* engine/lines.c: the killer moves and the lines of the search. */
void store_line(struct psion_searcher *eng, uint16_t ply, uint16_t entry);           /* 15CE */
void store_move(struct psion_searcher *eng, uint16_t ply, uint16_t entry);           /* 15FF */

/* engine/ply.c: per-ply helpers of the search. */
uint16_t new_bound(struct psion_searcher *eng, uint16_t score, uint16_t bound_p2, uint16_t entry); /* 17BC */
void ply_schedule(struct psion_searcher *eng);                                 /* 195B */
int move_possible(struct psion_searcher *eng, uint16_t move);                         /* 1A51 */

/* engine/tables.c: the set-up of the evaluation's tables. */
void setup_piece_values(struct psion_searcher *eng);                           /* 3621 */
void setup_opening_tables(struct psion_searcher *eng);                         /* 377D */
void setup_square_tables(struct psion_position *eng, uint16_t rows);                 /* 3869, 386E */
void setup_square_tables_bits(struct psion_position *eng, uint16_t rows, uint8_t dl, uint8_t dh); /* 38B7, 38BF */
void setup_piece_tables(struct psion_searcher *eng, uint16_t rows, uint16_t ranks);  /* 390A, 3911 */
void setup_piece_table(struct psion_searcher *eng, uint16_t rows, uint16_t ranks, uint16_t table,
                       uint8_t base, uint8_t dh);        /* 3958 */

/* engine/kings.c: the tables around the kings. */
void setup_castled_white(struct psion_position *eng, int king);                 /* 3AC8 */
void setup_castled_black(struct psion_position *eng, int king, uint8_t side);   /* 3AF6 */
void setup_king_list_a(struct psion_position *eng, uint8_t side);                    /* 3B22 */
void setup_king_list_b(struct psion_position *eng, uint8_t side);                    /* 3B27 */
uint8_t setup_king_score_a(struct psion_position *eng, uint8_t side);                /* 3B4B */
uint8_t setup_king_score_b(struct psion_position *eng, uint8_t side);                /* 3B50 */
void setup_king_table_a(struct psion_searcher *eng);                           /* 3C5A */
void setup_king_table_b(struct psion_searcher *eng);                           /* 3C62 */

/* engine/pawns.c: the tables for the pawns. */
uint16_t setup_pawn_pattern(struct psion_position *eng, uint16_t list, uint16_t table, uint16_t sq, int black); /* 3D55 */
void setup_pawn_pairs(struct psion_position *eng, uint16_t list, uint8_t king);      /* 3D74 */
void setup_pawn_neighbours(struct psion_position *eng, int sq, int black);      /* 3DA7 */
void setup_passed_pawn(struct psion_searcher *eng, int sq, int black);          /* 3E00 */
void setup_pawn_file(struct psion_position *eng, int sq, uint16_t table, uint8_t v); /* 3F9D */
void setup_file_tables(struct psion_position *eng);                            /* 40EA */
void setup_file_tables_at(struct psion_position *eng, uint8_t first, uint16_t white, uint16_t black,
                          uint16_t gaps);                /* 411D */

/* engine/repeat.c: random numbers, repetitions, a piece's origin. */
int psion_repeats(struct psion_engine *eng);                                 /* 41B5, readable */
void psion_random_next(struct psion_engine *eng);                            /* 4186, readable */

/* Called by the game loop where it sets SP (the game loop starting
 * again with an empty stack: 2420, 26EB, 2818): the stacks that the
 * hand-written engine keeps in C are emptied as well (engine/makemove.c). */
void psion_stack_reset(struct psion_engine *eng);

/* engine/search.c: the search's frames emptied (by psion_stack_reset). */
void psion_search_reset(struct psion_engine *eng);

/* engine/makemove.c: make and unmake. */
/* 1C5C: make the move at `entry` in the move list (`move` its word):
 * 0 if illegal (taken back), 2, or FF02h/0002h for a move back (see
 * makemove.c); *bx what Lang's code leaves in BX. */
uint16_t make_move(struct psion_searcher *eng, uint16_t entry, uint16_t move, uint16_t *bx);
/* 1FB8: unmake the last move made; returns what Lang's code leaves in
 * BX. */
uint16_t unmake_move(struct psion_searcher *eng);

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
int ply_decide(struct psion_searcher *eng, uint16_t at, struct ply_eval *p, enum ply_decision *d);

/* The game loop's calls (engine/helpers.c, attacked.c, repeat.c,
 * schedule.c, tables.c): readable C, with the effects on memory of the
 * register routines at the same addresses. */
int square_index(uint8_t sq);                            /* 0D80 */
uint8_t index_square(uint8_t i);                         /* 0D74 */
void game_board_clear(struct psion_engine *eng, uint8_t sq);                       /* 0D49 */
uint16_t next_ply(struct psion_searcher *eng, uint16_t entry);                       /* 28D2 */
void square_tables(struct psion_position *eng);                                /* 28FC */
void copy_board(struct psion_position *eng, uint8_t *dst);                           /* 2956 */
void search_start(struct psion_engine *eng);                                 /* 2937 */
void gives_check(struct psion_searcher *eng, uint16_t entry);                        /* 1B1D */
int repeated_twice(struct psion_searcher *eng);                                /* 41A1 */
void time_used(struct psion_searcher *eng);                                    /* 0E84 */
void piece_values_plain(struct psion_searcher *eng);                           /* 361C */

/* engine/search.c: the search. */
int root_scores(struct psion_searcher *eng, uint16_t list, uint16_t *best); /* 0D8C, 0D92 */
int search_driver(struct psion_engine *eng, uint16_t *entry);      /* 0FFD */

/* engine/board.c: the search board from the game's board (3407); a new
 * game's board, then the same (33D9). 0 if the position cannot be set up
 * (Lang's code goes to 26E0, ILLEGAL POSITION). */
int setup_board(struct psion_engine *eng);
int new_board(struct psion_engine *eng);

/* engine/book.c: the opening book (4249), for the list of legal moves
 * ending at list_end: its move put last in the list. Whether a book
 * move was chosen. */
int book_move(struct psion_engine *eng, uint16_t list_end);

/* engine/display.c: what the engine shows (the drawing itself is gone),
 * by Lang's routines: */
void show_board(struct psion_engine *eng);                  /* 0416 */
void show_line(struct psion_searcher *eng, uint16_t score);         /* 043E */
void show_search_line(struct psion_searcher *eng);            /* 0AEF */
void clear_line(struct psion_engine *eng);                  /* 0494 */
void clear_text(struct psion_engine *eng);                  /* 0499 */
void show_message(struct psion_engine *eng, uint8_t m);           /* 04BA */
void show_status(struct psion_engine *eng);                 /* 04CD */
void show_thinking(struct psion_engine *eng);               /* 0974 */
void show_message_0C(void);             /* 0B01 */
void unselect(struct psion_searcher *eng);                    /* 0BC3 */
void move_typed(struct psion_searcher *eng);                  /* 0987 */
void record_move(struct psion_engine *eng, uint16_t entry, uint16_t move);  /* 0C26 */

/* engine/analysis.c: the writes the adapter's analysis follows (see
 * struct psion_analysis): each writes the variable and reports it. */
void set_iteration(struct psion_searcher *eng, uint8_t v);          /* 5A67 */
void set_window_low(struct psion_searcher *eng, uint16_t v);        /* 713A */
void set_window_high(struct psion_searcher *eng, uint16_t minus_beta);  /* 704C */
void set_ply(struct psion_searcher *eng, uint8_t ply2);             /* 7076 */
void set_ply_word(struct psion_searcher *eng, uint16_t ply2);       /* 7076, a word (the game loop) */
void set_time_normal(struct psion_searcher *eng, uint16_t v);       /* 5A78: the adapter may replace it */
void set_time_most(struct psion_searcher *eng, uint16_t v);         /* 5A7A: the same */
void set_search_time(struct psion_searcher *eng, uint16_t v);       /* 5A7C: the adapter may cap it */
void line_shown(struct psion_searcher *eng);                  /* after 7150..7161 are written */

/* engine/game.c: the keyboard poll of the search (0632): MOVE-NOW. */
void search_keyboard(void);

/* engine/setup.c: the set-up of the evaluation before a search. */
void setup_evaluation(struct psion_searcher *eng);                             /* 3679 */

#endif
