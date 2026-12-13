/* Richard Lang's per-ply routines of the search (Psion Chess 2.13,
 * 0259:1633..1639 and 17F3..195A, but for 17BC and 17F6, see
 * engine/ply.c), rewritten by hand from the lifted code
 * (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The table at 5A94 holds a routine for each ply (built by 195B, see
 * docs/stack.md, pattern 4). The search calls it after making a move
 * (the move's entry at SI): it evaluates the position (2974; the
 * score in BP, for the side that moved, so -BP for the side to move),
 * compares it with the bounds (DX, the bound at BX, CX, DI) and the
 * move's and position's flags (the entry's fourth byte; 5A71), and
 * decides:
 *   ZF set (AL = 0)           this move is done: unmake, next move
 *   ZF and SF clear (AX = 1)  search deeper
 *   SF set (AL bit 7)         a cutoff
 * and may mark the move (bit 2 of its fourth byte: searched deeper
 * later). Each routine's entry + 3 skips the evaluation; the search uses
 * it (155B) when the evaluation was done already; those entries stay
 * lifted.
 *
 *   1633  evaluate, then deeper
 *   1821  the quiescence of captures: stop at a score beyond DX, else
 *         by the checks and the threats (5A71)
 *   186D  the same, with the extensions of 1895
 *   1895  a margin of 5 (3 without threats) against DX, then of 60
 *         for a check, and of 10-CX
 *   18DA  a margin of 8 against DX and 20 more, by the threats
 *   18FC  a margin of 23 (or 64) against the bound at BX
 *   1919  a margin of 44 against the bound at BX, or CX more
 *   1934  a margin of 96, or CX more
 *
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

static uint16_t neg16(struct psion_regs *r, uint16_t a)
{
    flags16(r, (uint16_t)(0u - a), a != 0);
    return (uint16_t)(0u - a);
}

static uint8_t test8(struct psion_regs *r, uint8_t a, uint8_t b)
{
    flags8(r, a & b, 0);
    return a & b;
}

/* ja after a cmp or sub */
static int above(const struct psion_regs *r) { return !r->cf && !r->zf; }

/* call 2974, returning to ret */
static void evaluate(struct psion_regs *r, uint16_t ret)
{
    push(r, ret);
    if (psion_evaluate(r) != ret)
        psion_fault(ret, "2974 returned elsewhere");
}

/* The decisions. */

/* 1930, 1849, 18F8: deeper (AX = 1). */
static uint32_t deeper(struct psion_regs *r)
{
    r->ax = 0;
    flags16(r, 0, 0);
    r->ax = 1;
    flags16(r, 1, r->cf);
    return pop(r);
}

/* 1916, 194B, 1958, 1817: done (AL = 0). */
static uint32_t done(struct psion_regs *r)
{
    set_lo(&r->ax, 0);
    flags8(r, 0, 0);
    return pop(r);
}

/* 18D7, 17F3: a cutoff (AL bit 7). */
static uint32_t cutoff(struct psion_regs *r)
{
    uint8_t al = (uint8_t)(lo(r->ax) | 0x80);
    set_lo(&r->ax, al);
    flags8(r, al, 0);
    return pop(r);
}

/* 18F4: mark the move, and deeper. */
static uint32_t mark_deeper(struct psion_regs *r)
{
    WB(r->si + 3, (uint8_t)(RB(r->si + 3) | 0x04));
    flags8(r, RB(r->si + 3), 0);
    return deeper(r);
}

/* 183D, 1887: mark the move, and done with AL = 4 (ZF clear). */
static uint32_t mark(struct psion_regs *r)
{
    set_lo(&r->ax, 4);
    uint8_t b = (uint8_t)(RB(r->si + 3) | 4);
    WB(r->si + 3, b);
    flags8(r, b, 0);
    flags8(r, 4, 0);
    return pop(r);
}

/* 1633 */
static uint32_t evaluate_body(struct psion_regs *r)
{
    return deeper(r);
}

uint32_t psion_ply_evaluate(struct psion_regs *r)
{
    evaluate(r, 0x1636);
    return evaluate_body(r);
}

