/* Per-ply helpers of Richard Lang's search (Psion Chess 2.13, 0259:17BC..
 * 17F2, 17F6..1820 with 183D..1844, 195B..19AC, and 19AE..1B1C), rewritten
 * by hand from the lifted code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 *   17BC  a score (-BP) better than the bound at BX: the new bound, the
 *         move at SI as the ply's killer and as its line (see
 *         engine/lines.c); ZF and SF by CL at the return
 *   17F6  after the search of the move at SI: mark it (bit 2 of its
 *         fourth byte) if AX-CX is at most DX, else AL = 0 or AX = 1 by
 *         the move's flags and the bounds
 *   195B  the schedule of the plies for the next iteration: the words at
 *         5A94 (the routine of each ply, see docs/stack.md), from the
 *         iteration's step (5A67) and the table at 0416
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

#define RB(a) psion_rb((uint16_t)(a))
#define RW(a) psion_rw((uint16_t)(a))
#define WB(a, v) psion_wb((uint16_t)(a), (uint8_t)(v))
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

static void flags8(struct psion_regs *r, uint8_t res, int cf)
{
    r->cf = (uint8_t)cf;
    r->zf = res == 0;
    r->sf = res >> 7;
    r->pf = EVEN(res);
}

static void flags16(struct psion_regs *r, uint16_t res, int cf)
{
    r->cf = (uint8_t)cf;
    r->zf = res == 0;
    r->sf = (uint8_t)(res >> 15);
    r->pf = EVEN(res);
}

static uint16_t add16(struct psion_regs *r, uint16_t a, uint16_t b)
{
    uint32_t s = (uint32_t)a + b;
    flags16(r, (uint16_t)s, s > 0xFFFF);
    return (uint16_t)s;
}

static uint16_t sub16(struct psion_regs *r, uint16_t a, uint16_t b)
{
    flags16(r, (uint16_t)(a - b), a < b);
    return (uint16_t)(a - b);
}

static uint16_t shl16(struct psion_regs *r, uint16_t a)
{
    flags16(r, (uint16_t)(a << 1), a >> 15);
    return (uint16_t)(a << 1);
}

static uint16_t neg16(struct psion_regs *r, uint16_t a)
{
    flags16(r, (uint16_t)(0u - a), a != 0);
    return (uint16_t)(0u - a);
}

/* jbe and ja, after a cmp */
static int below_or_equal(const struct psion_regs *r) { return r->cf || r->zf; }

static int step(const struct psion_regs *r) { return r->df ? -2 : 2; }

static void stosw(struct psion_regs *r)
{
    WW(r->di, r->ax);
    r->di = (uint16_t)(r->di + step(r));
}

static uint16_t lodsw(struct psion_regs *r)
{
    uint16_t v = RW(r->si);
    r->si = (uint16_t)(r->si + step(r));
    return v;
}

/* 17BC */
uint32_t psion_new_bound(struct psion_regs *r)
{
    r->bp = neg16(r, r->bp);
    sub16(r, r->bp, RW(r->bx));
    if (!below_or_equal(r)) {
        WW(r->bx, r->bp);
        r->ax = RW(0x7076);
        r->bp = RW(r->si);
        uint8_t t = RB(r->si + 3) & 0x03;
        flags8(r, t, 0);
        if (t == 0) {
            r->di = add16(r, 0x6FFE, r->ax);
            WW(r->di, r->bp);
        }
        uint8_t al = lo(r->ax);
        flags8(r, (uint8_t)(al - 0x11), al < 0x11);
        if (r->sf) {
            /* The line: the move, then an empty line for the next ply. */
            r->di = r->ax;
            r->di = shl16(r, r->di);
            r->di = shl16(r, r->di);
            r->di = shl16(r, r->di);
            r->di = add16(r, r->di, r->ax);
            r->di = add16(r, r->di, 0x7090);
            uint16_t t2 = r->bp;
            r->bp = r->ax;
            r->ax = t2;
            stosw(r);
            r->ax = 0;
            flags16(r, 0, 0);
            stosw(r);
            WW(r->di + 0x0E, r->ax);
        }
    }
    flags8(r, lo(r->cx), 0);
    return HAND_RET;
}

