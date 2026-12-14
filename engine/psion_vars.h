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
