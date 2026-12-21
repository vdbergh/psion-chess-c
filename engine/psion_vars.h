/* The engine's data, by name: Psion's variables, once in its 64 KB data
 * segment, as C objects. Where the code still reaches data by Lang's
 * addresses (the move lists, the history, the evaluation's tables, the
 * board), psion_place() and the helpers below say where it lives.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_VARS_H
#define PSION_VARS_H

#include "psion_engine.h"
#include <string.h>

/* The engine's data, gathered in one structure (struct psion_engine, at
 * the end of this file; phase 11 of docs/porting/plan.md), reached
 * through eng. The old names of the objects stay, for now, as
 * macros over that pointer: each through an accessor declared here and
 * defined after the structure, since the helpers below use the objects
 * before their types are complete. */
struct psion_engine;
struct pieces; struct state; struct pos_vars; struct game_vars;
struct search_vars; struct scratch; struct display_vars; struct book_vars;
struct pos_state; struct loop_vars;
#define PSION_ACCESS static inline __attribute__((always_inline))
/* The position (struct psion_position, a part of the engine): the board,
 * the piece lists, the position's variables, the evaluation's tables and
 * scratch, the count of zero writes. A function that uses nothing else
 * is given only it; PSION_POS(eng) is the position of an engine, or the
 * position itself, so that the macros below work with either. */
struct psion_position;
/* The search (struct psion_searcher, a part of the engine that holds the
 * position): what the search uses besides the position (its variables,
 * the move lists, the bounds, the state, the game's variables and
 * history, the undo stack, its frames, the analysis's handlers). A
 * function that uses nothing else is given only it; PSION_SEARCH(eng) is
 * the search of an engine, or the search itself. */
struct psion_searcher;
PSION_ACCESS struct psion_position *psion_pos_of_(struct psion_engine *eng);
PSION_ACCESS struct psion_position *psion_pos_of_search_(struct psion_searcher *sr);
PSION_ACCESS struct psion_position *psion_pos_self_(struct psion_position *pos) { return pos; }
#define PSION_POS(x) (_Generic((x), struct psion_engine *: psion_pos_of_, \
                                     struct psion_searcher *: psion_pos_of_search_, \
                                     struct psion_position *: psion_pos_self_)(x))
PSION_ACCESS struct psion_searcher *psion_search_of_(struct psion_engine *eng);
PSION_ACCESS struct psion_searcher *psion_search_self_(struct psion_searcher *sr) { return sr; }
#define PSION_SEARCH(x) (_Generic((x), struct psion_engine *: psion_search_of_, \
                                        struct psion_searcher *: psion_search_self_)(x))
PSION_ACCESS struct pos_vars *psion_posv_(struct psion_position *eng);
PSION_ACCESS struct pos_state *psion_pstate_(struct psion_position *eng);
#define psion_pstate(eng) (*psion_pstate_(PSION_POS(eng)))
PSION_ACCESS struct loop_vars *psion_loopv_(struct psion_engine *eng);
#define psion_loopv(eng) (*psion_loopv_(eng))
#define psion_posv(eng) (*psion_posv_(PSION_POS(eng)))
PSION_ACCESS unsigned long long *psion_board_zeros_(struct psion_position *eng);
#define psion_board_zeros(eng) (*psion_board_zeros_(PSION_POS(eng)))
PSION_ACCESS struct state *psion_state_(struct psion_searcher *eng);
#define psion_state(eng) (*psion_state_(PSION_SEARCH(eng)))
PSION_ACCESS uint16_t *psion_routines_(struct psion_searcher *eng);
#define psion_routines(eng) (psion_routines_(PSION_SEARCH(eng)))
PSION_ACCESS uint8_t *psion_o_board_(struct psion_position *eng);
#define psion_o_board(eng) (psion_o_board_(PSION_POS(eng)))
PSION_ACCESS uint8_t *psion_o_tables_(struct psion_position *eng);
#define psion_o_tables(eng) (psion_o_tables_(PSION_POS(eng)))
PSION_ACCESS struct pieces *psion_pieces_(struct psion_position *eng);
#define psion_pieces(eng) (psion_pieces_(PSION_POS(eng)))
PSION_ACCESS struct search_vars *psion_search_(struct psion_searcher *eng);
#define psion_search(eng) (*psion_search_(PSION_SEARCH(eng)))
PSION_ACCESS struct game_vars *psion_game_(struct psion_searcher *eng);
#define psion_game(eng) (*psion_game_(PSION_SEARCH(eng)))
PSION_ACCESS uint8_t *psion_user_lists_(struct psion_searcher *eng);
#define psion_user_lists(eng) (psion_user_lists_(PSION_SEARCH(eng)))
PSION_ACCESS uint16_t *psion_kept_(struct psion_searcher *eng);
#define psion_kept(eng) (psion_kept_(PSION_SEARCH(eng)))
PSION_ACCESS uint16_t *psion_history_(struct psion_searcher *eng);
#define psion_history(eng) (psion_history_(PSION_SEARCH(eng)))
PSION_ACCESS uint8_t *psion_o_lists_(struct psion_searcher *eng);
#define psion_o_lists(eng) (psion_o_lists_(PSION_SEARCH(eng)))
PSION_ACCESS uint16_t *psion_book_path_(struct psion_engine *eng);
#define psion_book_path(eng) (psion_book_path_(eng))
PSION_ACCESS uint16_t *psion_bounds_(struct psion_searcher *eng);
#define psion_bounds(eng) (psion_bounds_(PSION_SEARCH(eng)))
PSION_ACCESS struct display_vars *psion_display_(struct psion_engine *eng);
#define psion_display(eng) (*psion_display_(eng))
PSION_ACCESS uint8_t *psion_text_(struct psion_engine *eng);
#define psion_text(eng) (psion_text_(eng))
PSION_ACCESS uint16_t *psion_sorted_(struct psion_searcher *eng);
#define psion_sorted(eng) (psion_sorted_(PSION_SEARCH(eng)))
PSION_ACCESS struct scratch *psion_scratch_(struct psion_position *eng);
#define psion_scratch(eng) (*psion_scratch_(PSION_POS(eng)))
PSION_ACCESS struct book_vars *psion_book_(struct psion_engine *eng);
#define psion_book(eng) (*psion_book_(eng))
PSION_ACCESS uint8_t *psion_o_game_board_(struct psion_engine *eng);
#define psion_o_game_board(eng) (psion_o_game_board_(eng))
PSION_ACCESS uint16_t *psion_roots_(struct psion_searcher *eng);
#define psion_roots(eng) (psion_roots_(PSION_SEARCH(eng)))
PSION_ACCESS uint8_t *psion_text_in_use_(struct psion_engine *eng);
#define psion_text_in_use(eng) (*psion_text_in_use_(eng))
PSION_ACCESS uint8_t *psion_o_start_position_(struct psion_engine *eng);
#define psion_o_start_position(eng) (psion_o_start_position_(eng))


