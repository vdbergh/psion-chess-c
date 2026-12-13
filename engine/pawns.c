/* Richard Lang's set-up of the tables for the pawns (Psion Chess 2.13,
 * 0259:3D55..3F76), rewritten by hand from the lifted code
 * (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The squares are addresses in the word board at 5B00 (see
 * engine/tables.c). 3DA7 and 3E00 take the pawn's colour in SF (set:
 * black) and its square in SI.
 *
 *   3D55  from the list at SI (a value a square, ending in 0, negated
 *         for black, DH negative): the value added at DI+BX and its
 *         three images by the rotation of BL by CL and its xor with
 *         EEh; BX two on for each
 *   3D74  the pairs of squares at SI (a word; the next three bytes are
 *         squares to compare DL with): if DL is one of them, 10 more in
 *         6300 and 10 less in 6310 at both squares of the pair; tried
 *         again for the mirrored DL and pair while the xor leaves AX
 *         negative
 *   3DA7  a pawn's neighbours: 1 (or -1 for black) more at the tables
 *         0B20/0700 (0AF0/0710 for black) around it, as far as the
 *         squares beside it are empty or hold pawns
 *   3E00  a passed pawn (no enemy pawn ahead of it, or beside the
 *         squares ahead): its value by the distance of the enemy king
 *         and by 7059, the squares ahead of it, its neighbours, and the
 *         squares of the table at 0876 around the square in front of it
 *   3F9D  the square BX, unless it holds a piece other than a pawn, or a
 *         pawn beside a pawn: AH added at DI+BX, and beside it as far as
 *         the squares there are empty or hold pawns
 *   40EA  the tables at 6C00, 6B00 and 6A00, indexed by a byte of eight
 *         files' bits: 6C00 by the groups of adjacent bits (DL for the
 *         first bit of a group, DL+2 for each further one), 6B00 and
 *         6A00 (4148) from
 *         the values per file at SI and BP (for the kings' wings: 0929
 *         or 0931) and at 0950
 *   4148  a table at DI by a byte of eight files' bits: the values per
 *         file at BP for each group of adjacent bits, less the value at
 *         BX for each gap between groups, less one more after the first;
 *         at least 0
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

static uint8_t add8(struct psion_regs *r, uint8_t a, uint8_t b)
{
    unsigned s = (unsigned)a + b;
    flags8(r, (uint8_t)s, s > 0xFF);
    return (uint8_t)s;
}

static uint8_t sub8(struct psion_regs *r, uint8_t a, uint8_t b)
{
    flags8(r, (uint8_t)(a - b), a < b);
    return (uint8_t)(a - b);
}

static uint8_t inc8(struct psion_regs *r, uint8_t a)
{
    flags8(r, (uint8_t)(a + 1), r->cf);
    return (uint8_t)(a + 1);
}

static uint8_t dec8(struct psion_regs *r, uint8_t a)
{
    flags8(r, (uint8_t)(a - 1), r->cf);
    return (uint8_t)(a - 1);
}

static uint8_t neg8(struct psion_regs *r, uint8_t a)
{
    flags8(r, (uint8_t)(0u - a), a != 0);
    return (uint8_t)(0u - a);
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

static void mem8(struct psion_regs *r, uint16_t a,
                 uint8_t (*op)(struct psion_regs *, uint8_t, uint8_t), uint8_t v)
{
    WB(a, op(r, RB(a), v));
}

static void mem_inc(struct psion_regs *r, uint16_t a) { WB(a, inc8(r, RB(a))); }
static void mem_dec(struct psion_regs *r, uint16_t a) { WB(a, dec8(r, RB(a))); }

/* test byte [a],v: returns the and */
static uint8_t test_mem(struct psion_regs *r, uint16_t a, uint8_t v)
{
    uint8_t t = RB(a) & v;
    flags8(r, t, 0);
    return t;
}

