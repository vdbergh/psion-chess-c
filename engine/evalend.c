/* Richard Lang's evaluation, its last part (Psion Chess 2.13,
 * 0259:2993..2A3B..2CDD, 2CDE..2E2D), rewritten by hand from the lifted
 * code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The evaluation (2974) runs the pieces' handlers in the order of the
 * piece lists (docs/stack.md, pattern 2). The black king's handler, at
 * 2A3B, comes last and finishes the evaluation (pattern 5):
 *
 * 1. King safety (2A3B..2A85, 2CDE..2D11): whether the king of the side
 *    that has just moved is attacked, using the attack tables the
 *    handlers built.
 * 2. The work list (2A85..2A39, items handled by 2993, 29C4, 29DF): the
 *    pinned pieces the sliders found. A pinned piece's attacks, except
 *    along the pin, are taken out of its side's attack table.
 * 3. The pawn structure (2A8A..2B0A, with the pawns on the seventh rank
 *    at 2D13..2E1D), from the masks per file at 5A52 and the tables at
 *    6A00..6D00. The result is kept at 5A60.
 * 4. The exchanges (2B1E..2C48): for each piece of each side, what it
 *    can lose on its square, from both sides' attack tables (which are
 *    cleared on the way). The two largest threats of each side are kept
 *    at 702..705, and where the largest is at 706.
 * 5. The score (2C4A..2CDD), returned in BP, with flags for the move
 *    written into its move-list entry.
 *
 * The memory and all the registers at the return are those of Lang's
 * code, so this works on the registers as they are, in *r. Built with
 * -DPSION_CHECK_HANDWRITTEN, every call runs both versions and compares
 * them (see tools/lift.py).
 */
#include "psion_engine.h"
#include "handwritten.h"

#define RB(a) psion_rb((uint16_t)(a))
#define RW(a) psion_rw((uint16_t)(a))
#define WB(a, v) psion_wb((uint16_t)(a), (uint8_t)(v))
#define WW(a, v) psion_ww((uint16_t)(a), (uint16_t)(v))

/* PF after an operation with this 8-bit result: set if even parity. The
 * board's border squares have even parity, pieces odd. */
#define EVEN(x) (psion_parity[(uint8_t)(x)])

/* The halves of a register. */
static uint8_t lo(uint16_t x) { return (uint8_t)x; }
static uint8_t hi(uint16_t x) { return (uint8_t)(x >> 8); }
static void set_lo(uint16_t *x, uint8_t v) { *x = (uint16_t)((*x & 0xFF00) | v); }
static void set_hi(uint16_t *x, uint8_t v) { *x = (uint16_t)((*x & 0x00FF) | v << 8); }
static void swap16(uint16_t *a, uint16_t *b) { uint16_t t = *a; *a = *b; *b = t; }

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

static uint16_t lodsw(struct psion_regs *r)
{
    uint16_t v = RW(r->si);
    r->si = (uint16_t)(r->si + 2);
    return v;
}

static uint8_t lodsb(struct psion_regs *r)
{
    uint8_t v = RB(r->si);
    r->si = (uint16_t)(r->si + 1);
    return v;
}

/* sub [a],v (a word). */
static void sub_word(uint16_t a, uint16_t v)
{
    WW(a, RW(a) - v);
}

/* 2E20: 1B69 for the square at DI, with BX, CX, DX, DI kept (on the
 * stack, as Lang's code does). Called from `ret`'s caller. */
static void call_2E20(struct psion_regs *r, uint16_t ret)
{
    push(r, ret);
    push(r, r->bx);
    push(r, r->cx);
    push(r, r->dx);
    push(r, r->di);
    r->bx = r->di;
    psion_lifted_call(0x1B69, 0x2E29, r);
    r->di = pop(r);
    r->dx = pop(r);
    r->cx = pop(r);
    r->bx = pop(r);
    (void)pop(r);
}

/* --- 2. The work list --------------------------------------------- */

/* 2993: a pinned slider. Its steps (a word, then bytes, ending in 0),
 * except along the pin (CL), in both directions. */
