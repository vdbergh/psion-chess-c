/* Richard Lang's time per move and the steps of the iterative deepening
 * (Psion Chess 2.13, 0259:0E84..0F45 and 0F46..0FFC), rewritten by hand
 * from the lifted code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 *   0E84  the time used so far by the level's schedule: 7268 = the
 *         level's time per move (the table at 0417, by the level at
 *         725A; 7263) times the moves played less two
 *   0EB1  the time for this move: the moves to the next time control
 *         (by tens), the time left for them, and from it the normal
 *         time (5A78) and the most (5A7A); three quarters of the normal
 *         time for the last move before the control and for a
 *         recapture. With a level of its own (725A negative) none.
 *   0F46  the step of the next iteration (5A67, from the table at
 *         0408 into 714C) from the time used so far (5A7C, 713C)
 *         against the time for the move; AL = 0 (ZF set) to stop
 *   0FD8  the window of the next iteration (704C, 704E, 713A): around
 *         the last score, or open
 *
 * The flags of mul and div are those of the lifter (tools/lift.py):
 * mul sets ZF (by AX) and CF (by DX), div none. The memory, the
 * registers and the flags at the return are those of Lang's code.
 * Built with -DPSION_CHECK_HANDWRITTEN, every call runs both versions
 * and compares them (see tools/lift.py).
 */
#include "psion_engine.h"
#include "handwritten.h"

#define RB(a) psion_rb((uint16_t)(a))
#define RW(a) psion_rw((uint16_t)(a))
#define WB(a, v) psion_wb((uint16_t)(a), (uint8_t)(v))
#define WW(a, v) psion_ww((uint16_t)(a), (uint16_t)(v))

#define EVEN(x) (psion_parity[(uint8_t)(x)])

static uint8_t lo(uint16_t x) { return (uint8_t)x; }
static void set_lo(uint16_t *x, uint8_t v) { *x = (uint16_t)((*x & 0xFF00) | v); }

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

static void swap(uint16_t *a, uint16_t *b)
{
    uint16_t t = *a;
    *a = *b;
    *b = t;
}

/* The flags of results (CF as given). */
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

static uint8_t sub8(struct psion_regs *r, uint8_t a, uint8_t b)
{
    flags8(r, (uint8_t)(a - b), a < b);
    return (uint8_t)(a - b);
}

static uint8_t add8(struct psion_regs *r, uint8_t a, uint8_t b)
{
    unsigned s = (unsigned)a + b;
    flags8(r, (uint8_t)s, s > 0xFF);
    return (uint8_t)s;
}

static uint16_t sub16(struct psion_regs *r, uint16_t a, uint16_t b)
{
    flags16(r, (uint16_t)(a - b), a < b);
    return (uint16_t)(a - b);
}

static uint16_t add16(struct psion_regs *r, uint16_t a, uint16_t b)
{
    uint32_t s = (uint32_t)a + b;
    flags16(r, (uint16_t)s, s > 0xFFFF);
    return (uint16_t)s;
}

static uint16_t shr16(struct psion_regs *r, uint16_t a)
{
    flags16(r, (uint16_t)(a >> 1), a & 1);
    return (uint16_t)(a >> 1);
}

/* inc and dec keep CF. */
static uint16_t inc16(struct psion_regs *r, uint16_t a)
{
    flags16(r, (uint16_t)(a + 1), r->cf);
    return (uint16_t)(a + 1);
}

static uint16_t dec16(struct psion_regs *r, uint16_t a)
{
    flags16(r, (uint16_t)(a - 1), r->cf);
    return (uint16_t)(a - 1);
}

/* jbe: below or equal, after a cmp */
static int below_or_equal(const struct psion_regs *r) { return r->cf || r->zf; }

/* mul with a word: DX:AX = AX * v */
static void mul16(struct psion_regs *r, uint16_t v)
{
    uint32_t t = (uint32_t)r->ax * v;
    r->ax = (uint16_t)t;
    r->dx = (uint16_t)(t >> 16);
    r->zf = r->ax == 0;
    r->cf = r->dx != 0;
}

/* 0E84 */
uint32_t psion_time_used(struct psion_regs *r)
{
    uint8_t level = RB(0x725A);
    set_lo(&r->ax, level);
    flags8(r, level, 0);
    if (!(level & 0x80)) {
        r->ax = level;                          /* cbw */
        r->bx = 0x0417;
        set_lo(&r->ax, RB(r->bx + lo(r->ax)));  /* xlat */
        WB(0x7263, lo(r->ax));
        WW(0x7266, 0x000F);
        swap(&r->bx, &r->ax);
        r->ax = shr16(r, RW(0x7260));
        r->ax = dec16(r, r->ax);
        r->ax = dec16(r, r->ax);
        if (!r->sf) {
            mul16(r, r->bx);
            WW(0x7268, r->ax);
            return HAND_RET;
        }
    }
    r->ax = 0;
    flags16(r, 0, 0);
    WW(0x7268, r->ax);
    return HAND_RET;
}

