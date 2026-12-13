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
            /* 0D99: a cutoff: the caller's cutoff path (its two words
             * dropped; Lang's code drops the return address too) */
            call(r, 0x1FB8, 0x0D9C);
            r->sp = add16(r, r->sp, 4);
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
        return HAND_RET;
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
    return HAND_RET;
}

static uint8_t lo(uint16_t x) { return (uint8_t)x; }
static uint8_t hi(uint16_t x) { return (uint8_t)(x >> 8); }
static void set_lo(uint16_t *x, uint8_t v) { *x = (uint16_t)((*x & 0xFF00) | v); }
static void set_hi(uint16_t *x, uint8_t v) { *x = (uint16_t)((*x & 0x00FF) | v << 8); }

static void xchg(uint16_t *a, uint16_t *b)
{
    uint16_t t = *a;
    *a = *b;
    *b = t;
}

static uint8_t sub8(struct psion_regs *r, uint8_t a, uint8_t b)
{
    flags8(r, (uint8_t)(a - b), a < b);
    return (uint8_t)(a - b);
}

static uint8_t log8(struct psion_regs *r, uint8_t res) { flags8(r, res, 0); return res; }
static uint16_t log16(struct psion_regs *r, uint16_t res) { flags16(r, res, 0); return res; }

static uint16_t neg16(struct psion_regs *r, uint16_t a)
{
    flags16(r, (uint16_t)(0u - a), a != 0);
    return (uint16_t)(0u - a);
}

static uint16_t lodsw(struct psion_regs *r)
{
    uint16_t v = RW(r->si);
    r->si = (uint16_t)(r->si + step2(r));
    return v;
}

/* A near call that may end elsewhere (a per-ply routine's non-local
 * exit, after which the lifted code has gone on): then pass it up. */
#define CALL(entry, ret) do { \
        uint32_t res_ = psion_lifted_call_res((uint16_t)(entry), (ret), r); \
        if (res_ != (ret)) \
            return res_; \
    } while (0)

/* The frames of the search (docs/stack.md, pattern 4; Lang kept them on
 * the machine stack, four words above the undo block of each move): for
 * each ply below the root, what going down saved: the depth budget
 * (714C), the place in the parent's move list (SI), and the parent's
 * move being searched (5A6E, 5A70). */
#define MAX_FRAMES 128
static struct frame {
    uint16_t budget, next, move[2];
} frames[MAX_FRAMES];
static int nframes;

void psion_search_reset(void)
{
    nframes = 0;
}

/* 1470, 14DA: back up a ply: the frame restored, the parent's move
 * unmade (and the side to move changed back by the caller). */
static uint32_t pop_frame(struct psion_regs *r, uint16_t ret)
{
    if (nframes <= 0)
        psion_fault(ret, "search: no frame to back up to");
    const struct frame *f = &frames[--nframes];
    r->di = 0x5A6E;
    WW(r->di, f->move[0]);
    r->di = (uint16_t)(r->di + step2(r));
    WW(r->di, f->move[1]);
    r->di = (uint16_t)(r->di + step2(r));
    r->bx = f->move[0];
    r->si = f->next;
    r->ax = f->budget;
    WW(0x714C, r->ax);
    return psion_lifted_call_res(0x1FB8, ret, r);
}

/* The per-ply routines that can leave into the search (175A, 1778,
 * 1796; 1731..1757, 1799..17BB): a score beyond DX is a cutoff (1754);
 * else, for a check (bits C0h of the move's fourth byte, odd), whether
 * the side in check has a reply (206B): if not, a mate: the bound and
 * the line (17BC), the move unmade, and the search goes on at 14BA (at
 * the root) or at 1470 (below), the routine's return address dropped
 * (HAND_JUMP | 14BA or 1470). Else 17BC, the new bound. */
static uint32_t ply_1799(struct psion_regs *r)
{
    r->bp = neg16(r, r->bp);
    sub16(r, r->bp, r->dx);
    if (below_or_equal(r)) {
        set_lo(&r->ax, log8(r, (uint8_t)(lo(r->ax) | 0x80)));     /* 1754 */
        return HAND_RET;
    }
    set_lo(&r->cx, 0);
    log8(r, RB(r->si + 3) & 0xC0);
    if (!r->sf || r->pf)
        return psion_new_bound(r);
    WB(0x5A72, (uint8_t)~RB(0x5A72));
    push(r, r->bp);
    push(r, r->bx);
    psion_lifted_call(0x206B, 0x17B2, r);
    r->bx = pop(r);
    r->bp = pop(r);
    if (!r->zf) {
        WB(0x5A72, (uint8_t)~RB(0x5A72));
        set_lo(&r->cx, 0);
        return psion_new_bound(r);
    }
    /* 173B: no reply: mate */
    WB(0x5A72, (uint8_t)~RB(0x5A72));
    r->ax = RW(0x7076);
    sub8(r, lo(r->ax), 2);
    xchg(&r->bp, &r->ax);
    if (r->zf) {
        psion_lifted_call(0x17BC, 0x1734, r);
        psion_lifted_call(0x1FB8, 0x1738, r);
        return HAND_JUMP | 0x14BA;
    }
    psion_lifted_call(0x17BC, 0x174A, r);
    psion_lifted_call(0x1FB8, 0x174E, r);
    r->si = sub16(r, r->si, 4);
    return HAND_JUMP | 0x1470;
}