static void item_slider(struct psion_regs *r)
{
    swap16(&r->si, &r->ax);
    uint8_t cl = lo(r->cx);
    if (cl & 0x80)
        set_lo(&r->cx, (uint8_t)-cl);
    r->ax = lodsw(r);
    for (;;) {
        if (lo(r->ax) != lo(r->cx)) {
            uint8_t ah;
            do {
                r->bx = (uint16_t)(r->bx + r->ax);
                ah = hi(r->ax) | RB(r->bx);
                set_hi(&r->ax, ah);
            } while (ah == 0);
            if (!EVEN(ah))
                sub_word((uint16_t)(r->bx + r->di), r->dx);
            r->ax = (uint16_t)(int16_t)(int8_t)lo(r->ax);   /* cbw */
            r->bx = (uint16_t)(r->bx - r->ax);
            set_lo(&r->bx, hi(r->cx));
            do {
                r->bx = (uint16_t)(r->bx - r->ax);
                ah = hi(r->ax) | RB(r->bx);
                set_hi(&r->ax, ah);
            } while (ah == 0);
            if (!EVEN(ah))
                sub_word((uint16_t)(r->bx + r->di), r->dx);
            r->ax = (uint16_t)(int16_t)(int8_t)lo(r->ax);   /* cbw */
            r->bx = (uint16_t)(r->bx + r->ax);
            set_lo(&r->bx, hi(r->cx));
        }
        set_lo(&r->ax, lodsb(r));
        if (lo(r->ax) == 0)
            return;
    }
}

/* 29C4: a pinned knight: all its steps (from 42h before it). */
static void item_knight(struct psion_regs *r)
{
    swap16(&r->si, &r->ax);
    set_hi(&r->ax, 0);
    r->bx = (uint16_t)(r->bx - 0x42);
    for (;;) {
        uint8_t ah = hi(r->ax) | RB(r->bx);
        set_hi(&r->ax, ah);
        if (ah != 0) {
            if (!EVEN(ah))
                sub_word((uint16_t)(r->bx + r->di), r->dx);
            set_hi(&r->ax, 0);
        }
        set_lo(&r->ax, lodsb(r));
        if (lo(r->ax) == 0) {
            r->bx = 0x5B00;
            return;
        }
        r->bx = (uint16_t)(r->bx + r->ax);
    }
}

/* 29DF: a pinned pawn: its two captures, except along the pin. */
static void item_pawn(struct psion_regs *r)
{
    r->bx = (uint16_t)(r->bx + r->ax);
    uint8_t cl = lo(r->cx);
    int second = 1;
    if (lo(r->ax) != cl) {
        cl = (uint8_t)-cl;
        set_lo(&r->cx, cl);
        if (lo(r->ax) != cl) {
            uint8_t ch = RB(r->bx);
            set_hi(&r->cx, ch);
            if (ch != 0 && !EVEN(ch))
                sub_word((uint16_t)(r->bx + r->di), r->dx);
            r->ax = (uint16_t)(r->ax + 4);
            if (lo(r->ax) == cl)
                return;
            cl = (uint8_t)-cl;
            set_lo(&r->cx, cl);
            if (lo(r->ax) == cl)
                return;
            second = 1;
        }
    }
    if (second) {
        r->bx = (uint16_t)(r->bx + 4);
        uint8_t al = RB(r->bx);
        set_lo(&r->ax, al);
        if (al != 0 && !EVEN(al))
            sub_word((uint16_t)(r->bx + r->di), r->dx);
    }
}

/* 2A27..2A39, 2A11: the items on the stack, down to the zero that 2974
 * pushed. An item is a square (high byte) and the pin's step (low). If
 * the same square comes again further down, the item is dropped and the
 * other gets step 1. */
static void work_list(struct psion_regs *r, uint16_t first)
{
    r->cx = first;
    while (r->cx != 0) {
        /* 2A2A: look for the same square further down. */
        r->si = r->sp;
        int dup = 0;
        for (;;) {
            r->ax = lodsw(r);
            if (r->ax == 0)
                break;
            if (hi(r->ax) == hi(r->cx)) {
                WB(r->si - 2, 1);
                dup = 1;
                break;
            }
        }
        if (!dup) {
            /* 2A11: the piece's row in the table at 077E. */
            set_lo(&r->bx, hi(r->cx));
            r->ax = (uint16_t)((0xB8 & RB(r->bx)) + 0x077E);
            swap16(&r->si, &r->ax);
            r->ax = lodsw(r);
            swap16(&r->di, &r->ax);         /* the attack table */
            r->ax = lodsw(r);               /* the steps */
            r->dx = RW(r->si + 2);          /* the weight */
            switch (RW(r->si)) {
            case 0x2993:
                item_slider(r);
                break;
            case 0x29C4:
                item_knight(r);
                break;
            case 0x29DF:
                item_pawn(r);
                break;
            default:
                psion_fault(RW(r->si), "evaluation: unknown item handler");
            }
        }
        r->cx = pop(r);
    }
}