/* 17F6 */
uint32_t psion_after_move(struct psion_regs *r)
{
    r->ax = sub16(r, r->ax, r->cx);
    sub16(r, r->ax, r->dx);
    if (below_or_equal(r)) {
        /* 183D */
        set_lo(&r->ax, 4);
        uint8_t b = (uint8_t)(RB(r->si + 3) | 4);
        WB(r->si + 3, b);
        flags8(r, b, 0);
        flags8(r, 4, 0);
        return HAND_RET;
    }
    uint8_t al = RB(r->si + 3);
    set_lo(&r->ax, al);
    flags8(r, al, 0);
    if (!(al & 0x80)) {
        sub16(r, r->cx, r->di);
        if (below_or_equal(r))
            r->cx = r->di;
        sub16(r, r->cx, RW(r->bx));
        int low = below_or_equal(r);
        if (!low) {
            al &= 0x70;
            set_lo(&r->ax, al);
            flags8(r, al, 0);
            if (al == 0) {
                r->bp = neg16(r, r->bp);
                sub16(r, r->bp, RW(r->bx));
                low = below_or_equal(r);
            }
        }
        if (low) {
            /* 1817 */
            set_lo(&r->ax, 0);
            flags8(r, 0, 0);
            return HAND_RET;
        }
    }
    /* 181D */
    r->ax = 1;
    flags16(r, 1, 0);
    return HAND_RET;
}

/* 195B */
uint32_t psion_ply_schedule(struct psion_regs *r)
{
    r->di = 0x5A94;
    set_lo(&r->ax, RB(0x5A67));
    r->dx = (uint16_t)(3 & r->ax);
    flags16(r, r->dx, 0);
    if (r->dx != 0) {
        /* 16 plies from the table at 0416, by the step: the routine of
         * the plies beyond the step's end 1633 (the evaluation); then
         * three more words. */
        r->ax &= 0x1C;
        flags16(r, r->ax, 0);
        WB(0x5A66, lo(r->ax));
        push(r, r->si);
        r->si = 0x0416;
        set_lo(&r->cx, 4);
        {
            uint16_t x = r->dx;
            r->dx = (uint16_t)(x << 4);
            flags16(r, r->dx, (x >> 12) & 1);
        }
        r->cx = 0x10;
        r->si = add16(r, r->si, r->dx);
        r->bp = r->si;
        r->ax = sub16(r, r->ax, 8);
        r->si = sub16(r, r->si, r->ax);
        do {
            r->ax = lodsw(r);
            sub16(r, r->si, r->bp);
            if (below_or_equal(r))
                r->ax = 0x1633;
            stosw(r);
            r->cx = (uint16_t)(r->cx - 1);
        } while (r->cx != 0);
        for (int i = 0; i < 3; i++) {
            WW(r->di, RW(r->si));
            r->si = (uint16_t)(r->si + step(r));
            r->di = (uint16_t)(r->di + step(r));
        }
        r->si = pop(r);
        return HAND_RET;
    }
    /* 1992: the step a multiple of 4: that many /2 plies of 163A, then
     * 1706 and 1754. */
    r->ax &= 0x1C;
    flags16(r, r->ax, 0);
    if (r->ax != 0) {
        uint16_t t = r->cx;
        r->cx = r->ax;
        r->ax = t;
        flags16(r, (uint16_t)(r->cx >> 1), r->cx & 1);
        r->cx = (uint16_t)(r->cx >> 1);
        r->ax = 0x163A;
        while (r->cx != 0) {
            stosw(r);
            r->cx = (uint16_t)(r->cx - 1);
        }
        set_lo(&r->ax, 2);
    }
    WB(0x5A66, lo(r->ax));
    r->ax = 0x1706;
    stosw(r);
    r->ax = 0x1754;
    stosw(r);
    return HAND_RET;
}

/* The two ends of 1A51. */
static uint32_t possible(struct psion_regs *r)
{
    flags16(r, r->dx, 0);
    return HAND_RET;
}

static uint32_t impossible(struct psion_regs *r)
{
    r->dx = 0;
    flags16(r, 0, 0);
    return HAND_RET;
}

/* 1B16: a capture: the piece on the square must be the other side's. */
static uint32_t capture(struct psion_regs *r)
{
    uint8_t cl = lo(r->cx) ^ hi(r->cx);
    set_lo(&r->cx, cl);
    if (!(cl & 0x80))
        return impossible(r);
    return possible(r);
}