/* ror bl,cl as the lifter has it: only CF changes. */
static void ror_bl(struct psion_regs *r)
{
    unsigned c = lo(r->cx) & 0x1F;
    unsigned x = lo(r->bx);
    unsigned k = c & 7;
    if (k) {
        uint8_t v = (uint8_t)((x >> k) | (x << (8 - k)));
        r->cf = v >> 7;
        set_lo(&r->bx, v);
    } else if (c) {
        r->cf = (uint8_t)(x >> 7);
    }
}

/* shr al,cl / shr bl,cl as the lifter has it. */
static uint8_t shr8_cl(struct psion_regs *r, uint8_t x)
{
    unsigned c = lo(r->cx) & 0x1F;
    if (c == 0)
        return x;
    uint8_t v = (uint8_t)(x >> c);
    flags8(r, v, (x >> (c - 1)) & 1);
    return v;
}

/* 3D55 */
uint32_t psion_pawn_pattern(struct psion_regs *r)
{
    uint8_t al;
    do {
        al = RB(r->si);
        r->si = (uint16_t)(r->si + (r->df ? -1 : 1));
        set_lo(&r->ax, al);
        flags8(r, hi(r->dx), 0);
        if (hi(r->dx) & 0x80) {
            al = neg8(r, al);
            set_lo(&r->ax, al);
        }
        push(r, r->bx);
        mem8(r, (uint16_t)(r->bx + r->di), add8, al);
        ror_bl(r);
        mem8(r, (uint16_t)(r->bx + r->di), add8, al);
        uint8_t bl = lo(r->bx) ^ 0xEE;
        flags8(r, bl, 0);
        set_lo(&r->bx, bl);
        mem8(r, (uint16_t)(r->bx + r->di), add8, al);
        ror_bl(r);
        mem8(r, (uint16_t)(r->bx + r->di), add8, al);
        r->bx = pop(r);
        r->bx = inc16(r, r->bx);
        r->bx = inc16(r, r->bx);
        flags8(r, al, 0);
    } while (al != 0);
    return HAND_RET;
}

/* 3D74 */
uint32_t psion_pawn_pairs(struct psion_regs *r)
{
    r->ax = RW(r->si);
    r->si = (uint16_t)(r->si + (r->df ? -2 : 2));
    for (;;) {
        uint8_t dl = lo(r->dx);
        int found = 0;
        for (int i = 0; i < 3 && !found; i++) {
            uint8_t b = RB(r->si + i);
            flags8(r, (uint8_t)(dl - b), dl < b);
            found = dl == b;
        }
        if (found)
            break;
        dl ^= 0xEE;
        flags8(r, dl, 0);
        set_lo(&r->dx, dl);
        r->ax ^= 0xEEEE;
        flags16(r, r->ax, 0);
        if (!(r->ax & 0x8000))
            return HAND_RET;
    }
    /* 3D8C */
    push(r, r->bx);
    r->bx = 0;
    flags16(r, 0, 0);
    set_lo(&r->bx, lo(r->ax));
    set_lo(&r->ax, 0x0A);
    mem8(r, (uint16_t)(r->bx + 0x6300), add8, 0x0A);
    mem8(r, (uint16_t)(r->bx + 0x6310), sub8, 0x0A);
    set_lo(&r->bx, hi(r->ax));
    mem8(r, (uint16_t)(r->bx + 0x6300), add8, 0x0A);
    mem8(r, (uint16_t)(r->bx + 0x6310), sub8, 0x0A);
    r->bx = pop(r);
    return HAND_RET;
}

