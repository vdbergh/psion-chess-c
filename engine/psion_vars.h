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
#define VIEW(type, at) ((type *)(void *)(psion_mem + (at)))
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

/* The search's per-ply data: arrays indexed by the ply counter (7076, the
 * ply times 2: p2 below; the root is ply 1, p2 = 2), a word per ply. */
#define PLY2           (*VIEW(uint8_t, 0x7076))   /* the ply counter */
#define PLY_ROUTINE(p2) (VIEW(view_word, 0x5A92)[(p2) / 2])  /* the ply's
                                       routine (a code address, 195B) */
#define KILLER(p2)     (VIEW(view_word, 0x6FFE)[(p2) / 2])  /* its killer */
#define BOUND(p2)      (VIEW(view_word, 0x704A)[(p2) / 2])  /* its bound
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

#endif
