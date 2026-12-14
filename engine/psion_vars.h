/* Psion's variables in its data segment, by name, for the engine code
 * written as readable C. The engine still keeps its state in the 64 KB
 * data segment (psion_mem): these give its addresses names and the
 * accesses a type. The names grow as the code is made readable.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_VARS_H
#define PSION_VARS_H

#include "psion_engine.h"

/* The game */
#define V_GAME_PLY        0x7260  /* word: plies played in the game */
#define V_SIDE            0x5A72  /* byte: bit 7 the side to move (black) and
                                     the game's phase in the low bits */
#define V_LEVEL           0x725A  /* byte: Psion's level (0..0Dh; negative:
                                     levels of their own, no time management) */
#define V_MODE            0x5A6B  /* byte: bit 7 the adapter's search */

/* The time (in Psion's seconds) */
#define V_LEVEL_TIMES     0x0417  /* bytes: each level's time per move */
#define V_LEVEL_TIME_DEF  0x7266  /* word: the time per move when the level's
                                     is 0 */
#define V_TIME_USED       0x7268  /* word: the time the level's schedule says
                                     has been used */
#define V_TIME_NORMAL     0x5A78  /* word: the normal time for this move */
#define V_TIME_MOST       0x5A7A  /* word: the most time for this move */
#define V_SEARCH_TIME     0x5A7C  /* word: the time of the search so far
                                     (counted up by the clock) */
#define V_SEARCH_TIME2    0x713C  /* word: more of it */

/* The iterations */
#define V_STEP            0x5A67  /* byte: the iteration's step */
#define V_STEP_GO_ON      0x5A6C  /* byte: set when the step was chosen to go
                                     on past half the time */
#define V_STEP_DEPTH      0x0408  /* bytes: the depth budget for each step */
#define V_BUDGET          0x714C  /* byte: the depth budget (the root's) */
#define V_SCORE           0x704E  /* word: the root's score (biased by
                                     8000h) */
#define V_ALPHA_NEG       0x704C  /* word: minus the root window's upper bound */
#define V_WINDOW_LOW      0x713A  /* word: the root window's lower bound */
#define V_LAST_SCORE      0x5A76  /* word: the score the iteration starts
                                     from */
#define V_LAST_MOVE       0x5A6E  /* word: the move made last */
#define V_PLY             0x7076  /* byte (a word for the game loop): the
                                     ply times 2 */

/* Typed views of the data (docs/data.md, "Order of work"): a structure
 * still kept at its place in the data segment, read and written through a
 * typed pointer. The engine's code uses the names; moving the structure
 * out of the segment later changes only where the pointer points.
 *
 * A view's accesses do not go through the accessors (psion_rb() and the
 * like), so the hooks do not see them: the check of the routines
 * rewritten by hand compares a viewed byte's value but not how it was
 * first accessed (psion_viewed(), engine/views.c), the harness does not
 * compare it as an input of the search, and the map's tracer does not
 * see it. The views need a little-endian host, and may_alias types (the
 * segment is a byte array). */
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "the typed views of the engine's data need a little-endian host"
#endif
/* Where Lang's address `a` of a structure lives: in the segment for the
 * builds compared with his code (PSION_ACCESS), in the structures' own
 * objects for the UCI program (engine/views.c: one byte array per region,
 * laid out as Lang's). Anything else is a fault. With a constant address
 * the choice is made by the compiler. */
#ifdef PSION_ACCESS
#define PLACE(obj, base, a) (psion_mem + (uint16_t)(a))
#else
#define PLACE(obj, base, a) ((obj) + (uint16_t)((uint16_t)(a) - (base)))
#endif
extern uint8_t psion_o_posv[], psion_o_state[], psion_o_routines[],
    psion_o_board[], psion_o_tables[], psion_o_pieces[], psion_o_search[],
    psion_o_game[], psion_o_history[], psion_o_lists[], psion_o_book_path[],
    psion_o_bounds[], psion_o_display[], psion_o_text[], psion_o_sorted[],
    psion_o_scratch[], psion_o_book_choice[], psion_o_game_board[],
    psion_o_roots[], psion_o_line_in_use[], psion_o_start_position[];
