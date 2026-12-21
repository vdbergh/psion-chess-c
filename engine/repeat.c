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
#include "moves.h"
#include "vars_engine.h"

/* --- Readable C, for the search and the game loop (the same effects
 *     on memory). --- */

/* Back from the move before *pos in the history of moves (a word each,
 * from-square high, to-square low) until the pieces moved are back where
 * they were, following at most four: each one's original square (low
 * byte) and its square now (high byte), or 1 for none. Walking back, a
 * move whose to-square is a followed piece's square now moves it to the
 * move's from-square; when it is back on its original square it is no
 * longer followed. When none is, the position repeats the one at *pos: 1.
 * 0 at an irreversible move (any of the bits 1111h), or a fifth piece. */
static int pieces_back(struct psion_searcher *sr, uint16_t *pos)
{
    uint16_t piece[4] = { 1, 1, 1, 1 };
    for (;;) {
        *pos = (uint16_t)(*pos - 1);
        uint16_t move = HIST(sr, *pos);
        if (move & 0x1111)
            return 0;                   /* irreversible */
        uint8_t to = (uint8_t)move, from = (uint8_t)(move >> 8);
        int k = 0;
        while (k < 4 && piece[k] != 1 && to != (uint8_t)(piece[k] >> 8))
            k++;
        if (k == 4)
            return 0;                   /* a fifth piece */
        if (piece[k] == 1) {
            piece[k] = move;            /* a new piece */
            continue;
        }
        piece[k] = (uint16_t)(from << 8 | (uint8_t)piece[k]);
        if (from != (uint8_t)piece[k])
            continue;
        /* This one is back: the others move up. */
        for (int j = k; j < 3; j++)
            piece[j] = piece[j + 1];
        piece[3] = 1;
        if (piece[0] == 1)
            return 1;
    }
}

/* The test of 41C0: whether the position at *pos in the history repeats
 * one since the last irreversible move, with the same side to move (the
 * parity of the history index against parity's: in Lang's code bit 1 of
 * the history's addresses). Returns 1 for a repetition (*pos at it). */
static int repeats_from(struct psion_searcher *sr, uint16_t *pos, uint8_t parity)
{
    do {
        if (!pieces_back(sr, pos))
            return 0;
    } while ((*pos ^ parity) & 1);
    return 1;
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
int repeated_twice(struct psion_searcher *sr)
{
    if (PSTATE(sr)->reversible >= 0x64)
        return 1;
    uint16_t pos = GAME(sr)->history_end;
    POSV(sr)->parity = (uint8_t)pos;
    if (!repeats_from(sr, &pos, (uint8_t)pos))
        return 0;
    return repeats_from(sr, &pos, POSV(sr)->parity);
}
