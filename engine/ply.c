/* Per-ply helpers of Richard Lang's search (Psion Chess 2.13, 0259:17BC..
 * 17F2, 195B..19AC, and 19AE..1B1C), rewritten
 * by hand from the lifted code (tools/lift.py).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 *   17BC  a score better than the ply's bound: the new bound, the move
 *         as the ply's killer and as its line (see engine/lines.c); a
 *         C function of the search's (engine/search.c, 1799)
 *   195B  the schedule of the plies for the next iteration: the words at
 *         5A94 (the routine of each ply, see docs/porting/stack.md), from the
 *         iteration's step (5A67) and the table at 0416 (plain C: only
 *         the driver calls it)
 *   1A51  move_possible(): whether the move (from-square high, to-square
 *         low: the squares' bytes, with the bits 11h for the special
 *         moves) can be played in the position. For the killers and the
 *         move back (engine/makemove.c).
 *
 * Readable C with the effects on memory of Lang's code. (Checked call by
 * call against the lifted code until phase 8.)
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

/* jbe and ja, after a cmp */
/* 17BC: a score (minus `score`) better than the bound BOUND(bound_p2):
 * the new bound, and the move at `entry` as the ply's killer (if quiet:
 * neither of the bits 3 of its fourth byte) and, below the ply 11h, as
 * its line, the line of the next ply empty. Returns what Lang's code
 * leaves in BP (the search keeps it): minus the score, or the move, or
 * below the ply 11h the ply. */
uint16_t new_bound(struct psion_searcher *eng, uint16_t score, uint16_t bound_p2, uint16_t entry)
{
    uint16_t v = (uint16_t)-score;
    if (v <= BOUND(eng, bound_p2))
        return v;
    BOUND(eng, bound_p2) = v;
    uint16_t ply = PLY2(eng);
    uint16_t move = entry_move(eng, entry);
    if ((ENTRY(eng, entry)->flags & 0x03) == 0)
        KILLER(eng, ply) = move;
    if ((uint8_t)((uint8_t)ply - 0x11) & 0x80) {
        uint16_t *line = LINE(eng, ply);
        line[0] = move;
        line[1] = 0;
        line[9] = 0;                    /* the next ply's line */
        return ply;
    }
    return move;
}

/* 195B: the routine of each ply (the words at 5A94) for the next
 * iteration, by its step (5A67). With a step not a multiple of 4: the
 * step's plies (its bits 1Ch, kept at 5A66) from the row of the table
 * at 0416 for the step's low bits, the plies beyond them 1633 (the
 * evaluation), and three more words. Else that many /2 plies of 163A,
 * then 1706 and 1754 (5A66: 2, or 0 without them). */
void ply_schedule(struct psion_searcher *eng)
{
    uint8_t step = STATE(eng)->step;
    unsigned p2 = 2;                    /* from the root's (5A94) */
    uint8_t plies = step & 0x1C;
    if (step & 0x03) {
        STATE(eng)->sorted_plies = (uint8_t)(plies);
        uint16_t row = (uint16_t)(0x0416 + ((step & 0x03) << 4));
        uint16_t from = (uint16_t)(row - (uint16_t)(plies - 8));
        for (int k = 0; k < 16; k++, p2 += 2) {
            uint16_t w = data16(from);
            from = (uint16_t)(from + 2);
            PLY_ROUTINE(eng, p2) = from <= row ? 0x1633 : w;
        }
        for (int k = 0; k < 3; k++, p2 += 2, from = (uint16_t)(from + 2))
            PLY_ROUTINE(eng, p2) = data16(from);
        return;
    }
    /* 1992 */
    for (int k = 0; k < plies / 2; k++, p2 += 2)
        PLY_ROUTINE(eng, p2) = 0x163A;
    STATE(eng)->sorted_plies = (uint8_t)(plies ? 2 : 0);
    PLY_ROUTINE(eng, p2) = 0x1706;
    PLY_ROUTINE(eng, p2 + 2) = 0x1754;
}

/* 1A51: whether the move (DH from, DL to: the low bytes of their
 * squares, with the bits 11h for the special moves) can be played in
 * the position: by the side to move (5A72), along the table at
 * 055C/055D (the step, and the kinds of pieces that move by the
 * squares' difference), to an empty square or onto an enemy piece
 * (bit 0 of DL: a capture), a pawn's moves, castling and the double
 * step. For the killers and the moves of the last line, and the moves
 * back (engine/makemove.c). */

/* 1B07, 1B16: at the square `to`: empty and the move's to square as it
 * is (no capture), or an enemy piece and a capture. */
static int arrive(struct psion_position *eng, int to, uint8_t dl, uint8_t piece)
{
    uint8_t there = CELL(eng, to).piece;
    if (there == 0)
        return (uint8_t)to == dl;
    if ((uint8_t)to == dl)
        return 0;
    return ((there ^ piece) & 0x80) != 0;
}

