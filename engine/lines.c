/* Richard Lang's tables of the killer moves and of the lines found by the
 * search (Psion Chess 2.13, 0259:15CE..1632 and 163A..1649), rewritten
 * by hand from the lifted code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * AL is the ply times two. The killer of a ply is the word at 6FFE+AL
 * (a quiet move: neither of the bits 3 of its fourth byte); the line of
 * a ply is 9 words at 7090+9*AL, ending in 0, the line of the next ply
 * following at 7090+9*(AL+2). From the ply 11h on only the killer is
 * kept.
 *
 *   15CE  the move at SI as the ply's killer, and as the first move of
 *         its line, followed by the next ply's line (but at the ply 10h)
 *   15FF  the same, with the move alone as the line
 *   163A  1B1D (does the move at SI give check), then DX = the bound at
 *         704A+[7076] (the ply's), AX = [7076]+1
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

static void cmp8(struct psion_regs *r, uint8_t a, uint8_t b)
{
    flags8(r, (uint8_t)(a - b), a < b);
}

static uint16_t add16(struct psion_regs *r, uint16_t a, uint16_t b)
{
    uint32_t s = (uint32_t)a + b;
    flags16(r, (uint16_t)s, s > 0xFFFF);
    return (uint16_t)s;
}

static uint16_t shl16(struct psion_regs *r, uint16_t a)
{
    flags16(r, (uint16_t)(a << 1), a >> 15);
    return (uint16_t)(a << 1);
}

/* The killer: test byte [si+3],3; and if it is a quiet move, the word
 * at SI to 6FFE+AX through REG (DI or BX). */
static void killer(struct psion_regs *r, uint16_t *reg)
{
    uint8_t t = RB(r->si + 3) & 0x03;
    flags8(r, t, 0);
    if (t == 0) {
        *reg = add16(r, 0x6FFE, r->ax);
        WW(*reg, r->dx);
    }
}

/* REG = 7090 + 9*AX */
static void line_of(struct psion_regs *r, uint16_t *reg)
{
    *reg = r->ax;
    *reg = shl16(r, *reg);
    *reg = shl16(r, *reg);
    *reg = shl16(r, *reg);
    *reg = add16(r, *reg, r->ax);
    *reg = add16(r, *reg, 0x7090);
}

/* 1623: from the ply 11h on, the killer alone. */
static uint32_t killer_only(struct psion_regs *r)
{
    uint8_t t = RB(r->si + 3) & 0x03;
    flags8(r, t, 0);
    if (t == 0) {
        r->bx = add16(r, 0x6FFE, r->ax);
        r->dx = RW(r->si);
        WW(r->bx, r->dx);
    }
    return pop(r);
}

/* 15CE */
uint32_t psion_store_line(struct psion_regs *r)
{
    cmp8(r, lo(r->ax), 0x11);
    if (!r->sf)
        return killer_only(r);
    r->dx = RW(r->si);
    killer(r, &r->di);
    line_of(r, &r->di);
    cmp8(r, lo(r->ax), 0x10);
    int last = r->zf;
    int step = r->df ? -2 : 2;
    swap(&r->dx, &r->ax);
    WW(r->di, r->ax);
    r->di = (uint16_t)(r->di + step);
    if (!last) {
        do {
            r->ax = RW(r->di + 0x10);
            WW(r->di, r->ax);
            r->di = (uint16_t)(r->di + step);
            flags16(r, r->ax, 0);
        } while (r->ax != 0);
    }
    swap(&r->dx, &r->ax);
    return pop(r);
}

/* 15FF */
uint32_t psion_store_move(struct psion_regs *r)
{
    cmp8(r, lo(r->ax), 0x11);
    if (!r->sf)
        return killer_only(r);
    r->dx = RW(r->si);
    killer(r, &r->bx);
    line_of(r, &r->bx);
    WW(r->bx, r->dx);
    return pop(r);
}

/* 163A */
uint32_t psion_check_and_bound(struct psion_regs *r)
{
    push(r, 0x163D);
    if (psion_gives_check(r) != 0x163D)
        psion_fault(0x163A, "1B1D returned elsewhere");
    r->bx = 0x704C;
    r->ax = RW(0x7076);
    r->bx = add16(r, r->bx, r->ax);
    r->dx = RW(r->bx - 2);
    r->ax = (uint16_t)(r->ax + 1);
    flags16(r, r->ax, r->cf);
    return pop(r);
}
