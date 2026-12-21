/* Richard Lang's random numbers, test for repetitions, and the origin of
 * a piece through a list of moves (Psion Chess 2.13, 0259:4186..41A0,
 * 41A1..4206 with 4207..423E, and 4373..438F), rewritten by hand from the
 * lifted code (tools/lift.py).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 *   4186  the next random number: 714E += rol(X,5) - (ror(X+5,7) ^ X),
 *         X = 714E (psion_random_next())
 *   41BC  whether the position repeats: back from a place in the list of
 *         moves made (a word each: from and to), up to the last
 *         irreversible move (any of the bits 1111h), while at most four
 *         pieces have moved and all have come back to where they started
 *         (repeats_from()); a repetition counts with the same side to
 *         move (the parity of the distance, kept at 5A4C)
 *   41B5  41BC from the current ply (7264 + 7076): psion_repeats(), for
 *         the search
 *   41A1  a second repetition (41BC twice), unless 5A73 is 100 or more:
 *         repeated_twice(), for the game loop
 *
 * Readable C with the effects on memory of Lang's code. (Until phase 8
 * the register versions were checked call by call against the lifted
 * code.)
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

/* --- Readable C, for the search and the game loop (the same effects
 *     on memory). --- */

/* The test of 41C0: back from the move before *pos in the history of
 * moves (a word each, from-square high, to-square low), up to the last
 * irreversible move (any of the bits 1111h), following at most four
 * pieces: each one's original square (low byte) and its square now
 * (high byte), or 1 for none. Walking back, a move whose to-square is a
 * followed piece's square now moves it to the move's from-square; when it
 * is back on its original square it is no longer followed. When none is,
 * the position repeats the one at *pos; a repetition counts only with the
 * same side to move (the parity of the history index against parity's:
 * in Lang's code bit 1 of the history's addresses),
 * else the walk goes on. Returns 1 for a repetition (*pos at it). */
static int repeats_from(struct psion_searcher *eng, uint16_t *pos, uint8_t parity)
{
    uint16_t piece[4];
restart:
    piece[0] = piece[1] = piece[2] = piece[3] = 1;
    for (;;) {
        *pos = (uint16_t)(*pos - 1);
        uint16_t move = HIST(eng, *pos);
        if (move & 0x1111)
            return 0;                   /* irreversible */
        uint8_t to = (uint8_t)move, from = (uint8_t)(move >> 8);
        int k;
        for (k = 0; k < 4; k++) {
            if (piece[k] == 1)
                break;                  /* a new piece */
            if (to == (uint8_t)(piece[k] >> 8))
                break;                  /* a followed piece */
            if (k == 3)
                return 0;               /* a fifth piece */
        }
        if (piece[k] == 1) {
            piece[k] = move;
            continue;
        }
        int back = from == (uint8_t)piece[k];
        piece[k] = (uint16_t)(from << 8 | (uint8_t)piece[k]);
        if (!back)
            continue;
        if (k == 0 && piece[1] == 1) {
            /* All pieces back. */
            if (((*pos ^ parity) & 1) == 0)
                return 1;
            goto restart;
        }
        for (int j = k; j < 3; j++)
            piece[j] = piece[j + 1];
        piece[3] = 1;
    }
}

/* 41B5: whether the position after the current ply's move repeats one
 * since the last irreversible move, with the same side to move. */
int psion_repeats(struct psion_engine *eng)
{
    uint16_t pos = (uint16_t)(GAME(eng)->history_end + PLY2(eng) / 2);
    POSV(eng)->parity = (uint8_t)pos;
    return repeats_from(PSION_SEARCH(eng), &pos, (uint8_t)pos);
}

/* 4186: the next random number (714E). */
void psion_random_next(struct psion_engine *eng)
{
    uint16_t x = VARS(eng)->random;
    uint16_t b = (uint16_t)(x + 5);
    b = (uint16_t)((b >> 7 | b << 9) ^ x);
    uint16_t a = (uint16_t)((uint16_t)(x << 5 | x >> 11) - b);
    VARS(eng)->random = (uint16_t)((uint16_t)(x + a));
}

/* 41A1: whether the game is drawn: 100 plies without an irreversible
 * move, or the position at the history's end repeated twice before
 * (with the same side to move). */
int repeated_twice(struct psion_searcher *eng)
{
    if (PSTATE(eng)->reversible >= 0x64)
        return 1;
    uint16_t pos = GAME(eng)->history_end;
    POSV(eng)->parity = (uint8_t)pos;
    if (!repeats_from(PSION_SEARCH(eng), &pos, (uint8_t)pos))
        return 0;
    return repeats_from(PSION_SEARCH(eng), &pos, POSV(eng)->parity);
}