#define IN(a, lo, hi) ((uint16_t)((uint16_t)(a) - (lo)) <= (hi) - (lo))
#define BOARD_PLACE(a) PLACE(psion_o_board, 0x5ABA, a)   /* 5ABA..60FF */
#define LISTS_PLACE(a) PLACE(psion_o_lists, 0x7B00, a)   /* 7B00..9077 */
/* The regions of psion_place(), in its order (the first that holds an
 * address wins): the object, its base address, the region's range. */
#define PSION_REGIONS(X) \
    X(lists, 0x7B00, 0x7B00, 0x9077) \
    X(board, 0x5ABA, 0x5ABA, 0x60FF) \
    X(pieces, 0x6700, 0x6700, 0x67FF) \
    X(tables, 0x6100, 0x6100, 0x6DFF) \
    X(search, 0x6FFE, 0x6FFE, 0x7161) \
    X(state, 0x5A62, 0x5A62, 0x5A85) \
    X(routines, 0x5A92, 0x5A92, 0x5AB9) \
    X(posv, 0x5A42, 0x5A42, 0x5A61) \
    X(game, 0x7256, 0x7256, 0x7269) \
    X(history, 0x7272, 0x7272, 0x7AFF) \
    X(scratch, 0x06FC, 0x06FC, 0x0709) \
    X(sorted, 0x03DC, 0x03DC, 0x0407) \
    X(game_board, 0x5A00, 0x5A00, 0x5A41) \
    X(roots, 0x6E00, 0x6E00, 0x6FFB) \
    X(start_position, 0x7216, 0x7216, 0x7255) \
    X(book_choice, 0x2640, 0x2640, 0x2643) \
    X(display, 0x0352, 0x0352, 0x0357) \
    X(text, 0x039B, 0x039B, 0x03DA) \
    X(line_in_use, 0x71A3, 0x71A3, 0x71A3)

/* For an address not known when compiling: its region's number (1 on, in
 * the order above; 0 for none) and each region's object minus its base,
 * set up by psion_views_load() (engine/views.c). */
extern uint8_t psion_region_of[65536];
extern intptr_t psion_region_delta[];
void psion_place_fault(uint16_t a);

