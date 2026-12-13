/* Richard Lang's test whether a side in check has a reply (Psion Chess
 * 2.13, 0259:206B..223C: the entries 206B, 20B2, 2117, 2162, 21BA,
 * 2211 and 223D), rewritten by hand from the lifted code
 * (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * After a move that gives check (its entry in the move list at SI), the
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
 *   2162  whether the piece at BX is pinned to its king
 *
 * The king's square is kept at 5A4C meanwhile. A reply is found when ZF
 * is clear on return, with DX the move (DH from, DL to).
 *
 * The memory, the registers and the flags at the return are those of
 * Lang's code. Built with -DPSION_CHECK_HANDWRITTEN, every call runs
 * both versions and compares them (see tools/lift.py).
 */
#include "psion_engine.h"
#include "handwritten.h"

#define RB(a) psion_rb((uint16_t)(a))
#define RW(a) psion_rw((uint16_t)(a))
#define WW(a, v) psion_ww((uint16_t)(a), (uint16_t)(v))

#define EVEN(x) (psion_parity[(uint8_t)(x)])

static uint8_t lo(uint16_t x) { return (uint8_t)x; }
static uint8_t hi(uint16_t x) { return (uint8_t)(x >> 8); }
static void set_lo(uint16_t *x, uint8_t v) { *x = (uint16_t)((*x & 0xFF00) | v); }
static void set_hi(uint16_t *x, uint8_t v) { *x = (uint16_t)((*x & 0x00FF) | v << 8); }

static void push(struct psion_regs *r, uint16_t v)
{
    r->sp = (uint16_t)(r->sp - 2);
    WW(r->sp, v);
}

static uint16_t pop(struct psion_regs *r)
{
    uint16_t v = RW(r->sp);
    r->sp = (uint16_t)(r->sp + 2);
    return v;
}

static uint32_t ret(struct psion_regs *r)
{
    return HAND_RET;
}

/* The flags of an 8- or 16-bit result (CF clear: or, and, xor, sub of
 * equal values). */
static void flags8(struct psion_regs *r, uint8_t res)
{
    r->cf = 0;
    r->zf = res == 0;
    r->sf = res >> 7;
    r->pf = EVEN(res);
}

static void flags16(struct psion_regs *r, uint16_t res)
{
    r->cf = 0;
    r->zf = res == 0;
    r->sf = (uint8_t)(res >> 15);
    r->pf = EVEN(res);
}

/* inc dx: CF kept. */
static void inc_dx(struct psion_regs *r)
{
    r->dx = (uint16_t)(r->dx + 1);
    r->zf = r->dx == 0;
    r->sf = (uint8_t)(r->dx >> 15);
    r->pf = EVEN(r->dx);
}

/* A near call to a hand-written routine, returning to `back`. */
static void call(struct psion_regs *r, uint16_t back, uint32_t (*f)(struct psion_regs *))
{
    (void)back;
    if (f(r) != HAND_RET)
        psion_fault(back, "routine returned elsewhere");
}

/* 2162: is the piece at BX pinned to its king (at 5A4C)? ZF set if so.
 * AX, CX, DI and BP are kept. */
