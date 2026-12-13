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
#include "psion_vars.h"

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
static void set_lo(uint16_t *x, uint8_t v) { *x = (uint16_t)((*x & 0xFF00) | v); }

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

static uint16_t neg16(struct psion_regs *r, uint16_t a)
{
    flags16(r, (uint16_t)(0u - a), a != 0);
    return (uint16_t)(0u - a);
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

/* pop_frame, its exits passed up */
#define POP_FRAME(ret) do { \
        uint32_t res_ = pop_frame(r, (ret)); \
        if (res_ != (ret)) \
            return res_; \
    } while (0)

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

/* The phase of a ply's moves, in the fourth byte of its list's head:
 * the recapture being tried (then the killer), the killer (then the
 * recapture), or the moves (generated, after these two). */
enum { TRY_RECAPTURE = 1, TRY_KILLER = 2, TRY_MOVES = 3 };

/* 127F..12C5: at the root, before each move: whether the search stops
 * for the time. Only in the adapter's search (5A6B bit 7), not at
 * Psion's level 0Dh nor at a step with bit 7 (5A67): when the search's
 * time has reached 11/8 of the normal time for the move, the root's score
 * is not at the window's lower bound (failing low) and is less than 12
 * below the score the iteration started from. */
static int root_time_up(void)
{
    if (get8(V_STEP) & 0x80)
        return 0;
    if (get8(V_LEVEL) == 0x0D)
        return 0;
    if (!(get8(V_MODE) & 0x80))
        return 0;
    uint16_t normal = get16(V_TIME_NORMAL);
    if ((uint16_t)(normal + 3 * (normal >> 3)) > get16(V_SEARCH_TIME))
        return 0;
    uint16_t score = get16(V_SCORE);
    if (score == get16(V_WINDOW_LOW))
        return 0;
    return (uint16_t)(score + 0x0C) > get16(V_LAST_SCORE);
}

/* 155F..15CA: under threat (5A71 bit 2), beyond the step's plies, only
 * the moves that may matter are searched: the special moves (bit 0 of the
 * to square), those with bit 5 of the entry's flags, and those that may
 * give check to the king at 67DE (675E when 5A72 bit 7 is set): the to
 * square on a line with it (the table at 055D, by the squares'
 * difference: the directions, and the step before it), the moving piece
 * (the board at 5B00, at the from square) able to move along it, and for
 * a slider the squares between empty. */
static int matters_under_threat(uint16_t move, uint16_t entry)
{
    uint8_t to = (uint8_t)move, from = (uint8_t)(move >> 8);
    if (to & 0x01)
        return 1;
    if (get8((uint16_t)(entry + 3)) & 0x20)
        return 1;
    uint8_t king = get8((get8(V_SIDE) & 0x80) ? 0x675E : 0x67DE);
    uint16_t line = (uint16_t)(0x055D + king - to);
    uint8_t dirs = get8(line);
    if (dirs == 0)
        return 0;
    int8_t step = (int8_t)get8((uint16_t)(line - 1));
    uint8_t piece = get8((uint16_t)(0x5B00 | (from & 0xEE)));
    if (piece & 0x12) {
        /* a slider */
        if ((piece & 0x12 & dirs) == 0)
            return 0;
        uint16_t sq = (uint16_t)(0x5B00 | to);
        for (;;) {
            sq = (uint16_t)(sq + (uint16_t)(int16_t)step);
            if ((uint8_t)sq == king)
                return 1;
            if (get8(sq))
                return 0;
        }
    }
    if ((piece & dirs) == 0)
        return 0;
    if ((piece & 0x28) == 0)
        return 0;
    if ((piece & 0x28) != 0x28)
        return step == 0;
    if (!((piece ^ (uint8_t)step) & 0x80))
        return 0;
    return (dirs & 0x30) == 0x30;
}

/* 1267: the iteration's search, from the root's moves (SI at the end of
 * the list) down, by the per-ply routines (docs/stack.md, pattern 4).
 * The frames and the undo blocks stay on the machine stack. */