/* Lang's addresses still named: his data's time per move for each level
 * and depth budget for each step, and the entry of the move made last
 * (5A6E, in the state: ENTRY(V_LAST_MOVE)). */
#define V_LEVEL_TIMES     0x0417  /* bytes: each level's time per move */
#define V_STEP_DEPTH      0x0408  /* bytes: the depth budget for each step */
#define V_LAST_MOVE       0x5A6E  /* the move made last (its entry) */

/* The engine's data in C objects (docs/porting/data.md): structures with named
 * fields, and byte arrays for the regions still reached by Lang's
 * addresses (the move lists, the history, the evaluation's tables, the
 * board).
 *
 * Any byte order (phase 8, step 5): a word Lang's code also reads as
 * two bytes is kept as its two bytes, low first (struct entry, struct
 * cell, struct att, and ml16(), eval16() over the byte
 * arrays); a word kept as a uint16_t is only read as that word. */
/* Where Lang's address `a` lives, for the data still reached by his
 * addresses: in the object of its region (engine/views.c), laid out as
 * his. Anything else is a fault. With a constant address the choice is
 * made by the compiler. */
#define PLACE(obj, base, a) ((obj) + (uint16_t)((uint16_t)(a) - (base)))
#define IN(a, lo, hi) ((uint16_t)((uint16_t)(a) - (lo)) <= (hi) - (lo))
#define BOARD_PLACE(eng, a) PLACE(psion_o_board(eng), 0x5ABA, a)   /* 5ABA..60FF */
#define LISTS_PLACE(eng, a) PLACE(psion_o_lists(eng), 0x7B00, a)   /* 7B00..9077 */
struct state;
struct pos_vars;
struct game_vars;
/* The piece lists (see PIECES below). */
struct pieces {
    uint16_t eval[16], gen[16], at[16], flags[16];
};
/* The regions of psion_place(), in its order (the first that holds an
 * address wins): the object, its base address, the region's range; the
 * position's, the rest of the search's, the rest of the engine's. */
#define PSION_REGIONS_POSITION(eng, X) \
    X(psion_o_board(eng), 0x5ABA, 0x5ABA, 0x60FF) \
    X((uint8_t *)psion_pieces(eng), 0x6700, 0x6700, 0x67FF) \
    X(psion_o_tables(eng), 0x6100, 0x6100, 0x6DFF) \
    X((uint8_t *)&psion_posv(eng), 0x5A42, 0x5A42, 0x5A61)
#define PSION_REGIONS_SEARCHER(eng, X) \
    X(psion_o_lists(eng), 0x7B00, 0x7B00, 0x9077) \
    X(psion_user_lists(eng), 0x9100, 0x9100, 0x9277) \
    X((uint8_t *)&psion_state(eng), 0x5A62, 0x5A62, 0x5A85) \
    X((uint8_t *)&psion_game(eng), 0x7256, 0x7256, 0x7269)
#define PSION_REGIONS_ENGINE(eng, X) \
    X(psion_o_game_board(eng), 0x5A00, 0x5A00, 0x5A41) \
    X(psion_o_start_position(eng), 0x7216, 0x7216, 0x7255)

__attribute__((noreturn)) void psion_place_fault(uint16_t a);

/* The region's object, by comparing with each region in turn: chosen by
 * the compiler for a constant address. The move entries, which most of
 * the addresses not known when compiling are, have ENTRY() below; the
 * others are few (phase 11: the 64 KB table that mapped every address
 * to its region is gone). psion_place() takes the engine, the search or
 * the position, and reaches their regions only: a constant address
 * beyond them is an error when compiling (psion_place_beyond()). */
void psion_place_beyond(void) __attribute__((error("an address beyond the part of the engine given")));
#define PSION_PLACE_X(obj, base, lo, hi) \
    if (IN(a, lo, hi)) return PLACE(obj, base, a);
static inline __attribute__((always_inline)) uint8_t *psion_place_position_(struct psion_position *eng, uint16_t a)
{
    PSION_REGIONS_POSITION(eng, PSION_PLACE_X)
    if (__builtin_constant_p(a))
        psion_place_beyond();
    psion_place_fault(a);
}
static inline __attribute__((always_inline)) uint8_t *psion_place_searcher_(struct psion_searcher *eng, uint16_t a)
{
    PSION_REGIONS_SEARCHER(eng, PSION_PLACE_X)
    PSION_REGIONS_POSITION(eng, PSION_PLACE_X)
    if (__builtin_constant_p(a))
        psion_place_beyond();
    psion_place_fault(a);
}
static inline __attribute__((always_inline)) uint8_t *psion_place_engine_(struct psion_engine *eng, uint16_t a)
{
    PSION_REGIONS_SEARCHER(eng, PSION_PLACE_X)
    PSION_REGIONS_POSITION(eng, PSION_PLACE_X)
    PSION_REGIONS_ENGINE(eng, PSION_PLACE_X)
    psion_place_fault(a);
}
#define psion_place(x, a) (_Generic((x), struct psion_engine *: psion_place_engine_, \
                                         struct psion_searcher *: psion_place_searcher_, \
                                         struct psion_position *: psion_place_position_)((x), (a)))