/* 0EB1 */
uint32_t psion_time_for_move(struct psion_regs *r)
{
    for (;;) {
        r->bx = 0x0417;
        r->cx = shr16(r, RW(0x7260));
        r->ax = 0;
        flags16(r, 0, 0);
        WB(0x5A67, 0);
        uint8_t level = RB(0x725A);
        set_lo(&r->ax, level);
        flags8(r, level, 0);
        if (level & 0x80)
            return HAND_RET;                      /* F43: jmp 0AFD (ret) */
        uint8_t al = RB(r->bx + level);         /* xlat */
        set_lo(&r->ax, al);
        flags8(r, al, 0);
        if (al == 0)
            r->ax = RW(0x7266);
        push(r, r->ax);
        /* The moves to the next time control, by tens (from 20). */
        r->bp = 0x0A;
        r->di = r->bp;
        do {
            r->di = add16(r, r->di, r->bp);
            sub16(r, r->di, r->cx);
        } while (below_or_equal(r));
        r->bp = r->di;
        r->bp = sub16(r, r->bp, r->cx);
        mul16(r, r->di);
        r->ax = sub16(r, r->ax, RW(0x7268));
        if (!r->sf)
            break;
        /* 0EAD: the schedule is behind: count it again (0E84) and
         * start over. */
        r->ax = pop(r);
        (void)0x0EB1;
        if (psion_time_used(r) != HAND_RET)
            psion_fault(0x0EAE, "0E84 returned elsewhere");
    }
    r->dx = 0;
    flags16(r, 0, 0);
    if (r->bp == 0)
        psion_fault(0x0EE7, "division fault");
    {
        uint16_t q = (uint16_t)(r->ax / r->bp);
        r->dx = (uint16_t)(r->ax % r->bp);
        r->ax = q;
    }
    r->dx = pop(r);
    sub16(r, r->ax, r->dx);
    if (below_or_equal(r)) {
        r->cx = r->ax;
        r->cx = shr16(r, r->cx);
        r->cx = shr16(r, r->cx);
        r->ax = sub16(r, r->ax, r->cx);
    }
    /* EF6: the normal time, at most twice the level's. */
    r->cx = r->ax;
    r->dx = add16(r, r->dx, r->dx);
    sub16(r, r->ax, r->dx);
    if (!below_or_equal(r))
        r->ax = r->dx;
    WW(0x5A78, r->ax);
    /* The most: the normal time (before its cap) times the moves to the
     * control plus three, over four; at most three times the normal
     * time. */
    r->bp = add16(r, r->bp, 3);
    swap(&r->cx, &r->ax);
    mul16(r, r->bp);
    r->ax = shr16(r, r->ax);
    r->ax = shr16(r, r->ax);
    r->dx = r->cx;
    r->cx = add16(r, r->cx, r->cx);
    r->cx = add16(r, r->cx, r->dx);
    sub16(r, r->ax, r->cx);
    if (!below_or_equal(r))
        r->ax = r->cx;
    r->ax = inc16(r, r->ax);
    WW(0x5A7A, r->ax);
    r->bp = sub16(r, r->bp, 4);
    if (!r->zf) {
        /* Not the last move before the control: only for a recapture
         * (the move at SI a capture, the one before it not, on the
         * square of 5A6E). */
        uint8_t m = RB(r->si);
        set_lo(&r->ax, m);
        flags8(r, m & 1, 0);
        if (!(m & 1))
            return HAND_RET;
        uint8_t t = RB(r->si - 4) & 1;
        flags8(r, t, 0);
        if (t)
            return HAND_RET;
        sub8(r, RB(0x5A6E), m);
        if (!r->zf)
            return HAND_RET;
    }
    /* F34: three quarters of the normal time (plus one). */
    r->ax = RW(0x5A78);
    r->cx = r->ax;
    r->cx = shr16(r, r->cx);
    r->cx = shr16(r, r->cx);
    r->ax = sub16(r, r->ax, r->cx);
    r->ax = inc16(r, r->ax);
    WW(0x5A78, r->ax);
    return HAND_RET;
}

/* F56: the step in DL; 714C from the table at 0408. Entered with the
 * step in DL and the registers of F56 (after the xchg of F55, if from
 * there). */
