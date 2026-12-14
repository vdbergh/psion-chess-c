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
