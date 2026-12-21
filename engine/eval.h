/* The evaluation: its state and results, the sliders, the end of the
 * evaluation, and the set-up of its tables before a search (the pieces',
 * the squares', the kings' and the pawns'). The numbers are the
 * addresses of Lang's routines in Psion's code (segment 0259).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_EVAL_H
#define PSION_EVAL_H

#include "psion_engine.h"
struct psion_position; struct psion_searcher;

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

/* engine/evaluate.c: the evaluation of the position after the move at
 * `entry`. */
void evaluation(struct psion_searcher *sr, uint16_t entry, struct eval *e);

/* engine/sliders.c: the sliding pieces' handlers (2E2E.. white,
 * 2F6F.. black), for the piece in slot n of its side's list. */
enum slider { BISHOP, ROOK, QUEEN };
void scan_slider(struct psion_position *pos, struct eval *e, int n, int black, enum slider kind);

/* engine/evalend.c: the end of the evaluation (2A3B, the black king's
 * handler): the king's safety, the pins, the pawns, the exchanges. */
void eval_finish(struct psion_searcher *sr, struct eval *e);

/* engine/setup.c: the set-up of the evaluation before a search. */
void setup_evaluation(struct psion_searcher *sr);                             /* 3679 */

/* engine/helpers.c: the squares' tables (28FC). */
void square_tables(struct psion_position *pos);

/* engine/tables.c: the set-up of the evaluation's tables. */
void piece_values_plain(struct psion_searcher *sr);                           /* 361C */
void setup_piece_values(struct psion_searcher *sr);                           /* 3621 */
void setup_opening_tables(struct psion_searcher *sr);                         /* 377D */
void setup_square_tables(struct psion_position *pos, uint16_t rows);                 /* 3869, 386E */
void setup_square_tables_bits(struct psion_position *pos, uint16_t rows, uint8_t dl, uint8_t dh); /* 38B7, 38BF */
void setup_piece_tables(struct psion_searcher *sr, uint16_t rows, uint16_t ranks);  /* 390A, 3911 */
void setup_piece_table(struct psion_searcher *sr, uint16_t rows, uint16_t ranks, uint16_t table,
                       uint8_t base, uint8_t dh);        /* 3958 */

/* engine/kings.c: the tables around the kings. */
void setup_castled_white(struct psion_position *pos, int king);                 /* 3AC8 */
void setup_castled_black(struct psion_position *pos, int king, uint8_t side);   /* 3AF6 */
void setup_king_list_a(struct psion_position *pos, uint8_t side);                    /* 3B22 */
void setup_king_list_b(struct psion_position *pos, uint8_t side);                    /* 3B27 */
uint8_t setup_king_score_a(struct psion_position *pos, uint8_t side);                /* 3B4B */
uint8_t setup_king_score_b(struct psion_position *pos, uint8_t side);                /* 3B50 */
void setup_king_table_a(struct psion_searcher *sr);                           /* 3C5A */
void setup_king_table_b(struct psion_searcher *sr);                           /* 3C62 */

/* engine/pawns.c: the tables for the pawns. */
uint16_t setup_pawn_pattern(struct psion_position *pos, uint16_t list, uint16_t table, uint16_t sq, int black); /* 3D55 */
void setup_pawn_pairs(struct psion_position *pos, uint16_t list, uint8_t king);      /* 3D74 */
void setup_pawn_neighbours(struct psion_position *pos, int sq, int black);      /* 3DA7 */
void setup_passed_pawn(struct psion_searcher *sr, int sq, int black);          /* 3E00 */
void setup_pawn_file(struct psion_position *pos, int sq, uint16_t table, uint8_t v); /* 3F9D */
void setup_file_tables(struct psion_position *pos);                            /* 40EA */
void setup_file_tables_at(struct psion_position *pos, uint8_t first, uint16_t white, uint16_t black,
                          uint16_t gaps);                /* 411D */

#endif