/* 194E: within CX more than DI of the bound at BX, and no threats. */
static uint32_t margin_cx(struct psion_regs *r, uint8_t al)
{
    r->di = add16(r, r->di, r->cx);
    sub16(r, r->di, RW(r->bx));
    if (above(r))
        return deeper(r);
    if (test8(r, al, 0xB8))
        return deeper(r);
    return done(r);
}

/* 1926: within DI of the bound at BX, and none of the flags A8h. */
static uint32_t margin_bp(struct psion_regs *r, uint8_t al)
{
    r->di = add16(r, r->di, r->bp);
    sub16(r, r->di, RW(r->bx));
    if (above(r))
        return deeper(r);
    if (test8(r, al, 0xA8) == 0)
        return done(r);
    return deeper(r);
}

/* 1937 */
static uint32_t margin_96(struct psion_regs *r)
{
    r->di = 0x60;
    uint8_t al = RB(r->si + 3);
    set_lo(&r->ax, al);
    if (test8(r, al, 0x40) == 0)
        return margin_cx(r, al);
    r->di = add16(r, r->di, r->bp);
    sub16(r, r->di, RW(r->bx));
    if (above(r))
        return deeper(r);
    if (test8(r, al, 0xB8))
        return deeper(r);
    return done(r);
}

/* 1934 */
uint32_t psion_ply_margin_96(struct psion_regs *r)
{
    evaluate(r, 0x1937);
    return margin_96(r);
}

/* 1919 */
static uint32_t margin_44(struct psion_regs *r)
{
    r->di = 0x2C;
    uint8_t al = RB(r->si + 3);
    set_lo(&r->ax, al);
    if (test8(r, al, 0x40) == 0)
        return margin_cx(r, al);
    return margin_bp(r, al);
}

uint32_t psion_ply_margin_44(struct psion_regs *r)
{
    evaluate(r, 0x191C);
    return margin_44(r);
}

/* 18FF */
static uint32_t margin_23(struct psion_regs *r)
{
    r->di = 0x17;
    uint8_t al = RB(r->si + 3);
    set_lo(&r->ax, al);
    if (test8(r, al, 0x40))
        return margin_bp(r, al);
    r->di = 0x40;
    r->di = add16(r, r->di, r->bp);
    sub16(r, r->di, RW(r->bx));
    if (above(r))
        return deeper(r);
    if (test8(r, al, 0xA8))
        return deeper(r);
    return done(r);
}

/* 18FC */
uint32_t psion_ply_margin_23(struct psion_regs *r)
{
    evaluate(r, 0x18FF);
    return margin_23(r);
}

static uint32_t by_threats_18cc(struct psion_regs *r, uint8_t al);

/* 18C8: by the threats (AL from 5A71). */
static uint32_t by_threats(struct psion_regs *r, uint8_t al)
{
    if (test8(r, al, 0x08))
        return mark_deeper(r);
    return by_threats_18cc(r, al);
}

/* 18CC */
static uint32_t by_threats_18cc(struct psion_regs *r, uint8_t al)
{
    al &= 0x60;
    set_lo(&r->ax, al);
    flags8(r, al, 0);
    flags8(r, (uint8_t)(al - 0x20), al < 0x20);
    if (al == 0x20 && test8(r, RB(r->si + 3), al))
        return mark_deeper(r);
    return cutoff(r);
}

/* 18DA */
static uint32_t margin_8(struct psion_regs *r)
{
    r->di = 8;
    r->di = sub16(r, r->di, r->bp);
    r->di = sub16(r, r->di, r->dx);
    if (above(r))
        return margin_96(r);
    uint8_t al = RB(0x5A71);
    set_lo(&r->ax, al);
    if (test8(r, al, 0xB8) == 0)
        return cutoff(r);
    if (r->sf)
        return margin_96(r);
    r->di = add16(r, r->di, 0x14);
    if (!r->sf)
        return deeper(r);
    return mark_deeper(r);
}

uint32_t psion_ply_margin_8(struct psion_regs *r)
{
    evaluate(r, 0x18DD);
    return margin_8(r);
}