/* 3DA7 */
uint32_t psion_pawn_neighbours(struct psion_regs *r)
{
    push(r, r->bp);
    uint8_t al;
    if (r->sf) {
        r->bx = 0x0AF0;
        r->bp = 0x0710;
        al = 0xFF;
    } else {
        r->bx = 0x0B20;
        r->bp = 0x0700;
        al = 0x01;
    }
    set_lo(&r->ax, al);
    uint16_t si = r->si;
    mem8(r, (uint16_t)(r->bx + si), add8, al);
    /* The left: if the square beside is empty or holds a pawn (odd
     * parity), and then on the right likewise. */
    uint8_t t = test_mem(r, (uint16_t)(si - 2), 0xFF);
    int right_only = t != 0 && EVEN(t);
    if (!right_only) {
        mem8(r, (uint16_t)(r->bx + si - 2), add8, al);
        mem8(r, (uint16_t)(r->bp + si - 2), add8, al);
        if (test_mem(r, (uint16_t)(r->bp + si + 0x1E), 0xFF))
            mem8(r, (uint16_t)(r->bp + si + 0x1E), add8, al);
        if (test_mem(r, (uint16_t)(r->bp + si - 0x22), 0xFF))
            mem8(r, (uint16_t)(r->bp + si - 0x22), add8, al);
        t = test_mem(r, (uint16_t)(si + 2), 0xFF);
        if (t != 0 && EVEN(t)) {
            r->bp = pop(r);
            return HAND_RET;
        }
    }
    /* 3DE6 */
    mem8(r, (uint16_t)(r->bx + si + 2), add8, al);
    mem8(r, (uint16_t)(r->bp + si + 2), add8, al);
    if (test_mem(r, (uint16_t)(r->bp + si + 0x22), 0xFF))
        mem8(r, (uint16_t)(r->bp + si + 0x22), add8, al);
    if (test_mem(r, (uint16_t)(r->bp + si - 0x1E), 0xFF))
        mem8(r, (uint16_t)(r->bp + si - 0x1E), add8, al);
    r->bp = pop(r);
    return HAND_RET;
}

/* xor al,dh; js (the colour's pawn); and al,28h; cmp al,28h */
static int enemy_pawn(struct psion_regs *r, uint8_t al)
{
    al ^= hi(r->dx);
    flags8(r, al, 0);
    set_lo(&r->ax, al);
    if (!(al & 0x80))
        return 0;
    al &= 0x28;
    set_lo(&r->ax, al);
    sub8(r, al, 0x28);
    return r->zf;
}

