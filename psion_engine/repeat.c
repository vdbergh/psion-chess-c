/* Richard Lang's random numbers and test for repetitions (Psion Chess
 * 2.13).
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * - psion_random_next(): the next random number;
 * - psion_repeats(): whether the position after the current ply's move
 *   repeats one, for the search;
 * - repeated_twice(): a second repetition, or 100 plies without an
 *   irreversible move, for the game.
 */
#include "psion_engine.h"
#include "moves.h"
#include "vars_engine.h"

/* Back from the move before *pos in the history of moves (a word each,
 * from-square high, to-square low) until the pieces moved are back where
 * they were, following at most four: each one's original square (low
 * byte) and its square now (high byte), or 1 for none. Walking back, a
 * move whose to-square is a followed piece's square now moves it to the
 * move's from-square; when it is back on its original square it is no
 * longer followed. When none is, the position repeats the one at *pos: 1.
 * 0 at an irreversible move (any of the bits 1111h), or a fifth piece. */
static int pieces_back(struct psion_searcher *sr, uint16_t *pos, uint16_t floor)
{
    uint16_t piece[4] = { 1, 1, 1, 1 };
    for (;;) {
        *pos = (uint16_t)(*pos - 1);
        if (*pos < floor)
            return 0;                   /* other rights before (not Psion's) */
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

/* Whether the position at *pos in the history repeats one since the last
 * irreversible move, with the same side to move (the parity of the history
 * index). Returns 1 for a repetition (*pos at it). */
static int repeats_from(struct psion_searcher *sr, uint16_t *pos, uint8_t parity, uint16_t floor)
{
    do {
        if (!pieces_back(sr, pos, floor))
            return 0;
    } while ((*pos ^ parity) & 1);
    return 1;
}

/* Whether the position after the current ply's move repeats one
 * since the last irreversible move, with the same side to move. */
int psion_repeats(struct psion_engine *eng)
{
    uint16_t pos = (uint16_t)(GAME(eng)->history_end + PLY2(eng) / 2);
    return repeats_from(PSION_SEARCH(eng), &pos, (uint8_t)pos, 0);
}

/* The next random number. */
void psion_random_next(struct psion_engine *eng)
{
    uint16_t x = VARS(eng)->random;
    uint16_t b = (uint16_t)(x + 5);
    b = (uint16_t)((b >> 7 | b << 9) ^ x);
    uint16_t a = (uint16_t)((uint16_t)(x << 5 | x >> 11) - b);
    VARS(eng)->random = (uint16_t)((uint16_t)(x + a));
}

/* Whether the game is drawn: 100 plies without an irreversible
 * move, or the position at the history's end repeated twice before
 * (with the same side to move). */
int repeated_twice(struct psion_searcher *sr)
{
    if (PSTATE(sr)->reversible >= 0x64)
        return 1;
    return repeated_since(sr, 0);
}

int repeated_since(struct psion_searcher *sr, uint16_t floor)
{
    uint16_t pos = GAME(sr)->history_end;
    uint8_t parity = (uint8_t)pos;
    if (!repeats_from(sr, &pos, parity, floor))
        return 0;
    return repeats_from(sr, &pos, parity, floor);
}