/* 1A72: the piece from `from` to `to`, by the table. */
static int by_table(struct psion_searcher *eng, int from, int to, uint8_t piece, uint16_t move)
{
    uint8_t dl = (uint8_t)move, dh = (uint8_t)(move >> 8);
    uint16_t t = (uint16_t)(0x055D + to - from);
    uint8_t kinds = data8(t);
    uint8_t sliding = piece & 0x12;
    if (sliding) {
        /* 1ACD: a slider: the squares between empty. */
        if (!(kinds & sliding))
            return 0;
        int step = (int8_t)data8((uint16_t)(t - 1));
        for (int at = from + step;; at += step) {
            if (at == to)
                return arrive(PSION_POS(eng), to, dl, piece);
            if (CELL(eng, at).piece != 0)
                return 0;
        }
    }
    if (!(piece & kinds))
        return 0;
    if (!(piece & 0x1A)) {
        if (!(piece & 0x01)) {
            /* 1AE6: a knight: no step between the squares */
            if (data8((uint16_t)(t - 1)) != 0)
                return 0;
            return arrive(PSION_POS(eng), to, dl, piece);
        }
        /* 1AF5: the king: to a square the other side does not attack. */
        if (att_word(PSION_POS(eng), !(piece & 0x80), to) != 0)
            return 0;
        return arrive(PSION_POS(eng), to, dl, piece);
    }
    /* 1A89: a pawn: forwards for its side. */
    if (!((data8((uint16_t)(t - 1)) ^ piece) & 0x80))
        return 0;
    if ((uint8_t)to == dl) {
        /* a step straight on, to an empty square */
        if ((kinds & 0x22) != 0x22)
            return 0;
        return CELL(eng, to).piece == 0;
    }
    /* 1AA3: a capture, or en passant to an empty square */
    if ((kinds & 0x30) != 0x30)
        return 0;
    uint8_t there = CELL(eng, to).piece;
    if (there != 0)
        return ((there ^ piece) & 0x80) != 0;
    if (!((uint8_t)(0x40 + dh) & 0x80))
        return 0;
    uint8_t beside = (uint8_t)((to & 0x0E) + (dh & 0xE0));
    uint16_t last = emove(&STATE(eng)->last);
    if (!((last >> 8) & 0x01))
        return 0;               /* the last move not a double step */
    return (uint8_t)last == beside;
}

/* 19AE: castling: the squares between empty and not attacked by the
 * other side, the rook in place and unmoved. */
static int castling(struct psion_searcher *eng, int from, int to, uint8_t piece, uint16_t move)
{
    uint8_t dl = (uint8_t)move, dh = (uint8_t)(move >> 8);
    if (dh & 0x10)
        return 0;
    if ((uint8_t)to != dl)
        return 0;
    if (STATE(eng)->last.flags & 0x80)
        return 0;               /* in check */
    int other = !(piece & 0x80);
#define FREE(eng, sq) ((cell_word(PSION_POS(eng), sq) | att_word(PSION_POS(eng), other, sq)) == 0)
    int rook;
    if (dl < dh) {
        /* the queen's side */
        if (!FREE(eng, from - 2) || from - 4 != to)
            return 0;
        if (!FREE(eng, from - 4))
            return 0;
        if (cell_word(PSION_POS(eng), from - 6) != 0)
            return 0;
        rook = from - 8;
    } else {
        if (!FREE(eng, from + 2) || from + 4 != to)
            return 0;
        if (!FREE(eng, from + 4))
            return 0;
        rook = from + 6;
    }
#undef FREE
    /* 19FC: the rook, unmoved */
    uint8_t code = CELL(eng, rook).piece;
    return code != 0 && (code & 0x35) == 0;
}

/* 1A0F: a special move: castling, or a pawn's double step. */
static int special(struct psion_searcher *eng, int from, uint8_t piece, uint16_t move)
{
    uint8_t dl = (uint8_t)move, dh = (uint8_t)(move >> 8);
    int to = dl & 0xEE;
    if ((piece & 0x3E) == 0)
        return castling(PSION_SEARCH(eng), from, to, piece, move);
    if ((piece & 0x28) != 0x28)
        return 0;
    if ((uint8_t)(0x40 + dh) & 0x80)
        return 0;
    int two = from + ((piece & 0x80) ? 0x40 : -0x40);
    uint8_t code = CELL(eng, two).piece;
    if (!psion_parity[code])
        return 0;
    if (code != 0)
        return by_table(PSION_SEARCH(eng), from, to, piece, move);
    if (to != two)
        return 0;
    if (dh & 0x10)
        return 0;
    int between = from + (two - from) / 2;
    if (CELL(eng, between).piece != 0)
        return 0;
    return dl == (uint8_t)to;
}

int move_possible(struct psion_searcher *eng, uint16_t move)
{
    uint8_t dh = (uint8_t)(move >> 8);
    int from = dh & 0xEE;
    uint8_t piece = CELL(eng, from).piece;
    if (piece == 0)
        return 0;
    if ((PSTATE(eng)->side ^ piece) & 0x80)
        return 0;
    if ((uint8_t)from != dh)
        return special(PSION_SEARCH(eng), from, piece, move);
    return by_table(PSION_SEARCH(eng), from, (uint8_t)move & 0xEE, piece, move);
}