/* 3E00 */
uint32_t psion_passed_pawn(struct psion_regs *r)
{
    if (r->sf) {
        r->cx = 0x20;
        set_hi(&r->dx, 0x80);
    } else {
        r->cx = 0xFFE0;
        set_hi(&r->dx, 0x00);
    }
    push(r, r->bp);
    r->bp = r->si;
    r->bp = add16(r, r->bp, r->cx);
    r->bx = r->si;
    set_hi(&r->ax, hi(r->bx));
    set_lo(&r->dx, 0);
    /* The squares ahead, to the board's edge (BH changes): an enemy pawn
     * on the file or beside it stops it being passed. */
    int blocked = 0;
    for (;;) {
        r->dx = inc16(r, r->dx);
        r->dx = inc16(r, r->dx);
        r->bx = add16(r, r->bx, r->cx);
        sub8(r, hi(r->ax), hi(r->bx));
        if (hi(r->ax) != hi(r->bx))
            break;
        if (enemy_pawn(r, RB(r->bx))) {
            blocked = 1;
            break;
        }
        uint8_t al = RB(r->bx + 2);
        set_lo(&r->ax, al);
        flags8(r, al, 0);
        if (!EVEN(al) && enemy_pawn(r, al)) {
            blocked = 1;
            break;
        }
        al = RB(r->bx - 2);
        set_lo(&r->ax, al);
        flags8(r, al, 0);
        if (!EVEN(al) && enemy_pawn(r, al)) {
            blocked = 1;
            break;
        }
    }
    if (blocked) {
        set_hi(&r->dx, 2);                      /* 3E4F */
    } else {
        /* 3E54: the distance of the enemy king to the last square. */
        r->bx = sub16(r, r->bx, r->cx);
        uint8_t al = RB(0x675E);
        set_lo(&r->ax, al);
        if (!test_mem(r, r->si, 0x80)) {
            al = RB(0x67DE);
            set_lo(&r->ax, al);
        }
        r->cx = 0x0E0E;
        uint8_t cl = 0x0E & al;
        uint8_t ch = 0x0E & lo(r->bx);
        flags8(r, cl, 0);
        flags8(r, ch, 0);
        ch = sub8(r, ch, cl);
        if (ch & 0x80)
            ch = neg8(r, ch);
        set_lo(&r->cx, cl);
        set_hi(&r->cx, ch);
        al &= 0xE0;
        flags8(r, al, 0);
        uint8_t bl = lo(r->bx) & 0xE0;
        flags8(r, bl, 0);
        set_lo(&r->cx, 4);
        al = shr8_cl(r, al);
        bl = shr8_cl(r, bl);
        set_lo(&r->bx, bl);
        al = sub8(r, al, bl);
        flags8(r, al, 0);
        if (al & 0x80)
            al = neg8(r, al);
        set_lo(&r->ax, al);
        sub8(r, al, ch);
        if (!r->cf) {
            ch = al;
            set_hi(&r->cx, ch);
        }
        /* 3E87 */
        al = RB(0x7059);
        set_lo(&r->ax, al);
        uint8_t ah = 1;
        sub8(r, lo(r->dx), ch);
        if (r->cf) {
            ah = 2;
            flags8(r, al & 0x40, 0);
            if (!(al & 0x40))
                ah = 5;
        }
        set_hi(&r->ax, ah);
        set_hi(&r->dx, 3);
        set_lo(&r->dx, sub8(r, lo(r->dx), 7));
        if (r->sf)
            set_hi(&r->dx, 4);
        /* 3EA1: the pawn's square, and the squares ahead of it. */
        r->bx = r->si;
        ch = hi(r->bx);
        set_hi(&r->cx, ch);
        if (!test_mem(r, r->si, 0x80)) {
            mem8(r, (uint16_t)(r->si + 0x700), sub8, ah);
            flags8(r, al & 0x40, 0);
            if (!(al & 0x40))
                r->bp = sub16(r, r->bp, 0x20);
            for (;;) {
                r->bx = add16(r, r->bx, 0x20);
                sub8(r, ch, hi(r->bx));
                if (ch != hi(r->bx))
                    break;
                mem8(r, (uint16_t)(r->bx + 0x900), add8, 3);
                mem8(r, (uint16_t)(r->bx + 0x910), sub8, 2);
            }
        } else {
            mem8(r, (uint16_t)(r->si + 0x710), add8, ah);
            flags8(r, al & 0x40, 0);
            if (!(al & 0x40))
                r->bp = add16(r, r->bp, 0x20);
            for (;;) {
                r->bx = sub16(r, r->bx, 0x20);
                sub8(r, ch, hi(r->bx));
                if (ch != hi(r->bx))
                    break;
                mem8(r, (uint16_t)(r->bx + 0x910), sub8, 3);
                mem8(r, (uint16_t)(r->bx + 0x900), add8, 2);
            }
        }
    }
    /* 3EE6: the neighbours. */
    r->cx = 0x02FF;
    uint8_t cl = 0xFF, ch = 0x02;
    if (!test_mem(r, r->si, 0x80)) {
        sub8(r, RB(r->si + 0x40), cl);
        if (!r->zf) {
            sub8(r, RB(r->si + 2), cl);
            if (!r->zf) {
                mem_inc(r, (uint16_t)(r->si + 0x702));
                if (test_mem(r, (uint16_t)(r->si + 0x6E2), cl))
                    mem8(r, (uint16_t)(r->si + 0x6E2), add8, ch);
            }
            sub8(r, RB(r->si - 2), cl);
            if (!r->zf) {
                mem_inc(r, (uint16_t)(r->si + 0x6FE));
                if (test_mem(r, (uint16_t)(r->si + 0x6DE), cl))
                    mem8(r, (uint16_t)(r->si + 0x6DE), add8, ch);
            }
        }
        mem8(r, (uint16_t)(r->si + 0xAE0), sub8, hi(r->dx));
    } else {
        sub8(r, RB(r->si - 0x40), cl);
        if (!r->zf) {
            sub8(r, RB(r->si + 2), cl);
            if (!r->zf) {
                mem_dec(r, (uint16_t)(r->si + 0x712));
                if (test_mem(r, (uint16_t)(r->si + 0x732), cl))
                    mem8(r, (uint16_t)(r->si + 0x732), sub8, ch);
            }
            sub8(r, RB(r->si - 2), cl);
            if (!r->zf) {
                mem_dec(r, (uint16_t)(r->si + 0x70E));
                if (test_mem(r, (uint16_t)(r->si + 0x72E), cl))
                    mem8(r, (uint16_t)(r->si + 0x72E), sub8, ch);
            }
        }
        mem8(r, (uint16_t)(r->si + 0xB30), add8, hi(r->dx));
    }
    /* 3F4E: around the square in front (BP), by the steps at 0876; one
     * more for the last of the passed pawns (7058). */
    r->di = 0x0876;
    r->ax = 0;
    flags16(r, 0, 0);
    r->bx = r->bp;
    mem_dec(r, 0x7058);
    if (r->zf)
        set_hi(&r->dx, inc8(r, hi(r->dx)));
    do {
        r->bx = add16(r, r->bx, r->ax);
        sub8(r, RB(r->bx), cl);
        if (!r->zf) {
            mem8(r, (uint16_t)(r->bx + 0xB00), add8, hi(r->dx));
            mem8(r, (uint16_t)(r->bx + 0xB10), sub8, hi(r->dx));
        }
        r->bx = sub16(r, r->bx, r->ax);
        set_lo(&r->ax, RB(r->di));
        r->di = inc16(r, r->di);
        r->ax = (uint16_t)(int16_t)(int8_t)lo(r->ax);
        flags16(r, r->ax, 0);
    } while (r->ax != 0);
    r->bp = pop(r);
    return HAND_RET;
}

