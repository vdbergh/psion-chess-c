/* Richard Lang's test whether a side in check has a reply (Psion Chess
 * 2.13, 0259:206B..223C: the entries 206B, 20B2, 2117, 2162, 21BA,
 * 2211 and 223D), rewritten by hand from the lifted code
 * (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * After a move that gives check (its entry in the move list), the
 * search asks whether the side in check can get out of it (for mate):
 *
 *   206B  any reply, trying the ways below in an order that depends on
 *         the check (a double check: only the king)
 *   20B2  a king move to a square that is not attacked (the king is
 *         taken off its square meanwhile, so that it does not block)
 *   2117  taking the checking piece, with a piece that is not pinned,
 *         or with the king if the piece is not defended
 *   21BA  putting a piece between the king and a checking slider
 *   2211  taking a checking pawn en passant
 *   223D  whether a piece that is not pinned can move to a square
 *   2162  whether the piece on a square is pinned to its king
 *
 * The king's square is kept at 5A4C meanwhile. A reply is a move: its
 * from square's low byte in the high byte, its to square's in the low
 * byte (+1 for a capture); 0 for none.
 *
 * Only the search calls 206B (with Lang's registers: the move's entry
 * in SI, the reply in DX and ZF clear if there is one; checked at each
 * call on those and memory).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

#define KING_AT 0x5A4C

/* A walk of the attack test from scratch (its inputs CX and DI only
 * shape what it leaves in registers). */
static struct walk fresh(uint8_t cl)
{
    struct walk w;
    w.cx = cl;
    w.di = 0;
    return w;
}

/* 2162: is the piece on `sq` pinned to its king (at 5A4C)? */
static int pinned(uint16_t sq)
{
    uint16_t king = get16(KING_AT);
    uint16_t line = (uint16_t)(0x055C + (uint16_t)(sq - king));
    int8_t step = (int8_t)data8(line);
    if (step == 0)
        return king == sq;      /* not on a line: the king's square itself */
    uint8_t colour = get8(king);
    /* From the king to the piece: empty squares only. */
    uint16_t at = king;
    for (;;) {
        at = (uint16_t)(at + (uint16_t)(int16_t)step);
        if (at == sq)
            break;
        if (get8(at) != 0)
            return 0;
    }
    /* Beyond it: an enemy piece that moves along this line. */
    uint8_t code = 0;
    do {
        at = (uint16_t)(at + (uint16_t)(int16_t)step);
        code = (uint8_t)(code | get8(at));
    } while (code == 0);
    if (psion_parity[code])
        return 0;
    if (!((colour ^ code) & 0x80))
        return 0;
    return (code & 0x12 & data8((uint16_t)(line + 1))) != 0;
}

/* 20B2: can the king step to a square that is not attacked? Its steps:
 * 2, then the bytes at 067A (ending in 0). */
static uint16_t king_escape(void)
{
    uint16_t king = get16(KING_AT);
    uint16_t piece = get16(king);
    set16(king, 0);             /* the king off its square */
    uint8_t cl = (uint8_t)piece;
    uint16_t steps = 0x067A;
    int8_t step = 2;
    for (;;) {
        uint16_t to = (uint16_t)(king + (uint16_t)(int16_t)step);
        uint8_t there = get8(to);
        int free = there == 0 || (!psion_parity[there] && ((there ^ cl) & 0x80));
        if (free) {
            /* Attacked? The other side's attack table, then its pieces
             * (1B69). */
            uint16_t count = get16((uint16_t)(to + ((cl & 0x80) ? 0x300 : 0x480)));
            if (count == 0) {
                struct walk w = fresh(cl);
                if (!attacked_by_list(get16((cl & 0x80) ? 0x5A48 : 0x5A4A), to, &w)) {
                    /* 2103: the king can go there. */
                    uint16_t move = (uint16_t)((king & 0xFF) << 8 | (to & 0xFF));
                    if (get8(to) != 0)
                        move = (uint16_t)(move + 1);    /* a capture */
                    set16(king, piece);
                    return move;
                }
            }
        }
        step = (int8_t)data8(steps++);
        if (step == 0)
            break;
    }
    set16(king, piece);         /* the king back */
    return 0;
}

/* 2117: can the piece on `sq` (the checking piece) be taken? */
static uint16_t capture_checker(uint16_t sq)
{
    struct walk w = fresh(0);
    if (!attacked_square(sq, &w))
        return 0;
    for (;;) {
        if (!((uint8_t)w.cx & 0x3A)) {
            /* 2137: only the king attacks it: if it is not defended. */
            uint8_t king = w.slot;
            int black = get8(sq) & 0x80;
            uint16_t count = get16((uint16_t)(sq + (black ? 0x480 : 0x300)));
            if (count == 0) {
                struct walk d = fresh((uint8_t)w.cx);
                d.cx = w.cx;
                d.di = w.di;
                if (!attacked_by_list(get16(black ? 0x5A4A : 0x5A48), sq, &d))
                    return (uint16_t)((king << 8 | (sq & 0xFF)) + 1);
            }
            return 0;
        }
        /* An attacker that is not the king: if it is not pinned. */
        uint16_t from = (uint16_t)((sq & 0xFF00) | w.slot);
        if (!pinned(from))
            return (uint16_t)(((from & 0xFF) << 8 | (sq & 0xFF)) + 1);
        if (!attacked_more(sq, &w))
            return 0;
    }
}

