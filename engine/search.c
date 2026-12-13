/* Richard Lang's search (Psion Chess 2.13, 0259:0D92..0E83), rewritten by
 * hand from the lifted code (engine/lifted.c). See docs/stack.md,
 * pattern 4.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 *   0D92  the sub-search: each move of the list ending at SI (4 bytes a
 *         move, backwards to a 0 word) is made and given to the ply's
 *         routine ([5A92+ply], the table built by 195B). A move found
 *         illegal gets the score 1; one the routine sends deeper gets
 *         its score (-BP after unmake, 8 more for a capture or a move
 *         with bit 7 of its fourth byte) and goes into the list at 03E0,
 *         sorted, the best first (its end is the word on top of the
 *         stack). At the end the best ten moves are moved to the end of
 *         the move list, in order, and the list at 03E0 is copied
 *         below it. A cutoff from the ply's routine leaves through the
 *         caller's cutoff path (14CA): unmake, drop the two words and
 *         the return address, and jump there.
 *
 * Lang's use of the stack is kept: the parts of the search still
 * lifted, make and unmake share it (docs/stack.md). The search is not
 * checked call by call (its calls reach the clock and the keyboard):
 * tests/handdiff.sh compares whole recorded searches, make by make, with
 * the lifted code.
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

static int below_or_equal(const struct psion_regs *r) { return r->cf || r->zf; }

static int step2(const struct psion_regs *r) { return r->df ? -2 : 2; }

static void stosw(struct psion_regs *r)
{
    WW(r->di, r->ax);
    r->di = (uint16_t)(r->di + step2(r));
}

static void movsw(struct psion_regs *r)
{
    WW(r->di, RW(r->si));
    r->si = (uint16_t)(r->si + step2(r));
    r->di = (uint16_t)(r->di + step2(r));
}

/* A near call to a routine (through its wrapper: hooks, checks). */
static void call(struct psion_regs *r, uint16_t entry, uint16_t ret)
{
    psion_lifted_call(entry, ret, r);
}