#define VIEW(eng, type, at) ((type *)(void *)psion_place(eng, (uint16_t)(at)))
#define VIEW_CHECK(type, field, at, base) \
    _Static_assert(__builtin_offsetof(type, field) == (at) - (base), \
                   #type "." #field " at " #at)

/* A move's entry (4 bytes), in a move list (the user's from 7C32 down,
 * the search's from 9074 down, the list kept at 7C78) or elsewhere (the
 * move made last at 5A6E, the game loop's at 5A80): the engine passes
 * entries by their address, and reads them through this view. */
struct entry {
    uint8_t to, from;       /* the move: the to- and from-square (the low
                               bytes of their board addresses, with the
                               bits 11h of the special moves); as a word
                               (entry_move()) to-square low */
    uint8_t target;         /* what was on the to-square (the generator);
                               then the evaluation's results */
    uint8_t flags;          /* bit 7 check, 6 double check, 5 a move
                               back, 2 searched deeper, 1..0 not quiet ...
                               (with target, the info word) */
};
/* The move and the info word, as Lang's code reads and writes them (low
 * byte first, on any host). */
static inline uint16_t emove(const struct entry *e) { return (uint16_t)(e->to | e->from << 8); }
static inline uint16_t einfo(const struct entry *e) { return (uint16_t)(e->target | e->flags << 8); }
static inline void set_emove(struct entry *e, uint16_t v) { e->to = (uint8_t)v; e->from = (uint8_t)(v >> 8); }
static inline void set_einfo(struct entry *e, uint16_t v) { e->target = (uint8_t)v; e->flags = (uint8_t)(v >> 8); }
/* An entry by its address: in the search's lists (7B00..9077), the
 * user's (9100..9277), or the state's two (5A6E, the move made last;
 * 5A80, the game loop's). */
static inline __attribute__((always_inline)) struct entry *entry_place(struct psion_searcher *eng, uint16_t a)
{
    if (__builtin_constant_p(a))
        return VIEW(eng, struct entry, a);
    if (__builtin_expect(IN(a, 0x7B00, 0x9077), 1))
        return (struct entry *)(void *)PLACE(psion_o_lists(eng), 0x7B00, a);
    if (IN(a, 0x9100, 0x9277))
        return (struct entry *)(void *)PLACE(psion_user_lists(eng), 0x9100, a);
    if (IN(a, 0x5A62, 0x5A85))
        return (struct entry *)(void *)PLACE((uint8_t *)&psion_state(eng), 0x5A62, a);
    psion_place_fault(a);
}
#define ENTRY(eng, a) entry_place(PSION_SEARCH(eng), (uint16_t)(a))
#define entry_move(eng, a) emove(ENTRY(eng, a))
#define entry_info(eng, a) einfo(ENTRY(eng, a))
#define set_entry_move(eng, a, v) set_emove(ENTRY(eng, a), (v))
#define set_entry_info(eng, a, v) set_einfo(ENTRY(eng, a), (v))

/* The game (DS:7256..7269). */
struct __attribute__((may_alias)) game_vars {
    uint16_t start_ply;     /* 7256: the ply the search's history starts at
                               (2937: the game's ply at the start of the
                               search); 0 for a game from the start */
    uint8_t start_side;     /* 7258: the side to move then (5A72) */
    uint8_t unused_7259;    /* 7259: the analysis display (struct
                               loop_vars) */
    uint8_t level;          /* 725A: 0..0Dh (0Bh level 11, 0Dh Infinite);
                               80h and up: levels of their own */
    uint8_t unused_725b;    /* 725B, 725C: the user's side, what the
                               status line shows (struct loop_vars) */
    uint8_t unused_725c;
    uint8_t unused_725d;    /* 725D: the R key's flag (not used here) */
    uint8_t easy;           /* 725E: easy mode (no pondering) */
    uint8_t unused_725f;
    uint16_t ply;           /* 7260: plies played (from 14h or 15h after a
                               set-up) */
    uint8_t unused_7262;    /* 7262: two-player mode (struct loop_vars) */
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
VIEW_CHECK(struct game_vars, level_time, 0x7263, 0x7256);
VIEW_CHECK(struct game_vars, history_end, 0x7264, 0x7256);
VIEW_CHECK(struct game_vars, time_used, 0x7268, 0x7256);
_Static_assert(sizeof(struct game_vars) == 0x14, "game_vars");
#define GAME(eng) (&psion_game(eng))

/* The state of the search and the game loop (DS:5A62..5A85). */
struct __attribute__((may_alias)) state {
    uint16_t unused_5a62;   /* 5A62, 5A64: the kings' values (the
                               position's: struct pos_state) */
    uint16_t unused_5a64;
    uint8_t sorted_plies;   /* 5A66: the plies of the step that the
                               sub-search sorts (195B) */
    uint8_t step;           /* 5A67: the iteration's step (the analysis
                               follows it: set_iteration()) */
    uint8_t move_back;      /* 5A68: 2 when make finds a move back
                               (1DF2), 0 from the search */
    uint8_t unused_5a69;
    uint8_t unused_5a6a;    /* 5A6A: the game loop's mode (struct
                               loop_vars) */
    uint8_t own_search;     /* 5A6B: bit 7 Psion's search, 1 pondering */
    uint8_t step_go_on;     /* 5A6C: the step chosen to go on past half
                               the time */
    uint8_t time_up;        /* 5A6D: time up, or MOVE-NOW */
    struct entry last;      /* 5A6E: the move made last (its entry): the
                               move, the checking piece's square in
                               target (5A70; bit 0 a double check), the
                               check and the threats in flags (5A71: bit
                               7 in check, bit 6 a double check, ...) */
    uint8_t unused_5a72;    /* 5A72, 5A73: the side to move, the plies
                               since the last irreversible move (the
                               position's: struct pos_state) */
    uint8_t unused_5a73;
    uint16_t unused_5a74;   /* 5A74: where a takeback stops (struct
                               loop_vars) */
    uint16_t last_score;    /* 5A76: the score the iteration starts from */
    uint16_t time_normal;   /* 5A78: the normal time for this move */
    uint16_t time_most;     /* 5A7A: the most time for this move */
    uint16_t search_time;   /* 5A7C: the time of the search so far */
    uint8_t unused_5a7e;    /* 5A7E: 46h before Psion's search */
    uint8_t unused_5a7f;
    struct entry entry;     /* 5A80: a move entry for the game loop (the
                               takeback's moves; set-up's square) */
    uint16_t unused_5a84;   /* 5A84: a move typed while Psion ponders
                               (the game loop keeps its own) */
};
VIEW_CHECK(struct state, step, 0x5A67, 0x5A62);
VIEW_CHECK(struct state, own_search, 0x5A6B, 0x5A62);
VIEW_CHECK(struct state, last, 0x5A6E, 0x5A62);
VIEW_CHECK(struct state, last_score, 0x5A76, 0x5A62);
VIEW_CHECK(struct state, search_time, 0x5A7C, 0x5A62);
VIEW_CHECK(struct state, unused_5a84, 0x5A84, 0x5A62);
_Static_assert(sizeof(struct state) == 0x24, "state");
#define STATE(eng) (&psion_state(eng))

/* The position's part of Lang's state: the side to move and the plies
 * since the last irreversible move, the kings' values (at their own
 * addresses in Lang's data, loaded so: engine/views.c). */
struct pos_state {
    uint16_t king_white;    /* 5A62: the value of the white king's move
                               (castling or not), by the set-up */
    uint16_t king_black;    /* 5A64: the same for black (negated) */
    uint8_t side;           /* 5A72: bit 7 the side to move (black), the
                               game's phase in the low bits */
    uint8_t reversible;     /* 5A73: the plies since the last
                               irreversible move */
};
#define PSTATE(eng) (&psion_pstate(eng))

/* The game loop's part of Lang's state and game variables (the same). */
struct loop_vars {
    uint8_t mode;           /* 5A6A: the game loop's mode: 0 playing, 1
                               and 3 set-up, 80h.. the game over */
    uint16_t takeback_end;  /* 5A74: where a takeback stops (history) */
    uint8_t analysis;       /* 7259: the analysis display on (A key) */
    uint8_t user;           /* 725B: the user's side (xor 5A72: whose turn) */
    uint8_t shown;          /* 725C: what the status line shows */
    uint8_t two_player;     /* 7262: 80h two-player mode; 0 Psion plays */
};
#define LOOPV(eng) (&psion_loopv(eng))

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

/* The set-up's counts before a search (3679, DS:7050..7059), and set-up
 * mode's colour (7054, 7055) between searches. During a search the same
 * bytes hold the bounds of the plies 3 and on (BOUND): Lang's code uses
 * them for both, at different times (docs/porting/data.md, "Shared memory"). */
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

/* The evaluation's tables (DS:6100..6DFF): built before each search, or
 * at the start of a game. 6100..66FF are 0x88 tables of words (a row of
 * 20h bytes a rank: the pieces' at 6100, 6300, 6400, 6500, the squares'
 * at 6200, the kings' at 6600); 6800..6DFF bytes by rank and file
 * (6800, 6900), by a byte of eight files' bits (6A00..6CFF) and whether
 * a byte is a square (6D00). The engine addresses them as Lang does, by
 * his addresses (a table's base and a square's offset: his data names
 * the tables so), a byte at a time. (6700..67FF, the piece lists, are
 * the position's.) */
/* They are the position's: the helpers take the position, and through
 * the macros an engine or a position (PSION_POS). */
static inline uint8_t *eval_at_(struct psion_position *eng, uint16_t a)
{
    return psion_o_tables(eng) + (uint16_t)(a - 0x6100);
}
static inline uint8_t eval8_(struct psion_position *eng, uint16_t a) { return *eval_at_(eng, a); }
static inline uint16_t eval16_(struct psion_position *eng, uint16_t a)
{
    return (uint16_t)(eval8_(eng, a) | eval8_(eng, (uint16_t)(a + 1)) << 8);
}
static inline void set_eval8_(struct psion_position *eng, uint16_t a, uint8_t v) { *eval_at_(eng, a) = v; }
static inline void set_eval16_(struct psion_position *eng, uint16_t a, uint16_t v)
{
    set_eval8_(eng, a, (uint8_t)v);
    set_eval8_(eng, (uint16_t)(a + 1), (uint8_t)(v >> 8));
}
#define eval_at(x, a) eval_at_(PSION_POS(x), a)
#define eval8(x, a) eval8_(PSION_POS(x), a)
#define eval16(x, a) eval16_(PSION_POS(x), a)
#define set_eval8(x, a, v) set_eval8_(PSION_POS(x), a, v)
#define set_eval16(x, a, v) set_eval16_(PSION_POS(x), a, v)

/* The history (Lang's 7272..7AFF): the moves of the game and then of the
 * search, a word a ply, by index (Lang's address 7272 + 2 * the index):
 * the start mark FFFFh at 1 (7274), the first move at 2 (7276);
 * GAME->history_end is the next ply's index. The book compares it with
 * its path (book.c). */
#define HISTORY_WORDS 0x447
#define HISTORY_FIRST 2                 /* the first move's index */
static inline uint16_t *hist_word(struct psion_searcher *eng, unsigned i)
{
    if (i >= HISTORY_WORDS)
        psion_fault((uint16_t)(0x7272 + 2 * i), "past the history");
    return &psion_history(eng)[i];
}
#define HIST(eng, i) (*hist_word(PSION_SEARCH(eng), i))


/* A word in a view (the segment is a byte array). */

/* The position (docs/porting/data.md, "The position"). A square is Lang's byte:
 * row × 20h + file × 2 (a8 = 00, h1 = EEh). The code computes with a
 * square as an int offset from a8 (the guards are at -46h..-1 and
 * 100h..145h), and these say where its data is: one object laid out as
 * Lang's memory from 5ABA to 60FF (the board, the sliders' and the
 * attack tables), and the piece lists. A slot keeps its square
 * (SQUARE_OF; CAPTURED for a captured piece), as a uint16_t: Lang's
 * board address less BOARD_AT, whose low byte is 0, so that the low byte
 * and the differences are his. */

/* The search board (5ABA..5C45): a word per square, the piece's code and
 * its slot's byte (the low byte of the slot's address: 00..1E white,
 * 80..9E black); FFFF off the board. Its writes of 0 are the node count
 * (support.h, PSION_ZERO). */
struct cell {
    uint8_t piece, slot;    /* as a word (cell_word()), the piece low */
};
#define BOARD_AT 0x5B00
#define GUARD 0x46      /* the guard rows: squares -46h..-1, 100h..145h */
#define CELL(eng, s) (*(struct cell *)(void *)BOARD_PLACE(eng, BOARD_AT + (s)))
static inline uint16_t cell_word(struct psion_position *eng, int s)
{
    return (uint16_t)(CELL(eng, s).piece | CELL(eng, s).slot << 8);
}
static inline void set_cell(struct psion_position *eng, int s, uint16_t v)
{
    PSION_ZERO(eng, (uint16_t)(BOARD_AT + s), v);
    CELL(eng, s).piece = (uint8_t)v;
    CELL(eng, s).slot = (uint8_t)(v >> 8);
}
static inline void set_piece(struct psion_position *eng, int s, uint8_t v)
{
    PSION_ZERO(eng, (uint16_t)(BOARD_AT + s), v);
    CELL(eng, s).piece = v;
}
static inline void set_slot(struct psion_position *eng, int s, uint8_t v)
{
    PSION_ZERO(eng, (uint16_t)(BOARD_AT + s + 1), v);
    CELL(eng, s).slot = v;
}

/* The piece lists (6700 white, 6780 black): 16 slots a side, the king's
 * the last. A slot's four words are 20h bytes apart: the evaluation's
 * handler, the move generator's, the square (SQUARE_OF(); CAPTURED for
 * a captured piece: Lang's 5ABA, the first guard) and the flags. */
#define PIECES(eng, black) (&psion_pieces(eng)[(black) ? 1 : 0])
#define SQUARE_OF(eng, black, n) ((int)(int16_t)PIECES(eng, black)->at[n])
#define CAPTURED ((uint16_t)-GUARD)     /* a captured piece's square
                                           (Lang's 5ABA, the first guard) */
/* A slot's byte on the board. */
#define SLOT_BYTE(black, n) ((uint8_t)(((black) ? 0x80 : 0) | (n) << 1))
/* Lang's address of a slot's square word (6740.., 67C0..): where the
 * attack test's walk of a list stands (it can go past the list's end). */
#define SLOT_AT(black, n) ((uint16_t)(((black) ? 0x67C0 : 0x6740) + 2 * (n)))
/* A slot's square word by its address (6740..675F, 67C0..67DF), as
 * Lang's code walks the lists. A walk can run past a list's end when a
 * king has been captured (engine/evaluate.c), and reads on as Lang's. */
static inline uint16_t at_word(struct psion_position *eng, uint16_t a)
{
    if ((uint16_t)(a - 0x6740) < 0x20 || (uint16_t)(a - 0x67C0) < 0x20)
        return PIECES(eng, (a & 0x80) != 0)->at[(a >> 1) & 0x0F];
    /* Past a list's end: another word, which Lang's code takes as a
     * board address (BOARD_AT + the square). */
    uint16_t w;
    if (IN(a, 0x6700, 0x67FE) && !(a & 1))
        w = ((const uint16_t *)psion_pieces(eng))[(a - 0x6700) / 2];
    else {
        /* The piece lists' other bytes, or the evaluation's tables
         * around them (6100..6DFF): the only regions a walk reaches. */
        const uint8_t *p;
        if (IN(a, 0x6700, 0x67FE))
            p = (const uint8_t *)psion_pieces(eng) + (a - 0x6700);
        else if (a == 0x67FF)           /* a byte of each */
            return (uint16_t)((((const uint8_t *)psion_pieces(eng))[0xFF] |
                               psion_o_tables(eng)[0x6800 - 0x6100] << 8) - BOARD_AT);
        else if (IN(a, 0x6100, 0x6DFE))
            p = psion_o_tables(eng) + (a - 0x6100);
        else
            psion_place_fault(a);
        w = (uint16_t)(p[0] | p[1] << 8);
    }
    return (uint16_t)(w - BOARD_AT);
}

/* The attack counts (5E00 white, 5F80 black, + the attacked square): the
 * even byte counts pawns (40h each) and knights (1 each), the odd byte
 * the king's and the other steps. */
struct att {
    uint8_t near, steps;    /* as a word (att_word()), near low */
};
#define ATTACKS(eng, black, s) (*(struct att *)(void *)BOARD_PLACE(eng, ((black) ? 0x5F80 : 0x5E00) + (s)))
static inline uint16_t att_word(struct psion_position *eng, int black, int s)
{
    return (uint16_t)(ATTACKS(eng, black, s).near | ATTACKS(eng, black, s).steps << 8);
}

/* The position's variables (5A42..5A61). */
struct __attribute__((may_alias)) pos_vars {
    uint16_t balance;       /* 5A42: material and position, 8000h biased */
    int16_t first[2];       /* 5A44 white, 5A46 black: the first slot in
                               use, by number (Lang's: the address of
                               its square's word; while the set-up fills
                               the lists, the next slot's - 40h) */
    int16_t head[2];        /* 5A48, 5A4A: the first slot without the
                               pawns, by number (Lang's: the address of
                               its handler) */
    uint16_t king_at;       /* 5A4C: the king's square (escape.c; Lang's
                               board address, the same low byte) */
    uint8_t parity;         /* the repetition test's parity (repeat.c;
                               in Lang's code the low byte of 5A4C: each
                               use writes it before it reads it) */
    uint8_t unused;
    uint8_t pawn_files[16]; /* 5A50: a byte of file bits per rank and
                               side (the pawns' masks) */
    uint8_t pawn_score;     /* 5A60: the pawn structure's score */
    uint8_t last_file;      /* 5A61: the last file bit */
};
VIEW_CHECK(struct pos_vars, first, 0x5A44, 0x5A42);
VIEW_CHECK(struct pos_vars, head, 0x5A48, 0x5A42);
VIEW_CHECK(struct pos_vars, king_at, 0x5A4C, 0x5A42);
VIEW_CHECK(struct pos_vars, pawn_files, 0x5A50, 0x5A42);
VIEW_CHECK(struct pos_vars, pawn_score, 0x5A60, 0x5A42);
_Static_assert(sizeof(struct pos_vars) == 0x20, "pos_vars");
#define POSV(eng) (&psion_posv(eng))
/* The move lists, reached by handles (a move's entry by the handle of its
 * first byte, as Lang's code by its address):
 * - the search's lists, from 9074 down, one ply's below the other's (the
 *   next ply's list starts where the ply's ends; each writes above its
 *   start): the whole of Lang's buffer, 7B00..9077, at his addresses, so
 *   that they fault where his would run into the history (bug 3,
 *   docs/bugs.md);
 * - the user's list (Lang's 7B00..7C77: the list from 7C32 down, the hint
 *   at 7C34, the board kept at 7C38), in a buffer of its own, by handles
 *   1600h above his addresses (USER_LISTS);
 * - the list kept between searches (Lang's 7C78..7E77), an array of its
 *   own (KEPT).
 * In Lang's buffer a deep search's lists run over the kept list and the
 * user's list. That is harmless, and so is keeping them apart: the kept
 * list is read only at a search's start, and written after Psion's move
 * (or its mark reset, 240E) before any later read; the user's list is
 * made and used at the user's turn. */
#define USER_LISTS 0x1600
#define USER_LIST_TOP (0x7C32 + USER_LISTS)     /* the user's list's start */
#define USER_HINT (0x7C34 + USER_LISTS)         /* the hint */
#define USER_BOARD (0x7C38 + USER_LISTS)        /* the board kept (64 bytes) */
static inline uint8_t *ml_at(struct psion_searcher *eng, uint16_t a)
{
    if ((uint16_t)(a - 0x7B00) <= 0x9077 - 0x7B00)
        return LISTS_PLACE(eng, a);
    if ((uint16_t)(a - (0x7B00 + USER_LISTS)) < 0x178)
        return psion_user_lists(eng) + (a - (0x7B00 + USER_LISTS));
    psion_fault(a, "not an address of the move lists");
}
/* The list kept between searches: words, its mark (FFFFh: none) at
 * KEPT_MARK (Lang's 7E74). */
#define KEPT_WORDS 0x100
#define KEPT_MARK 0xFE
static inline uint8_t ml8(struct psion_searcher *eng, uint16_t a) { return *ml_at(PSION_SEARCH(eng), a); }
static inline uint16_t ml16(struct psion_searcher *eng, uint16_t a)
{
    return (uint16_t)(ml8(PSION_SEARCH(eng), a) | ml8(PSION_SEARCH(eng), (uint16_t)(a + 1)) << 8);
}
static inline void set_ml8(struct psion_searcher *eng, uint16_t a, uint8_t v) { *ml_at(PSION_SEARCH(eng), a) = v; }
static inline void set_ml16(struct psion_searcher *eng, uint16_t a, uint16_t v)
{
    *ml_at(PSION_SEARCH(eng), a) = (uint8_t)v;
    *ml_at(PSION_SEARCH(eng), (uint16_t)(a + 1)) = (uint8_t)(v >> 8);
}


/* The byte at square s's place in the position, for a walk that may go
 * past the board's guards (the board object reaches from -46h to 5FFh:
 * the guards, then the sliders' and the attack tables); a fault beyond. */
static inline uint8_t board_byte(struct psion_position *eng, int s)
{
    if (s < -GUARD || s > 0x5FF)
        psion_fault((uint16_t)(BOARD_AT + s), "a square off the position");
    return *BOARD_PLACE(eng, BOARD_AT + s);
}

/* A square plus a step, as Lang's 16-bit addition of the board
 * addresses (a step may be a word with a high byte of its own). */
static inline int square_add(int s, uint16_t step)
{
    return (int)(uint16_t)(BOARD_AT + s + step) - BOARD_AT;
}

/* The sliders' and the attack tables (5C80..607F, with the gap and
 * guards between them), cleared. */
static inline void clear_attack_tables(struct psion_position *eng)
{
    memset(BOARD_PLACE(eng, 0x5C80), 0, 0x400);
}

/* The sliders' attacks, written by the evaluation (5C80 white, 5C90
 * black, + the square: the left and right halves of each row): the first
 * piece a slider meets on a line (the even byte), and the pieces behind
 * it (x-rays, the odd byte). */
struct __attribute__((may_alias)) ray { uint8_t first, xray; };
#define RAYS(eng, black, s) (*(struct ray *)(void *)BOARD_PLACE(eng, ((black) ? 0x5C90 : 0x5C80) + (s)))

/* The search's variables (6FFE..7161), in Lang's layout: the per-ply
 * arrays, indexed by the ply counter (7076, the ply times 2: p2 below;
 * the root is ply 1, p2 = 2), a word per ply, the set-up's counts, the
 * variables at 7136. The ply counter reaches about 40 (the per-ply
 * routines, 195B), so the list bases of the plies beyond 12 are words
 * of the lines (7090..): one array for both, as Lang's memory. */
struct __attribute__((may_alias)) search_vars {
    uint16_t killer[21];        /* 6FFE: KILLER */
    uint16_t unused_7028[17];
    uint16_t bounds_place[3];   /* 704A..704F: the bounds' (BOUND: an
                                   object of their own) */
    struct counts counts;       /* 7050..7059: COUNTS */
    uint16_t unused_705a[14];
    struct {
        uint16_t w[96];         /* 7076..7135: the ply counter (PLY2: the
                                   low byte of the first word; the game
                                   loop writes the word), the list bases
                                   (LIST_BASE), from 7090 the lines
                                   (LINE) */
    } plies;
    struct vars7136 vars;       /* 7136..7161: VARS */
};
VIEW_CHECK(struct search_vars, counts, 0x7050, 0x6FFE);
VIEW_CHECK(struct search_vars, plies, 0x7076, 0x6FFE);
VIEW_CHECK(struct search_vars, vars, 0x7136, 0x6FFE);
_Static_assert(sizeof(struct search_vars) == 0x7162 - 0x6FFE, "search_vars");
#define SEARCH(eng) (&psion_search(eng))
#define COUNTS(eng) (&SEARCH(eng)->counts)
#define VARS(eng) (&SEARCH(eng)->vars)

#define PLY2(eng)           ((uint8_t)SEARCH(eng)->plies.w[0])   /* the ply counter */
static inline void set_ply2(struct psion_searcher *eng, uint8_t p2)
{
    SEARCH(eng)->plies.w[0] = (uint16_t)((SEARCH(eng)->plies.w[0] & 0xFF00) | p2);
}
/* The move generator's and the evaluation's scratch (06FC..0709). */
struct scratch {
    uint16_t skip;          /* 06FC: the generator's second move left out */
    uint16_t unused_06fe;   /* 06FE: the generator's SP in Lang's code */
    uint16_t slider;        /* 0700: the sliders' saved score (sliders.c) */
    uint8_t mine[2];        /* 0702: the two largest threats to the side
                               to move */
    uint8_t theirs[2];      /* 0704: the two largest to the other side */
    uint8_t threat_sq;      /* 0706: the square of the largest */
    uint8_t unused_0707;
    uint8_t mark;           /* 0708: the moved piece's to-square, or the
                               checking piece's slot; bit 4 the other
                               side's turn in the exchanges */
    uint8_t marks;          /* 0709: the evaluation's flags for the entry
                               (80h check, 40h, 18h, 10h) */
};
_Static_assert(sizeof(struct scratch) == 0x0E, "scratch");
#define SCRATCH(eng) (&psion_scratch(eng))

/* What the engine keeps of Psion's display: the cursor's square (0352:
 * 0 = a8 .. 63 = h1), the flag that the board is to be shown again
 * (0357), the text line (039B..03DA) and whether it is in use (71A3). */
struct display_vars {
    uint8_t cursor;         /* 0352 */
    uint8_t unused_0353[4];
    uint8_t redraw;         /* 0357 */
};
#define DISPLAY(eng) (&psion_display(eng))

/* The book's choice (2640: 4 while it looks, FFh none, 0 ...) and the
 * end of the list of legal moves it chooses from (2642). */
struct book_vars {
    uint8_t choice;         /* 2640 */
    uint8_t unused_2641;
    uint16_t list_end;      /* 2642 */
};
#define BOOK_VARS(eng) (&psion_book(eng))

/* The game's board (5A00..5A41): a byte a square, 0 = a8 .. 63 = h1,
 * then the end mark (FFh). The game loop still reaches it by Lang's
 * addresses (mem8()). */
#define GAME_BOARD(eng, i) (psion_o_game_board(eng)[i])

/* The sub-search's list (03DC..0407, engine/search.c). */

/* The root moves' table (6E00..6FFB): a row of 6 words for each root
 * move (2Ah rows), its move and the line found for it (5 words). */
#define ROOT_ROWS 0x2A
static inline uint16_t *root_word(struct psion_searcher *eng, int k)
{
    if (k < 0 || k >= 0xFE)
        psion_fault((uint16_t)(0x6E00 + 2 * k), "past the root moves' table");
    return &psion_roots(eng)[k];
}
#define ROOTS(eng, k) (*root_word(PSION_SEARCH(eng), k))

/* The per-ply routines (5A92..5AB9: code addresses, set by 195B). */
#define PLY_ROUTINE(eng, p2) (psion_routines(eng)[(p2) / 2])
#define ROUTINES_AT 0x5A92              /* Lang's address of PLY_ROUTINE(0) */
#define KILLER(eng, p2)     (SEARCH(eng)->killer[(p2) / 2])  /* its killer */
/* The bounds (704A + the ply counter: BOUND(p2 + 2) is the ply's own,
 * 704C the root's: minus the window's upper end, 704E its score). In
 * Lang's code they share 7050..7063 with the set-up's counts (COUNTS);
 * here they have an object of their own. */
#define BOUND(eng, p2)      (psion_bounds(eng)[(p2) / 2])
#define SCORE(eng)          BOUND(eng, 4)         /* 704E: the root's score */
#define LIST_BASE(eng, p2)  (SEARCH(eng)->plies.w[(p2) / 2])  /* the base of its
                                       move list (7078 the root's; the
                                       array's element 0 is the counter) */
#define LINE(eng, p2)       (&SEARCH(eng)->plies.w[13 + 9 * ((p2) / 2)])  /* its
                                       line: 9 words, ending in 0 */

/* Lang's constant data: the tables and the book (DS:0360..263F, from
 * Chess2.ovl: engine/data.c), read from there rather than from the data
 * segment's image. Only for the parts the engine never writes
 * (docs/porting/data.md). */
#define LANG_DATA_OFFSET 0x0360
static inline uint8_t data8(uint16_t a)
{
    return psion_engine_data[(uint16_t)(a - LANG_DATA_OFFSET)];
}
static inline uint16_t data16(uint16_t a)
{
    return (uint16_t)(data8(a) | data8((uint16_t)(a + 1)) << 8);
}

/* The bytes of Psion's interface the game loop reads, by their address
 * in its data segment: the set-up and promotion letters (0358..036F),
 * the key tables (0682..06EF) and the key letters (4038..405F). */
uint8_t psion_ui8(struct psion_engine *eng, uint16_t a);
static inline uint16_t psion_ui16(struct psion_engine *eng, uint16_t a)
{
    return (uint16_t)(psion_ui8(eng, a) | psion_ui8(eng, (uint16_t)(a + 1)) << 8);
}


/* The book's path (Lang's 8878..88B7, in his code the memory of the
 * deepest move lists): its start mark FFFFh at 0, then a move per depth
 * from 1, the book stopping at ply 18h. Its index j goes with the
 * history's j + 1 (1604h apart in Lang's memory). */
#define BOOK_PATH_WORDS 0x20
static inline uint16_t *path_word(struct psion_engine *eng, unsigned j)
{
    if (j >= BOOK_PATH_WORDS)
        psion_fault((uint16_t)(0x8878 + 2 * j), "past the book's path");
    return &psion_book_path(eng)[j];
}
#define BOOK_PATH(eng, j) (*path_word(eng, j))


/* Any of the engine's structures by Lang's address (psion_place()), for
 * the code that still computes his addresses outside a view: the game's
 * board and start position, the root moves' table, the search's scratch,
 * the display's state. */
static inline uint8_t mem8(struct psion_searcher *eng, uint16_t a) { return *psion_place(eng, a); }
static inline uint16_t mem16(struct psion_searcher *eng, uint16_t a)
{
    return (uint16_t)(*psion_place(eng, a) | *psion_place(eng, (uint16_t)(a + 1)) << 8);
}
static inline void set_mem8(struct psion_searcher *eng, uint16_t a, uint8_t v) { *psion_place(eng, a) = v; }
static inline void set_mem16(struct psion_searcher *eng, uint16_t a, uint16_t v)
{
    *psion_place(eng, a) = (uint8_t)v;
    *psion_place(eng, (uint16_t)(a + 1)) = (uint8_t)(v >> 8);
}


/* The search's frames (engine/search.c) and what the promotion prompt
 * keeps (engine/game.c). */
#define MAX_FRAMES 128
struct frame {
    uint16_t budget, next, move[2];
};
struct prompt {
    uint16_t first;
    uint16_t search_time;
    int to;
    uint8_t piece;
};
#define UNDO_WORDS 4096
#define UNDO_BLOCKS 512

/* The position (see PSION_POS above). */
struct psion_position {
    struct pos_vars posv;
    struct pos_state pstate;
    uint8_t o_board[0x646] __attribute__((aligned(16)));
    uint8_t o_tables[0xD00] __attribute__((aligned(16)));
    struct pieces pieces[2];
    struct scratch scratch;
    /* The writes of 0 to the search board (support/support.h). */
    unsigned long long board_zeros;
};

/* The search (see PSION_SEARCH above). */
struct psion_searcher {
    struct psion_position pos;
    struct state state;
    uint16_t routines[20];
    struct search_vars search;
    struct game_vars game;
    uint8_t user_lists[0x178];
    uint16_t kept[KEPT_WORDS];
    uint16_t history[HISTORY_WORDS];
    uint8_t o_lists[0x1578] __attribute__((aligned(16)));
    uint16_t bounds[22];
    uint16_t sorted[0x16];
    uint16_t roots[0xFE];
    /* engine/makemove.c: the undo stack. */
    uint16_t undo[UNDO_WORDS];
    int nundo;
    int blocks[UNDO_BLOCKS];
    int nblocks;
    /* engine/search.c: the search's frames. */
    struct frame frames[MAX_FRAMES];
    int nframes;
    /* engine/analysis.c: the analysis's handlers. */
    const struct psion_analysis *an;
};

/* All the engine's data (docs/engine.md, "The globals"). */
struct psion_engine {
    struct psion_searcher sr;
    struct loop_vars loopv;
    uint16_t book_path[BOOK_PATH_WORDS];
    struct display_vars display;
    uint8_t text[0x40];
    struct book_vars book;
    uint8_t o_game_board[0x42] __attribute__((aligned(16)));
    uint8_t text_in_use;
    uint8_t o_start_position[0x40] __attribute__((aligned(16)));
    /* engine/views.c: the bytes of Psion's interface the game loop reads. */
    const uint8_t *image;     /* the start-up image the engine was loaded
                                 from (constant): 0358..036F, 0682..06EF,
                                 4038..405F are read from it */
    /* engine/game.c: the game loop's state, the move typed, Psion's move
     * and whether the search found one, the promotion prompt's. */
    int loop_state;
    uint16_t typed;
    uint16_t entry;
    int found;
    struct prompt prompt;
};
PSION_ACCESS unsigned long long *psion_board_zeros_(struct psion_position *eng) { return &eng->board_zeros; }
PSION_ACCESS struct psion_position *psion_pos_of_(struct psion_engine *eng) { return &eng->sr.pos; }
PSION_ACCESS struct psion_position *psion_pos_of_search_(struct psion_searcher *sr) { return &sr->pos; }
PSION_ACCESS struct psion_searcher *psion_search_of_(struct psion_engine *eng) { return &eng->sr; }

PSION_ACCESS struct pos_vars *psion_posv_(struct psion_position *eng) { return &eng->posv; }
PSION_ACCESS struct pos_state *psion_pstate_(struct psion_position *eng) { return &eng->pstate; }
PSION_ACCESS struct loop_vars *psion_loopv_(struct psion_engine *eng) { return &eng->loopv; }
PSION_ACCESS struct state *psion_state_(struct psion_searcher *eng) { return &eng->state; }
PSION_ACCESS uint16_t *psion_routines_(struct psion_searcher *eng) { return eng->routines; }
PSION_ACCESS uint8_t *psion_o_board_(struct psion_position *eng) { return eng->o_board; }
PSION_ACCESS uint8_t *psion_o_tables_(struct psion_position *eng) { return eng->o_tables; }
PSION_ACCESS struct pieces *psion_pieces_(struct psion_position *eng) { return eng->pieces; }
PSION_ACCESS struct search_vars *psion_search_(struct psion_searcher *eng) { return &eng->search; }
PSION_ACCESS struct game_vars *psion_game_(struct psion_searcher *eng) { return &eng->game; }
PSION_ACCESS uint8_t *psion_user_lists_(struct psion_searcher *eng) { return eng->user_lists; }
PSION_ACCESS uint16_t *psion_kept_(struct psion_searcher *eng) { return eng->kept; }
PSION_ACCESS uint16_t *psion_history_(struct psion_searcher *eng) { return eng->history; }
PSION_ACCESS uint8_t *psion_o_lists_(struct psion_searcher *eng) { return eng->o_lists; }
PSION_ACCESS uint16_t *psion_book_path_(struct psion_engine *eng) { return eng->book_path; }
PSION_ACCESS uint16_t *psion_bounds_(struct psion_searcher *eng) { return eng->bounds; }
PSION_ACCESS struct display_vars *psion_display_(struct psion_engine *eng) { return &eng->display; }
PSION_ACCESS uint8_t *psion_text_(struct psion_engine *eng) { return eng->text; }
PSION_ACCESS uint16_t *psion_sorted_(struct psion_searcher *eng) { return eng->sorted; }
PSION_ACCESS struct scratch *psion_scratch_(struct psion_position *eng) { return &eng->scratch; }
PSION_ACCESS struct book_vars *psion_book_(struct psion_engine *eng) { return &eng->book; }
PSION_ACCESS uint8_t *psion_o_game_board_(struct psion_engine *eng) { return eng->o_game_board; }
PSION_ACCESS uint16_t *psion_roots_(struct psion_searcher *eng) { return eng->roots; }
PSION_ACCESS uint8_t *psion_text_in_use_(struct psion_engine *eng) { return &eng->text_in_use; }
PSION_ACCESS uint8_t *psion_o_start_position_(struct psion_engine *eng) { return eng->o_start_position; }

#endif