/* 2211: a pawn on `at` that can take the checking pawn (on `checker`)
 * en passant, if it moved two squares (its target is the byte at
 * entry+1); `dir` the side's pawn direction. */
static uint16_t en_passant_reply(uint16_t at, uint16_t checker, uint16_t dir, uint16_t entry)
{
    uint8_t code = get8(at);
    if ((code & 0x38) != 0x28)
        return 0;
    if (!((get8(at) ^ (uint8_t)dir) & 0x80))
        return 0;
    if ((uint8_t)(checker + 2 * dir + 1) != get8((uint16_t)(entry + 1)))
        return 0;
    if (pinned(at))
        return 0;
    return (uint16_t)(((at & 0xFF) << 8 | (uint8_t)(checker + dir)) + 1);
}

/* 223D: can a piece that is not pinned move to the square `at`? (dir:
 * the side's pawn direction, its sign bit the side.) First a pawn's step
 * from behind (or double step), then any other piece. */
static uint16_t block(uint16_t at, uint16_t dir)
{
    uint16_t from = (uint16_t)(at - dir);
    uint8_t code = get8(from);
    int pawn = 0;
    uint8_t dh = 0;
    if (!psion_parity[code]) {
        if ((code & 0x28) == 0x28) {
            dh = (uint8_t)from;
            pawn = 1;
        }
    } else {
        /* 225F: an empty square: a pawn two squares behind, on its
         * second rank. */
        from = (uint16_t)(from - dir);
        if (!((uint8_t)((uint8_t)from + 0x40) & 0x80)) {
            code = get8(from);
            if (!psion_parity[code]) {
                dh = (uint8_t)((uint8_t)from + 1);
                if ((code & 0x28) == 0x28)
                    pawn = 1;
            }
        }
    }
    if (pawn && ((get8(from) ^ (uint8_t)dir) & 0x80) && !pinned(from))
        return (uint16_t)(dh << 8 | (at & 0xFF));
    /* 2277: the side's other pieces that attack the square. */
    struct walk w = fresh((uint8_t)(dir & 0x80));
    w.cx = (uint16_t)((dir & 0xFF00) | (dir & 0x80));
    if (!attacked_by_side(at, (dir & 0x80) != 0, &w))
        return 0;
    for (;;) {
        uint16_t sq = (uint16_t)((at & 0xFF00) | w.slot);
        if ((get8(sq) & 0x28) != 0x28 && !pinned(sq))
            return (uint16_t)((sq & 0xFF) << 8 | (at & 0xFF));
        if (!attacked_more(at, &w))
            return 0;
    }
}

/* 21BA: can a piece be put between the king and the checking piece (on
 * the move's target, entry+2)? */
static uint16_t interpose(uint16_t entry)
{
    uint16_t king = get16(KING_AT);
    uint16_t checker = (uint16_t)(0x5B00 | (0xEE & get8((uint16_t)(entry + 2))));
    int8_t step = (int8_t)data8((uint16_t)(0x055C + (uint16_t)(checker - king)));
    if (step == 0)
        return 0;               /* not on a line */
    uint16_t dir = (get8(king) & 0x80) ? 0x0020 : 0xFFE0;
    uint16_t at = (uint16_t)(king + (uint16_t)(int16_t)step);
    if (get8(at) == 0) {
        /* The squares between: can a piece go there? */
        do {
            uint16_t move = block(at, dir);
            if (move)
                return move;
            at = (uint16_t)(at + (uint16_t)(int16_t)step);
        } while (get8(at) == 0);
        return 0;
    }
    /* 21FA: the checking piece is next to the king: a pawn may be taken
     * en passant. */
    if ((get8(at) & 0x28) != 0x28)
        return 0;
    uint16_t move = en_passant_reply((uint16_t)(at + 2), at, dir, entry);
    if (move)
        return move;
    return en_passant_reply((uint16_t)(at - 2), at, dir, entry);
}

/* 206B: after the move at `entry`, which gives check, a reply of the
 * side in check, or 0. */
uint16_t check_reply(uint16_t entry)
{
    uint16_t king = get16(0x67DE);
    if (!(get8(V_SIDE) & 0x80))
        king = (uint16_t)((king & 0xFF00) | get8(0x675E));
    set16(KING_AT, king);
    uint16_t cx = get16((uint16_t)(entry + 2));
    if (cx & 0x01)
        return king_escape();   /* a double check */
    uint16_t checker = (uint16_t)((king & 0xFF00) | (cx & 0xEE));
    uint16_t move;
    if ((uint8_t)(cx >> 8) & 0x40) {
        /* The checking piece first: take it, then the king, then
         * between. */
        if ((move = capture_checker(checker)) != 0)
            return move;
        if ((move = king_escape()) != 0)
            return move;
        return interpose(entry);
    }
    if ((move = king_escape()) != 0)
        return move;
    if ((move = interpose(entry)) != 0)
        return move;
    return capture_checker((uint16_t)(0x5B00 | (0xEE & get8((uint16_t)(entry + 2)))));
}

/* 206B with Lang's registers: SI the move's entry; DX the reply, ZF
 * clear if there is one. */
uint32_t psion_check_reply(struct psion_regs *r)
{
    uint16_t move = check_reply(r->si);
    if (move)
        r->dx = move;
    r->zf = move == 0;
    return HAND_RET;
}