/* 0D92 */
uint32_t psion_subsearch(struct psion_regs *r)
{
    push(r, r->si);
    r->di = 0x03E0;
    push(r, r->di);
    for (;;) {
        /* 0DAA: the next move */
        r->si = sub16(r, r->si, 4);
        r->dx = RW(r->si);
        flags16(r, r->dx, 0);
        if (r->dx == 0)
            break;
        call(r, 0x1C5C, 0x0DB6);
        flags16(r, r->bp, 0);
        if (r->bp == 0) {
            /* 0DA7: illegal */
            r->bp = inc16(r, r->bp);
            WW(r->si, r->bp);
            continue;
        }
        r->di = 0x5A92;
        r->di = add16(r, r->di, RW(0x7076));
        call(r, RW(r->di), 0x0DC3);
        if (r->zf) {
            /* 0DA2: done with it: the score 1 */
            call(r, 0x1FB8, 0x0DA5);
            r->bp = 0;
            flags16(r, 0, 0);
            r->bp = inc16(r, r->bp);
            WW(r->si, r->bp);
            continue;
        }
        if (r->sf) {
            /* 0D99: a cutoff: the caller's cutoff path */
            call(r, 0x1FB8, 0x0D9C);
            r->sp = add16(r, r->sp, 6);
            return HAND_JUMP | 0x14CA;
        }
        /* Deeper: into the sorted list by the score. */
        call(r, 0x1FB8, 0x0DCA);
        flags8(r, RB(r->si) & 0x01, 0);
        int bonus = RB(r->si) & 0x01;
        if (!bonus) {
            uint8_t t = RB(r->si + 3) & 0x80;
            flags8(r, t, 0);
            bonus = t != 0;
        }
        if (bonus)
            r->bp = add16(r, r->bp, 8);
        r->ax = pop(r);
        sub16(r, r->ax, 0x0408);
        if (r->zf) {
            /* The list is full (ten moves): only if better than the
             * last. */
            push(r, r->ax);
            r->ax = sub16(r, r->ax, 4);
            uint16_t t = r->di;
            r->di = r->ax;
            r->ax = t;
            sub16(r, r->bp, RW(r->di));
            if (below_or_equal(r))
                continue;
        } else {
            /* 0DFF */
            r->di = r->ax;
            r->ax = add16(r, r->ax, 4);
            push(r, r->ax);
        }
        /* 0DE7: shift the worse ones down */
        for (;;) {
            r->ax = RW(r->di - 4);
            sub16(r, r->bp, r->ax);
            if (below_or_equal(r))
                break;
            stosw(r);
            r->ax = RW(r->di - 4);
            stosw(r);
            r->di = sub16(r, r->di, 8);
        }
        WW(r->di, r->bp);
        WW(r->di + 2, r->si);
    }
    /* 0E07: the end of the move list */
    r->dx = pop(r);
    r->di = 0x03E0;
    sub16(r, r->di, r->dx);
    if (r->zf) {
        /* 0E80: none went deeper */
        r->si = pop(r);
        r->bp = 0;
        flags16(r, 0, 0);
        return pop(r);
    }
    r->bx = 1;
    r->cx = 0x0A;
    r->bp = RW(r->di);
    int short_list = 0;
    for (;;) {
        /* 0E17: the moves of the list at 03E0 into it, each marked 1 in
         * the move list */
        sub16(r, r->di, r->dx);
        if (r->zf) {
            short_list = 1;
            break;
        }
        r->si = RW(r->di + 2);
        movsw(r);
        movsw(r);
        WW(r->si - 4, r->bx);
        r->cx = (uint16_t)(r->cx - 1);
        if (r->cx == 0)
            break;
    }
    if (!short_list) {
        /* 0E25: the other moves (not marked 1) moved down over them */
        r->si = pop(r);
        push(r, r->si);
        r->di = (uint16_t)(r->si - 0x2C);
        r->dx = 4;
        r->cx = 0x0A;
        do {
            r->si = sub16(r, r->si, r->dx);
            r->ax = RW(r->si);
            r->ax = dec16(r, r->ax);
            if (!r->zf) {
                r->ax = inc16(r, r->ax);
                r->di = add16(r, r->di, r->dx);
                do {
                    r->di = sub16(r, r->di, r->dx);
                    r->bx = RW(r->di);
                    r->bx = dec16(r, r->bx);
                } while (!r->zf);
                stosw(r);
                r->ax = RW(r->si + 2);
                stosw(r);
                r->di = sub16(r, r->di, 8);
            }
            r->cx = (uint16_t)(r->cx - 1);
        } while (r->cx != 0);
        /* 0E4B */
        r->si = (uint16_t)(r->di + 4);
        for (;;) {
            r->si = sub16(r, r->si, r->dx);
            r->ax = RW(r->si);
            r->ax = dec16(r, r->ax);
            if (r->zf)
                continue;
            r->ax = inc16(r, r->ax);
            if (r->zf)
                break;
            stosw(r);
            r->ax = RW(r->si + 2);
            stosw(r);
            r->di = sub16(r, r->di, 8);
        }
    } else {
        /* 0E62 */
        r->ax = 0;
        flags16(r, 0, 0);
    }
    /* 0E64: the end of the list, then the moves of 03E0 below it */
    stosw(r);
    stosw(r);
    r->bx = pop(r);
    r->di = 0xFFFC;
    r->di = add16(r, r->di, r->bx);
    r->si = 0x03E0;
    r->ax = 8;
    r->cx = 0x0A;
    do {
        movsw(r);
        movsw(r);
        r->di = sub16(r, r->di, r->ax);
        r->cx = (uint16_t)(r->cx - 1);
    } while (r->cx != 0);
    r->si = r->bx;
    flags16(r, r->bp, 0);
    return pop(r);
}
