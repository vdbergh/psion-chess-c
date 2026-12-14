/* Routines of Lang's engine rewritten by hand (phase 6b, see
 * docs/plan.md). Each replaces the lifted routine at the same address:
 * it takes the registers in *r as the lifted routine would, leaves them
 * and memory as it would, and returns the address its ret pops.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_HANDWRITTEN_H
#define PSION_HANDWRITTEN_H

#include "psion_engine.h"

/* What a hand-written handler (one that ends with an indirect jump, see
 * tools/lift.py) returns: HAND_JUMP | the address it jumps to. */
#define HAND_JUMP 0x20000u

/* A routine rewritten by hand returns HAND_RET where Lang's code returns
 * (ret): its return address is not on the machine stack (the wrapper
 * f_xxxx takes it off before the call, when the caller is lifted code,
 * and gives it back after; a hand-written caller calls the function
 * directly). */
#define HAND_RET 0x40000u
/* The cont with which the check calls a handler's lifted version, so that
 * it returns at its indirect jumps too (no code is at address 1). */
#define HAND_STOP 0x0001u

/* For hand-written code: call the routine at entry, as a near call
 * returning to ret would: a routine rewritten by hand directly, without a
 * return address on the machine stack (with its hook, and in the check
 * build its check); a lifted one with ret pushed. Returns HAND_RET, or
 * HAND_JUMP | target, or where a lifted routine returned instead of ret.
 * (engine/lifted.c) */
uint32_t psion_call(uint16_t entry, uint16_t ret, struct psion_regs *r);

/* The same, checking that it returns. */
void psion_lifted_call(uint16_t entry, uint16_t ret, struct psion_regs *r);

/* The same, returning where the routine went: ret, or the address of a
 * return elsewhere (a non-local exit, after which the lifted code has
 * gone on), which the caller passes up as the lifted code would. */
uint32_t psion_lifted_call_res(uint16_t entry, uint16_t ret, struct psion_regs *r);

/* engine/movegen.c */
uint32_t psion_gen_moves(struct psion_regs *r);          /* 30B0 */
uint32_t psion_gen_moves_except(struct psion_regs *r);   /* 30B4 */

/* The evaluation (engine/evaluate.c, sliders.c, evalend.c): its state
 * and its results, Lang's registers at the return of 2974. */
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
    uint16_t bound_at;          /* BX: 704C + the ply */
    uint16_t bound;             /* DX: the bound below the ply */
};

/* engine/sliders.c: the sliding pieces' handlers (2E2E.. white,
 * 2F6F.. black), `after` just past the piece's slot in its list. */
enum slider { BISHOP, ROOK, QUEEN };
void scan_slider(struct eval *e, uint16_t after, int black, enum slider kind);

/* engine/evalend.c: the end of the evaluation (2A3B, the black king's
 * handler): the king's safety, the pins, the pawns, the exchanges. */
void eval_finish(struct eval *e);

/* engine/evaluate.c: the evaluation of the position after the move at
 * `entry`. */
void evaluation(uint16_t entry, struct eval *e);
uint32_t psion_evaluate(struct psion_regs *r);           /* 2974 */

/* engine/attacks.c: the updates of the attack tables for a piece that
 * appears on or leaves a square. */
uint16_t psion_attacks_add(uint8_t square, uint8_t kind);    /* 1F16 */
uint16_t psion_attacks_remove(uint8_t square, uint8_t kind); /* 1F4A */

/* engine/attacked.c: the walk of the test whether a square is attacked:
 * whether a piece attacks (found), its square's low byte (slot, when
 * has_slot), where the walk stopped (next: AX for 1B6F), and what Lang's
 * code leaves in CX, DI and the flags. cx and di are also inputs (CL to
 * 1B4B and 1B6F; DI's old value goes into AX at each step). */