/* 1B07: at the square BX, CL being 0: empty and the move's to-square, or
 * an enemy piece and not a special to-square. */
static uint32_t arrive(struct psion_regs *r)
{
    uint8_t cl = (uint8_t)(lo(r->cx) | RB(r->bx));
    set_lo(&r->cx, cl);
    if (cl == 0)
        return lo(r->bx) == lo(r->dx) ? possible(r) : impossible(r);
    if (lo(r->bx) == lo(r->dx))
        return impossible(r);
    return capture(r);
}

/* 1A72: the piece CH from BP to BX, by the table at 055C/055D (the step
 * and the pieces that move along it, by the difference of the
 * squares). */
static uint32_t by_table(struct psion_regs *r)
{
    r->di = (uint16_t)(0x055D + r->bx - r->bp);
    uint8_t cl = RB(r->di);
    set_lo(&r->cx, cl);
    uint8_t ch = hi(r->cx);
    uint8_t ah = hi(r->ax) & 0x12;
    set_hi(&r->ax, ah);
    if (ah != 0) {
        /* 1ACD: a slider: the squares between must be empty. */
        cl &= ah;
        set_lo(&r->cx, cl);
        if (cl == 0)
            return impossible(r);
        set_lo(&r->ax, RB(r->di - 1));
        r->di = r->bp;
        r->ax = (uint16_t)(int16_t)(int8_t)lo(r->ax);
        set_lo(&r->cx, 0);
        for (;;) {
            r->di = (uint16_t)(r->di + r->ax);
            if (r->di == r->bx)
                return arrive(r);
            cl = RB(r->di);
            set_lo(&r->cx, cl);
            if (cl != 0)
                return impossible(r);
        }
    }
    if (!(ch & cl))
        return impossible(r);
    if (!(ch & 0x1A)) {
        if (!(ch & 0x01)) {
            /* 1AE6: a knight: any step of the table. */
            cl = RB(r->di - 1);
            set_lo(&r->cx, cl);
            if (cl == 0)
                return arrive(r);
            return impossible(r);
        }
        /* 1AF5: the king: the square not attacked. */
        r->ax = RW(r->bx + 0x480);
        if (ch & 0x80)
            r->ax = RW(r->bx + 0x300);
        if (r->ax != 0)
            return impossible(r);
        set_lo(&r->cx, 0);
        return arrive(r);
    }
    /* 1A89: a pawn: forwards for its side. */
    uint8_t al = (uint8_t)(RB(r->di - 1) ^ ch);
    set_lo(&r->ax, al);
    if (!(al & 0x80))
        return impossible(r);
    if (lo(r->bx) == lo(r->dx)) {
        /* A step straight on, to an empty square. */
        cl = (uint8_t)((cl & 0x22) - 0x22);
        set_lo(&r->cx, cl);
        if (cl != 0)
            return impossible(r);
        cl = RB(r->bx);
        set_lo(&r->cx, cl);
        if (cl != 0)
            return impossible(r);
        return possible(r);
    }
    /* 1AA3: a capture, or en passant on an empty square. */
    cl = (uint8_t)((cl & 0x30) - 0x30);
    set_lo(&r->cx, cl);
    if (cl != 0)
        return impossible(r);
    cl = RB(r->bx);
    set_lo(&r->cx, cl);
    if (cl != 0)
        return capture(r);
    uint8_t dh = hi(r->dx);
    al = (uint8_t)(0x40 + dh);
    set_lo(&r->ax, al);
    if (!(al & 0x80))
        return impossible(r);
    al = 0xE0 & dh;
    set_lo(&r->ax, al);
    set_lo(&r->bx, (uint8_t)((lo(r->bx) & 0x0E) + al));
    r->ax = RW(0x5A6E);
    set_hi(&r->ax, hi(r->ax) & 0x01);
    if (hi(r->ax) == 0)
        return impossible(r);
    if (lo(r->ax) == lo(r->bx))
        return possible(r);
    return impossible(r);
}

/* 19AE: castling: the squares between empty and not attacked, the rook
 * in place and unmoved. */
