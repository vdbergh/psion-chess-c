/* Richard Lang's random numbers, test for repetitions, and the origin of
 * a piece through a list of moves (Psion Chess 2.13, 0259:4186..41A0,
 * 41A1..4206 with 4207..423E, and 4373..438F), rewritten by hand from the
 * lifted code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 *   4186  the next random number: 714E += rol(X,5) - (ror(X+5,7) ^ X),
 *         X = 714E; AX the step
 *   41BC  whether the position repeats: back from the move before AX
 *         (the list of moves made, a word each: from and to), up to the
 *         last irreversible move (any of the bits 1111h), while at most
 *         four pieces have moved and all have come back to where they
 *         started (BX, CX, DX, BP follow them: a count when 1, else the
 *         piece's square now and then); ZF set (and AL as the parity of
 *         the distance in plies matches 5A4C) for a repetition with the
 *         same side to move
 *   41B5  41BC from the current ply (7264 + 7076): psion_repeats(),
 *         readable C, for the hand-written search
 *   41A1  a second repetition (41BC twice), unless 5A73 is 100 or more
 *         (then AL = 0, ZF set)
 *   4373  the square the piece on AL started from, following the list
 *         of moves (byte pairs, backwards from BX, ending in FFh): AH
 *
 * The memory, the registers and the flags at the return are those of
 * Lang's code. Built with -DPSION_CHECK_HANDWRITTEN, every call runs
 * both versions and compares them (see tools/lift.py).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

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

static void xchg(uint16_t *a, uint16_t *b)
{
    uint16_t t = *a;
    *a = *b;
    *b = t;
}

/* 4186 */
uint32_t psion_random(struct psion_regs *r)
{
    r->ax = VARS->random;
    push(r, r->bx);
    r->bx = r->ax;
    r->bx = add16(r, r->bx, 5);
    set_lo(&r->cx, 7);
    r->bx = (uint16_t)(r->bx >> 7 | r->bx << 9);                /* ror bx,7 */
    r->cf = (uint8_t)(r->bx >> 15);
    r->bx ^= r->ax;
    flags16(r, r->bx, 0);
    set_lo(&r->cx, 5);
    r->ax = (uint16_t)(r->ax << 5 | r->ax >> 11);               /* rol ax,5 */
    r->cf = (uint8_t)(r->ax & 1);
    r->ax = sub16(r, r->ax, r->bx);
    VARS->random = (uint16_t)(add16(r, VARS->random, r->ax));
    r->bx = pop(r);
    return HAND_RET;
}

/* 41C0: the test, with the moves before DI. */
static uint32_t repetition(struct psion_regs *r)
{
L_41C0:
    r->bx = 1;
    r->cx = r->bx;
    r->dx = r->bx;
L_41C7:
    r->bp = 1;
L_41CA:
    /* The move before: irreversible ends the test (ZF clear). */
    r->di = dec16(r, r->di);
    r->di = dec16(r, r->di);
    r->ax = hist16(r->di);
    flags16(r, r->ax & 0x1111, 0);
    if (r->ax & 0x1111)
        return HAND_RET;
    /* The first piece (BX): a free slot takes the move. */
    r->bx = dec16(r, r->bx);
    if (r->zf) {
        xchg(&r->bx, &r->ax);
        goto L_41CA;
    }
    r->bx = inc16(r, r->bx);
    cmp8(r, lo(r->ax), hi(r->bx));
    if (!r->zf)
        goto L_41F0;
    /* It moved again: from where it now is to... */
    cmp8(r, hi(r->ax), lo(r->bx));
    set_hi(&r->bx, hi(r->ax));
    if (!r->zf)
        goto L_41CA;
    /* ...back where it was: the slot is free; if it was the only one, a
     * repetition (if the side to move is the same). */
    r->cx = dec16(r, r->cx);
    if (r->zf)
        goto L_4233;
    r->cx = inc16(r, r->cx);
    r->bx = r->cx;
    r->cx = r->dx;
    r->dx = r->bp;
    goto L_41C7;
L_41F0:
    /* The second piece (CX). */
    r->cx = (uint16_t)(r->cx - 1);                              /* loop */
    if (r->cx == 0) {
        xchg(&r->cx, &r->ax);
        goto L_41CA;
    }
    r->cx = inc16(r, r->cx);
    cmp8(r, lo(r->ax), hi(r->cx));
    if (!r->zf)
        goto L_4207;
    cmp8(r, hi(r->ax), lo(r->cx));
    set_hi(&r->cx, hi(r->ax));
    if (!r->zf)
        goto L_41CA;
    r->cx = r->dx;
    r->dx = r->bp;
    goto L_41C7;
L_4207:
    /* The third piece (DX). */
    r->dx = dec16(r, r->dx);
    if (r->zf) {
        xchg(&r->dx, &r->ax);
        goto L_41CA;
    }
    r->dx = inc16(r, r->dx);
    cmp8(r, lo(r->ax), hi(r->dx));
    if (!r->zf)
        goto L_421C;
    cmp8(r, hi(r->ax), lo(r->dx));
    set_hi(&r->dx, hi(r->ax));
    if (!r->zf)
        goto L_41CA;
    r->dx = r->bp;
    goto L_41C7;
L_421C:
    /* The fourth piece (BP); a fifth ends the test (ZF clear). */
    r->bp = dec16(r, r->bp);
    if (r->zf) {
        xchg(&r->bp, &r->ax);
        goto L_41CA;
    }
    r->bp = inc16(r, r->bp);
    xchg(&r->bp, &r->dx);
    cmp8(r, lo(r->ax), hi(r->dx));
    if (!r->zf)
        return HAND_RET;                  /* with BP and DX exchanged */
    cmp8(r, hi(r->ax), lo(r->dx));
    set_hi(&r->dx, hi(r->ax));
    xchg(&r->bp, &r->dx);
    if (!r->zf)
        goto L_41CA;
    goto L_41C7;
L_4233:
    /* All back: a repetition if the distance has the parity of 5A4C;
     * else go on. */
    r->ax = r->di;
    {
        uint8_t al = (uint8_t)((lo(r->ax) ^ POSV->parity) & 0x02);
        set_lo(&r->ax, al);
        flags8(r, al, 0);
        if (al == 0)
            return HAND_RET;
    }
    goto L_41C0;
}