/* --- 1. King safety ----------------------------------------------- */

/* 2CEA: the king is in check: 1B69 on the side's pieces (AX: the head
 * of its list). */
static void in_check(struct psion_regs *r)
{
    psion_lifted_call(0x1B69, 0x2CED, r);
    swap16(&r->dx, &r->ax);
    set_hi(&r->ax, 0x80);
    WW(0x0708, r->ax);
}

static void king_attacked(struct psion_regs *r, int bonus)
{
    r->bp = (uint16_t)(r->bp + bonus);
    r->ax = 0x9001;
    WW(0x0708, r->ax);
}

static void king_safety(struct psion_regs *r)
{
    uint8_t al = RB(0x5A72);
    set_lo(&r->ax, al);
    uint8_t cl = al & 3;
    set_lo(&r->cx, cl);
    r->bp = (uint16_t)((int16_t)r->bp >> cl);   /* sar bp,cl */
    if (!(al & 0x80)) {
        /* White to move: the black king, at 67DE. */
        uint16_t k = RW(0x67DE);
        r->ax = r->bx;
        r->bx = k;
        al = (uint8_t)(RB(r->bx + 0x300) + RB(r->bx + 0x180));
        set_lo(&r->ax, al);
        if (al == 0)
            return;
        r->bp = (uint16_t)(r->bp + 2);
        uint8_t ah = RB(r->bx + 0x180);
        set_hi(&r->ax, ah);
        if (ah == 0)
            goto mark;
        /* 2CDE */
        if (EVEN(ah & 0x15))
            { king_attacked(r, 8); return; }
        ah = (uint8_t)(ah - al);
        set_hi(&r->ax, ah);
        if (ah != 0)
            { king_attacked(r, 8); return; }
        r->ax = RW(0x5A48);
        { in_check(r); return; }
    } else {
        /* Black to move: the white king, at 675E. */
        uint16_t k = RW(0x675E);
        r->ax = r->bx;
        r->bx = k;
        al = (uint8_t)(RB(r->bx + 0x480) + RB(r->bx + 0x190));
        set_lo(&r->ax, al);
        if (al == 0)
            return;
        r->bp = (uint16_t)(r->bp - 2);
        uint8_t ah = RB(r->bx + 0x190);
        set_hi(&r->ax, ah);
        if (ah == 0)
            goto mark;
        /* 2D02 */
        if (EVEN(ah & 0x15))
            { king_attacked(r, -8); return; }
        ah = (uint8_t)(ah - al);
        r->ax = RW(0x5A4A);
        if (ah == 0)
            { in_check(r); return; }
        { king_attacked(r, -8); return; }
    }
mark:
    set_lo(&r->ax, 0x80);
    WB(0x0709, 0x80);
}

/* --- 3. The pawn structure ---------------------------------------- */

/* 2D13..2D94 (white) and 2D96..2E18 (black): the pawns on the seventh
 * rank, in the masks BL (white, from 5A5D) and CL (black, from 5A52),
 * one bit per file. */
