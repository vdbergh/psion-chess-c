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

/* engine/sliders.c: the evaluation's handlers for the sliding pieces. */
uint32_t psion_scan_bishop_white(struct psion_regs *r);  /* 2E2E */
uint32_t psion_scan_queen_white(struct psion_regs *r);   /* 2E36 */
uint32_t psion_scan_rook_white(struct psion_regs *r);    /* 2E3B */
uint32_t psion_scan_bishop_black(struct psion_regs *r);  /* 2F6F */
uint32_t psion_scan_queen_black(struct psion_regs *r);   /* 2F77 */
uint32_t psion_scan_rook_black(struct psion_regs *r);    /* 2F7C */

/* engine/evalend.c: the end of the evaluation (the black king's
 * handler). */
uint32_t psion_eval_finish(struct psion_regs *r);        /* 2A3B */

/* engine/evaluate.c: the evaluation, its start and the loop over the
 * pieces' handlers. */
uint32_t psion_evaluate(struct psion_regs *r);           /* 2974 */

/* engine/attacks.c: the updates of the attack tables for a piece that
 * appears on or leaves a square. */
uint16_t psion_attacks_add(uint8_t square, uint8_t kind);    /* 1F16 */
uint16_t psion_attacks_remove(uint8_t square, uint8_t kind); /* 1F4A */

/* engine/attacked.c: whether a square is attacked. */
uint32_t psion_gives_check(struct psion_regs *r);        /* 1B1D */
uint32_t psion_attacked(struct psion_regs *r);           /* 1B46 */
uint32_t psion_attacked_side(struct psion_regs *r);      /* 1B4B */
uint32_t psion_attacked_list(struct psion_regs *r);      /* 1B69 */
uint32_t psion_attacked_more(struct psion_regs *r);      /* 1B6F */

/* engine/escape.c: whether a side in check has a reply. */
uint32_t psion_check_reply(struct psion_regs *r);        /* 206B */
uint32_t psion_king_escape(struct psion_regs *r);        /* 20B2 */
uint32_t psion_capture_checker(struct psion_regs *r);    /* 2117 */
uint32_t psion_pinned(struct psion_regs *r);             /* 2162 */
uint32_t psion_interpose(struct psion_regs *r);          /* 21BA */
uint32_t psion_en_passant_reply(struct psion_regs *r);   /* 2211 */
uint32_t psion_block(struct psion_regs *r);              /* 223D */

/* engine/rootlist.c: the root moves and their lines. */
uint32_t psion_keep_line(struct psion_regs *r);          /* 1166 */
uint32_t psion_copy_line(struct psion_regs *r);          /* 1192 */
uint32_t psion_best_first(struct psion_regs *r);         /* 11A6 */
uint32_t psion_keep_lines(struct psion_regs *r);         /* 1213 */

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
uint32_t psion_store_line(struct psion_regs *r);         /* 15CE */
uint32_t psion_store_move(struct psion_regs *r);         /* 15FF */
uint32_t psion_check_and_bound(struct psion_regs *r);    /* 163A */

/* engine/ply.c: per-ply helpers of the search. */
uint32_t psion_new_bound(struct psion_regs *r);          /* 17BC */
uint32_t psion_ply_schedule(struct psion_regs *r);       /* 195B */
uint32_t psion_move_possible(struct psion_regs *r);      /* 1A51 */

/* engine/tables.c: the set-up of the evaluation's tables. */
uint32_t psion_piece_values_plain(struct psion_regs *r); /* 361C */
uint32_t psion_piece_values(struct psion_regs *r);       /* 3621 */
uint32_t psion_value_rows(struct psion_regs *r);         /* 3648 */
uint32_t psion_opening_tables(struct psion_regs *r);     /* 377D */
uint32_t psion_bonus_at(struct psion_regs *r);           /* 384B */
uint32_t psion_malus_at(struct psion_regs *r);           /* 385A */
uint32_t psion_square_tables_a(struct psion_regs *r);    /* 3869 */
uint32_t psion_square_tables_b(struct psion_regs *r);    /* 386E */
uint32_t psion_square_table(struct psion_regs *r);       /* 3896 */
uint32_t psion_square_tables_c(struct psion_regs *r);    /* 38B7 */
uint32_t psion_square_tables_d(struct psion_regs *r);    /* 38BF */
uint32_t psion_rows_by_bits(struct psion_regs *r);       /* 38F1 */
uint32_t psion_piece_tables_a(struct psion_regs *r);     /* 390A */
uint32_t psion_piece_tables_b(struct psion_regs *r);     /* 3911 */
uint32_t psion_piece_table_castling(struct psion_regs *r);/* 3942 */
uint32_t psion_piece_table(struct psion_regs *r);        /* 3958 */

/* engine/kings.c: the tables around the castled kings. */
uint32_t psion_castled_white(struct psion_regs *r);      /* 3AC8 */
uint32_t psion_castled_black(struct psion_regs *r);      /* 3AF6 */
uint32_t psion_king_list_a(struct psion_regs *r);        /* 3B22 */
uint32_t psion_king_list_b(struct psion_regs *r);        /* 3B27 */
uint32_t psion_king_score_a(struct psion_regs *r);       /* 3B4B */
uint32_t psion_king_score_b(struct psion_regs *r);       /* 3B50 */
uint32_t psion_shelter_white_a(struct psion_regs *r);    /* 3B8B */
uint32_t psion_shelter_white_b(struct psion_regs *r);    /* 3B94 */
uint32_t psion_shelter_pawn_white(struct psion_regs *r); /* 3BA5 */
uint32_t psion_files_ahead_white(struct psion_regs *r);  /* 3BD5 */
uint32_t psion_shelter_black_a(struct psion_regs *r);    /* 3BF2 */
uint32_t psion_shelter_black_b(struct psion_regs *r);    /* 3BFB */
uint32_t psion_shelter_pawn_black(struct psion_regs *r); /* 3C0C */
uint32_t psion_files_ahead_black(struct psion_regs *r);  /* 3C3C */
uint32_t psion_king_table_a(struct psion_regs *r);       /* 3C5A */
uint32_t psion_king_table_b(struct psion_regs *r);       /* 3C62 */

/* engine/pawns.c: the tables for the pawns. */
uint32_t psion_pawn_pattern(struct psion_regs *r);       /* 3D55 */
uint32_t psion_pawn_pairs(struct psion_regs *r);         /* 3D74 */
uint32_t psion_pawn_neighbours(struct psion_regs *r);    /* 3DA7 */
uint32_t psion_passed_pawn(struct psion_regs *r);        /* 3E00 */
uint32_t psion_pawn_file(struct psion_regs *r);          /* 3F9D */
uint32_t psion_file_tables(struct psion_regs *r);        /* 40EA */
uint32_t psion_file_tables_411D(struct psion_regs *r);     /* 411D */
uint32_t psion_file_groups(struct psion_regs *r);        /* 4148 */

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