uint32_t psion_iteration_search(struct psion_regs *r)
{
    int decision;
    goto L_1267;
L_1247:
    /* A repetition (41B5): the move unmade, scored as a draw (143B). */
    CALL(0x1FB8, 0x124A);
    r->ax = RW(0x7076);
    r->di = (uint16_t)(0x704E + r->ax);
    goto L_143B;
L_1255:
    /* A move back (make's BP negative: it takes back the side's move
     * two plies before): skipped (unmade) when the ply's bound (704C +
     * ply) is negative. */
    r->di = (uint16_t)(0x704D + get16(0x7076));
    if (!(RB(r->di) & 0x80))
        goto L_1276;
    CALL(0x1FB8, 0x1264);
L_1264:
    r->si = (uint16_t)(r->si - 4);
L_1267:
    /* The next move of the ply (its list down from SI, to a 0), made
     * (1C5C; BP 0: illegal). */
    r->dx = RW(r->si);
    if (r->dx == 0)
        goto L_1469;
    CALL(0x1C5C, 0x1270);
    if (r->bp == 0)
        goto L_1264;
    if (r->bp & 0x8000)
        goto L_1255;
L_1276:
    if (psion_repeats())
        goto L_1247;
    r->ax = RW(0x7076);
    sub8(r, lo(r->ax), 2);
    if (!r->zf)
        goto L_12D9;
    /* At the root: the move not marked; whether the time is up (the
     * calls of 0AFD there are a bare ret). */
    WB(r->si + 3, RB(r->si + 3) & 0xFB);
    if (!root_time_up())
        goto L_12D6;
    CALL(0x1FB8, 0x12CB);
    return HAND_RET;                      /* the time is up */
L_12CC:
    /* A mate in fewer plies found already (12E3): the move unmade, back
     * up a ply. */
    {
        uint16_t ply = r->ax;
        CALL(0x1FB8, 0x12D0);
        r->ax = ply;
    }
    set_lo(&r->ax, (uint8_t)(lo(r->ax) - 4));
    goto L_14D2;
L_12D6:
    CALL(0x1213, 0x12D9);
L_12D9:
    r->bx = 0x704A;
    r->bx = add16(r, r->bx, r->ax);
    r->dx = RW(r->bx);
    WW(r->bx + 4, r->dx);
L_12E3: {
    /* Go down a ply, after the move at SI; AX the ply (7076), DX the
     * bound: a mate in fewer plies already (the bound and the new ply
     * beyond FFFFh): unmade, back up (12CC). */
    uint16_t ply = (uint16_t)(r->ax + 2);
    if ((uint32_t)r->dx + ply > 0xFFFF) {
        r->ax = ply;
        goto L_12CC;
    }
    set8(V_SIDE, get8(V_SIDE) ^ 0x80);
    set8(0x5A68, 0);
    /* 12F4: the frame: the budget, the place in the list, the parent's
     * move; the move (its word and its flags) into 5A6E, 5A70. */
    uint16_t move = get16(r->si), flags = get16((uint16_t)(r->si + 2));
    if (nframes >= MAX_FRAMES)
        psion_fault(0x12F4, "search: too many plies");
    frames[nframes].budget = get16(V_BUDGET);
    frames[nframes].next = r->si;
    frames[nframes].move[0] = get16(V_LAST_MOVE);
    frames[nframes].move[1] = get16(V_LAST_MOVE + 2);
    nframes++;
    set16(V_LAST_MOVE, move);
    set16(V_LAST_MOVE + 2, flags);
    /* The depth budget: one less, two for some moves (A0h: for a check,
     * or a special move). */
    if (flags & 0xA000)
        set8(V_BUDGET, (uint8_t)(get8(V_BUDGET) - (((flags & 0x8000) || (move & 1)) ? 2 : 1)));
    /* 131C: the new ply: its list below the parent's (7078 + ply: its
     * start, 14h below), empty. */
    set8(0x7076, (uint8_t)ply);
    uint16_t list = (uint16_t)(get16((uint16_t)(0x7076 + ply)) - 4);
    set16((uint16_t)(0x7078 + ply), (uint16_t)(list - 0x14));
    set16((uint16_t)(list - 4), 0);
    set16((uint16_t)(list + 4), 0);
    r->ax = (uint16_t)(list - 0x14);
    r->bx = 0;
    r->cx = ply;
    r->dx = (uint16_t)((flags & 0xFF00) | (uint8_t)flags >> 1);
    r->si = list;
    r->di = (uint16_t)(0x707A + ply);
    /* The first moves to try: */
    if (flags & 0x01)
        goto L_13A8;                    /* the killer */
    if (flags & 0x8000)
        goto L_1350;                    /* in check: the replies */
    if (flags & 0x10) {
        WB(r->si + 3, TRY_RECAPTURE);
        goto L_136C;                    /* the recapture */
    }
    WB(r->si + 3, TRY_KILLER);
    goto L_13AC;
}
L_1350: {
    /* The parent's move gives check: a reply (206B, from 5A6E) first;
     * none: the ply is done (mate). */
    WB(r->si + 3, TRY_MOVES);
    uint16_t list = r->si;
    r->si = V_LAST_MOVE;
    CALL(0x206B, 0x135B);
    r->si = list;
    if (r->zf)
        goto L_1470;
    WW(r->si, r->dx);
    CALL(0x1C5C, 0x1363);
    goto L_13C5;
}
L_1368:
    WB(r->si + 3, TRY_MOVES);
L_136C: {
    /* The recapture: of the piece the parent's move moved (its to
     * square, 5A70), if 1B46 finds it attacked, unless it was the move
     * tried before (BX). */
    uint16_t tried = r->bx;
    r->ax = (uint16_t)(0x5B00 | (get8(V_LAST_MOVE + 2) & 0xEE));
    CALL(0x1B46, 0x1377);
    r->ax = tried;
    if (r->zf)
        goto L_13EB;
    r->bx = (uint16_t)(lo(r->dx) << 8 | (uint8_t)(r->bx + 1));
    if (r->bx == tried)
        goto L_13EB;
    WW(r->si, r->bx);
    r->dx = r->bx;
    CALL(0x1C5C, 0x1388);
    if (r->bp != 0)
        goto L_13C5;
}
L_138C:
    /* The move tried (illegal, or searched): the next one. */
    set_lo(&r->ax, RB(r->si + 3));
    r->si = (uint16_t)(r->si - 4);
    WW(r->si - 4, 0);
    goto L_139C;
L_1399:
    set_lo(&r->ax, RB(r->si + 3));
L_139C:
    /* By the ply's phase (the list's fourth byte): */
    switch (lo(r->ax) & 0x03) {
    case TRY_RECAPTURE:
        goto L_13A4;                    /* then the killer */
    case TRY_KILLER:
        goto L_1368;                    /* then the recapture */
    default:
        goto L_13EB;                    /* then the moves */
    }
L_13A4:
    r->cx = RW(0x7076);
L_13A8:
    WB(r->si + 3, TRY_MOVES);
L_13AC:
    /* The ply's killer (6FFE + ply), unless it was the move tried before
     * (BX), if it can be played (1A51). */
    r->di = (uint16_t)(0x6FFE + r->cx);
    r->dx = RW(r->di);
    if (r->bx == r->dx)
        goto L_13EB;
    CALL(0x1A51, 0x13BA);
    if (r->zf)
        goto L_1399;
    WW(r->si, r->dx);
    CALL(0x1C5C, 0x13C1);
    if (r->bp == 0)
        goto L_138C;
L_13C5:
    /* A move made (BP make's result, not 0): beyond the step's plies
     * (5A66) on at 1511; else the ply's routine (5A92 + ply). */
    set_lo(&r->ax, get8(0x7076));
    if (get8(0x7076) > get8(0x5A66))
        goto L_1511;
    {
        uint16_t made = r->bp;
        r->di = (uint16_t)(0x5A92 + get16(0x7076));
        PER_PLY(RW(r->di), 0x13DB, decision);
        r->bp = made;
    }
    if (decision == PLY_DONE)
        goto L_13E6;
    if (decision == PLY_CUTOFF)
        goto L_14C7;
    goto L_1276;
L_13E6:
    CALL(0x1FB8, 0x13E9);
    goto L_138C;
L_13EB:
    /* The ply's moves: generated (30B4) but for the two tried before
     * (the list's [si+4] and [si+8], in BP and AX: the killer last), then
     * searched one ply deeper by the sub-search at the plies of the step
     * (5A66), or one by one. */
    CALL(0x0632, 0x13EE);
    r->bp = 0;
    r->ax = RW(r->si + 4);
    if (r->ax != 0) {
        r->bp = RW(r->si + 8);
        if (!(r->ax & 0x01))
            xchg(&r->bp, &r->ax);
    }
    CALL(0x30B4, 0x1402);
    set_lo(&r->ax, get8(0x7076));
    if (get8(0x7076) > get8(0x5A66))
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
    /* Back at a ply whose first moves were being tried (AL its phase,
     * from 1469): on with the next. */
    if (lo(r->ax) == TRY_MOVES)
        goto L_13EB;
    r->bx = RW(r->si + 4);
    WW(r->si - 4, 0);
    if (lo(r->ax) == TRY_RECAPTURE)
        goto L_13A4;
    goto L_1368;
L_142A: {
    /* No legal move at the ply below (AL the ply): a mate if the move
     * there gave check (the score the ply, the distance), unless marked
     * (its score kept, 14A2); a draw if not, unless marked. */
    WB(0x5A68, lo(r->ax));
    uint8_t f = get8((uint16_t)(r->si + 3)) & 0x84;
    if (f == 0x80) {
        r->bp = r->ax;
        goto L_1444;
    }
    if (f != 0)
        goto L_14A2;
}
L_143B:
    /* A draw (a repetition too, 1247): 8003h, or minus that, by the
     * ply's parity. */
    r->bp = (r->ax & 0x02) ? 0x8003 : (uint16_t)-0x8003;
L_1444:
    /* No line from the ply (70A2 + 9 * ply), at the plies below 10h. */
    if (lo(r->ax) < 0x10) {
        r->bx = (uint16_t)(0x70A2 + 9 * r->ax);
        WW(r->bx, 0);
    }
    goto L_14A4;
L_145C:
    /* Back at the root: the iteration is done. */
    CALL(0x1166, 0x145F);
    set8(0x7076, 2);
    r->ax = (uint16_t)((r->ax & 0xFF00) | 3);
    r->zf = 0;
    return HAND_RET;
L_1466:
    return HAND_JUMP | 0x1147;          /* a root move failed high */
L_1469:
    /* The ply's list is used up: the next phase, if its first moves were
     * being tried (1416). */
    set_lo(&r->ax, get8((uint16_t)(r->si + 7)) & 0x03);
    if (lo(r->ax) != 0)
        goto L_1416;
L_1470:
    /* The ply's moves are done: back up (from the root: the iteration
     * is done). */
    set8(0x7076, (uint8_t)(get8(0x7076) - 2));
    if (get8(0x7076) == 0)
        goto L_145C;
    POP_FRAME(0x1487);
    set8(V_SIDE, get8(V_SIDE) ^ 0x80);
    if (get8(0x5A6D))
        goto L_1470;                    /* MOVE-NOW: all the way up */
    r->ax = get16(0x7076);
    r->di = (uint16_t)(0x704E + r->ax);
    if (get8(0x5A68) == 0)
        goto L_142A;
L_14A2:
    r->bp = RW(r->di);
L_14A4:
    /* The score of the ply below (BP, for its side; DI at its bounds,
     * 704E + ply): at or below its first bound (704A + ply) a cutoff;
     * negated, above its second (704C + ply) a new best for the ply,
     * and its line (15CE): at the root (AL 2), a new best root move. */
    if (r->bp <= RW(r->di - 4))
        goto L_14CD;
    r->bp = (uint16_t)-r->bp;
    if (r->bp <= RW(r->di - 2))
        goto L_14EF;
    WW(r->di - 2, r->bp);
    CALL(0x15CE, 0x14B6);
    if (lo(r->ax) != 2)
        goto L_14EF;
L_14BA:
    /* A new best root move: shown (0AEF), first in the list (11A6). */
    CALL(0x0AEF, 0x14BD);
    CALL(0x11A6, 0x14C0);
    if (r->zf)
        goto L_145C;
    r->ax = 2;
    goto L_14EF;
L_14C7:
    CALL(0x1FB8, 0x14CA);
L_14CA:
    /* A cutoff: the move kept (15FF, the killer), back up a ply (from
     * the root: a fail high, 1466). */
    r->ax = RW(0x7076);
L_14CD:
    CALL(0x15FF, 0x14D0);
    set_lo(&r->ax, (uint8_t)(lo(r->ax) - 2));
L_14D2:
    if (lo(r->ax) == 0)
        goto L_1466;
    WB(0x7076, lo(r->ax));
    POP_FRAME(0x14E7);
    set8(V_SIDE, get8(V_SIDE) ^ 0x80);
    r->ax = RW(0x7076);
L_14EF:
    /* The ply's next move: by the sub-search's list (1264) at the step's
     * plies, else one by one (14FE). */
    if (lo(r->ax) > get8(0x5A66))
        goto L_14FE;
    goto L_1264;
L_14FB:
    CALL(0x1FB8, 0x14FE);
L_14FE:
    /* Beyond the step's plies: the moves one by one, from the list down
     * (to a 0), made (1C5C), under threat only those that may matter. */
    r->si = (uint16_t)(r->si - 4);
    r->dx = RW(r->si);
    if (r->dx == 0)
        goto L_1469;
    if ((get8(0x5A71) & 0x04) && !matters_under_threat(r->dx, r->si))
        goto L_14FE;
    CALL(0x1C5C, 0x1511);
L_1511:
    /* The move made (BP: 0 illegal, negative a move back): the ply's
     * routine (5A92 + ply) decides; deeper: down a ply (12E3), the move's
     * bound (BX + 2) from the routine's DX. */
    if (r->bp == 0)
        goto L_14FE;
    if (r->bp & 0x8000)
        goto L_1530;
    r->di = (uint16_t)(0x5A92 + get16(0x7076));
    PER_PLY(RW(r->di), 0x1520, decision);
L_1520:
    if (decision == PLY_DONE)
        goto L_14FB;
    if (decision == PLY_CUTOFF)
        goto L_14C7;
    r->ax = RW(0x7076);
    WW(r->bx + 2, r->dx);
    goto L_12E3;
L_1530:
    /* A move back: skipped when the ply's bound is negative (as 1255),
     * a draw if it repeats (1247); else evaluated (a score at or
     * above even taken as even, 8000h) and the ply's routine at its entry + 3. */
    r->bx = (uint16_t)(0x704D + get16(0x7076));
    if (RB(r->bx) & 0x80)
        goto L_14FB;
    if (psion_repeats())
        goto L_1247;
    CALL(0x2974, 0x1544);
    if (r->bp & 0x8000) {
        r->bp = 0x8000;
        r->cx = 0x8000;
    }
    r->di = (uint16_t)(0x5A92 + get16(0x7076));
    r->ax = (uint16_t)(RW(r->di) + 3);
    PER_PLY(r->ax, 0x155D, decision);
    goto L_1520;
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
    uint16_t root;                      /* the root's first move (SI) */
    nframes = 0;
    CALL(0x3679, 0x1000);
    if (!(get8(V_MODE) & 0x80)) {
        CALL(0x30B0, 0x103B);
        goto L_103B;
    }
    /* With the adapter's search (5A6B bit 7): the moves generated; when
     * the table at 7C78 holds a move list (7E74 not FFFF), it is taken
     * (over the 200h bytes below SI) and its first move evaluated. */
    r->ax = 0;
    set16(0x7152, 0);
    CALL(0x3407, 0x100F);
    CALL(0x30B0, 0x1012);
    r->ax = (uint16_t)(get16(0x7E74) + 1);
    if (r->ax == 0)
        goto L_103B;
    for (unsigned k = 0; k < 0x200; k += 2)
        set16((uint16_t)(r->si - 0x200 + k), get16((uint16_t)(0x7C78 + k)));
    r->di = r->si;
    r->cx = 0;
    root = r->si;
    r->si = (uint16_t)(r->si - 4);
    r->dx = RW(r->si);
    CALL(0x1C5C, 0x102F);
    CALL(0x2974, 0x1032);
    CALL(0x1FB8, 0x1035);
    r->si = root;
    goto L_1041;
L_103B:
    CALL(0x0D8C, 0x103E);
    if (r->zf)
        return HAND_RET;                  /* no legal move */
L_1041:
    /* The root's score (BP) as the iteration's start; the clock and
     * MOVE-NOW cleared, no line (70A2). */
    r->ax = r->bp;
    set16(V_SCORE, r->ax);
    set16(V_LAST_SCORE, r->ax);
    set8(0x5A6D, 0);
    set16(V_SEARCH_TIME, 0);
    set16(V_SEARCH_TIME2, 0);
    set16(0x70A2, 0);
    set16(0x70A4, 0);
    r->ax = 0;
    r->di = 0x70A6;
    CALL(0x4249, 0x105B);
    r->si = (uint16_t)(r->si - 4);
    root = r->si;
    if (!r->zf)
        goto L_1141;                      /* a book move */
    /* The root moves' table at 6E00 (for each move: its word, a 0, then
     * 8 bytes; 2Ah moves), from the list down. */
    for (unsigned k = 0; k < 0x2A; k++) {
        set16((uint16_t)(0x6E00 + 12 * k), get16(r->si));
        set16((uint16_t)(0x6E02 + 12 * k), 0);
        r->si = (uint16_t)(r->si - 4);
    }
    r->cx = 0;
    r->di = (uint16_t)(0x6E00 + 12 * 0x2A);
    r->si = root;
    psion_time_for_move(r->si);
L_107E:
    /* The next iteration: its step (0F46; none: the end), the per-ply
     * table (195B), the window (0FD8). */
    if (!psion_next_iteration())
        goto L_10C7;
    CALL(0x195B, 0x1086);
    psion_iteration_window();
L_1089:
    root = r->si;
    {
        uint32_t res = psion_iteration_search(r);
        if (res == (HAND_JUMP | 0x1147))
            goto L_1147;
        if (res != HAND_RET)
            return res;
    }
    r->si = root;
    {
        /* 108E: what the iteration found: the score; stop at a mate (the
         * score's high byte FFh or 0), after an iteration of the even
         * steps (10E7), at MOVE-NOW, or with one move only; a score at
         * the window's lower bound (failing low): searched again from 0
         * (1125). */
        uint16_t score = get16(V_SCORE);
        set16(V_LAST_SCORE, score);
        r->ax = score;
        if ((score >> 8) == 0xFF)
            goto L_10C7;
        if ((get8(V_STEP) & 0x03) == 0)
            goto L_10E7;
        if ((score >> 8) == 0)
            goto L_10C7;
        if (get8(0x5A6D))
            goto L_10C7;
        if (get16(V_WINDOW_LOW) == score)
            goto L_1125;
        r->cx = RW(r->si - 4);
        if (r->cx == 0)
            goto L_10C7;
        /* Level 0: a random move (10EF); else on but at step 1Bh, unless
         * at level 0Dh. */
        set_lo(&r->ax, get8(V_LEVEL));
        if (lo(r->ax) == 0)
            goto L_10EF;
        if (get8(V_STEP) != 0x1B)
            goto L_107E;
        if (lo(r->ax) == 0x0D)
            goto L_107E;
    }
L_10C7:
    /* The end: the search's time into the clock account (7268, half of
     * it after MOVE-NOW), AX = 1. */
    if (get8(V_MODE) & 0x80) {
        uint16_t t = get16(V_SEARCH_TIME);
        if (get8(0x7262))
            t >>= 1;
        set16(V_TIME_USED, (uint16_t)(get16(V_TIME_USED) + t));
    }
    r->di = get16(0x7264);
    set16(r->di, 0);
    r->di = (uint16_t)(r->di + 2);
    r->ax = 1;
    flags16(r, 1, 0);
    return HAND_RET;
L_10E7:
    r->di = get16(0x7264);
    set16(r->di, 0);
    r->di = (uint16_t)(r->di + 2);
    r->ax = 0;
    flags16(r, 0, 0);
    return HAND_RET;
L_10EF:
    /* Level 0: a random choice (4186) among the moves within reach of
     * the best (6, or 14 with 725E, the margin): the first move whose
     * score with the margin is below even and the random bits (714E)
     * clear, else the last; the best if its score is not below. */
    if (RB(r->si) & 0x01)
        goto L_10C7;
    for (;;) {
        psion_random_next();
        r->dx = RW(r->si);
        if (r->dx == 0) {
            r->si = (uint16_t)(r->si + 4);
            break;
        }
        CALL(0x1C5C, 0x1101);
        CALL(0x2974, 0x1104);
        CALL(0x1FB8, 0x1107);
        uint8_t bits = get8(0x725E) ? 3 : 1;
        set_lo(&r->ax, bits);
        r->bp = (uint16_t)(r->bp + (get8(0x725E) ? 14 : 6));
        if (!(r->bp & 0x8000)) {
            r->si = root;
            goto L_1141;
        }
        if ((get8(0x714E) & bits) == 0)
            break;
        r->si = (uint16_t)(r->si - 4);
    }
    /* 1134: the move chosen goes first. */
    CALL(0x11A6, 0x1137);
    set16(0x70A4, 0);
    set16(0x7152, 0);
    r->ax = root;
L_1141:
    CALL(0x0632, 0x1145);
    goto L_10C7;
L_1125:
    /* Failing low: the window from 0. */
    r->ax = 0;
    set16(V_WINDOW_LOW, 0);
    set16(V_SCORE, 0);
    set_lo(&r->dx, 0x2A);
    goto L_1089;
L_1147:
    /* A root move failed high (from 1466): it goes first, and the
     * iteration is searched again with the window from the new score.
     * (The call of 0AFD at 1163 is a bare ret.) */
    CALL(0x11A6, 0x114A);
    set16(V_ALPHA_NEG, 0);
    r->ax = get16(V_WINDOW_LOW);
    set16(V_SCORE, r->ax);
    r->di = 0x7050;
    set_lo(&r->dx, 0x25);
    r->si = root;
    goto L_1089;
}