/* 3F9D */
uint32_t psion_pawn_file(struct psion_regs *r)
{
    uint8_t al = RB(r->bx);
    set_lo(&r->ax, al);
    flags8(r, al, 0);
    if (al != 0) {
        if (EVEN(al))
            return HAND_RET;                      /* a piece */
        al &= 0x28;
        al = sub8(r, al, 0x28);
        set_lo(&r->ax, al);
        if (al == 0) {
            /* A pawn: not beside another pawn. */
            al = RB(r->bx + 2);
            set_lo(&r->ax, al);
            flags8(r, al, 0);
            int check_left = 0;
            if (al != 0) {
                if (EVEN(al)) {
                    check_left = 1;
                } else {
                    al &= 0x28;
                    set_lo(&r->ax, al);
                    sub8(r, al, 0x28);
                    check_left = r->zf;
                }
            }
            if (check_left) {
                al = RB(r->bx - 2);
                set_lo(&r->ax, al);
                flags8(r, al, 0);
                if (al != 0) {
                    if (EVEN(al))
                        return HAND_RET;
                    al &= 0x28;
                    set_lo(&r->ax, al);
                    sub8(r, al, 0x28);
                    if (r->zf)
                        return HAND_RET;
                }
            }
        }
    }
    /* 3FC7 */
    if (!test_mem(r, (uint16_t)(r->bx + r->di), 0xFF))
        return HAND_RET;
    mem8(r, (uint16_t)(r->bx + r->di), add8, hi(r->ax));
    uint8_t t = test_mem(r, (uint16_t)(r->bx + 2), 0xFF);
    if (t == 0 || !EVEN(t))
        mem8(r, (uint16_t)(r->bx + r->di + 2), add8, hi(r->ax));
    t = test_mem(r, (uint16_t)(r->bx - 2), 0xFF);
    if (t == 0 || !EVEN(t))
        mem8(r, (uint16_t)(r->bx + r->di - 2), add8, hi(r->ax));
    return HAND_RET;
}

static uint8_t shr8(struct psion_regs *r, uint8_t a)
{
    flags8(r, (uint8_t)(a >> 1), a & 1);
    return (uint8_t)(a >> 1);
}

static void stosb(struct psion_regs *r, uint8_t v)
{
    WB(r->di, v);
    r->di = (uint16_t)(r->di + (r->df ? -1 : 1));
}