/* 1898 */
static uint32_t margin_5(struct psion_regs *r)
{
    r->di = 5;
    uint8_t al = RB(0x5A71);
    set_lo(&r->ax, al);
    if (test8(r, al, 0xA8) == 0) {
        r->di = (uint16_t)(r->di - 1);
        flags16(r, r->di, r->cf);
        r->di = (uint16_t)(r->di - 1);
        flags16(r, r->di, r->cf);
    }
    r->di = sub16(r, r->di, r->bp);
    sub16(r, r->di, r->dx);
    if (!above(r)) {
        test8(r, al, 0xC0);
        if (!r->sf)
            return by_threats(r, al);
        if (r->pf) {
            r->di = 0x3C;
            r->di = sub16(r, r->di, r->bp);
            sub16(r, r->di, r->dx);
            if (!above(r))
                return by_threats(r, al);
        }
    }
    /* 18B9 */
    r->di = 0x0A;
    r->di = sub16(r, r->di, r->cx);
    sub16(r, r->di, r->dx);
    if (!above(r)) {
        uint8_t b = (uint8_t)(RB(r->si + 3) | 0x04);
        WB(r->si + 3, b);
        flags8(r, b, 0);
    }
    return margin_23(r);
}

/* 1895 */
uint32_t psion_ply_margin_5(struct psion_regs *r)
{
    evaluate(r, 0x1898);
    return margin_5(r);
}

/* 186D */
static uint32_t quiescence_checks(struct psion_regs *r)
{
    r->bp = neg16(r, r->bp);
    sub16(r, r->bp, r->dx);
    if (above(r)) {
        r->ax = 0x0C;
        return psion_after_move(r);     /* 188F: jmp 17F6 */
    }
    uint8_t al = RB(0x5A71);
    set_lo(&r->ax, al);
    if (test8(r, al, 0x88) == 0)
        return by_threats_18cc(r, al);
    if (test8(r, al, 0x40) == 0)
        return mark(r);
    if (test8(r, RB(r->si + 3), 0x40) == 0)
        return by_threats(r, al);
    return mark(r);
}

uint32_t psion_ply_quiescence_checks(struct psion_regs *r)
{
    evaluate(r, 0x1870);
    return quiescence_checks(r);
}

/* 1821 */
static uint32_t quiescence(struct psion_regs *r)
{
    r->bp = neg16(r, r->bp);
    sub16(r, r->bp, r->dx);
    if (above(r)) {
        /* 184D: the score is beyond DX. */
        uint8_t al = RB(r->si + 3);
        set_lo(&r->ax, al);
        flags8(r, al, 0);
        if (al & 0x80)
            return deeper(r);
        r->bp = neg16(r, r->bp);
        sub16(r, r->bp, RW(r->bx));
        if (above(r))
            return deeper(r);
        if (test8(r, al, 0x08))
            return deeper(r);
        sub16(r, r->di, RW(r->bx));
        if (!above(r))
            return done(r);
        if (test8(r, al, 0x40)) {
            test8(r, RB(r->si), 0x01);
            return pop(r);
        }
        test8(r, al, 0x20);
        return pop(r);
    }
    uint8_t al = (uint8_t)(RB(0x5A71) & 0xF8);
    set_lo(&r->ax, al);
    flags8(r, al, 0);
    if (al == 0)
        return cutoff(r);
    if (al & 0x80) {
        al &= 0x40;
        set_lo(&r->ax, al);
        flags8(r, al, 0);
        if (al)
            return mark(r);
        return deeper(r);
    }
    flags8(r, (uint8_t)(al - 0x40), al < 0x40);
    if (al == 0x40)
        return cutoff(r);
    if (al > 0x40)
        return mark(r);
    flags8(r, (uint8_t)(al - 0x10), al < 0x10);
    if (al != 0x10)
        return deeper(r);
    return mark(r);
}

uint32_t psion_ply_quiescence(struct psion_regs *r)
{
    evaluate(r, 0x1824);
    return quiescence(r);
}

/* The routines at their entry + 3, the evaluation done (the search
 * calls them so at 155B): the address's routine, or 0 if it is not one
 * of these. */
uint32_t (*psion_ply_after_evaluation(uint16_t at))(struct psion_regs *)
{
    switch (at) {
    case 0x1636: return evaluate_body;
    case 0x1824: return quiescence;
    case 0x1870: return quiescence_checks;
    case 0x1898: return margin_5;
    case 0x18DD: return margin_8;
    case 0x18FF: return margin_23;
    case 0x191C: return margin_44;
    case 0x1937: return margin_96;
    }
    return 0;
}