/* 41BC */
uint32_t psion_repetition(struct psion_regs *r)
{
    POSV->parity = lo(r->ax);
    xchg(&r->di, &r->ax);
    return repetition(r);
}


/* 41A1 */
uint32_t psion_repetition_twice(struct psion_regs *r)
{
    cmp8(r, STATE->reversible, 0x64);
    if (!r->cf) {
        set_lo(&r->ax, 0);
        flags8(r, 0, 0);
        return HAND_RET;
    }
    r->ax = GAME->history_end;
    (void)0x41AE;
    if (psion_repetition(r) != HAND_RET)
        psion_fault(0x41AB, "41BC returned elsewhere");
    if (!r->zf)
        return HAND_RET;
    return repetition(r);
}

/* 4373 */
uint32_t psion_origin_square(struct psion_regs *r)
{
    push(r, r->cx);
    uint8_t ah = 0xEE & lo(r->ax);
    flags8(r, ah, 0);
    set_hi(&r->ax, ah);
    for (;;) {
        r->bx = dec16(r, r->bx);
        uint8_t cl = hist8(r->bx);
        set_lo(&r->cx, cl);
        cmp8(r, cl, 0xFF);
        if (r->zf)
            break;
        r->bx = dec16(r, r->bx);
        cl &= 0xEE;
        flags8(r, cl, 0);
        set_lo(&r->cx, cl);
        cmp8(r, cl, hi(r->ax));
        if (r->zf) {
            ah = 0xEE & hist8(r->bx);
            flags8(r, ah, 0);
            set_hi(&r->ax, ah);
        }
    }
    r->cx = pop(r);
    return HAND_RET;
}

/* --- Readable C, for the hand-written search (the same effects on
 *     memory; no registers or flags). --- */

/* The test of 41C0: back from the move before *pos in the history of
 * moves (a word each, from-square high, to-square low), up to the last
 * irreversible move (any of the bits 1111h), following at most four
 * pieces: each one's original square (low byte) and its square now
 * (high byte), or 1 for none. Walking back, a move whose to-square is a
 * followed piece's square now moves it to the move's from-square; when it
 * is back on its original square it is no longer followed. When none is,
 * the position repeats the one at *pos; a repetition counts only with the
 * same side to move (the bit 1 of the history offset against parity),
 * else the walk goes on. Returns 1 for a repetition (*pos at it). */
static int repeats_from(uint16_t *pos, uint8_t parity)
{
    uint16_t piece[4];
restart:
    piece[0] = piece[1] = piece[2] = piece[3] = 1;
    for (;;) {
        *pos = (uint16_t)(*pos - 2);
        uint16_t move = hist16(*pos);
        if (move & 0x1111)
            return 0;                   /* irreversible */
        uint8_t to = (uint8_t)move, from = (uint8_t)(move >> 8);
        int k;
        for (k = 0; k < 4; k++) {
            if (piece[k] == 1)
                break;                  /* a new piece */
            if (to == (uint8_t)(piece[k] >> 8))
                break;                  /* a followed piece */
            if (k == 3)
                return 0;               /* a fifth piece */
        }
        if (piece[k] == 1) {
            piece[k] = move;
            continue;
        }
        int back = from == (uint8_t)piece[k];
        piece[k] = (uint16_t)(from << 8 | (uint8_t)piece[k]);
        if (!back)
            continue;
        if (k == 0 && piece[1] == 1) {
            /* All pieces back. */
            if (((*pos ^ parity) & 2) == 0)
                return 1;
            goto restart;
        }
        for (int j = k; j < 3; j++)
            piece[j] = piece[j + 1];
        piece[3] = 1;
    }
}

/* 41B5: whether the position after the current ply's move repeats one
 * since the last irreversible move, with the same side to move. */
int psion_repeats(void)
{
    uint16_t pos = (uint16_t)(GAME->history_end + PLY2);
    POSV->parity = (uint8_t)pos;
    return repeats_from(&pos, (uint8_t)pos);
}

/* 4186: the next random number (714E). */
void psion_random_next(void)
{
    uint16_t x = VARS->random;
    uint16_t b = (uint16_t)(x + 5);
    b = (uint16_t)((b >> 7 | b << 9) ^ x);
    uint16_t a = (uint16_t)((uint16_t)(x << 5 | x >> 11) - b);
    VARS->random = (uint16_t)((uint16_t)(x + a));
}
