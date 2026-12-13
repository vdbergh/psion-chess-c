/* Richard Lang's set-up of the evaluation's tables before a search (Psion
 * Chess 2.13, 0259:361C..3678 and 377D..398E), rewritten by hand from
 * the lifted code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The tables are indexed by the square's address in the word board at
 * 5B00 (0x88, two bytes a square: 16 words a rank); a white entry at
 * T+n has its black counterpart, negated, at T+F0h-n's rank.
 *
 *   361C  3621 with the style (7054) 0
 *   3621  the piece values at 6100 (the words from 082E, each row of
 *         eight squares by 3648), then 5A62, 5A64 and the tables at 6200
 *         and 62E0 cleared
 *   3648  eight rows of eight words AX and eight of -AX at DI, AX first
 *         adjusted by the style (7054): by AX/16, at most 10
 *   377D  3911, then in the opening (7260 below 15h) the corrections
 *         for the pieces still on their squares, and those for the
 *         pawns on 5BC6.. and 5B26.. (384B, 385A)
 *   384B  if the byte at BX has the bits 28h, add AH at BX+830h; BX+2
 *   385A  the same, subtracting at BX+7E0h
 *   3869  the square tables of 6200 from 08D9 (3896), then the
 *         corrections from 084C (and, mirrored, for black)
 *   386E  the same from 08E1
 *   3896  the table at 6200 from SI: a byte a rank, as eight words, and
 *         its negation for the mirrored rank (from 62F0 down)
 *   38B7  3896 from 08F1, then DL and DH (0204h) added in the rows by the
 *         bits of 5A53/5A55/5A5C/5A5A (38F1)
 *   38BF  the same from 08E9 with 0103h
 *   38F1  add DL at BX+2n for the bits n (of CL) with neither of the
 *         bits 3 set in the shifted CL; DH and DL exchanged
 *   390A  the tables of the pieces at 6100 and 6300 (3958, 3942) from
 *         the bytes at 08D1..
 *   3911  the same from 08A1.. and 0899..
 *   3942  3958, with DH from the castling rights (7050)
 *   3958  a table of 8 ranks at DI from the rows at SI and the rank
 *         values at BP, plus DL and the style; and its negation,
 *         mirrored, at DI+F0h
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

static void call(struct psion_regs *r, uint16_t ret, uint32_t (*f)(struct psion_regs *))
{
    (void)ret;
    if (f(r) != HAND_RET)
        psion_fault(ret, "table set-up returned elsewhere");
}

/* The flags of the instructions, as the lifter has them. */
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

static uint16_t dec16(struct psion_regs *r, uint16_t a)
{
    flags16(r, (uint16_t)(a - 1), r->cf);
    return (uint16_t)(a - 1);
}

static uint16_t neg16(struct psion_regs *r, uint16_t a)
{
    flags16(r, (uint16_t)(0u - a), a != 0);
    return (uint16_t)(0u - a);
}

/* The byte in memory changed by an operation, with its flags. */
static void mem8(struct psion_regs *r, uint16_t a,
                 uint8_t (*op)(struct psion_regs *, uint8_t, uint8_t), uint8_t v)
{
    WB(a, op(r, RB(a), v));
}

static void mem_inc(struct psion_regs *r, uint16_t a) { WB(a, inc8(r, RB(a))); }
static void mem_dec(struct psion_regs *r, uint16_t a) { WB(a, dec8(r, RB(a))); }

/* and al,mask; cmp al,mask: whether the byte at a has all the bits. */
static int has_bits(struct psion_regs *r, uint16_t a, uint8_t mask)
{
    uint8_t al = RB(a) & mask;
    set_lo(&r->ax, al);
    sub8(r, al, mask);
    return r->zf;
}

static int step1(const struct psion_regs *r) { return r->df ? -1 : 1; }
static int step2(const struct psion_regs *r) { return r->df ? -2 : 2; }

static uint8_t lodsb(struct psion_regs *r)
{
    uint8_t v = RB(r->si);
    r->si = (uint16_t)(r->si + step1(r));
    return v;
}

static void stosw(struct psion_regs *r)
{
    WW(r->di, r->ax);
    r->di = (uint16_t)(r->di + step2(r));
}

static void rep_stosw(struct psion_regs *r)
{
    while (r->cx != 0) {
        stosw(r);
        r->cx = (uint16_t)(r->cx - 1);
    }
}

static void xchg(uint16_t *a, uint16_t *b)
{
    uint16_t t = *a;
    *a = *b;
    *b = t;
}

