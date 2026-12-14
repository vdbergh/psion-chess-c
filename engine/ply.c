/* Per-ply helpers of Richard Lang's search (Psion Chess 2.13, 0259:17BC..
 * 17F2, 195B..19AC, and 19AE..1B1C), rewritten
 * by hand from the lifted code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 *   17BC  a score better than the ply's bound: the new bound, the move
 *         as the ply's killer and as its line (see engine/lines.c); a
 *         C function of the search's (engine/search.c, 1799)
 *   195B  the schedule of the plies for the next iteration: the words at
 *         5A94 (the routine of each ply, see docs/stack.md), from the
 *         iteration's step (5A67) and the table at 0416 (plain C: only
 *         the driver calls it)
 *   1A51  whether the move in DX (DH from, DL to: the low bytes of their
 *         addresses in the word board at 5B00, with the bits 11h for the
 *         special moves) can be played in the position: DX kept and ZF
 *         clear if so, DX = 0 and ZF set if not. For the killers and the
 *         moves of the last line.
 *
 * The string instructions follow the direction flag, as in Lang's code.
 * The memory, the registers and the flags at the return are those of
 * Lang's code. Built with -DPSION_CHECK_HANDWRITTEN, every call runs
 * both versions and compares them (see tools/lift.py).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"



/* jbe and ja, after a cmp */
/* 17BC: a score (minus `score`) better than the bound at `bound_at`:
 * the new bound, and the move at `entry` as the ply's killer (if quiet:
 * neither of the bits 3 of its fourth byte) and, below the ply 11h, as
 * its line, the line of the next ply empty. Returns what Lang's code
 * leaves in BP (the search keeps it): minus the score, or the move, or
 * below the ply 11h the ply. */