static void seventh_rank(struct psion_regs *r, int black)
{
    uint8_t bl = black ? lo(r->cx) : lo(r->bx);
    set_lo(&r->bx, bl);
    if (bl == 0)
        return;
    r->di = black ? 0x5B0E : 0x5BEE;
    /* The set bits from the highest down. DI goes down two bytes for each
     * bit skipped on the way to a set one (2D1C), but not for a set bit
     * that follows one just handled (2D92: Lang's code handles it at the
     * same DI). */
    for (;;) {
        while (!(bl & 0x80)) {
            r->di = (uint16_t)(r->di - 2);
            bl = (uint8_t)(bl + bl);
        }
        set_lo(&r->bx, bl);
        uint8_t al = RB(r->di);
        set_lo(&r->ax, al);
        if (al == 0) {
            /* The square ahead is empty: the side's pieces that can
             * stop the pawn (the first slot whose handler & 11h is 0,
             * and with a value; see the slots at [si+1Eh]). */
            r->si = RW(black ? 0x5A46 : 0x5A44);
            for (;;) {
                r->ax = lodsw(r);
                al = lo(r->ax) & 0x11;
                set_lo(&r->ax, al);
                if (al != 0)
                    continue;
                al = RB(r->si + 0x1E);
                set_lo(&r->ax, al);
                if (al == 0)
                    break;
                al = (uint8_t)(al - 0x10);
                set_lo(&r->ax, al);
                if (!(al & 0x80))
                    break;
            }
            int to_move = black ? !(lo(r->dx) & 0x80) : (lo(r->dx) & 0x80) != 0;
            int sgn = black ? 1 : -1;
            uint16_t own = black ? 0x480 : 0x300, opp = black ? 0x300 : 0x480;
            if (!to_move) {
                if (al != 0) {
                    r->bp = (uint16_t)(r->bp + sgn * 6);
                    r->ax = RW(r->di + own);
                    if (r->ax == 0) {
                        /* Is the square ahead safe? 1B69 with the pawn
                         * taken off its square. */
                        uint16_t behind = (uint16_t)(r->di + (black ? 0x20 : -0x20));
                        uint16_t t = RW(behind);
                        WW(behind, r->ax);
                        r->ax = t;
                        push(r, r->ax);
                        r->ax = RW(black ? 0x5A4A : 0x5A48);
                        call_2E20(r, black ? 0x2DDC : 0x2D57);
                        uint16_t v = pop(r);
                        if (!black)
                            r->ax = v;
                        WW(behind, v);
                        if (r->zf)
                            r->bp = (uint16_t)(r->bp + sgn * 0x20);
                    }
                } else {
                    /* 2D62, 2DE6 */
                    al = RB(r->di + own + 1);
                    set_lo(&r->ax, al);
                    if (al == 0) {
                        r->bp = (uint16_t)(r->bp + sgn * 0x48);
                    } else {
                        al = RB(r->di + opp + 1);
                        set_lo(&r->ax, al);
                        if (al != 0)
                            r->bp = (uint16_t)(r->bp + sgn * 0x48);
                    }
                }
            } else {
                WB(0x0709, RB(0x0709) | 0x18);
                if (al == 0) {
                    /* 2D7E, 2E02 */
                    al = RB(r->di + opp + 1);
                    set_lo(&r->ax, al);
                    if (al != 0) {
                        r->bp = (uint16_t)(r->bp + sgn * 0x48);
                    } else {
                        al = black
                            ? (uint8_t)(RB(r->di + 0x49F) | RB(r->di + 0x481) | RB(r->di + 0x4A3))
                            : (uint8_t)(RB(r->di + 0x2E3) | RB(r->di + 0x301) | RB(r->di + 0x2DF));
                        set_lo(&r->ax, al);
                        if (al == 0)
                            r->bp = (uint16_t)(r->bp + sgn * 0x48);
                    }
                }
            }
        }
        bl = lo(r->bx);
        bl = (uint8_t)(bl + bl);
        set_lo(&r->bx, bl);
        if (bl == 0)
            return;
    }
}