/* 3648 */
uint32_t psion_value_rows(struct psion_regs *r)
{
    r->dx = r->ax;
    r->dx = neg16(r, r->dx);
    set_lo(&r->cx, 4);
    r->bx = r->ax;
    flags16(r, (uint16_t)(r->bx >> 4), (r->bx >> 3) & 1);   /* shr bx,cl */
    r->bx = (uint16_t)(r->bx >> 4);
    sub8(r, lo(r->bx), 0x0A);
    if (!(r->cf || r->zf))
        set_lo(&r->bx, 0x0A);
    uint8_t style = RB(0x7054);
    flags8(r, style, 0);
    if (style != 0) {
        if (style & 0x80)
            r->bx = neg16(r, r->bx);
        r->ax = add16(r, r->ax, r->bx);
        r->dx = add16(r, r->dx, r->bx);
    }
    r->bx = 8;
    do {
        set_lo(&r->cx, 8);
        rep_stosw(r);
        xchg(&r->dx, &r->ax);
        set_lo(&r->cx, 8);
        rep_stosw(r);
        xchg(&r->dx, &r->ax);
        r->bx = dec16(r, r->bx);
    } while (r->bx != 0);
    return HAND_RET;
}

/* 3621 */
uint32_t psion_piece_values(struct psion_regs *r)
{
    r->di = 0x6100;
    r->si = 0x082E;
    r->ax = 0x48;
    r->cx = 0;
    flags16(r, 0, 0);
    do {
        call(r, 0x362F, psion_value_rows);
        set_lo(&r->ax, lodsb(r));
        flags16(r, r->ax, 0);
    } while (r->ax != 0);
    r->di = 0x5A62;
    stosw(r);
    stosw(r);
    set_lo(&r->cx, 0x10);
    r->di = 0x6200;
    rep_stosw(r);
    set_lo(&r->cx, 0x10);
    r->di = 0x62E0;
    rep_stosw(r);
    return HAND_RET;
}

/* 361C */
uint32_t psion_piece_values_plain(struct psion_regs *r)
{
    r->ax = 0;
    flags16(r, 0, 0);
    WB(0x7054, 0);
    return psion_piece_values(r);
}

/* 384B */
uint32_t psion_bonus_at(struct psion_regs *r)
{
    if (has_bits(r, r->bx, 0x28))
        mem8(r, (uint16_t)(r->bx + 0x830), add8, hi(r->ax));
    r->bx = inc16(r, r->bx);
    r->bx = inc16(r, r->bx);
    return HAND_RET;
}

/* 385A */
uint32_t psion_malus_at(struct psion_regs *r)
{
    if (has_bits(r, r->bx, 0x28))
        mem8(r, (uint16_t)(r->bx + 0x7E0), sub8, hi(r->ax));
    r->bx = inc16(r, r->bx);
    r->bx = inc16(r, r->bx);
    return HAND_RET;
}

/* 3958 from 395A: DH set. */
static uint32_t piece_table(struct psion_regs *r)
{
    uint8_t style = RB(0x7054);
    set_lo(&r->ax, style);
    uint8_t dl = add8(r, lo(r->dx), style);
    set_lo(&r->dx, dl);
    uint8_t dh = sub8(r, hi(r->dx), style);
    dh = sub8(r, dh, style);
    set_hi(&r->dx, dh);
    r->bx = (uint16_t)(r->di + 0xF0);
    for (;;) {
        r->cx = 8;
        uint8_t ah = RB(r->bp);
        r->bp = inc16(r, r->bp);
        ah = add8(r, ah, lo(r->dx));
        set_hi(&r->ax, ah);
        do {
            uint8_t al = lodsb(r);
            al = add8(r, al, ah);
            WB(r->di, al);
            r->di = (uint16_t)(r->di + step1(r));
            r->di = inc16(r, r->di);
            al = add8(r, al, hi(r->dx));
            al = neg8(r, al);
            set_lo(&r->ax, al);
            WB(r->bx, al);
            r->bx = inc16(r, r->bx);
            r->bx = inc16(r, r->bx);
            r->cx = (uint16_t)(r->cx - 1);
        } while (r->cx != 0);
        r->di = add16(r, r->di, 0x10);
        r->si = sub16(r, r->si, 8);
        r->bx = dec16(r, r->bx);
        set_lo(&r->bx, sub8(r, lo(r->bx), 0x2F));
        if (r->cf)
            break;
    }
    r->bp = sub16(r, r->bp, 8);
    return HAND_RET;
}