uint32_t psion_pinned(struct psion_regs *r)
{
    push(r, r->ax);
    push(r, r->cx);
    push(r, r->di);
    r->ax = RW(0x5A4C);
    r->cx = (uint16_t)(r->bx - r->ax);
    r->di = (uint16_t)(0x055C + r->cx);
    uint8_t cl = RB(r->di);
    set_lo(&r->cx, cl);
    if (cl == 0) {
        /* Not on a line with the king: pinned only if it is the king's
         * square itself. */
        if (r->ax == r->bx)
            goto pinned;
        goto free;
    }
    push(r, r->bp);
    r->bp = r->bx;
    {
        uint16_t t = r->bx;
        r->bx = r->ax;          /* the king */
        r->ax = t;
        t = r->cx;
        r->cx = r->ax;
        r->ax = t;
    }
    r->ax = (uint16_t)(int16_t)(int8_t)lo(r->ax);   /* the step */
    set_lo(&r->cx, 0);
    set_hi(&r->cx, RB(r->bx));  /* the king's colour */
    /* From the king to the piece: empty squares only. */
    for (;;) {
        r->bx = (uint16_t)(r->bx + r->ax);
        if (r->bx == r->bp)
            break;
        set_lo(&r->cx, RB(r->bx));
        if (lo(r->cx) != 0)
            goto not_pinned;
    }
    /* Beyond it: an enemy piece that moves along this line. */
    do {
        r->bx = (uint16_t)(r->bx + r->ax);
        set_lo(&r->cx, (uint8_t)(lo(r->cx) | RB(r->bx)));
    } while (lo(r->cx) == 0);
    if (EVEN(lo(r->cx)))
        goto not_pinned;
    set_hi(&r->cx, hi(r->cx) ^ lo(r->cx));
    if (!(hi(r->cx) & 0x80))
        goto not_pinned;
    set_lo(&r->cx, (uint8_t)(lo(r->cx) & 0x12 & RB(r->di + 1)));
    if (lo(r->cx) == 0)
        goto not_pinned;
    {
        uint16_t t = r->bp;
        r->bp = r->bx;
        r->bx = t;
    }
    r->bp = pop(r);
pinned:
    set_lo(&r->ax, 0);
    flags8(r, 0);
    r->di = pop(r);
    r->cx = pop(r);
    r->ax = pop(r);
    return ret(r);
not_pinned:
    {
        uint16_t t = r->bp;
        r->bp = r->bx;
        r->bx = t;
    }
    r->bp = pop(r);
free:
    r->ax = 1;                  /* sub ax,ax; inc ax */
    r->cf = 0;
    r->zf = 0;
    r->sf = 0;
    r->pf = EVEN(1);
    r->di = pop(r);
    r->cx = pop(r);
    r->ax = pop(r);
    return ret(r);
}

/* 20B2: can the king (at 5A4C) step to a square that is not attacked?
 * Its steps: 2, then the bytes at 067A (ending in 0). */
uint32_t psion_king_escape(struct psion_regs *r)
{
    r->di = 0x067A;
    r->bx = RW(0x5A4C);
    r->bp = RW(r->bx);
    WW(r->bx, 0);               /* the king off its square */
    r->cx = r->bp;
    set_lo(&r->ax, 0x02);
    for (;;) {
        push(r, r->di);
        r->ax = (uint16_t)(int16_t)(int8_t)lo(r->ax);
        r->bx = (uint16_t)(r->bx + r->ax);
        uint8_t al = RB(r->bx);
        set_lo(&r->ax, al);
        int free = 0;
        if (al == 0) {
            free = 1;           /* empty */
        } else if (!EVEN(al)) {
            al ^= lo(r->cx);
            set_lo(&r->ax, al);
            free = (al & 0x80) != 0;    /* an enemy piece */
        }
        if (free) {
            /* Attacked? The other side's attack table, then its pieces
             * (1B69). */
            uint16_t list;
            if (lo(r->cx) & 0x80) {
                r->ax = RW(r->bx + 0x300);
                list = 0x5A48;
            } else {
                r->ax = RW(r->bx + 0x480);
                list = 0x5A4A;
            }
            if (r->ax == 0) {
                r->ax = RW(list);
                call(r, 0x20F0, psion_attacked_list);
                if (r->zf) {
                    /* 2103: the king can go there. */
                    r->di = pop(r);
                    uint8_t there = RB(r->bx);
                    set_lo(&r->dx, lo(r->bx));
                    if (there != 0)
                        r->dx = (uint16_t)(r->dx + 1);  /* a capture */
                    r->bx = RW(0x5A4C);
                    set_hi(&r->dx, lo(r->bx));
                    WW(r->bx, r->bp);
                    flags16(r, r->dx);
                    return ret(r);
                }
                r->cx = r->bp;
            }
        }
        r->di = pop(r);
        r->bx = RW(0x5A4C);
        al = RB(r->di);
        r->di = (uint16_t)(r->di + 1);
        set_lo(&r->ax, al);
        if (al == 0)
            break;
    }
    WW(r->bx, r->bp);           /* the king back */
    flags8(r, 0);
    return ret(r);
}