/* 175D, 177B: by the depth budget (714C), less for some moves: the
 * quiescence (1824) when it runs out, else 1799. */
static uint32_t ply_budget(struct psion_regs *r, int add4)
{
    uint8_t al = RB(0x714C);
    set_lo(&r->ax, al);
    log8(r, RB(r->si + 3) & 0xA0);
    if (!r->zf) {
        int one = 0;
        if (!r->sf) {
            log8(r, RB(r->si) & 0x01);
            one = r->zf;
        }
        if (!one) {
            al = (uint8_t)(al - 1);
            flags8(r, al, r->cf);
        }
        al = (uint8_t)(al - 1);
        flags8(r, al, r->cf);
        set_lo(&r->ax, al);
    }
    if (add4) {
        unsigned t = (unsigned)al + 4;
        al = (uint8_t)t;
        flags8(r, al, t > 0xFF);
    } else {
        flags8(r, al, 0);
    }
    set_lo(&r->ax, al);
    if (!r->sf)
        return ply_1799(r);
    return psion_ply_after_evaluation(0x1824)(r);
}

static void evaluate(struct psion_regs *r, uint16_t ret)
{
    psion_lifted_call(0x2974, ret, r);
}

/* 175A */
uint32_t psion_ply_budget_4(struct psion_regs *r)
{
    evaluate(r, 0x175D);
    return ply_budget(r, 1);
}

/* 1778 */
uint32_t psion_ply_budget(struct psion_regs *r)
{
    evaluate(r, 0x177B);
    return ply_budget(r, 0);
}

/* 1796 */
uint32_t psion_ply_mate(struct psion_regs *r)
{
    evaluate(r, 0x1799);
    return ply_1799(r);
}

/* A call of the ply's routine at entry (or at entry + 3), returning to
 * ret: the hand-written routines directly (the + 3 ones and those that
 * can leave into the search), the others through their wrappers. */
static uint32_t per_ply(struct psion_regs *r, uint16_t entry, uint16_t ret)
{
    uint32_t res = 0;
    uint32_t (*f)(struct psion_regs *) = 0;
    switch (entry) {
    case 0x175A: f = psion_ply_budget_4; break;
    case 0x175D: res = ply_budget(r, 1); break;
    case 0x1778: f = psion_ply_budget; break;
    case 0x177B: res = ply_budget(r, 0); break;
    case 0x1796: f = psion_ply_mate; break;
    case 0x1799: f = ply_1799; break;
    case 0x1706:
    case 0x1754:
        /* The routines of the iterations of the even steps (1706..1757),
         * which the UCI program's levels never use: they have a move
         * loop of their own, with Lang's frames on the machine stack. */
        psion_fault(entry, "search: the even steps' per-ply routines are not supported");
        return 0;
    default: f = psion_ply_after_evaluation(entry);
    }
    if (res == 0) {
        if (!f)
            return psion_lifted_call_res(entry, ret, r);
        res = f(r);
    }
    return res == HAND_RET ? ret : res;
}

/* The per-ply routine's decision (engine/plies.c): the move is done, to
 * be searched deeper, or a cutoff. */
enum { PLY_DONE, PLY_DEEPER, PLY_CUTOFF };

/* A call of the ply's routine in the loop, its decision into d; its exits
 * (a mate found, 173B) are jumps there. */
#define PER_PLY(entry, ret, d) do { \
        uint32_t res_ = per_ply(r, (uint16_t)(entry), (ret)); \
        if (res_ == (HAND_JUMP | 0x14BA)) \
            goto L_14BA; \
        if (res_ == (HAND_JUMP | 0x1470)) \
            goto L_1470; \
        if (res_ != (ret)) \
            return res_; \
        d = r->zf ? PLY_DONE : r->sf ? PLY_CUTOFF : PLY_DEEPER; \
    } while (0)