static void pawn_structure(struct psion_regs *r)
{
    uint8_t al = RB(0x5A72);
    set_lo(&r->ax, al);
    if (al & 0x80)
        WB(0x0708, RB(0x0708) | 0x10);
    swap16(&r->dx, &r->ax);
    r->ax = RW(0x5A60);
    if (hi(r->ax) != 0) {
        r->si = 0x5A52;
        if (lo(r->dx) & 0x40) {
            al = lodsb(r);
            set_lo(&r->ax, al);
            set_lo(&r->cx, al);
            set_lo(&r->bx, RB(r->si + 0x0A));
            al |= lo(r->bx);
            set_lo(&r->ax, al);
            if (al != 0) {
                seventh_rank(r, 0);
                seventh_rank(r, 1);
                r->si = 0x5A53;
            } else {
                WB(0x5A61, al);
            }
            /* 2AB3: the masks per file through the tables at 6D00. */
            set_lo(&r->dx, lo(r->cx));
            r->bx = 0x6D00;
            r->di = 5;
            set_hi(&r->cx, 0xFF);
            al = lodsb(r);
            set_lo(&r->ax, al);
            set_hi(&r->ax, al);
            set_hi(&r->dx, al);
            do {
                al = RB(r->bx + lo(r->ax));
                set_lo(&r->ax, al);
                set_hi(&r->cx, hi(r->cx) & al);
                al = RB(r->si);
                set_lo(&r->ax, al);
                set_lo(&r->dx, lo(r->dx) | al);
                al = RB(r->bx + al);
                set_lo(&r->ax, al);
                set_hi(&r->ax, hi(r->ax) & al);
                al = lodsb(r);
                al &= hi(r->cx);
                set_lo(&r->ax, al);
                set_lo(&r->cx, lo(r->cx) | al);
                al = lodsb(r);
                set_lo(&r->ax, al);
                set_hi(&r->ax, hi(r->ax) | al);
                set_hi(&r->dx, hi(r->dx) | al);
                r->di = (uint16_t)(r->di - 1);
            } while (r->di != 0);
            set_hi(&r->bx, (uint8_t)(hi(r->bx) - 1));
            al = RB(r->bx + lo(r->cx));
            set_lo(&r->bx, hi(r->ax));
            al = (uint8_t)(al - RB(r->bx));
            set_lo(&r->ax, al);
        } else {
            /* 2AE7: no pawn can promote soon: the masks or'ed. */
            r->ax = lodsw(r);
            swap16(&r->dx, &r->ax);
            for (int i = 0; i < 5; i++) {
                r->ax = lodsw(r);
                r->dx |= r->ax;
            }
            r->ax = 0;
        }
        /* 2AFA */
        r->bx = 0x6B00;
        set_lo(&r->bx, lo(r->dx));
        al = (uint8_t)(lo(r->ax) + RB(r->bx));
        set_lo(&r->bx, hi(r->dx));
        al = (uint8_t)(al - RB(r->bx - 0x100));
        set_lo(&r->ax, al);
        WB(0x5A60, al);
    }
    /* 2B0A */
    r->ax = (uint16_t)(int16_t)(int8_t)lo(r->ax);
    r->bp = (uint16_t)(r->bp + r->ax);
    r->bp = (uint16_t)(r->bp + RW(0x5A42));
}

/* --- 4. The exchanges --------------------------------------------- */

/* 2B8E..2BE2: what the piece on BX can lose, from the attackers in CX
 * (the opponent's) and DX (its own), with the piece values at 68C0..
 * and 69C0... AH is the piece's value on entry, the threat after. */
static int exchange(struct psion_regs *r)
{
    r->bx = 0x68C0;
    uint8_t bl = (uint8_t)(0xC0 & lo(r->dx));
    set_lo(&r->bx, bl);
    if (bl == 0)
        r->bp = (uint16_t)(r->bp - RW(0x714A));
    bl |= lo(r->dx);
    set_lo(&r->bx, bl);
    uint8_t al = hi(r->ax);
    set_lo(&r->dx, 0xFF);
    if (bl == 0) {
        uint8_t dh = hi(r->dx);
        set_hi(&r->dx, bl);
        set_lo(&r->bx, dh);
        r->bp = (uint16_t)(r->bp - 1);
    }
    /* BA4 */
    {
        uint8_t t = lo(r->cx);
        set_lo(&r->cx, lo(r->bx));
        set_lo(&r->bx, t);
    }
    al = (uint8_t)(al - RB(r->bx));
    set_lo(&r->ax, al);
    if (!(al & 0x80))
        goto baa;
    goto bac;
baa:
    set_lo(&r->dx, al);
bac:
    bl = RB(r->bx + 0x100);
    set_lo(&r->bx, bl);
    if (bl == 0) {
        bl = hi(r->cx);
        set_lo(&r->bx, bl);
        if (bl == 0)
            goto c1c;
        set_hi(&r->cx, 0);
    }
    r->bp = (uint16_t)(r->bp - 1);
    {
        uint8_t t = lo(r->cx);
        set_lo(&r->cx, lo(r->bx));
        set_lo(&r->bx, t);
    }
    al = (uint8_t)(al + RB(r->bx));
    set_lo(&r->ax, al);
    if ((uint8_t)(al - hi(r->ax)) & 0x80) {
        if ((uint8_t)(al - lo(r->dx)) & 0x80)
            goto c1c;
        set_hi(&r->ax, al);
    }
    bl = RB(r->bx + 0x100);
    set_lo(&r->bx, bl);
    if (bl == 0) {
        bl = hi(r->dx);
        set_lo(&r->bx, bl);
        if (bl == 0)
            return 1;           /* BE4 */
        set_hi(&r->dx, 0);
        r->bp = (uint16_t)(r->bp - 1);
    }
    {
        uint8_t t = lo(r->cx);
        set_lo(&r->cx, lo(r->bx));
        set_lo(&r->bx, t);
    }
    al = (uint8_t)(al - RB(r->bx));
    set_lo(&r->ax, al);
    if ((uint8_t)(al - lo(r->dx)) & 0x80)
        goto bac;
    if ((uint8_t)(al - hi(r->ax)) & 0x80)
        goto baa;
    return 1;
c1c:
    set_hi(&r->ax, lo(r->dx));
    return !(hi(r->ax) & 0x80) ? 1 : 0;
}