static uint32_t castling(struct psion_regs *r)
{
    uint8_t dh = hi(r->dx), dl = lo(r->dx);
    if (dh & 0x10)
        return impossible(r);
    if (lo(r->bx) != dl)
        return impossible(r);
    uint8_t al = RB(0x5A71);
    set_lo(&r->ax, al);
    if (al & 0x80)
        return impossible(r);
    r->di = r->si;
    r->si = r->bp;
    r->bp = (hi(r->cx) & 0x80) ? 0x300 : 0x480;
    if (dl < dh) {
        /* Queen side, backwards. */
        r->si = (uint16_t)(r->si - 2);
        r->df = 1;
        int bad = 0;
        r->ax = lodsw(r);
        r->ax |= RW(r->bp + r->si + 2);
        if (r->ax != 0 || r->si != r->bx)
            bad = 1;
        if (!bad) {
            r->ax = lodsw(r);
            r->ax |= RW(r->bp + r->si + 2);
            if (r->ax != 0)
                bad = 1;
        }
        if (!bad) {
            r->ax = lodsw(r);
            if (r->ax != 0)
                bad = 1;
        }
        r->df = 0;
        if (bad) {
            r->si = r->di;
            return impossible(r);
        }
    } else {
        r->si = (uint16_t)(r->si + 2);
        r->ax = lodsw(r);
        r->ax |= RW(r->bp + r->si - 2);
        int bad = r->ax != 0 || r->si != r->bx;
        if (!bad) {
            r->ax = lodsw(r);
            r->ax |= RW(r->bp + r->si - 2);
            bad = r->ax != 0;
        }
        if (bad) {
            r->si = r->di;
            return impossible(r);
        }
    }
    /* 19FC: the rook. */
    al = (uint8_t)(lo(r->ax) | RB(r->si));
    set_lo(&r->ax, al);
    if (al == 0 || (al & 0x35) != 0) {
        if (al != 0)
            set_lo(&r->ax, al & 0x35);
        r->si = r->di;
        return impossible(r);
    }
    set_lo(&r->ax, 0);
    r->si = r->di;
    return possible(r);
}

/* 1A0F: a special move (bits 11h of DH): castling, or a pawn's double
 * step. */
static uint32_t special(struct psion_regs *r)
{
    set_lo(&r->bx, 0xEE & lo(r->dx));
    uint8_t al = 0x3E & hi(r->ax);
    set_lo(&r->ax, al);
    if (al == 0)
        return castling(r);
    al &= 0x28;
    set_lo(&r->ax, al);
    if (al != 0x28)
        return impossible(r);
    uint8_t dh = hi(r->dx);
    al = (uint8_t)(0x40 + dh);
    set_lo(&r->ax, al);
    if (al & 0x80)
        return impossible(r);
    r->di = (hi(r->cx) & 0x80) ? 0x40 : 0xFFC0;
    r->di = (uint16_t)(r->di + r->bp);
    uint8_t cl = RB(r->di);
    set_lo(&r->cx, cl);
    if (!EVEN(cl))
        return impossible(r);
    if (cl != 0)
        return by_table(r);
    if (r->bx != r->di)
        return impossible(r);
    if (dh & 0x10)
        return impossible(r);
    r->di = (uint16_t)(r->di - r->bp);
    r->di = (uint16_t)((int16_t)r->di >> 1);
    r->bp = (uint16_t)(r->bp + r->di);
    cl = RB(r->bp);
    set_lo(&r->cx, cl);
    if (cl != 0)
        return impossible(r);
    if (lo(r->dx) != lo(r->bx))
        return impossible(r);
    return possible(r);
}

/* 1A51 */
uint32_t psion_move_possible(struct psion_regs *r)
{
    r->bx = 0x5B00;
    r->ax = 0x00EE;
    uint8_t dh = hi(r->dx);
    set_lo(&r->ax, (uint8_t)(0xEE & dh));
    set_lo(&r->bx, lo(r->ax));
    uint8_t piece = RB(r->bx);
    set_hi(&r->ax, piece);
    if (piece == 0)
        return impossible(r);
    uint8_t al = (uint8_t)(RB(0x5A72) ^ piece);
    set_lo(&r->ax, al);
    if (al & 0x80)
        return impossible(r);
    set_hi(&r->cx, piece);
    r->bp = r->bx;
    int is_special = lo(r->bx) != dh;
    set_lo(&r->bx, 0xEE);
    if (is_special)
        return special(r);
    set_lo(&r->bx, (uint8_t)(0xEE & lo(r->dx)));
    return by_table(r);
}