/* 3958 */
uint32_t psion_piece_table(struct psion_regs *r)
{
    set_hi(&r->dx, 0);
    flags8(r, 0, 0);
    return piece_table(r);
}

/* 3942 */
uint32_t psion_piece_table_castling(struct psion_regs *r)
{
    set_hi(&r->dx, 0);
    flags8(r, 0, 0);
    r->ax = RW(0x7050);
    flags8(r, lo(r->ax), 0);
    if (lo(r->ax) != 0)
        r->dx = add16(r, r->dx, 0xFE02);
    flags8(r, hi(r->ax), 0);
    if (hi(r->ax) != 0)
        set_hi(&r->dx, add8(r, hi(r->dx), 2));
    return piece_table(r);
}

/* 3917 */
static uint32_t piece_tables(struct psion_regs *r)
{
    set_lo(&r->dx, 0x47);
    r->di = 0x6100;
    call(r, 0x391F, psion_piece_table);
    r->si = 0x08B9;
    r->bp = 0x08C1;
    set_lo(&r->dx, 0x48);
    r->di = 0x6300;
    call(r, 0x392D, psion_piece_table_castling);
    r->si = 0x08A9;
    r->bp = 0x08B1;
    set_lo(&r->dx, 0x7C);
    call(r, 0x3938, psion_piece_table);
    r->si = 0x08B9;
    r->bp = 0x08C9;
    set_lo(&r->dx, 0xDD);
    return psion_piece_table(r);
}

/* 390A */
uint32_t psion_piece_tables_a(struct psion_regs *r)
{
    r->si = 0x08D1;
    r->bp = r->si;
    return piece_tables(r);
}

/* 3911 */
uint32_t psion_piece_tables_b(struct psion_regs *r)
{
    r->si = 0x08A1;
    r->bp = 0x0899;
    return piece_tables(r);
}

/* 377D */
uint32_t psion_opening_tables(struct psion_regs *r)
{
    call(r, 0x3780, psion_piece_tables_b);
    r->dx = 0x15;
    r->dx = sub16(r, r->dx, RW(0x7260));
    if (!r->sf) {
        /* The opening: the knights and bishops out, the centre pawns. */
        WW(0x714A, 0);
        set_hi(&r->ax, 2);
        mem8(r, 0x616C, sub8, 2);
        mem8(r, 0x6162, sub8, 2);
        mem8(r, 0x619C, add8, 2);
        mem8(r, 0x6192, add8, 2);
        mem_dec(r, 0x6362);
        mem_inc(r, 0x6392);
        mem_inc(r, 0x638E);
        mem_dec(r, 0x637E);
        flags16(r, (uint16_t)(r->dx >> 1), r->dx & 1);
        r->dx = (uint16_t)(r->dx >> 1);
        if (has_bits(r, 0x5BE6, 0x13)) {
            mem8(r, 0x61AA, add8, 2);
            mem8(r, 0x65E6, add8, lo(r->dx));
        }
        if (has_bits(r, 0x5B06, 0x13)) {
            mem8(r, 0x615A, sub8, 2);
            mem8(r, 0x6516, sub8, lo(r->dx));
        }
    }
    /* 37D5: the pieces on their squares. */
    set_hi(&r->ax, 3);
    if (has_bits(r, 0x5BE4, 0x18)) {
        mem8(r, 0x65C6, sub8, 3);
        mem8(r, 0x61C6, sub8, 3);
    }
    if (has_bits(r, 0x5BEA, 0x18)) {
        mem8(r, 0x65C8, sub8, 3);
        mem8(r, 0x61C8, sub8, 3);
    }
    if (has_bits(r, 0x5B04, 0x18)) {
        mem8(r, 0x6536, add8, 3);
        mem8(r, 0x6136, add8, 3);
    }
    if (has_bits(r, 0x5B0A, 0x18)) {
        mem8(r, 0x6538, add8, 3);
        mem8(r, 0x6138, add8, 3);
    }
    mem8(r, 0x63C2, add8, 3);
    mem8(r, 0x63CC, add8, 3);
    mem8(r, 0x6332, sub8, 3);
    mem8(r, 0x633C, sub8, 3);
    /* The pawns. */
    set_hi(&r->ax, 2);
    r->bx = 0x5BC6;
    call(r, 0x3833, psion_malus_at);
    call(r, 0x3836, psion_malus_at);
    set_lo(&r->bx, 0x26);
    call(r, 0x383B, psion_bonus_at);
    mem_inc(r, 0x64E0);
    mem_inc(r, 0x64EE);
    mem_dec(r, 0x6410);
    mem_dec(r, 0x641E);
    return psion_bonus_at(r);
}

