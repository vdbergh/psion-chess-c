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
/* 30B4: the moves of the side to move but skip1 and skip2 into the ply's
 * list (7076/7078), Lang's SP at `stack` (a word below it is used);
 * returns the top of the list. */
uint16_t gen_moves_except(uint16_t skip1, uint16_t skip2, uint16_t stack);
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
/* 1C5C: make the move at `entry` in the move list (`move` its word):
 * 0 if illegal (taken back), 2, or FF02h/0002h for a move back (see
 * makemove.c); *bx what Lang's code leaves in BX. */
uint16_t make_move(uint16_t entry, uint16_t move, uint16_t *bx);
/* 1FB8: unmake the last move made; returns what Lang's code leaves in
 * BX. */
uint16_t unmake_move(void);
uint32_t psion_make(struct psion_regs *r);               /* 1C5C */
uint32_t psion_unmake(struct psion_regs *r);             /* 1FB8 */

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
    uint16_t bound_at;  /* BX: the ply's own bound is the word there */
};
enum ply_decision { PLY_DONE, PLY_DEEPER, PLY_CUTOFF, PLY_MATE_ROOT, PLY_MATE };
int ply_decide(uint16_t at, struct ply_eval *p, enum ply_decision *d);

/* engine/search.c: the search (not checked call by call; see
 * tests/handdiff.sh). */
uint32_t psion_subsearch(struct psion_regs *r);          /* 0D92 */
uint32_t psion_iteration_search(struct psion_regs *r);   /* 1267 */
uint32_t psion_search_driver(struct psion_regs *r);      /* 0FFD */

/* engine/board.c: the search board from the game's board (3407); a new
 * game's board, then the same (33D9). 0 if the position cannot be set up
 * (Lang's code goes to 26E0, ILLEGAL POSITION). */
int setup_board(void);
int new_board(void);

/* engine/book.c: the opening book (4249), for the list of legal moves
 * ending at list_end: its move put last in the list. Whether a book
 * move was chosen. */
int book_move(uint16_t list_end);

/* engine/display.c: what the engine shows (the drawing itself is gone),
 * by Lang's routines: */
void show_board(void);                  /* 0416 */
void show_line(uint16_t score);         /* 043E */
void show_search_line(void);            /* 0AEF */
void clear_line(void);                  /* 0494 */
void clear_text(void);                  /* 0499 */
void show_message(uint8_t m);           /* 04BA */
void show_status(void);                 /* 04CD */
void show_thinking(void);               /* 0974 */
void show_message_0C(void);             /* 0B01 */
void unselect(void);                    /* 0BC3 */
void move_typed(void);                  /* 0987 */
void record_move(uint16_t entry, uint16_t move);  /* 0C26 */

/* engine/views.c: whether the byte is in a typed view (the check of the
 * routines rewritten by hand compares its value, not its first access). */
int psion_viewed(uint16_t a);

/* engine/analysis.c: the writes the adapter's analysis follows (see
 * struct psion_analysis): each writes the variable and reports it. */
void set_iteration(uint8_t v);          /* 5A67 */
void set_window_low(uint16_t v);        /* 713A */
void set_window_high(uint16_t minus_beta);  /* 704C */
void set_ply(uint8_t ply2);             /* 7076 */
void set_ply_word(uint16_t ply2);       /* 7076, a word (the game loop) */
void set_time_normal(uint16_t v);       /* 5A78: the adapter may replace it */
void set_time_most(uint16_t v);         /* 5A7A: the same */
void set_search_time(uint16_t v);       /* 5A7C: the adapter may cap it */
void line_shown(void);                  /* after 7150..7161 are written */

/* engine/game.c: the keyboard poll of the search (0632): MOVE-NOW. r:
 * the search's registers, for the adapter's poll. */
void search_keyboard(struct psion_regs *r);

/* engine/setup.c: the set-up of the evaluation before a search. */
uint32_t psion_setup(struct psion_regs *r);              /* 3679 */

#endif