/* 1267: the iteration's search, from the root's moves (SI at the end of
 * the list) down, by the per-ply routines (docs/stack.md, pattern 4).
 * The frames and the undo blocks stay on the machine stack. */
uint32_t psion_iteration_search(struct psion_regs *r)
{
    int decision;
    goto L_1267;
L_1244:
    goto L_1469;
L_1247:
    /* A repetition: score it as a draw (by the iteration's bound). */
    CALL(0x1FB8, 0x124A);
    r->ax = RW(0x7076);
    r->di = 0x704E;
    r->di = add16(r, r->di, r->ax);
    goto L_143B;
L_1255:
    r->di = 0x704D;
    r->di = add16(r, r->di, RW(0x7076));
    log8(r, RB(r->di) & 0x80);
    if (!r->sf)
        goto L_1276;
    CALL(0x1FB8, 0x1264);
L_1264:
    r->si = sub16(r, r->si, 4);
L_1267:
    /* The next move of the ply */
    r->dx = log16(r, RW(r->si));
    if (r->dx == 0)
        goto L_1244;
    CALL(0x1C5C, 0x1270);
    log16(r, r->bp);
    if (r->bp == 0)
        goto L_1264;
    if (r->sf)
        goto L_1255;
L_1276:
    if (psion_repeats())
        goto L_1247;
    r->ax = RW(0x7076);
    sub8(r, lo(r->ax), 2);
    if (!r->zf)
        goto L_12D9;
    /* At the root: the clock (0AFD), and whether the time is up. */
    WB(r->si + 3, log8(r, RB(r->si + 3) & 0xFB));
    CALL(0x0AFD, 0x1289);
    log8(r, RB(0x5A67) & 0x80);
    if (r->sf)
        goto L_12D6;
    set_lo(&r->ax, RB(0x725A));
    sub8(r, lo(r->ax), 0x0D);
    if (r->zf)
        goto L_12D6;
    log8(r, RB(0x5A6B) & 0x80);
    if (!r->sf)
        goto L_12D6;
    r->ax = RW(0x5A78);
    r->dx = r->ax;
    set_lo(&r->cx, 3);
    flags16(r, (uint16_t)(r->ax >> 3), (r->ax >> 2) & 1);
    r->ax = (uint16_t)(r->ax >> 3);
    r->dx = add16(r, r->dx, r->ax);
    r->dx = add16(r, r->dx, r->ax);
    r->dx = add16(r, r->dx, r->ax);
    sub16(r, r->dx, RW(0x5A7C));
    if (!r->cf && !r->zf)
        goto L_12D6;
    r->ax = RW(0x704E);
    sub16(r, r->ax, RW(0x713A));
    if (r->zf)
        goto L_12D6;
    r->ax = add16(r, r->ax, 0x0C);
    sub16(r, r->ax, RW(0x5A76));
    if (below_or_equal(r))
        goto L_12D6;
    CALL(0x0AFD, 0x12C8);
    CALL(0x1FB8, 0x12CB);
    return HAND_RET;                      /* the time is up */
L_12CC:
    xchg(&r->bp, &r->ax);
    CALL(0x1FB8, 0x12D0);
    xchg(&r->bp, &r->ax);
    set_lo(&r->ax, sub8(r, lo(r->ax), 4));
    goto L_14D2;
L_12D6:
    CALL(0x1213, 0x12D9);
L_12D9:
    r->bx = 0x704A;
    r->bx = add16(r, r->bx, r->ax);
    r->dx = RW(r->bx);
    WW(r->bx + 4, r->dx);
L_12E3:
    /* Go down a ply. */
    r->ax = (uint16_t)(r->ax + 1);
    flags16(r, r->ax, r->cf);
    r->ax = (uint16_t)(r->ax + 1);
    flags16(r, r->ax, r->cf);
    r->dx = add16(r, r->dx, r->ax);
    if (r->cf)
        goto L_12CC;
    xchg(&r->cx, &r->ax);
    WB(0x5A72, log8(r, (uint8_t)(RB(0x5A72) ^ 0x80)));
    WB(0x5A68, 0);
    /* 12F4: the frame */
    if (nframes >= MAX_FRAMES)
        psion_fault(0x12F4, "search: too many plies");
    frames[nframes].budget = RW(0x714C);
    frames[nframes].next = r->si;
    r->di = 0x5A6E;
    r->ax = RW(0x714C);
    frames[nframes].move[0] = RW(r->di);
    r->ax = lodsw(r);
    WW(r->di, r->ax);
    r->di = (uint16_t)(r->di + step2(r));
    xchg(&r->bx, &r->ax);
    frames[nframes].move[1] = RW(r->di);
    nframes++;
    r->ax = lodsw(r);
    WW(r->di, r->ax);
    r->di = (uint16_t)(r->di + step2(r));
    xchg(&r->dx, &r->ax);
    /* The depth budget: one less, two for some moves. */
    log8(r, hi(r->dx) & 0xA0);
    if (!r->zf) {
        int two = r->sf;
        if (!two) {
            uint8_t bl = lo(r->bx);
            flags8(r, (uint8_t)(bl >> 1), bl & 1);
            set_lo(&r->bx, (uint8_t)(bl >> 1));
            two = r->cf;
        }
        if (two) {
            WB(0x714C, sub8(r, RB(0x714C), 2));
        } else {
            uint8_t v = (uint8_t)(RB(0x714C) - 1);
            flags8(r, v, r->cf);
            WB(0x714C, v);
        }
    }
    /* 131C: the new ply */
    r->si = 0x7076;
    WB(r->si, lo(r->cx));
    r->si = add16(r, r->si, r->cx);
    r->ax = lodsw(r);
    r->ax = sub16(r, r->ax, 4);
    r->di = r->ax;
    xchg(&r->si, &r->di);
    r->ax = sub16(r, r->ax, 0x14);
    WW(r->di, r->ax);
    r->di = (uint16_t)(r->di + step2(r));
    r->bx = 0;
    flags16(r, 0, 0);
    WW(r->si - 4, r->bx);
    WW(r->si + 4, r->bx);
    {
        uint8_t dl = lo(r->dx);
        flags8(r, (uint8_t)(dl >> 1), dl & 1);
        set_lo(&r->dx, (uint8_t)(dl >> 1));
    }
    if (r->cf)
        goto L_13A8;
    log8(r, hi(r->dx));
    if (r->sf)
        goto L_1350;
    log8(r, RB(0x5A70) & 0x10);
    WB(r->si + 3, 1);
    if (!r->zf)
        goto L_136C;
    WB(r->si + 3, 2);
    goto L_13AC;
L_1350:
    /* In check: the replies (206B) */
    WB(r->si + 3, 3);
    push(r, r->si);
    r->si = 0x5A6E;
    CALL(0x206B, 0x135B);
    r->si = pop(r);
    if (r->zf)
        goto L_1470;
    WW(r->si, r->dx);
    CALL(0x1C5C, 0x1363);
    goto L_13C5;
L_1368:
    WB(r->si + 3, 3);
L_136C:
    /* Take back the piece that moved last, if it is attacked. */
    r->ax = 0x5BEE;
    set_lo(&r->ax, log8(r, lo(r->ax) & RB(0x5A70)));
    push(r, r->bx);
    CALL(0x1B46, 0x1377);
    r->ax = pop(r);
    if (r->zf)
        goto L_13EB;
    r->bx = (uint16_t)(r->bx + 1);
    flags16(r, r->bx, r->cf);
    set_hi(&r->bx, lo(r->dx));
    sub16(r, r->ax, r->bx);
    if (r->zf)
        goto L_13EB;
    WW(r->si, r->bx);
    r->dx = r->bx;
    CALL(0x1C5C, 0x1388);
    log16(r, r->bp);
    if (r->bp != 0)
        goto L_13C5;
L_138C:
    set_lo(&r->ax, RB(r->si + 3));
    r->si = sub16(r, r->si, 4);
    WW(r->si - 4, 0);
    goto L_139C;
L_1399:
    set_lo(&r->ax, RB(r->si + 3));
L_139C:
    set_lo(&r->ax, log8(r, lo(r->ax) & 0x03));
    if (r->pf)
        goto L_13EB;
    {
        uint8_t al = lo(r->ax);
        flags8(r, (uint8_t)(al >> 1), al & 1);
        set_lo(&r->ax, (uint8_t)(al >> 1));
    }
    if (!r->cf)
        goto L_1368;
L_13A4:
    r->cx = RW(0x7076);
L_13A8:
    WB(r->si + 3, 3);
L_13AC:
    /* The ply's killer, if it can be played */
    r->di = 0x6FFE;
    r->di = add16(r, r->di, r->cx);
    r->dx = RW(r->di);
    sub16(r, r->bx, r->dx);
    if (r->zf)
        goto L_13EB;
    CALL(0x1A51, 0x13BA);
    if (r->zf)
        goto L_1399;
    WW(r->si, r->dx);
    CALL(0x1C5C, 0x13C1);
    log16(r, r->bp);
    if (r->bp == 0)
        goto L_138C;
L_13C5:
    set_lo(&r->ax, RB(0x7076));
    sub8(r, lo(r->ax), RB(0x5A66));
    if (!below_or_equal(r))
        goto L_1511;
    push(r, r->bp);
    r->di = 0x5A92;
    r->di = add16(r, r->di, RW(0x7076));
    PER_PLY(RW(r->di), 0x13DB, decision);
    r->bp = pop(r);
    if (decision == PLY_DONE)
        goto L_13E6;
    if (decision == PLY_CUTOFF)
        goto L_14C7;
    goto L_1276;
L_13E6:
    CALL(0x1FB8, 0x13E9);
    goto L_138C;
L_13EB:
    /* The ply's moves: generated (30B4), then searched one ply deeper
     * by the sub-search at the plies of the step (5A66), or one by one. */
    CALL(0x0632, 0x13EE);
    r->bp = 0;
    flags16(r, 0, 0);
    r->ax = log16(r, RW(r->si + 4));
    if (r->ax != 0) {
        r->bp = RW(r->si + 8);
        log8(r, lo(r->ax) & 0x01);
        if (!(lo(r->ax) & 0x01))
            xchg(&r->bp, &r->ax);
    }
    CALL(0x30B4, 0x1402);
    set_lo(&r->ax, RB(0x7076));
    sub8(r, lo(r->ax), RB(0x5A66));
    if (!below_or_equal(r))
        goto L_14FE;
    {
        uint32_t res = psion_subsearch(r);
        if (res == (HAND_JUMP | 0x14CA))
            goto L_14CA;
        if (res != HAND_RET)
            return res;
    }
    if (r->zf)
        goto L_1470;
    goto L_1264;
L_1416:
    if (r->pf)
        goto L_13EB;
    r->bx = RW(r->si + 4);
    WW(r->si - 4, 0);
    {
        uint8_t al = lo(r->ax);
        flags8(r, (uint8_t)(al >> 1), al & 1);
        set_lo(&r->ax, (uint8_t)(al >> 1));
    }
    if (r->cf)
        goto L_13A4;
    goto L_1368;
L_142A:
    WB(0x5A68, lo(r->ax));
    log8(r, RB(r->si + 3) & 0x84);
    if (r->sf) {
        if (r->pf)
            goto L_14A2;
        r->bp = r->ax;
        goto L_1444;
    }
    if (!r->zf)
        goto L_14A2;
L_143B:
    r->bp = 0x8003;
    log8(r, lo(r->ax) & 0x02);
    if (lo(r->ax) & 0x02)
        goto L_1444;
    r->bp = neg16(r, r->bp);
L_1444:
    sub8(r, lo(r->ax), 0x10);
    if (r->cf) {
        r->bx = r->ax;
        r->bx = add16(r, r->bx, r->bx);
        r->bx = add16(r, r->bx, r->bx);
        r->bx = add16(r, r->bx, r->bx);
        r->bx = add16(r, r->bx, r->ax);
        r->bx = add16(r, r->bx, 0x70A2);
        WW(r->bx, 0);
    }
    goto L_14A4;
L_145C:
    /* Back at the root: the iteration is done. */
    CALL(0x1166, 0x145F);
    set_lo(&r->ax, 2);
    WB(0x7076, 2);
    r->ax = (uint16_t)(r->ax + 1);
    flags16(r, r->ax, r->cf);
    return HAND_RET;
L_1466:
    return HAND_JUMP | 0x1147;          /* a root move failed high */
L_1469:
    set_lo(&r->ax, log8(r, RB(r->si + 7) & 0x03));
    if (!r->zf)
        goto L_1416;
L_1470:
    /* The ply's moves are done: back up. */
    {
        uint8_t v = sub8(r, RB(0x7076), 2);
        WB(0x7076, v);
    }
    if (r->zf)
        goto L_145C;
    {
        uint32_t res = pop_frame(r, 0x1487);
        if (res != 0x1487)
            return res;
    }
    WB(0x5A72, log8(r, (uint8_t)(RB(0x5A72) ^ 0x80)));
    log8(r, RB(0x5A6D));
    if (!r->zf)
        goto L_1470;                    /* MOVE-NOW: all the way up */
    r->ax = RW(0x7076);
    r->di = 0x704E;
    r->di = add16(r, r->di, r->ax);
    log8(r, RB(0x5A68));
    if (r->zf)
        goto L_142A;
L_14A2:
    r->bp = RW(r->di);
L_14A4:
    /* The ply's score against its bounds */
    sub16(r, r->bp, RW(r->di - 4));
    if (below_or_equal(r))
        goto L_14CD;
    r->bp = neg16(r, r->bp);
    sub16(r, r->bp, RW(r->di - 2));
    if (below_or_equal(r))
        goto L_14EF;
    WW(r->di - 2, r->bp);
    CALL(0x15CE, 0x14B6);
    sub8(r, lo(r->ax), 2);
    if (!r->zf)
        goto L_14EF;
L_14BA:
    /* A new best root move */
    CALL(0x0AEF, 0x14BD);
    CALL(0x11A6, 0x14C0);
    if (r->zf)
        goto L_145C;
    r->ax = 2;
    goto L_14EF;
L_14C7:
    CALL(0x1FB8, 0x14CA);
L_14CA:
    /* A cutoff: back up a ply */
    r->ax = RW(0x7076);
L_14CD:
    CALL(0x15FF, 0x14D0);
    set_lo(&r->ax, sub8(r, lo(r->ax), 2));
L_14D2:
    if (r->zf)
        goto L_1466;
    WB(0x7076, lo(r->ax));
    {
        uint32_t res = pop_frame(r, 0x14E7);
        if (res != 0x14E7)
            return res;
    }
    WB(0x5A72, log8(r, (uint8_t)(RB(0x5A72) ^ 0x80)));
    r->ax = RW(0x7076);
L_14EF:
    sub8(r, lo(r->ax), RB(0x5A66));
    if (!below_or_equal(r))
        goto L_14FE;
    goto L_1264;
L_14F8:
    goto L_1469;
L_14FB:
    CALL(0x1FB8, 0x14FE);
L_14FE:
    /* Beyond the step's plies: the moves one by one */
    r->si = sub16(r, r->si, 4);
    r->dx = log16(r, RW(r->si));
    if (r->dx == 0)
        goto L_14F8;
    log8(r, RB(0x5A71) & 0x04);
    if (!r->zf)
        goto L_155F;
L_150E:
    CALL(0x1C5C, 0x1511);
L_1511:
    log16(r, r->bp);
    if (r->bp == 0)
        goto L_14FE;
    if (r->sf)
        goto L_1530;
    r->di = 0x5A92;
    r->di = add16(r, r->di, RW(0x7076));
    PER_PLY(RW(r->di), 0x1520, decision);
L_1520:
    if (decision == PLY_DONE)
        goto L_14FB;
    if (decision == PLY_CUTOFF)
        goto L_14C7;
    r->ax = RW(0x7076);
    WW(r->bx + 2, r->dx);
    goto L_12E3;
L_152D:
    goto L_1247;
L_1530:
    r->bx = 0x704D;
    r->bx = add16(r, r->bx, RW(0x7076));
    log8(r, RB(r->bx) & 0x80);
    if (r->sf)
        goto L_14FB;
    if (psion_repeats())
        goto L_152D;
    CALL(0x2974, 0x1544);
    log16(r, r->bp);
    if (r->sf) {
        r->bp = 0x8000;
        r->di = r->bp;
        r->cx = r->bp;
    }
    r->di = 0x5A92;
    r->di = add16(r, r->di, RW(0x7076));
    r->ax = RW(r->di);
    r->ax = add16(r, r->ax, 3);
    PER_PLY(r->ax, 0x155D, decision);
    goto L_1520;
L_155F:
    /* Under threat (5A71 bit 2): only the moves that matter */
    log8(r, lo(r->dx) & 0x01);
    if (!r->zf)
        goto L_150E;
    log8(r, RB(r->si + 3) & 0x20);
    if (!r->zf)
        goto L_150E;
    r->ax = 0;
    flags16(r, 0, 0);
    set_lo(&r->ax, log8(r, (uint8_t)(lo(r->ax) | RB(0x5A72))));
    set_lo(&r->ax, RB(0x67DE));
    if (r->sf)
        set_lo(&r->ax, RB(0x675E));
    r->di = 0x055D;
    r->di = add16(r, r->di, r->ax);
    r->cx = r->ax;
    set_lo(&r->ax, lo(r->dx));
    r->di = sub16(r, r->di, r->ax);
    set_hi(&r->ax, log8(r, (uint8_t)(hi(r->ax) | RB(r->di))));
    if (r->zf)
        goto L_15CB;
    r->bx = 0x5BEE;
    set_lo(&r->bx, log8(r, lo(r->bx) & hi(r->dx)));
    set_lo(&r->ax, RB(r->bx));
    if (log8(r, lo(r->ax) & 0x12) != 0)
        goto L_15B5;
    if (log8(r, lo(r->ax) & hi(r->ax)) == 0)
        goto L_15CB;
    if (log8(r, lo(r->ax) & 0x28) == 0)
        goto L_15CB;
    if (!r->pf)
        goto L_15AC;
    set_lo(&r->ax, log8(r, (uint8_t)(lo(r->ax) ^ RB(r->di - 1))));
    if (!r->sf)
        goto L_15CB;
    set_hi(&r->ax, log8(r, hi(r->ax) & 0x30));
    sub8(r, hi(r->ax), 0x30);
    if (!r->zf)
        goto L_15CB;
    goto L_150E;
L_15AC:
    if (log8(r, RB(r->di - 1)) != 0)
        goto L_15CB;
    goto L_150E;
L_15B5:
    set_lo(&r->ax, log8(r, lo(r->ax) & 0x12));
    set_lo(&r->ax, log8(r, lo(r->ax) & hi(r->ax)));
    if (lo(r->ax) == 0)
        goto L_15CB;
    set_lo(&r->ax, RB(r->di - 1));
    r->ax = (uint16_t)(int16_t)(int8_t)lo(r->ax);
    set_lo(&r->bx, lo(r->dx));
    for (;;) {
        r->bx = add16(r, r->bx, r->ax);
        sub8(r, lo(r->bx), lo(r->cx));
        if (r->zf)
            goto L_150E;
        set_hi(&r->cx, log8(r, (uint8_t)(hi(r->cx) | RB(r->bx))));
        if (!r->zf)
            break;
    }
L_15CB:
    goto L_14FE;
}


