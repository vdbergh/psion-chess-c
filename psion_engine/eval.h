/* The evaluation: its state and results, the sliders, the end of the
 * evaluation, and the set-up of its tables before a search (the pieces',
 * the kings' and the pawns').
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_EVAL_H
#define PSION_EVAL_H

#include "psion_engine.h"
struct psion_position; struct psion_searcher;

/* The evaluation (psion_engine/evaluate.c, sliders.c, evalend.c): its state and its
 * results. */
#define EVAL_ITEMS 128
struct eval {
    uint16_t entry;             /* the move's entry in the move list */
    uint16_t score;             /* the score so far; at the end the score for
                                   the side that moved */
    uint16_t items[EVAL_ITEMS]; /* the pins the sliders found: the first
                                   piece's square (high byte) and the step */
    int nitems;
    uint16_t threats;           /* the score with the threats */
    uint16_t before;            /* the score before the threats */
    uint16_t bound_p2;          /* the ply's own bound: BOUND(bound_p2) */
    uint16_t bound;             /* the bound below the ply */
};

/* psion_engine/evaluate.c: the evaluation of the position after the move at
 * `entry`. */
void evaluation(struct psion_searcher *sr, uint16_t entry, struct eval *e);

/* psion_engine/sliders.c: the sliding pieces, for the piece in slot n of its side's
 * list. */
enum slider { BISHOP, ROOK, QUEEN };
void scan_slider(struct psion_position *pos, struct eval *e, int n, int black, enum slider kind);

/* psion_engine/evalend.c: the end of the evaluation: the king's safety, the pins,
 * the pawns, the exchanges. */
void eval_finish(struct psion_searcher *sr, struct eval *e);

/* psion_engine/setup.c: the set-up of the evaluation before a search. */
void setup_evaluation(struct psion_searcher *sr);

/* psion_engine/helpers.c: the squares' tables. */
void square_tables(struct psion_position *pos);

/* psion_engine/tables.c: the set-up of the evaluation's tables. */
void piece_values_plain(struct psion_searcher *sr);
void setup_piece_values(struct psion_searcher *sr);
void setup_opening_tables(struct psion_searcher *sr);
void setup_square_tables(struct psion_position *pos, uint16_t rows);
void setup_square_tables_bits(struct psion_position *pos, uint16_t rows, uint8_t sixth, uint8_t fifth);
void setup_piece_tables(struct psion_searcher *sr, uint16_t rows, uint16_t ranks);
void setup_piece_table(struct psion_searcher *sr, uint16_t rows, uint16_t ranks, uint16_t table,
                       uint8_t base, uint8_t mirrored);

/* psion_engine/kings.c: the tables around the kings. */
void setup_castled_white(struct psion_position *pos, int king);
void setup_castled_black(struct psion_position *pos, int king, uint8_t side);
void setup_king_list_a(struct psion_position *pos, uint8_t side);
void setup_king_list_b(struct psion_position *pos, uint8_t side);
uint8_t setup_king_score_a(struct psion_position *pos, uint8_t side);
uint8_t setup_king_score_b(struct psion_position *pos, uint8_t side);
void setup_king_table_a(struct psion_searcher *sr);
void setup_king_table_b(struct psion_searcher *sr);

/* psion_engine/pawns.c: the tables for the pawns. */
uint16_t setup_pawn_pattern(struct psion_position *pos, uint16_t list, uint16_t table, uint16_t sq, int black);
void setup_pawn_pairs(struct psion_position *pos, uint16_t list, uint8_t king);
void setup_pawn_neighbours(struct psion_position *pos, int sq, int black);
void setup_passed_pawn(struct psion_searcher *sr, int sq, int black);
void setup_pawn_file(struct psion_position *pos, int sq, uint16_t table, uint8_t v);
void setup_file_tables(struct psion_position *pos);
void setup_file_tables_at(struct psion_position *pos, uint8_t first, uint16_t white, uint16_t black,
                          uint16_t gaps);

#endif