struct walk {
    int found, has_slot;
    uint8_t slot;
    uint16_t next, ax, cx, di;
    uint8_t cf, zf, sf, pf;
};
int attacked_by_list(uint16_t head, uint16_t target, struct walk *w); /* 1B69 */
int attacked_more(uint16_t target, struct walk *w);                   /* 1B6F */
int attacked_by_side(uint16_t target, int white, struct walk *w);     /* 1B4B */
int attacked_square(uint16_t sq, struct walk *w);                     /* 1B46 */

/* engine/attacked.c: whether a square is attacked. */
uint32_t psion_gives_check(struct psion_regs *r);        /* 1B1D */
uint32_t psion_attacked(struct psion_regs *r);           /* 1B46 */
uint32_t psion_attacked_side(struct psion_regs *r);      /* 1B4B */
uint32_t psion_attacked_list(struct psion_regs *r);      /* 1B69 */
uint32_t psion_attacked_more(struct psion_regs *r);      /* 1B6F */

/* engine/escape.c: whether a side in check has a reply. */
uint16_t check_reply(uint16_t entry);                     /* 206B */
uint32_t psion_check_reply(struct psion_regs *r);        /* 206B */

/* engine/rootlist.c: the root moves and their lines. */
void keep_line(uint16_t entry);                          /* 1166 */
int best_first(uint16_t entry);                          /* 11A6 */
void keep_lines(uint16_t entry);                         /* 1213 */

/* engine/helpers.c: small helpers of the search. */
uint32_t psion_square_64(struct psion_regs *r);          /* 0D80 */
uint32_t psion_square_board(struct psion_regs *r);       /* 0D74 */
uint32_t psion_clear_copy_square(struct psion_regs *r);  /* 0D49 */
uint32_t psion_next_ply(struct psion_regs *r);           /* 28D2 */
uint32_t psion_square_tables(struct psion_regs *r);      /* 28FC */
uint32_t psion_copy_board(struct psion_regs *r);         /* 2956 */
uint32_t psion_copy_board_5A00(struct psion_regs *r);    /* 2953 */
uint32_t psion_search_start(struct psion_regs *r);       /* 2937 */

/* engine/schedule.c: the time per move and the iterations' steps. */
uint32_t psion_time_used(struct psion_regs *r);          /* 0E84 */
/* Readable C, called from the hand-written driver only: */
void psion_time_for_move(uint16_t first);                /* 0EB1 */
int psion_next_iteration(void);                          /* 0F46 */
void psion_iteration_window(void);                       /* 0FD8 */

/* engine/lines.c: the killer moves and the lines of the search. */
void store_line(uint16_t ply, uint16_t entry);           /* 15CE */
void store_move(uint16_t ply, uint16_t entry);           /* 15FF */
uint32_t psion_check_and_bound(struct psion_regs *r);    /* 163A */

/* engine/ply.c: per-ply helpers of the search. */
uint16_t new_bound(uint16_t score, uint16_t bound_at, uint16_t entry); /* 17BC */
void ply_schedule(void);                                 /* 195B */
int move_possible(uint16_t move);                         /* 1A51 */
uint32_t psion_move_possible(struct psion_regs *r);      /* 1A51 */

/* engine/tables.c: the set-up of the evaluation's tables. */
uint32_t psion_piece_values_plain(struct psion_regs *r); /* 361C */
void setup_piece_values(void);                           /* 3621 */
void setup_opening_tables(void);                         /* 377D */
void setup_square_tables(uint16_t rows);                 /* 3869, 386E */
void setup_square_tables_bits(uint16_t rows, uint8_t dl, uint8_t dh); /* 38B7, 38BF */
void setup_piece_tables(uint16_t rows, uint16_t ranks);  /* 390A, 3911 */
void setup_piece_table(uint16_t rows, uint16_t ranks, uint16_t table,
                       uint8_t base, uint8_t dh);        /* 3958 */