/* 4148 */
uint32_t psion_file_groups(struct psion_regs *r)
{
    uint8_t cl = 0;
    set_lo(&r->cx, cl);
    do {
        r->si = 0;
        flags16(r, 0, 0);
        uint8_t ch = cl;
        r->ax = 0;
        for (;;) {
            /* 4151: skip the clear bits */
            ch = shr8(r, ch);
            if (r->cf)
                break;
            if (r->zf)
                goto done;
            r->si = inc16(r, r->si);
        }
        for (;;) {
            /* 415A: a group: its first file */
            uint8_t al = add8(r, lo(r->ax), RB(r->bp + r->si));
            set_lo(&r->ax, al);
            r->si = inc16(r, r->si);
            ch = shr8(r, ch);
            if (r->cf) {
                /* 416A: its other files */
                do {
                    al = add8(r, lo(r->ax), RB(r->bp + r->si));
                    set_lo(&r->ax, al);
                    r->si = inc16(r, r->si);
                    ch = shr8(r, ch);
                } while (r->cf);
                if (r->zf)
                    goto done;
                r->si = inc16(r, r->si);        /* 4157 */
            } else {
                /* The gap after a single file. */
                al = sub8(r, al, hi(r->ax));
                al = sub8(r, al, RB(r->bx + r->si));
                set_lo(&r->ax, al);
                set_hi(&r->ax, 1);
                r->si = inc16(r, r->si);
            }
            for (;;) {
                ch = shr8(r, ch);
                if (r->cf)
                    break;
                if (r->zf)
                    goto done;
                r->si = inc16(r, r->si);
            }
        }
done:
        set_hi(&r->cx, ch);
        {
            uint8_t al = lo(r->ax);
            flags8(r, al, 0);
            if (al & 0x80)
                al = 0;
            set_lo(&r->ax, al);
            stosb(r, al);
        }
        cl = inc8(r, cl);
        set_lo(&r->cx, cl);
    } while (cl != 0);
    return HAND_RET;
}

/* 411D: the table at 6C00, then 6B00 from SI and 6A00 from BP (also
 * the end of the set-up, engine/setup.c). */
uint32_t psion_file_tables_411D(struct psion_regs *r)
{
    r->di = 0x6C00;
    uint8_t cl = 0;
    set_lo(&r->cx, cl);
    do {
        uint8_t ah = cl;
        uint8_t al = 0;
        /* 4132: the groups of bits: DL for a group's first bit, DL+2 for
         * each further one. */
        for (;;) {
            ah = shr8(r, ah);
            if (r->cf) {
                for (;;) {
                    al = add8(r, al, lo(r->dx));         /* 4128 */
                    ah = shr8(r, ah);
                    if (!r->cf)
                        break;
                    al = add8(r, al, 2);
                }
                continue;
            }
            if (r->zf)
                break;
        }
        r->ax = (uint16_t)(ah << 8 | al);
        stosb(r, al);
        cl = inc8(r, cl);
        set_lo(&r->cx, cl);
    } while (cl != 0);
    r->di = 0x6B00;
    push(r, r->si);
    (void)0x4144;
    if (psion_file_groups(r) != HAND_RET)
        psion_fault(0x4141, "4148 returned elsewhere");
    r->di = 0x6A00;
    r->bp = pop(r);
    return psion_file_groups(r);
}

/* 40EA */
uint32_t psion_file_tables(struct psion_regs *r)
{
    set_lo(&r->dx, 4);
    r->bp = 0x0929;
    r->si = r->bp;
    uint8_t al = RB(0x67DE) & 0x08;
    set_lo(&r->ax, al);
    flags8(r, al, 0);
    if (al == 0)
        r->si = 0x0931;
    al = RB(0x675E) & 0x08;
    set_lo(&r->ax, al);
    flags8(r, al, 0);
    if (al == 0)
        r->bp = 0x0931;
    r->bx = 0x0950;
    return psion_file_tables_411D(r);
}

