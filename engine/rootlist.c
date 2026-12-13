/* Richard Lang's bookkeeping of the root moves and their lines (Psion
 * Chess 2.13, 0259:1166..1243: the entries 1166, 1192, 11A6 and 1213),
 * rewritten by hand from the lifted code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 *   1166  keep the current line (70B4..) in the table at 6E02, 6 bytes
 *         per root move, at the place of the root move at SI
 *   1192  copy the line at DI (up to 5 moves, ending in 0) to 7002
 *   11A6  put the root move at SI first in the root list (from 7078),
 *         with its line; in the iterations whose counter (5A67) has its
 *         low two bits clear, rotate the list instead
 *   1213  1166 and 1192, then a correction of the balance at 5A42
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

/* The string instructions, by the direction flag. */
static int step(const struct psion_regs *r) { return r->df ? -2 : 2; }

static uint16_t lodsw(struct psion_regs *r)
{
    uint16_t v = RW(r->si);
    r->si = (uint16_t)(r->si + step(r));
    return v;
}

static void stosw(struct psion_regs *r)
{
    WW(r->di, r->ax);
    r->di = (uint16_t)(r->di + step(r));
}

static void movsw(struct psion_regs *r)
{
    WW(r->di, RW(r->si));
    r->si = (uint16_t)(r->si + step(r));
    r->di = (uint16_t)(r->di + step(r));
}

static void rep_movsw(struct psion_regs *r)
{
    while (r->cx != 0) {
        movsw(r);
        r->cx = (uint16_t)(r->cx - 1);
    }
}

/* The flags of a 16-bit logical result (CF clear). */
static void flags16(struct psion_regs *r, uint16_t res)
{
    r->cf = 0;
    r->zf = res == 0;
    r->sf = (uint8_t)(res >> 15);
    r->pf = EVEN(res);
}

/* The flags of a 16-bit add or sub. */
static void flags_add(struct psion_regs *r, uint16_t a, uint16_t b)
{
    uint32_t s = (uint32_t)a + b;
    flags16(r, (uint16_t)s);
    r->cf = (uint8_t)(s >> 16);
}

static void flags_sub(struct psion_regs *r, uint16_t a, uint16_t b)
{
    flags16(r, (uint16_t)(a - b));
    r->cf = a < b;
}

/* inc di (CF kept). */
static void inc_di(struct psion_regs *r)
{
    r->di = (uint16_t)(r->di + 1);
    r->zf = r->di == 0;
    r->sf = (uint8_t)(r->di >> 15);
    r->pf = EVEN(r->di);
}

/* 1166 */
uint32_t psion_keep_line(struct psion_regs *r)
{
    r->di = 0x6E02;
    r->ax = RW(0x7078);
    flags_sub(r, r->ax, r->si);
    r->ax = (uint16_t)(r->ax - r->si);
    flags_sub(r, r->ax, 8);
    r->ax = (uint16_t)(r->ax - 8);
    if (r->sf)
        return HAND_RET;                  /* not a root move */
    flags_sub(r, r->ax, 0xA4);
    if (!r->cf && !r->zf)
        return HAND_RET;                  /* beyond the table */
    r->di = (uint16_t)(r->di + 3 * r->ax);
    r->si = 0x70B4;
    r->ax = lodsw(r);
    flags16(r, r->ax);
    if (r->ax == 0) {
        flags_add(r, r->di, 0x0C);
        r->di = (uint16_t)(r->di + 0x0C);
        return HAND_RET;
    }
    stosw(r);
    for (int i = 0; i < 4; i++)
        movsw(r);
    inc_di(r);
    inc_di(r);
    return HAND_RET;
}

/* 1192 */
uint32_t psion_copy_line(struct psion_regs *r)
{
    r->si = r->di;
    r->dx = RW(r->si - 2);
    r->di = 0x7002;
    r->cx = 5;
    for (;;) {
        r->ax = lodsw(r);
        flags16(r, r->ax);
        if (r->ax == 0)
            return HAND_RET;
        stosw(r);
        r->cx = (uint16_t)(r->cx - 1);  /* loop */
        if (r->cx == 0)
            return HAND_RET;
    }
}