/* 2117: can the piece on the square AX (the checking piece) be taken? */
uint32_t psion_capture_checker(struct psion_regs *r)
{
    call(r, 0x211A, psion_attacked);
    if (r->zf)
        return ret(r);
    for (;;) {
        if (!(lo(r->cx) & 0x3A)) {
            /* 2137: only the king attacks it: if it is not defended. */
            set_hi(&r->dx, lo(r->dx));
            int defended;
            if (RB(r->bx) & 0x80) {
                r->ax = RW(r->bx + 0x480);
                defended = r->ax != 0;
                if (!defended)
                    r->ax = RW(0x5A4A);
            } else {
                r->ax = RW(r->bx + 0x300);
                defended = r->ax != 0;
                if (!defended)
                    r->ax = RW(0x5A48);
            }
            if (!defended) {
                call(r, 0x2159, psion_attacked_list);
                if (r->zf) {   /* not defended by its side */
                    set_lo(&r->dx, lo(r->bx));
                    inc_dx(r);
                    return ret(r);
                }
            }
            r->ax = 0;
            flags16(r, 0);
            return ret(r);
        }
        /* An attacker that is not the king: if it is not pinned. */
        push(r, r->bx);
        set_lo(&r->bx, lo(r->dx));
        call(r, 0x2127, psion_pinned);
        if (!r->zf) {
            set_hi(&r->dx, lo(r->bx));
            r->bx = pop(r);
            set_lo(&r->dx, lo(r->bx));
            inc_dx(r);
            return ret(r);
        }
        r->bx = pop(r);
        call(r, 0x212D, psion_attacked_more);
        if (r->zf)
            return ret(r);
    }
}

/* 2211: a pawn at BX that can take the checking pawn (DX) en passant,
 * if it moved two squares (its target is the byte at [si+1]). */
uint32_t psion_en_passant_reply(struct psion_regs *r)
{
    uint8_t al = RB(r->bx) & 0x38;
    set_lo(&r->ax, al);
    if (al == 0x28) {
        al = RB(r->bx) ^ lo(r->cx);
        set_lo(&r->ax, al);
        if (al & 0x80) {
            r->ax = (uint16_t)(r->dx + r->cx + r->cx + 1);
            if (lo(r->ax) == RB(r->si + 1)) {
                call(r, 0x222E, psion_pinned);
                if (!r->zf) {
                    r->ax = (uint16_t)(r->dx + r->cx);
                    set_lo(&r->dx, lo(r->ax));
                    set_hi(&r->dx, lo(r->bx));
                    inc_dx(r);
                    return ret(r);
                }
            }
        }
    }
    set_lo(&r->ax, 0);
    flags8(r, 0);
    return ret(r);
}

/* 223D: can a piece that is not pinned move to the square BX - CX? (CX:
 * the direction of the side's pawns, its sign bit the side.) First a
 * pawn's step from behind (or double step), then any other piece. */
uint32_t psion_block(struct psion_regs *r)
{
    push(r, r->bx);
    r->bx = (uint16_t)(r->bx - r->cx);
    uint8_t al = RB(r->bx);
    set_lo(&r->ax, al);
    int pawn = 0;
    if (!EVEN(al)) {
        al &= 0x28;
        set_lo(&r->ax, al);
        if (al == 0x28) {
            set_hi(&r->dx, lo(r->bx));
            pawn = 1;
        }
    } else {
        /* 225F: an empty square: a pawn two squares behind, on its
         * second rank. */
        r->bx = (uint16_t)(r->bx - r->cx);
        r->ax = r->bx;
        set_lo(&r->ax, (uint8_t)(lo(r->ax) + 0x40));
        if (!(lo(r->ax) & 0x80)) {
            al = RB(r->bx);
            set_lo(&r->ax, al);
            if (!EVEN(al)) {
                set_hi(&r->dx, (uint8_t)(lo(r->bx) + 1));
                al &= 0x28;
                set_lo(&r->ax, al);
                if (al == 0x28)
                    pawn = 1;
            }
        }
    }
    if (pawn) {
        /* 224E */
        al = RB(r->bx) ^ lo(r->cx);
        set_lo(&r->ax, al);
        if (al & 0x80) {
            call(r, 0x2257, psion_pinned);
            if (!r->zf) {
                r->bx = pop(r);
                set_lo(&r->dx, lo(r->bx));
                flags16(r, r->dx);
                return ret(r);
            }
        }
    }
    /* 2277: the side's other pieces that attack the square. */
    r->bx = pop(r);
    set_lo(&r->cx, lo(r->cx) & 0x80);
    flags8(r, lo(r->cx));
    call(r, 0x227E, psion_attacked_side);
    if (r->zf)
        return ret(r);
    for (;;) {
        push(r, r->bx);
        set_lo(&r->bx, lo(r->dx));
        uint8_t dl = (uint8_t)(0x28 & RB(r->bx));
        set_lo(&r->dx, dl);
        if (dl == 0x28) {
            r->zf = 1;          /* a pawn does not move like this */
        } else {
            call(r, 0x228F, psion_pinned);
            set_hi(&r->dx, lo(r->bx));
        }
        r->bx = pop(r);
        if (!r->zf) {
            set_lo(&r->dx, lo(r->bx));
            flags16(r, r->dx);
            return ret(r);
        }
        call(r, 0x2297, psion_attacked_more);
        if (r->zf)
            return ret(r);
    }
}