/* 2BE4..2C48: keep the threat AH among the two largest of the side
 * (702/703 for white, 704/705 for black; 706: the square of white's
 * largest). */
static void record_threat(struct psion_regs *r)
{
    uint8_t al = RB(0x0708);
    set_lo(&r->ax, al);
    if (!(al & 0x10)) {
        uint8_t bl = RB(r->si - 2);
        set_lo(&r->bx, bl);
        if (al == bl) {
            set_hi(&r->ax, (uint8_t)(hi(r->ax) + 2));
            WB(0x0709, RB(0x0709) | 0x40);
        }
        al = RB(0x0702);
        set_lo(&r->ax, al);
        if (hi(r->ax) >= al) {
            r->ax = (uint16_t)(hi(r->ax) | al << 8);
            WW(0x0702, r->ax);
            WB(0x0706, lo(r->bx));
        } else if (hi(r->ax) > RB(0x0703)) {
            WB(0x0703, hi(r->ax));
        }
    } else {
        al = RB(0x0704);
        set_lo(&r->ax, al);
        if (hi(r->ax) > al) {
            r->ax = (uint16_t)(hi(r->ax) | al << 8);
            WW(0x0704, r->ax);
        } else if (hi(r->ax) > RB(0x0705)) {
            WB(0x0705, hi(r->ax));
        }
    }
}

/* 2B29..2B4A (white, DI = 2B29) and 2B6D..2B8C (black, DI = 2B6D): the
 * side's pieces, from the squares at SI. Returns at the end of the list
 * (a slot without a value at [si+1Eh]). */
static void exchanges(struct psion_regs *r, int black)
{
    uint16_t mine = black ? 0x190 : 0x180, theirs = black ? 0x180 : 0x190;
    uint16_t mine2 = black ? 0x480 : 0x300, theirs2 = black ? 0x300 : 0x480;
    for (;;) {
        /* lodsw; xchg bx,ax: the next piece's square. */
        uint16_t sq = lodsw(r);
        r->ax = r->bx;
        r->bx = sq;
        uint16_t t = RW(r->bx + theirs);
        WW(r->bx + theirs, r->cx);
        r->cx = (uint16_t)(t + RW(r->bx + theirs2));
        if (r->cx == 0) {
            WW(r->bx + mine, r->cx);
            continue;
        }
        if (lo(r->cx) == 0) {
            /* xchg ch,cl; and cl,0C0h */
            r->cx = (uint16_t)((lo(r->cx) << 8) | (hi(r->cx) & 0xC0));
            if (lo(r->cx) == 0) {
                WW(r->bx + mine, r->cx);
                continue;
            }
        }
        uint8_t ah = RB(r->si + 0x1E);
        set_hi(&r->ax, ah);
        if (ah == 0)
            return;
        t = RW(r->bx + mine);
        WW(r->bx + mine, r->dx);
        r->dx = (uint16_t)(t + RW(r->bx + mine2));
        if (r->dx == 0 || exchange(r))
            record_threat(r);
        r->cx = 0;
        r->dx = 0;
    }
}

/* --- 5. The score ------------------------------------------------- */