static inline __attribute__((always_inline)) uint8_t *psion_place(uint16_t a)
{
#ifdef PSION_ACCESS
    return psion_mem + a;
#else
    if (__builtin_constant_p(a)) {
#define X(name, base, lo, hi) \
        if (IN(a, lo, hi)) return PLACE(psion_o_##name, base, a);
        PSION_REGIONS(X)
#undef X
        psion_place_fault(a);
        return psion_mem + a;
    }
    uint8_t k = psion_region_of[a];
    if (__builtin_expect(k == 0, 0))
        psion_place_fault(a);
    return (uint8_t *)(psion_region_delta[k] + a);
#endif
}
#define VIEW(type, at) ((type *)(void *)psion_place((uint16_t)(at)))
#define VIEW_CHECK(type, field, at, base) \
    _Static_assert(__builtin_offsetof(type, field) == (at) - (base), \
                   #type "." #field " at " #at)

/* The game (DS:7256..7269). */
struct __attribute__((may_alias)) game_vars {
    uint16_t start_ply;     /* 7256: the ply the search's history starts at
                               (2937: the game's ply at the start of the
                               search); 0 for a game from the start */
    uint8_t start_side;     /* 7258: the side to move then (5A72) */
    uint8_t analysis;       /* 7259: the analysis display on (A key) */
    uint8_t level;          /* 725A: 0..0Dh (0Bh level 11, 0Dh Infinite);
                               80h and up: levels of their own */
    uint8_t user;           /* 725B: the user's side (xor 5A72: whose turn) */
    uint8_t shown;          /* 725C: what the status line shows */
    uint8_t unused_725d;    /* 725D: the R key's flag (not used here) */
    uint8_t easy;           /* 725E: easy mode (no pondering) */
    uint8_t unused_725f;
    uint16_t ply;           /* 7260: plies played (from 14h or 15h after a
                               set-up) */
    uint8_t two_player;     /* 7262: 80h two-player mode; 0 Psion plays */
    uint8_t level_time;     /* 7263: the level's time per move */
    uint16_t history_end;   /* 7264: the end of the history (7276..): the
                               address of the next move's word */
    uint16_t time_default;  /* 7266: the time per move when the level's
                               is 0 */
    uint16_t time_used;     /* 7268: the time the level's schedule says has
                               been used */
};
VIEW_CHECK(struct game_vars, start_ply, 0x7256, 0x7256);
VIEW_CHECK(struct game_vars, start_side, 0x7258, 0x7256);
VIEW_CHECK(struct game_vars, level, 0x725A, 0x7256);
VIEW_CHECK(struct game_vars, easy, 0x725E, 0x7256);
VIEW_CHECK(struct game_vars, ply, 0x7260, 0x7256);
VIEW_CHECK(struct game_vars, two_player, 0x7262, 0x7256);
VIEW_CHECK(struct game_vars, history_end, 0x7264, 0x7256);
VIEW_CHECK(struct game_vars, time_used, 0x7268, 0x7256);
#define GAME VIEW(struct game_vars, 0x7256)

/* The state of the search and the game loop (DS:5A62..5A85). */
struct __attribute__((may_alias)) state {
    uint16_t king_white;    /* 5A62: the value of the white king's move
                               (castling or not), by the set-up */
    uint16_t king_black;    /* 5A64: the same for black (negated) */
    uint8_t sorted_plies;   /* 5A66: the plies of the step that the
                               sub-search sorts (195B) */
    uint8_t step;           /* 5A67: the iteration's step (the analysis
                               follows it: set_iteration()) */
    uint8_t move_back;      /* 5A68: 2 when make finds a move back
                               (1DF2), 0 from the search */
    uint8_t unused_5a69;
    uint8_t mode;           /* 5A6A: the game loop's mode: 0 playing, 1
                               and 3 set-up, 80h.. the game over */
    uint8_t own_search;     /* 5A6B: bit 7 Psion's search, 1 pondering */
    uint8_t step_go_on;     /* 5A6C: the step chosen to go on past half
                               the time */
    uint8_t time_up;        /* 5A6D: time up, or MOVE-NOW */
    uint16_t last_move;     /* 5A6E: the move made last (its entry: the
                               move, then the two bytes below) */
    uint8_t last_checker;   /* 5A70: the checking piece's square (bit 0: a
                               double check) */
    uint8_t last_flags;     /* 5A71: the check and the threats (bit 7 in
                               check, bit 6 a double check, ...) */
    uint8_t side;           /* 5A72: bit 7 the side to move (black), the
                               game's phase in the low bits */
    uint8_t reversible;     /* 5A73: the plies since the last
                               irreversible move */
    uint16_t takeback_end;  /* 5A74: where a takeback stops (history) */
    uint16_t last_score;    /* 5A76: the score the iteration starts from */
    uint16_t time_normal;   /* 5A78: the normal time for this move */
    uint16_t time_most;     /* 5A7A: the most time for this move */
    uint16_t search_time;   /* 5A7C: the time of the search so far */
    uint8_t unused_5a7e;    /* 5A7E: 46h before Psion's search */
    uint8_t unused_5a7f;
    uint16_t entry_move;    /* 5A80: a move entry for the game loop (the
                               takeback's moves; set-up's square) */
    uint16_t entry_info;    /* 5A82 */
    uint16_t typed;         /* 5A84: a move typed while Psion ponders */
};
VIEW_CHECK(struct state, step, 0x5A67, 0x5A62);
VIEW_CHECK(struct state, mode, 0x5A6A, 0x5A62);
VIEW_CHECK(struct state, last_move, 0x5A6E, 0x5A62);
VIEW_CHECK(struct state, side, 0x5A72, 0x5A62);
VIEW_CHECK(struct state, search_time, 0x5A7C, 0x5A62);
VIEW_CHECK(struct state, typed, 0x5A84, 0x5A62);
#define STATE VIEW(struct state, 0x5A62)

/* The variables at DS:7136..7161: the root window's lower end, the
 * clock, the phase, the depth budget, the random number, and the line
 * shown for the analysis display. */
struct __attribute__((may_alias)) vars7136 {
    uint16_t unused_7136;   /* 7136, 7138: cleared when Psion thinks */
    uint16_t unused_7138;
    uint16_t window_low;    /* 713A: the root window's lower end, 0 after a
                               fail low (set_window_low()) */
    uint16_t pondered;      /* 713C: the time of the search before a
                               ponderhit */
    uint8_t unused_713e;
    uint8_t clock_on;       /* 713F: the clock counts (0B7B) */
    uint8_t unused_7140[4];
    uint8_t chosen;         /* 7144: the from-square chosen with Enter, + 1 */
    uint8_t unused_7145;
    uint8_t replay;         /* 7146: bit 7 replaying the game (R) */
    uint8_t unused_7147[3];
    uint16_t phase;         /* 714A: the game's phase, 0..4 (3679) */
    uint8_t budget;         /* 714C: the depth budget (the root's) */
    uint8_t unused_714d;
    uint16_t random;        /* 714E: the random number (4186; counted up
                               while Psion waits for a key) */
    uint16_t shown_score;   /* 7150: the line shown: its score */
    uint16_t shown_line[8]; /* 7152: its moves, ending in 0 */
};
VIEW_CHECK(struct vars7136, window_low, 0x713A, 0x7136);
VIEW_CHECK(struct vars7136, clock_on, 0x713F, 0x7136);
VIEW_CHECK(struct vars7136, chosen, 0x7144, 0x7136);
VIEW_CHECK(struct vars7136, phase, 0x714A, 0x7136);
VIEW_CHECK(struct vars7136, random, 0x714E, 0x7136);
VIEW_CHECK(struct vars7136, shown_line, 0x7152, 0x7136);
#define VARS VIEW(struct vars7136, 0x7136)

/* The set-up's counts before a search (3679, DS:7050..7059), and set-up
 * mode's colour (7054, 7055) between searches. During a search the same
 * bytes hold the bounds of the plies 3 and on (BOUND): Lang's code uses
 * them for both, at different times (docs/data.md, "Shared memory"). */
struct __attribute__((may_alias)) counts {
    uint16_t minors;        /* 7050: the minor pieces of each side, from -1
                               (white's in the low byte) */
    uint8_t balance;        /* 7052: the material balance */
    uint8_t unused_7053;
    uint8_t style;          /* 7054: who is ahead: 0, 1 white, FFh black;
                               in set-up mode the colour set up (bit 7) */
    uint8_t changed;        /* 7055: set-up mode: the board was changed */
    uint16_t last_minor;    /* 7056: where the last minor piece was */
    uint8_t pawns;          /* 7058: the pawns */
    uint8_t kinds;          /* 7059: 20h pawns, 40h pieces, 80h a queen */
};
VIEW_CHECK(struct counts, style, 0x7054, 0x7050);
VIEW_CHECK(struct counts, kinds, 0x7059, 0x7050);
#define COUNTS VIEW(struct counts, 0x7050)

/* The evaluation's tables (DS:6100..6DFF): built before each search, or
 * at the start of a game. 6100..66FF are 0x88 tables of words (a row of
 * 20h bytes a rank: the pieces' at 6100, 6300, 6400, 6500, the squares'
 * at 6200, the kings' at 6600); 6800..6DFF bytes by rank and file
 * (6800, 6900), by a byte of eight files' bits (6A00..6CFF) and whether
 * a byte is a square (6D00). The engine addresses them as Lang does, by
 * his addresses (a table's base and a square's offset); these are their
 * accesses, through a byte view, so that the tables can leave the
 * segment by changing EVAL_TABLES alone. (6700..67FF, the piece lists,
 * are the position's.) */
#define EVAL_TABLES VIEW(uint8_t, 0x6100)
static inline uint8_t *eval_at(uint16_t a)
{
    return EVAL_TABLES + (uint16_t)(a - 0x6100);
}
static inline uint8_t eval8(uint16_t a) { return *eval_at(a); }
static inline uint16_t eval16(uint16_t a)
{
    return (uint16_t)(eval8(a) | eval8((uint16_t)(a + 1)) << 8);
}
static inline void set_eval8(uint16_t a, uint8_t v) { *eval_at(a) = v; }
static inline void set_eval16(uint16_t a, uint16_t v)
{
    set_eval8(a, (uint8_t)v);
    set_eval8((uint16_t)(a + 1), (uint8_t)(v >> 8));
}

/* The history (DS:7272..7AFF): the moves of the game and then of the
 * search, a word a ply from 7276 (7274: FFFFh, the start mark;
 * GAME->history_end the next ply's address). The book compares it with
 * its path, 1604h above (book.c). Addressed by Lang's addresses, through
 * a byte view, as the evaluation's tables. */
#define HISTORY VIEW(uint8_t, 0x7272)
static inline uint8_t *hist_at(uint16_t a)
{
    return HISTORY + (uint16_t)(a - 0x7272);
}
static inline uint8_t hist8(uint16_t a) { return *hist_at(a); }
static inline uint16_t hist16(uint16_t a)
{
    return (uint16_t)(hist8(a) | hist8((uint16_t)(a + 1)) << 8);
}
static inline void set_hist8(uint16_t a, uint8_t v) { *hist_at(a) = v; }
static inline void set_hist16(uint16_t a, uint16_t v)
{
    set_hist8(a, (uint8_t)v);
    set_hist8((uint16_t)(a + 1), (uint8_t)(v >> 8));
}

/* A move's entry (4 bytes), in a move list (the user's from 7C32 down,
 * the search's from 9074 down, the list kept at 7C78) or elsewhere (the
 * move made last at 5A6E, the game loop's at 5A80): the engine passes
 * entries by their address, and reads them through this view. */
struct __attribute__((may_alias)) entry {
    union {
        uint16_t move;      /* to-square low, from-square high (the low
                               bytes of their board addresses, with the
                               bits 11h of the special moves) */
        struct { uint8_t to, from; };
    };
    union {
        uint16_t info;      /* what was on the to-square (the generator);
                               then the evaluation's results */
        struct {
            uint8_t target; /* its low byte: the piece taken */
            uint8_t flags;  /* bit 7 check, 6 double check, 5 a move
                               back, 2 searched deeper, 1..0 not quiet ... */
        };
    };
};
#define ENTRY(a) VIEW(struct entry, a)

/* A word in a view (the segment is a byte array). */
typedef uint16_t __attribute__((may_alias)) view_word;

/* The position (docs/data.md, "The position"). A square is Lang's byte:
 * row × 20h + file × 2 (a8 = 00, h1 = EEh). The code computes with a
 * square as an int offset from a8 (the guards are at -46h..-1 and
 * 100h..145h), and these say where its data is. Still at Lang's places
 * in the segment, so the views can be checked against his code. */

/* The search board (5ABA..5C45): a word per square, the piece's code and
 * its slot's byte (the low byte of the slot's address: 00..1E white,
 * 80..9E black); FFFF off the board. Its writes of 0 are the node count
 * (machine.h, PSION_ZERO). */
struct __attribute__((may_alias)) cell {
    union {
        uint16_t word;
        struct { uint8_t piece, slot; };
    };
};
#define BOARD_AT 0x5B00
#define CELL(s) (*(struct cell *)(void *)BOARD_PLACE(BOARD_AT + (s)))
static inline void set_cell(int s, uint16_t v)
{
    PSION_ZERO((uint16_t)(BOARD_AT + s), v);
    CELL(s).word = v;
}
static inline void set_piece(int s, uint8_t v)
{
    PSION_ZERO((uint16_t)(BOARD_AT + s), v);
    CELL(s).piece = v;
}

/* The piece lists (6700 white, 6780 black): 16 slots a side, the king's
 * the last. A slot's four words are 20h bytes apart: the evaluation's
 * handler, the move generator's, the square's board address (5ABA, the
 * first guard, for a captured piece) and the flags. */
struct __attribute__((may_alias)) pieces {
    view_word eval[16], gen[16], at[16], flags[16];
};
#define PIECES(black) ((struct pieces *)(void *)PLACE(psion_o_pieces, 0x6700, (black) ? 0x6780 : 0x6700))
#define SQUARE_OF(black, n) ((int)PIECES(black)->at[n] - BOARD_AT)
/* A slot's byte on the board, and back. */
#define SLOT_BYTE(black, n) ((uint8_t)(((black) ? 0x80 : 0) | (n) << 1))
#define SLOT_SIDE(b) ((b) >> 7)
#define SLOT_NUM(b) (((b) >> 1) & 0x0F)
/* A slot's square word by its address (6740..675F, 67C0..67DF), as
 * Lang's code walks the lists. A walk can run past a list's end when a
 * king has been captured (engine/evaluate.c), and reads on as Lang's. */
static inline uint16_t at_word(uint16_t a)
{
    if ((uint16_t)(a - 0x6740) < 0x20 || (uint16_t)(a - 0x67C0) < 0x20)
        return PIECES((a & 0x80) != 0)->at[(a >> 1) & 0x0F];
    return (uint16_t)(*psion_place(a) | *psion_place((uint16_t)(a + 1)) << 8);
}

/* For the code that still passes Lang's addresses (and leaves them in
 * his registers, checked): a word of the piece lists by its address
 * (6700..67FF), and a square's cell by its board address. */
#define LIST_WORD(a) (((view_word *)(void *)PIECES(((a) & 0x80) != 0))[((a) & 0x7F) >> 1])
#define CELL_AT(a) CELL((int)(uint16_t)(a) - BOARD_AT)
#define set_cell_at(a, v) set_cell((int)(uint16_t)(a) - BOARD_AT, v)

/* The attack counts (5E00 white, 5F80 black, + the attacked square): the
 * even byte counts pawns (40h each) and knights (1 each), the odd byte
 * the king's and the other steps. */
struct __attribute__((may_alias)) att {
    union {
        uint16_t word;
        struct { uint8_t near, steps; };
    };
};
#define ATTACKS(black, s) (*(struct att *)(void *)BOARD_PLACE(((black) ? 0x5F80 : 0x5E00) + (s)))

/* The position's variables (5A42..5A61). */
struct __attribute__((may_alias)) pos_vars {
    uint16_t balance;       /* 5A42: material and position, 8000h biased */
    uint16_t first[2];      /* 5A44 white, 5A46 black: the first slot in
                               use (the address of its square's word;
                               while the set-up fills the lists, the
                               next slot's - 40h) */
    uint16_t head[2];       /* 5A48, 5A4A: the first slot without the
                               pawns (the address of its handler) */
    union {
        uint16_t king_at;   /* 5A4C: the king's board address (escape.c) */
        uint8_t parity;     /* the repetition test's parity (repeat.c) */
    };
    uint16_t unused;        /* 5A4E */
    uint8_t pawn_files[16]; /* 5A50: a byte of file bits per rank and
                               side (the pawns' masks) */
    union {
        uint16_t pawn_word;
        struct {
            uint8_t pawn_score; /* 5A60: the pawn structure's score */
            uint8_t last_file;  /* 5A61: the last file bit */
        };
    };
};
VIEW_CHECK(struct pos_vars, first, 0x5A44, 0x5A42);
VIEW_CHECK(struct pos_vars, head, 0x5A48, 0x5A42);
VIEW_CHECK(struct pos_vars, king_at, 0x5A4C, 0x5A42);
VIEW_CHECK(struct pos_vars, pawn_files, 0x5A50, 0x5A42);
VIEW_CHECK(struct pos_vars, pawn_word, 0x5A60, 0x5A42);
#define POSV VIEW(struct pos_vars, 0x5A42)
/* The pawns' masks by Lang's addresses (5A50..5A5F). */
static inline uint8_t pawn8(uint16_t a) { return POSV->pawn_files[(uint16_t)(a - 0x5A50)]; }
static inline uint16_t pawn16(uint16_t a)
{
    return (uint16_t)(pawn8(a) | pawn8((uint16_t)(a + 1)) << 8);
}
static inline void set_pawn8(uint16_t a, uint8_t v) { POSV->pawn_files[(uint16_t)(a - 0x5A50)] = v; }

/* The move lists by Lang's addresses (7B00..9077: the user's moves and
 * the hint, the kept list at 7C78, the search's lists, the book's path
 * at 8878), for the code that fills and walks them by address. */
static inline uint8_t *ml_at(uint16_t a)
{
    if ((uint16_t)(a - 0x7B00) > 0x9077 - 0x7B00)
        psion_fault(a, "not an address of the move lists");
    return LISTS_PLACE(a);
}
static inline uint8_t ml8(uint16_t a) { return *ml_at(a); }
static inline uint16_t ml16(uint16_t a)
{
    return (uint16_t)(ml8(a) | ml8((uint16_t)(a + 1)) << 8);
}
static inline void set_ml8(uint16_t a, uint8_t v) { *ml_at(a) = v; }
static inline void set_ml16(uint16_t a, uint16_t v)
{
    *ml_at(a) = (uint8_t)v;
    *ml_at((uint16_t)(a + 1)) = (uint8_t)(v >> 8);
}

/* The scalar views by Lang's addresses, for the accesses of another size
 * than a field's (a byte of a word, two bytes as a word) and the per-ply
 * arrays' addresses still passed around: STATE and PLY_ROUTINE
 * (5A62..5A85, 5A92..5AB9), KILLER .. LINE and VARS (6FFE..7027,
 * 704A..7123, 7136..7161), GAME (7256..7269). */
static inline uint8_t *var_at(uint16_t a)
{
    if (!((uint16_t)(a - 0x5A62) <= 0x5A85 - 0x5A62
          || (uint16_t)(a - 0x5A92) <= 0x5AB9 - 0x5A92
          || (uint16_t)(a - 0x6FFE) <= 0x7027 - 0x6FFE
          || (uint16_t)(a - 0x704A) <= 0x7123 - 0x704A
          || (uint16_t)(a - 0x7136) <= 0x7161 - 0x7136
          || (uint16_t)(a - 0x7256) <= 0x7269 - 0x7256))
        psion_fault(a, "not an address of the views");
    if (IN(a, 0x6FFE, 0x7161))
        return PLACE(psion_o_search, 0x6FFE, a);
    return psion_place(a);
}
static inline uint8_t var8(uint16_t a) { return *var_at(a); }
static inline uint16_t var16(uint16_t a)
{
    return (uint16_t)(var8(a) | var8((uint16_t)(a + 1)) << 8);
}
static inline void set_var8(uint16_t a, uint8_t v) { *var_at(a) = v; }
static inline void set_var16(uint16_t a, uint16_t v)
{
    *var_at(a) = (uint8_t)v;
    *var_at((uint16_t)(a + 1)) = (uint8_t)(v >> 8);
}

/* The position by Lang's addresses, for the code that still computes
 * them (as eval8() for the evaluation's tables): the board and the attack
 * tables (5ABA..60FF: a captured piece's square is 5ABA, and the
 * exchanges reach its "attacks" at 5C3A and 5C4A, between the two) and
 * the piece lists (6700..67FF).
 * Anything else is a fault. The board's writes of 0 are counted. */
static inline uint8_t *pos_at(uint16_t a)
{
    if (IN(a, 0x5ABA, 0x60FF))
        return BOARD_PLACE(a);
    if (!IN(a, 0x6700, 0x67FF))
        psion_fault(a, "not an address of the position");
    return PLACE(psion_o_pieces, 0x6700, a);
}
static inline uint8_t pos8(uint16_t a) { return *pos_at(a); }
static inline uint16_t pos16(uint16_t a)
{
    return (uint16_t)(pos8(a) | pos8((uint16_t)(a + 1)) << 8);
}
static inline void set_pos8(uint16_t a, uint8_t v)
{
    PSION_ZERO(a, v);
    *pos_at(a) = v;
}
static inline void set_pos16(uint16_t a, uint16_t v)
{
    PSION_ZERO(a, v);
    *pos_at(a) = (uint8_t)v;
    *pos_at((uint16_t)(a + 1)) = (uint8_t)(v >> 8);
}

/* The sliders' attacks, written by the evaluation (5C80 white, 5C90
 * black, + the square: the left and right halves of each row): the first
 * piece a slider meets on a line (the even byte), and the pieces behind
 * it (x-rays, the odd byte). */
struct __attribute__((may_alias)) ray { uint8_t first, xray; };
#define RAYS(black, s) (*(struct ray *)(void *)BOARD_PLACE(((black) ? 0x5C90 : 0x5C80) + (s)))

/* The search's per-ply data: arrays indexed by the ply counter (7076, the
 * ply times 2: p2 below; the root is ply 1, p2 = 2), a word per ply. */
#define PLY2           (*VIEW(uint8_t, 0x7076))   /* the ply counter */
#define PLY_ROUTINE(p2) (VIEW(view_word, 0x5A92)[(p2) / 2])  /* the ply's
                                       routine (a code address, 195B) */
#define KILLER(p2)     (VIEW(view_word, 0x6FFE)[(p2) / 2])  /* its killer */
#define BOUND(p2)      (((view_word *)(void *)PLACE(psion_o_bounds, 0x704A, 0x704A))[(p2) / 2])  /* its bound
                                       (the root's, 704C: minus the window's
                                       upper end) */
#define LIST_BASE(p2)  (VIEW(view_word, 0x7076)[(p2) / 2])  /* the base of
                                       its move list (7078 the root's; the
                                       array's element 0 is the counter) */
#define LINE(p2)       (VIEW(view_word, 0x7090) + 9 * ((p2) / 2))  /* its
                                       line: 9 words, ending in 0 */

/* Lang's constant data: the tables and the book (DS:0360..263F, from
 * Chess2.ovl: engine/data.c), read from there rather than from the data
 * segment (where the start-up image still has them). Only for the parts
 * the engine never writes (docs/data.md). The read is still reported to
 * the access hook (-DPSION_ACCESS: the check of the routines rewritten by
 * hand and the harness compare what is read), not to the map's tracer. */
#define LANG_DATA_OFFSET 0x0360
static inline uint8_t data8(uint16_t a)
{
    PSION_ACC(a, 0);
    return psion_engine_data[(uint16_t)(a - LANG_DATA_OFFSET)];
}
static inline uint16_t data16(uint16_t a)
{
    return (uint16_t)(data8(a) | data8((uint16_t)(a + 1)) << 8);
}

static inline uint8_t get8(uint16_t a) { return psion_rb(a); }
static inline uint16_t get16(uint16_t a) { return psion_rw(a); }
static inline void set8(uint16_t a, uint8_t v) { psion_wb(a, v); }
static inline void set16(uint16_t a, uint16_t v) { psion_ww(a, v); }

/* Any view's byte by Lang's address, for code whose address can be in
 * more than one (a move's entry: in a list or the game loop's at 5A80). */
static inline uint8_t *view_at(uint16_t a)
{
    if ((uint16_t)(a - 0x7B00) <= 0x9077 - 0x7B00)
        return ml_at(a);
    return var_at(a);
}
static inline uint16_t view16(uint16_t a)
{
    return (uint16_t)(*view_at(a) | *view_at((uint16_t)(a + 1)) << 8);
}

/* The book's path (8878..88B7: its start mark FFFFh at 8878, then a move
 * per depth from 887A, the book stopping at ply 18h): in Lang's code the
 * memory of the deepest move lists, used by the book before the search;
 * in the UCI program an object of its own. */
static inline uint8_t *book_path_at(uint16_t a)
{
    if (!IN(a, 0x8878, 0x88B7))
        psion_fault(a, "not an address of the book's path");
    return PLACE(psion_o_book_path, 0x8878, a);
}

/* The bounds by Lang's addresses (704A + the ply counter: 704C the
 * root's, 704E its score), passed around as he does. In his code they
 * share 7050..7063 with the set-up's counts (COUNTS); in the UCI program
 * they have an object of their own. */
static inline uint8_t *bound_at(uint16_t a)
{
    if (!IN(a, 0x704A, 0x7075))
        psion_fault(a, "not an address of the bounds");
    return PLACE(psion_o_bounds, 0x704A, a);
}
static inline uint8_t bound8(uint16_t a) { return *bound_at(a); }
static inline uint16_t bound16(uint16_t a)
{
    return (uint16_t)(*bound_at(a) | *bound_at((uint16_t)(a + 1)) << 8);
}
static inline void set_bound16(uint16_t a, uint16_t v)
{
    *bound_at(a) = (uint8_t)v;
    *bound_at((uint16_t)(a + 1)) = (uint8_t)(v >> 8);
}

/* Any of the engine's structures by Lang's address (psion_place()), for
 * the code that still computes his addresses outside a view: the game's
 * board and start position, the root moves' table, the search's scratch,
 * the display's state. */
static inline uint8_t mem8(uint16_t a) { return *psion_place(a); }
static inline uint16_t mem16(uint16_t a)
{
    return (uint16_t)(*psion_place(a) | *psion_place((uint16_t)(a + 1)) << 8);
}
static inline void set_mem8(uint16_t a, uint8_t v) { *psion_place(a) = v; }
static inline void set_mem16(uint16_t a, uint16_t v)
{
    *psion_place(a) = (uint8_t)v;
    *psion_place((uint16_t)(a + 1)) = (uint8_t)(v >> 8);
}

#endif