/* 3896 */
uint32_t psion_square_table(struct psion_regs *r)
{
    r->di = 0x6200;
    r->bx = 0x62F0;
    do {
        r->ax = (uint16_t)(int16_t)(int8_t)lodsb(r);
        r->cx = 8;
        rep_stosw(r);
        xchg(&r->bx, &r->di);
        r->ax = neg16(r, r->ax);
        set_lo(&r->cx, 8);
        rep_stosw(r);
        xchg(&r->bx, &r->di);
        r->di = add16(r, r->di, 0x10);
        r->bx = dec16(r, r->bx);
        set_lo(&r->bx, sub8(r, lo(r->bx), 0x2F));
    } while (!r->cf);
    return HAND_RET;
}

/* 3871 */
static uint32_t square_tables(struct psion_regs *r)
{
    call(r, 0x3874, psion_square_table);
    r->si = 0x084C;
    push(r, r->si);
    r->bx = 0x6200;
    uint8_t al = lodsb(r);
    set_lo(&r->ax, al);
    do {
        set_lo(&r->bx, RB(r->si));
        r->si = inc16(r, r->si);
        mem8(r, r->bx, add8, al);
        al = lodsb(r);
        set_lo(&r->ax, al);
        flags8(r, al, 0);
    } while (al != 0);
    r->si = pop(r);
    al = lodsb(r);
    set_lo(&r->ax, al);
    do {
        uint8_t bl = RB(r->si);
        r->si = inc16(r, r->si);
        bl ^= 0xF0;
        flags8(r, bl, 0);
        set_lo(&r->bx, bl);
        mem8(r, r->bx, sub8, al);
        al = lodsb(r);
        set_lo(&r->ax, al);
        flags8(r, al, 0);
    } while (al != 0);
    return HAND_RET;
}

/* 3869 */
uint32_t psion_square_tables_a(struct psion_regs *r)
{
    r->si = 0x08D9;
    return square_tables(r);
}

/* 386E */
uint32_t psion_square_tables_b(struct psion_regs *r)
{
    r->si = 0x08E1;
    return square_tables(r);
}

/* 38F1 */
uint32_t psion_rows_by_bits(struct psion_regs *r)
{
    uint8_t al = lo(r->cx);
    set_lo(&r->ax, al);
    uint8_t ch = 8;
    set_hi(&r->cx, ch);
    int test = 1;
    for (;;) {
        if (test) {
            flags8(r, al & 0x03, 0);
            if ((al & 0x03) == 0)
                mem8(r, r->bx, add8, lo(r->dx));
        }
        ch = dec8(r, ch);
        set_hi(&r->cx, ch);
        if (ch == 0)
            break;
        r->bx = inc16(r, r->bx);
        r->bx = inc16(r, r->bx);
        flags8(r, (uint8_t)(al >> 1), al & 1);
        int carry = al & 1;
        al = (uint8_t)(al >> 1);
        set_lo(&r->ax, al);
        test = !carry;
    }
    r->dx = (uint16_t)(r->dx << 8 | r->dx >> 8);
    return HAND_RET;
}

/* 38C5 */
static uint32_t square_tables_bits(struct psion_regs *r)
{
    call(r, 0x38C8, psion_square_table);
    r->bx = 0x6240;
    set_lo(&r->cx, RB(0x5A53));
    call(r, 0x38D2, psion_rows_by_bits);
    uint8_t cl = (uint8_t)(lo(r->cx) | RB(0x5A55));
    set_lo(&r->cx, cl);
    flags8(r, cl, 0);
    r->bx = 0x6260;
    call(r, 0x38DC, psion_rows_by_bits);
    set_hi(&r->dx, neg8(r, hi(r->dx)));
    set_lo(&r->dx, neg8(r, lo(r->dx)));
    r->bx = 0x62B0;
    set_lo(&r->cx, RB(0x5A5C));
    call(r, 0x38EA, psion_rows_by_bits);
    r->bx = 0x6290;
    cl = (uint8_t)(lo(r->cx) | RB(0x5A5A));
    set_lo(&r->cx, cl);
    flags8(r, cl, 0);
    return psion_rows_by_bits(r);
}

/* 38B7 */
uint32_t psion_square_tables_c(struct psion_regs *r)
{
    r->si = 0x08F1;
    r->dx = 0x0204;
    return square_tables_bits(r);
}

/* 38BF */
uint32_t psion_square_tables_d(struct psion_regs *r)
{
    r->si = 0x08E9;
    r->dx = 0x0103;
    return square_tables_bits(r);
}