static uint32_t set_step(struct psion_regs *r)
{
    WB(0x5A67, lo(r->dx));
    r->bx = 0x0408;
    swap(&r->dx, &r->ax);
    r->ax = shr16(r, r->ax);
    uint8_t al = (uint8_t)(lo(r->ax) & 0x0F);
    set_lo(&r->ax, al);
    flags8(r, al, 0);
    al = RB(r->bx + al);                        /* xlat */
    WB(0x714C, al);
    r->ax = RW(0x704E);
    WW(0x5A76, r->ax);
    al = (uint8_t)(lo(r->ax) | 1);
    set_lo(&r->ax, al);
    flags8(r, al, 0);
    return HAND_RET;
}

/* F6F: no further iteration. */
static uint32_t stop(struct psion_regs *r)
{
    set_lo(&r->ax, 0);
    flags8(r, 0, 0);
    return HAND_RET;
}

/* 0F46 */
uint32_t psion_next_step(struct psion_regs *r)
{
    uint8_t bl = RB(0x5A67);
    set_lo(&r->bx, bl);
    uint8_t al = RB(0x725A);
    set_lo(&r->ax, al);
    flags8(r, al, 0);
    if (al & 0x80) {
        /* A level of its own: one iteration, its step the level. */
        flags8(r, bl, 0);
        if (bl != 0)
            return stop(r);
        swap(&r->dx, &r->ax);
        return set_step(r);
    }
    /* F72 */
    set_lo(&r->dx, 3);
    flags8(r, bl, 0);
    if (bl == 0) {
        /* The first iteration: 3, or 5 from the level 2 on (but not
         * 0Dh). */
        sub8(r, al, 0x0D);
        if (r->zf)
            return set_step(r);
        al = sub8(r, al, 2);
        set_lo(&r->ax, al);
        if (r->sf)
            return set_step(r);
        set_lo(&r->dx, 5);
        return set_step(r);
    }
    /* F84 */
    set_lo(&r->dx, 4);
    sub8(r, al, 0x0D);
    if (!r->zf) {
        r->ax = RW(0x5A7C);
        r->ax = add16(r, r->ax, RW(0x713C));
        r->cx = RW(0x5A78);
        r->cx = shr16(r, r->cx);
        sub16(r, r->ax, r->cx);
        if (!r->cf) {
            /* FC9: half the time used: stop, unless 5A6B says go on
             * (then a step of 2, noted in 5A6C). */
            uint8_t t = RB(0x5A6B) & 0x80;
            flags8(r, t, 0);
            if (t)
                return stop(r);
            set_lo(&r->dx, 2);
            WB(0x5A6C, 2);
        } else {
            /* By the time used against 3/16, then 3/32 of the normal
             * time: steps of 2, 4, or 2 again after step 9. */
            set_lo(&r->dx, 2);
            r->cx = shr16(r, r->cx);
            r->cx = shr16(r, r->cx);
            r->cx = shr16(r, r->cx);
            r->bp = r->cx;
            r->cx = shr16(r, r->cx);
            r->cx = add16(r, r->cx, r->bp);
            sub16(r, r->ax, r->cx);
            if (r->cf) {
                set_lo(&r->dx, 4);
                r->cx = shr16(r, r->cx);
                sub16(r, r->ax, r->cx);
                if (!r->cf) {
                    sub8(r, bl, 9);
                    if (r->zf)
                        set_lo(&r->dx, 2);
                }
            }
        }
    }
    /* FBC: the next step, at most 1Bh. */
    bl = add8(r, bl, lo(r->dx));
    set_lo(&r->bx, bl);
    sub8(r, bl, 0x1B);
    if (!r->cf) {
        bl = 0x1B;
        set_lo(&r->bx, bl);
    }
    set_lo(&r->dx, bl);
    return set_step(r);
}

/* 0FD8 */
uint32_t psion_window(struct psion_regs *r)
{
    r->di = 0x704C;
    int step = r->df ? -2 : 2;
    uint8_t t = RB(0x5A67) & 0x03;
    flags8(r, t, 0);
    if (t != 0) {
        r->ax = add16(r, RW(r->di + 2), 0x14);
        uint16_t x = r->ax;
        r->ax = (uint16_t)(0u - x);
        flags16(r, r->ax, x != 0);
        WW(r->di, r->ax);
        r->di = (uint16_t)(r->di + step);
        x = r->ax;
        r->ax = (uint16_t)(0u - x);
        flags16(r, r->ax, x != 0);
        r->ax = sub16(r, r->ax, 0x28);
    } else {
        r->ax = 0;
        flags16(r, 0, 0);
        WW(r->di, r->ax);
        r->di = (uint16_t)(r->di + step);
        r->ax = 0xF000;
    }
    WW(0x713A, r->ax);
    WW(r->di, r->ax);
    r->di = (uint16_t)(r->di + step);
    return HAND_RET;
}