/* engine/kings.c: the tables around the kings. */
void setup_castled_white(uint16_t king);                 /* 3AC8 */
void setup_castled_black(uint16_t king, uint8_t side);   /* 3AF6 */
void setup_king_list_a(uint8_t side);                    /* 3B22 */
void setup_king_list_b(uint8_t side);                    /* 3B27 */
uint8_t setup_king_score_a(uint8_t side);                /* 3B4B */
uint8_t setup_king_score_b(uint8_t side);                /* 3B50 */
void setup_king_table_a(void);                           /* 3C5A */
void setup_king_table_b(void);                           /* 3C62 */

/* engine/pawns.c: the tables for the pawns. */
uint16_t setup_pawn_pattern(uint16_t list, uint16_t table, uint16_t sq, int black); /* 3D55 */
void setup_pawn_pairs(uint16_t list, uint8_t king);      /* 3D74 */
void setup_pawn_neighbours(uint16_t sq, int black);      /* 3DA7 */
void setup_passed_pawn(uint16_t sq, int black);          /* 3E00 */
void setup_pawn_file(uint16_t sq, uint16_t table, uint8_t v); /* 3F9D */
void setup_file_tables(void);                            /* 40EA */
void setup_file_tables_at(uint8_t first, uint16_t white, uint16_t black,
                          uint16_t gaps);                /* 411D */

/* engine/repeat.c: random numbers, repetitions, a piece's origin. */
uint32_t psion_random(struct psion_regs *r);             /* 4186 */
uint32_t psion_repetition_twice(struct psion_regs *r);   /* 41A1 */
int psion_repeats(void);                                 /* 41B5, readable */
void psion_random_next(void);                            /* 4186, readable */
uint32_t psion_repetition(struct psion_regs *r);         /* 41BC */
uint32_t psion_origin_square(struct psion_regs *r);      /* 4373 */

/* Called by the lifted code where it sets SP (the game loop starting
 * again with an empty stack: 2420, 26EB, 2818): the stacks that the
 * hand-written engine keeps in C are emptied as well (engine/makemove.c). */
void psion_stack_reset(void);

/* engine/search.c: the search's frames emptied (by psion_stack_reset). */
void psion_search_reset(void);

/* engine/makemove.c: make and unmake. */
uint32_t psion_make(struct psion_regs *r);               /* 1C5C */
uint32_t psion_unmake(struct psion_regs *r);             /* 1FB8 */

/* engine/plies.c: the per-ply routines that return normally. */
uint32_t psion_ply_evaluate(struct psion_regs *r);       /* 1633 */
uint32_t psion_ply_quiescence(struct psion_regs *r);     /* 1821 */
uint32_t psion_ply_quiescence_checks(struct psion_regs *r);/* 186D */
uint32_t psion_ply_margin_5(struct psion_regs *r);       /* 1895 */
uint32_t psion_ply_margin_8(struct psion_regs *r);       /* 18DA */
uint32_t psion_ply_margin_23(struct psion_regs *r);      /* 18FC */
uint32_t psion_ply_margin_44(struct psion_regs *r);      /* 1919 */
uint32_t psion_ply_margin_96(struct psion_regs *r);      /* 1934 */
/* The routines above at their entry + 3 (the evaluation done): the
 * function for the address, or 0. */
uint32_t (*psion_ply_after_evaluation(uint16_t at))(struct psion_regs *);

/* engine/search.c: the search (not checked call by call; see
 * tests/handdiff.sh). */
uint32_t psion_subsearch(struct psion_regs *r);          /* 0D92 */
uint32_t psion_iteration_search(struct psion_regs *r);   /* 1267 */
uint32_t psion_search_driver(struct psion_regs *r);      /* 0FFD */
uint32_t psion_ply_budget_4(struct psion_regs *r);       /* 175A */
uint32_t psion_ply_budget(struct psion_regs *r);         /* 1778 */
uint32_t psion_ply_mate(struct psion_regs *r);           /* 1796 */

/* engine/setup.c: the set-up of the evaluation before a search. */
uint32_t psion_setup(struct psion_regs *r);              /* 3679 */

#endif