static uint32_t score(struct psion_regs *r)
{
    r->ax = RW(0x0702);
    swap16(&r->dx, &r->ax);
    r->ax = RW(0x0704);
    swap16(&r->cx, &r->ax);
    r->ax = RW(0x0708);
    if (lo(r->ax) & 0x10) {
        set_lo(&r->ax, lo(r->ax) & 0xEF);
        r->bp = (uint16_t)-r->bp;
    }
    push(r, r->bp);
    r->bx = 0;
    int threatened;
    if (r->ax & 0x8000) {
        swap16(&r->bx, &r->ax);
        set_lo(&r->ax, lo(r->ax) | lo(r->dx));
        threatened = lo(r->ax) != 0;
        if (!threatened) {
            r->di = r->bp;
            if (lo(r->cx) == 0)
                goto done;
            r->bp = (uint16_t)(r->bp + 1);
            goto own_threat;
        }
    } else {
        set_lo(&r->ax, RB(0x0706));
        swap16(&r->bx, &r->ax);
        set_lo(&r->ax, lo(r->ax) | lo(r->dx));
        threatened = lo(r->ax) != 0;
        if (!threatened) {
            r->di = r->bp;
            if (lo(r->cx) == 0)
                goto done;
            goto own_threat;
        }
    }
    /* 2C6C: the side to move's largest threat counts twice, the second
     * once. */
    r->bp = (uint16_t)(r->bp - r->ax);
    r->bp = (uint16_t)(r->bp - r->ax);
    set_lo(&r->bx, lo(r->bx) | 0x10);
    set_lo(&r->ax, hi(r->dx));
    r->bp = (uint16_t)(r->bp - r->ax);
    r->di = r->bp;
    if (lo(r->cx) == 0)
        goto done;
    set_lo(&r->ax, lo(r->cx));
    r->di = (uint16_t)(r->di + r->ax);
    r->di = (uint16_t)(r->di + r->ax);
    if (hi(r->bx) & 0x40) {
        set_hi(&r->bx, hi(r->bx) | 0x30);
        goto last_move;
    }
    goto more;
own_threat:
    set_lo(&r->ax, lo(r->cx));
    r->di = (uint16_t)(r->di + r->ax);
    r->di = (uint16_t)(r->di + r->ax);
more:
    r->bp = (uint16_t)(r->bp + 2);
    set_hi(&r->bx, hi(r->bx) | 0x30);
    if (hi(r->cx) == 0)
        goto last_move;
    r->bp = (uint16_t)(r->bp + 3);
    set_hi(&r->cx, (uint8_t)(hi(r->cx) - 0x10));
    if (!(hi(r->cx) & 0x80))
        r->bp = (uint16_t)(r->bp + 2);
    set_lo(&r->ax, RB(0x5A71) & 0xB0);
    if (lo(r->ax) != 0)
        goto done;
last_move:
    set_lo(&r->ax, RB(0x5A70) & 0x10);
    if (lo(r->ax) != 0)
        set_hi(&r->bx, hi(r->bx) & 0xDF);
done:
    /* 2CCB: the flags for the move, in its entry in the move list. */
    r->cx = pop(r);
    r->si = pop(r);
    WB(r->si + 2, lo(r->bx));
    WB(r->si + 3, RB(r->si + 3) | hi(r->bx));
    uint16_t ply = RW(0x7076);
    uint32_t sum = (uint32_t)0x704C + ply;
    r->bx = (uint16_t)sum;
    r->cf = (uint8_t)(sum >> 16);
    r->zf = r->bx == 0;
    r->sf = (uint8_t)(r->bx >> 15);
    r->pf = EVEN(r->bx);
    r->dx = RW(r->bx - 2);
    return pop(r);              /* ret */
}

/* 2A3B: the black king's handler, which finishes the evaluation. */
uint32_t psion_eval_finish(struct psion_regs *r)
{
    if (r->df)
        psion_fault(0x2A3B, "evaluation with the direction flag set");
    king_safety(r);
    work_list(r, pop(r));
    pawn_structure(r);
    r->cx = 0;
    r->dx = 0;
    r->si = RW(0x5A44);
    r->di = 0x2B29;
    exchanges(r, 0);
    /* 2B50: the other side. */
    WB(0x0708, RB(0x0708) ^ 0x10);
    r->cx = 0;
    r->bp = (uint16_t)-r->bp;
    r->si = RW(0x5A46);
    r->di = 0x2B6D;
    exchanges(r, 1);
    return score(r);
}