/* 0FFD: the search of the game loop's move (called at 244A): the set-up
 * (3679), the root moves generated and scored (0D8C; with 5A6B bit 7
 * set, also 3407 and the move list at 7C78 when there is one), the
 * book (4249), then the iterations (0EB1 the time, 0F46 the step, 195B
 * the per-ply table, 0FD8 the window, 1267 the search) until the step,
 * the clock or the result says stop. Returns AX = 1 (10DE), or AX = 0
 * (10E7, after an iteration of the even steps), or ZF set at once when
 * 0D8C finds no move. */
uint32_t psion_search_driver(struct psion_regs *r)
{
    nframes = 0;
    CALL(0x3679, 0x1000);
    log8(r, RB(0x5A6B) & 0x80);
    if (!r->sf) {
        CALL(0x30B0, 0x103B);
        goto L_103B;
    }
    /* With the adapter's search (5A6B bit 7): the moves generated; when
     * the table at 7C78 holds a move list (7E74 not FFFF), it is taken
     * and its first move evaluated. */
    r->ax = 0;
    flags16(r, 0, 0);
    WW(0x7152, r->ax);
    CALL(0x3407, 0x100F);
    CALL(0x30B0, 0x1012);
    r->ax = RW(0x7E74);
    r->ax = inc16(r, r->ax);
    if (r->zf)
        goto L_103B;
    push(r, r->si);
    r->di = (uint16_t)(r->si - 0x200);
    r->si = 0x7C78;
    r->cx = 0x100;
    while (r->cx != 0) {
        movsw(r);
        r->cx = (uint16_t)(r->cx - 1);
    }
    r->si = pop(r);
    push(r, r->si);
    r->si = sub16(r, r->si, 4);
    r->dx = RW(r->si);
    CALL(0x1C5C, 0x102F);
    CALL(0x2974, 0x1032);
    CALL(0x1FB8, 0x1035);
    r->si = pop(r);
    goto L_1041;
L_103B:
    CALL(0x0D8C, 0x103E);
    if (r->zf)
        return HAND_RET;                  /* no legal move */
L_1041:
    xchg(&r->bp, &r->ax);
    WW(0x704E, r->ax);
    WW(0x5A76, r->ax);
    r->ax = 0;
    flags16(r, 0, 0);
    WB(0x5A6D, 0);
    WW(0x5A7C, 0);
    WW(0x713C, 0);
    r->di = 0x70A2;
    stosw(r);
    stosw(r);
    CALL(0x4249, 0x105B);
    if (!r->zf) {
        /* A book move */
        r->si = sub16(r, r->si, 4);
        push(r, r->si);
        goto L_1141;
    }
    /* The root moves' table at 6E00 (6 bytes a move, 10 bytes apart) */
    r->si = sub16(r, r->si, 4);
    push(r, r->si);
    r->cx = 0x2A;
    r->di = 0x6E00;
    r->ax = 0;
    flags16(r, 0, 0);
    do {
        movsw(r);
        stosw(r);
        r->di = add16(r, r->di, 8);
        r->si = sub16(r, r->si, 6);
        r->cx = (uint16_t)(r->cx - 1);
    } while (r->cx != 0);
    r->si = pop(r);
    psion_time_for_move(r->si);
L_107E:
    if (!psion_next_iteration())
        goto L_10C7;
    CALL(0x195B, 0x1086);
    psion_iteration_window();
L_1089:
    push(r, r->si);
    {
        uint32_t res = psion_iteration_search(r);
        if (res == (HAND_JUMP | 0x1147))
            goto L_1147;
        if (res != HAND_RET)
            return res;
    }
    r->si = pop(r);
    /* 108E: what the iteration found */
    r->ax = RW(0x704E);
    WW(0x5A76, r->ax);
    {
        uint8_t ah = (uint8_t)(hi(r->ax) + 1);
        flags8(r, ah, r->cf);
        set_hi(&r->ax, ah);
    }
    if (r->zf)
        goto L_10C7;
    log8(r, RB(0x5A67) & 0x03);
    if (r->zf)
        goto L_10E7;
    {
        uint8_t ah = (uint8_t)(hi(r->ax) - 1);
        flags8(r, ah, r->cf);
        set_hi(&r->ax, ah);
    }
    if (r->zf)
        goto L_10C7;
    log8(r, RB(0x5A6D));
    if (!r->zf)
        goto L_10C7;
    sub16(r, RW(0x713A), r->ax);
    if (r->zf)
        goto L_1125;
    r->cx = RW(r->si - 4);
    if (r->cx == 0)
        goto L_10C7;
    set_lo(&r->ax, log8(r, RB(0x725A)));
    if (r->zf)
        goto L_10EF;
    sub8(r, RB(0x5A67), 0x1B);
    if (!r->zf)
        goto L_107E;
    sub8(r, lo(r->ax), 0x0D);
    if (r->zf)
        goto L_107E;
L_10C7:
    /* The end: the search's time into the clock account (7268, half of
     * it after MOVE-NOW), AX = 1. */
    log8(r, RB(0x5A6B) & 0x80);
    if (r->sf) {
        r->ax = RW(0x5A7C);
        log8(r, RB(0x7262));
        if (!r->zf) {
            flags16(r, (uint16_t)(r->ax >> 1), r->ax & 1);
            r->ax = (uint16_t)(r->ax >> 1);
        }
        WW(0x7268, add16(r, RW(0x7268), r->ax));
    }
    r->ax = 0;
    flags16(r, 0, 0);
    r->di = RW(0x7264);
    stosw(r);
    r->ax = inc16(r, r->ax);
    return HAND_RET;
L_10E7:
    r->ax = 0;
    flags16(r, 0, 0);
    r->di = RW(0x7264);
    stosw(r);
    return HAND_RET;
L_10EF:
    /* Level 0: a random choice among the moves within reach of the
     * best (4186). */
    log8(r, RB(r->si) & 0x01);
    if (!r->zf)
        goto L_10C7;
    push(r, r->si);
    for (;;) {
        psion_random_next();
        r->dx = log16(r, RW(r->si));
        if (r->dx == 0) {
            r->si = add16(r, r->si, 4);
            goto L_1134;
        }
        CALL(0x1C5C, 0x1101);
        CALL(0x2974, 0x1104);
        CALL(0x1FB8, 0x1107);
        set_lo(&r->ax, 1);
        log8(r, RB(0x725E));
        if (!r->zf) {
            set_lo(&r->ax, 3);
            r->bp = add16(r, r->bp, 8);
        }
        r->bp = add16(r, r->bp, 6);
        if (!r->sf)
            goto L_1141;
        log8(r, RB(0x714E) & lo(r->ax));
        if (r->zf)
            goto L_1134;
        r->si = sub16(r, r->si, 4);
    }
L_1125:
    r->ax = 0;
    flags16(r, 0, 0);
    WW(0x713A, 0);
    WW(0x704E, 0);
    set_lo(&r->dx, 0x2A);
    goto L_1159;
L_1134:
    CALL(0x11A6, 0x1137);
    r->ax = 0;
    flags16(r, 0, 0);
    WW(0x70A4, 0);
    WW(0x7152, 0);
    r->ax = pop(r);
    push(r, r->si);
L_1141:
    r->si = pop(r);
    CALL(0x0632, 0x1145);
    goto L_10C7;
L_1147:
    /* A root move failed high (from 1466): it goes first, and the
     * iteration is searched again with the window from the new score. */
    CALL(0x11A6, 0x114A);
    r->di = 0x704C;
    r->ax = 0;
    flags16(r, 0, 0);
    stosw(r);
    r->ax = RW(0x713A);
    stosw(r);
    set_lo(&r->dx, 0x25);
    r->si = pop(r);
L_1159:
    log8(r, RB(0x5A6B) & 0x80);
    if (!r->zf)
        CALL(0x0AFD, 0x1163);
    goto L_1089;
}