/* 21BA: can a piece be put between the king (5A4C) and the checking
 * piece (on the move's target, [si+2])? */
uint32_t psion_interpose(struct psion_regs *r)
{
    r->ax = RW(0x5A4C);
    r->bx = 0x5BEE;
    set_lo(&r->bx, lo(r->bx) & RB(r->si + 2));
    r->cx = (uint16_t)(r->bx - r->ax);
    {
        uint16_t t = r->bx;
        r->bx = r->ax;          /* the king */
        r->ax = t;
    }
    r->di = (uint16_t)(0x055C + r->cx);
    uint8_t al = RB(r->di);
    set_lo(&r->ax, al);
    if (al == 0) {
        flags8(r, 0);           /* not on a line: no */
        return ret(r);
    }
    /* CX: the side's pawn direction, from the king's colour. */
    r->cx = (RB(r->bx) & 0x80) ? 0x20 : (uint16_t)-0x20;
    r->ax = (uint16_t)(int16_t)(int8_t)al;
    r->bx = (uint16_t)(r->bx + r->ax);
    uint8_t dl = RB(r->bx);
    set_lo(&r->dx, dl);
    if (dl == 0) {
        /* The squares between: can a piece go there? */
        for (;;) {
            push(r, r->ax);
            push(r, r->cx);
            call(r, 0x21EB, psion_block);
            r->cx = pop(r);
            r->ax = pop(r);
            if (!r->zf)
                return ret(r);
            r->bx = (uint16_t)(r->bx + r->ax);
            dl = RB(r->bx);
            set_lo(&r->dx, dl);
            if (dl != 0)
                break;
        }
        set_lo(&r->ax, 0);
        flags8(r, 0);
        return ret(r);
    }
    /* 21FA: the checking piece is next to the king: a pawn may be taken
     * en passant. */
    al = 0x28 & dl;
    set_lo(&r->ax, al);
    if (al != 0x28) {
        set_lo(&r->ax, 0);
        flags8(r, 0);
        return ret(r);
    }
    r->dx = r->bx;
    r->bx = (uint16_t)(r->bx + 2);
    call(r, 0x220C, psion_en_passant_reply);
    if (!r->zf)
        return ret(r);
    r->bx = (uint16_t)(r->bx - 4);
    return psion_en_passant_reply(r);   /* falls into 2211 */
}

/* 206B: after the move at SI, which gives check, has the side in check a
 * reply? */
uint32_t psion_check_reply(struct psion_regs *r)
{
    r->ax = RW(0x67DE);
    if (!(RB(0x5A72) & 0x80))
        set_lo(&r->ax, RB(0x675E));
    WW(0x5A4C, r->ax);          /* the king in check */
    r->cx = RW(r->si + 2);
    if (lo(r->cx) & 0x01)
        return psion_king_escape(r);    /* a double check */
    set_hi(&r->cx, (uint8_t)(hi(r->cx) + hi(r->cx)));
    if (hi(r->cx) & 0x80) {
        /* The checking piece first: take it, then the king, then
         * between. */
        set_lo(&r->ax, (uint8_t)(0xEE & lo(r->cx)));
        call(r, 0x208E, psion_capture_checker);
        if (!r->zf)
            return ret(r);
        call(r, 0x2093, psion_king_escape);
        if (!r->zf)
            return ret(r);
        call(r, 0x2098, psion_interpose);
        return ret(r);
    }
    call(r, 0x209F, psion_king_escape);
    if (!r->zf)
        return ret(r);
    call(r, 0x20A4, psion_interpose);
    if (!r->zf)
        return ret(r);
    r->ax = 0x5BEE;
    set_lo(&r->ax, (uint8_t)(lo(r->ax) & RB(r->si + 2)));
    call(r, 0x20AF, psion_capture_checker);
    return ret(r);
}