uint16_t new_bound(uint16_t score, uint16_t bound_at, uint16_t entry)
{
    uint16_t v = (uint16_t)-score;
    if (v <= bound16(bound_at))
        return v;
    set_bound16(bound_at, v);
    uint16_t ply = PLY2;
    uint16_t move = ENTRY(entry)->move;
    if ((ENTRY(entry)->flags & 0x03) == 0)
        KILLER(ply) = move;
    if ((uint8_t)((uint8_t)ply - 0x11) & 0x80) {
        view_word *line = LINE(ply);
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
void ply_schedule(void)
{
    uint8_t step = STATE->step;
    unsigned p2 = 2;                    /* from the root's (5A94) */
    uint8_t plies = step & 0x1C;
    if (step & 0x03) {
        STATE->sorted_plies = (uint8_t)(plies);
        uint16_t row = (uint16_t)(0x0416 + ((step & 0x03) << 4));
        uint16_t from = (uint16_t)(row - (uint16_t)(plies - 8));
        for (int k = 0; k < 16; k++, p2 += 2) {
            uint16_t w = data16(from);
            from = (uint16_t)(from + 2);
            PLY_ROUTINE(p2) = from <= row ? 0x1633 : w;
        }
        for (int k = 0; k < 3; k++, p2 += 2, from = (uint16_t)(from + 2))
            PLY_ROUTINE(p2) = data16(from);
        return;
    }
    /* 1992 */
    for (int k = 0; k < plies / 2; k++, p2 += 2)
        PLY_ROUTINE(p2) = 0x163A;
    STATE->sorted_plies = (uint8_t)(plies ? 2 : 0);
    PLY_ROUTINE(p2) = 0x1706;
    PLY_ROUTINE(p2 + 2) = 0x1754;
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
static int arrive(uint16_t to, uint8_t dl, uint8_t piece)
{
    uint8_t there = pos8(to);
    if (there == 0)
        return (uint8_t)to == dl;
    if ((uint8_t)to == dl)
        return 0;
    return ((there ^ piece) & 0x80) != 0;
}

/* 1A72: the piece from `from` to `to`, by the table. */
static int by_table(uint16_t from, uint16_t to, uint8_t piece, uint16_t move)
{
    uint8_t dl = (uint8_t)move, dh = (uint8_t)(move >> 8);
    uint16_t t = (uint16_t)(0x055D + to - from);
    uint8_t kinds = data8(t);
    uint8_t sliding = piece & 0x12;
    if (sliding) {
        /* 1ACD: a slider: the squares between empty. */
        if (!(kinds & sliding))
            return 0;
        int16_t step = (int8_t)data8((uint16_t)(t - 1));
        for (uint16_t at = (uint16_t)(from + step);; at = (uint16_t)(at + step)) {
            if (at == to)
                return arrive(to, dl, piece);
            if (pos8(at) != 0)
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
            return arrive(to, dl, piece);
        }
        /* 1AF5: the king: to a square not attacked. */
        uint16_t count = pos16((uint16_t)(to + 0x480));
        if (piece & 0x80)
            count = pos16((uint16_t)(to + 0x300));
        if (count != 0)
            return 0;
        return arrive(to, dl, piece);
    }
    /* 1A89: a pawn: forwards for its side. */
    if (!((data8((uint16_t)(t - 1)) ^ piece) & 0x80))
        return 0;
    if ((uint8_t)to == dl) {
        /* a step straight on, to an empty square */
        if ((kinds & 0x22) != 0x22)
            return 0;
        return pos8(to) == 0;
    }
    /* 1AA3: a capture, or en passant to an empty square */
    if ((kinds & 0x30) != 0x30)
        return 0;
    uint8_t there = pos8(to);
    if (there != 0)
        return ((there ^ piece) & 0x80) != 0;
    if (!((uint8_t)(0x40 + dh) & 0x80))
        return 0;
    uint8_t beside = (uint8_t)((to & 0x0E) + (dh & 0xE0));
    uint16_t last = STATE->last_move;
    if (!((last >> 8) & 0x01))
        return 0;               /* the last move not a double step */
    return (uint8_t)last == beside;
}

/* 19AE: castling: the squares between empty and not attacked, the rook
 * in place and unmoved. */
static int castling(uint16_t from, uint16_t to, uint8_t piece, uint16_t move)
{
    uint8_t dl = (uint8_t)move, dh = (uint8_t)(move >> 8);
    if (dh & 0x10)
        return 0;
    if ((uint8_t)to != dl)
        return 0;
    if (STATE->last_flags & 0x80)
        return 0;               /* in check */
    uint16_t attacks = (piece & 0x80) ? 0x300 : 0x480;
    uint16_t rook;
    if (dl < dh) {
        /* the queen's side */
        if ((pos16((uint16_t)(from - 2)) | pos16((uint16_t)(attacks + from - 2))) != 0 ||
            (uint16_t)(from - 4) != to)
            return 0;
        if ((pos16((uint16_t)(from - 4)) | pos16((uint16_t)(attacks + from - 4))) != 0)
            return 0;
        if (pos16((uint16_t)(from - 6)) != 0)
            return 0;
        rook = (uint16_t)(from - 8);
    } else {
        if ((pos16((uint16_t)(from + 2)) | pos16((uint16_t)(attacks + from + 2))) != 0 ||
            (uint16_t)(from + 4) != to)
            return 0;
        if ((pos16((uint16_t)(from + 4)) | pos16((uint16_t)(attacks + from + 4))) != 0)
            return 0;
        rook = (uint16_t)(from + 6);
    }
    /* 19FC: the rook, unmoved */
    uint8_t code = pos8(rook);
    return code != 0 && (code & 0x35) == 0;
}

/* 1A0F: a special move: castling, or a pawn's double step. */
static int special(uint16_t from, uint8_t piece, uint16_t move)
{
    uint8_t dl = (uint8_t)move, dh = (uint8_t)(move >> 8);
    uint16_t to = (uint16_t)(0x5B00 | (dl & 0xEE));
    if ((piece & 0x3E) == 0)
        return castling(from, to, piece, move);
    if ((piece & 0x28) != 0x28)
        return 0;
    if ((uint8_t)(0x40 + dh) & 0x80)
        return 0;
    uint16_t two = (uint16_t)(from + ((piece & 0x80) ? 0x40 : 0xFFC0));
    uint8_t code = pos8(two);
    if (!psion_parity[code])
        return 0;
    if (code != 0)
        return by_table(from, to, piece, move);
    if (to != two)
        return 0;
    if (dh & 0x10)
        return 0;
    uint16_t between = (uint16_t)(from + (uint16_t)((int16_t)(uint16_t)(two - from) >> 1));
    if (pos8(between) != 0)
        return 0;
    return dl == (uint8_t)to;
}

int move_possible(uint16_t move)
{
    uint8_t dh = (uint8_t)(move >> 8);
    uint16_t from = (uint16_t)(0x5B00 | (dh & 0xEE));
    uint8_t piece = pos8(from);
    if (piece == 0)
        return 0;
    if ((STATE->side ^ piece) & 0x80)
        return 0;
    if ((uint8_t)from != dh)
        return special(from, piece, move);
    return by_table(from, (uint16_t)(0x5B00 | ((uint8_t)move & 0xEE)), piece, move);
}

/* 1A51 with Lang's registers: DX the move, kept if it can be played
 * (ZF clear), else 0 (ZF set). */
uint32_t psion_move_possible(struct psion_regs *r)
{
    if (!move_possible(r->dx))
        r->dx = 0;
    r->cf = 0;
    r->zf = r->dx == 0;
    r->sf = (uint8_t)(r->dx >> 15);
    r->pf = psion_parity[(uint8_t)r->dx];
    return HAND_RET;
}