/* 11A6 */
uint32_t psion_best_first(struct psion_regs *r)
{
    push(r, r->si);
    r->cx = 0;
    r->di = r->si;
    uint8_t t = RB(0x5A67) & 0x03;
    if (t != 0) {
        uint8_t b = RB(r->si + 3) & 0xFB;
        WB(r->si + 3, b);
        uint16_t move = lodsw(r);
        r->ax = r->bp;
        r->bp = move;
        uint16_t info = lodsw(r);
        r->ax = r->dx;
        r->dx = info;
        r->ax = lodsw(r);
        if (r->ax != 0) {
            /* The moves before it one place down, counting their lines'
             * words in CX. */
            do {
                r->cx = (uint16_t)(r->cx + 6);
                stosw(r);
                movsw(r);
                r->ax = lodsw(r);
            } while (r->ax != 0);
            /* xchg bp,ax; stosw; xchg dx,ax; stosw */
            uint16_t a = r->ax;
            r->ax = r->bp;
            r->bp = a;
            stosw(r);
            a = r->ax;
            r->ax = r->dx;
            r->dx = a;
            stosw(r);
            if (r->cx > 0xF6)
                r->cx = 0xF6;
            /* Their lines one place down too (backwards). */
            r->si = (uint16_t)(0x6DFE + 2 * r->cx);
            r->di = (uint16_t)(r->si + 0x0C);
            r->df = 1;
            rep_movsw(r);
            r->df = 0;
        }
        /* The best line first. */
        r->di = 0x6E00;
        r->si = 0x70A2;
        WW(r->si + 0x12, 0);
        r->cx = 6;
        rep_movsw(r);
        r->si = pop(r);
        uint8_t al = (uint8_t)(r->ax | 0x02);
        r->ax = (uint16_t)((r->ax & 0xFF00) | al);
        r->cf = 0;
        r->zf = al == 0;
        r->sf = al >> 7;
        r->pf = EVEN(al);
        return HAND_RET;
    }
    /* 11F8: find the end of the list (4 bytes per move), then move the
     * entries one place up from the end, backwards. */
    r->si = (uint16_t)(r->si + 4);
    for (;;) {
        r->ax = lodsw(r);
        if (r->ax == 0)
            break;
        r->si = (uint16_t)(r->si + 2);
    }
    r->si = (uint16_t)(r->si - 4);
    r->di = (uint16_t)(r->di + 2);
    r->df = 1;
    {
        uint16_t a = r->si;
        r->si = r->di;
        r->di = a;
    }
    do {
        movsw(r);
        r->ax = lodsw(r);
        stosw(r);
    } while (r->ax != 0);
    r->df = 0;
    flags16(r, 0);
    r->si = pop(r);
    return HAND_RET;
}

/* 1213 */
uint32_t psion_keep_lines(struct psion_regs *r)
{
    push(r, r->si);
    (void)0x1217;
    if (psion_keep_line(r) != HAND_RET)
        psion_fault(0x1213, "1166 returned elsewhere");
    (void)0x121A;
    if (psion_copy_line(r) != HAND_RET)
        psion_fault(0x1213, "1192 returned elsewhere");
    r->si = pop(r);
    r->di = RW(0x7264);
    uint8_t v = RB(r->di) & 0x10;
    flags16(r, v);
    if (v != 0) {
        uint8_t al = RB(0x5A72);
        r->ax = (uint16_t)((r->ax & 0xFF00) | al);
        v = al & 0x20;
        flags16(r, v);
        if (v != 0) {
            v = RB(0x704F) & 0x80;
            flags16(r, v);
            r->sf = v >> 7;
            if (v != 0) {
                uint16_t b = RW(0x5A42);
                flags_add(r, b, 2);
                b = (uint16_t)(b + 2);
                WW(0x5A42, b);
                flags16(r, al);
                r->sf = al >> 7;
                if (al & 0x80) {
                    flags_sub(r, b, 4);
                    WW(0x5A42, b - 4);
                }
            }
        }
    }
    r->ax = 2;
    return HAND_RET;
}
