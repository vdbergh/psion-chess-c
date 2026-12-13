/* Richard Lang's set-up of the tables around the castled kings (Psion
 * Chess 2.13, 0259:3AC8..3C58 and 3C5A..3C6F), rewritten by hand from the
 * lifted code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The squares are addresses in the word board at 5B00 (see
 * engine/tables.c); DH is 00h for white and E0h (or F0h's mirror) for
 * black, xored into a white square to get black's.
 *
 *   3AC8  the white king castled (BX its square; bit 3: the king's
 *         side): its shelter (3B94 or 3B8B), then the corrections of the
 *         list at 088C or 087F (3B27, 3B22), and more when the pawn on
 *         5BCC has moved
 *   3AF6  the same for black (3BFB or 3BF2, 5B2C)
 *   3B22  the list at 087F: pairs of a value and a square, ending in 0,
 *         added to the table at 6200 (white, DH positive) or subtracted
 *         at the mirrored square +10h (black)
 *   3B27  the same with the list at 088C
 *   3B4B  AH = what the list at 087F scores for the pawns in place,
 *         less 9 (pairs: a value and a square, or a square whose pawn
 *         gives one less, then a second value and square)
 *   3B50  the same with the list at 088C
 *   3B8B  the white king's shelter on the queen's side (5BC0..): the
 *         pawns' squares and the squares ahead of them less (3BA5)
 *   3B94  the same on the king's side (5BCA..)
 *   3BA5  for the pawn's square BP: 2 less in five tables, 1 in a
 *         sixth, and along the three files ahead (3BD5)
 *   3BD5  from BP by the step CX, until a piece other than a pawn, or a
 *         second pawn: 2 less at SI and DI from each square
 *   3BF2  the black king's shelter on the queen's side (5B20..), adding
 *   3BFB  the same on the king's side (5B2A..)
 *   3C0C  3BA5 for black
 *   3C3C  3BD5 for black
 *   3C5A  the king's table at 6600 (3958) from the rows at 0921 and the
 *         ranks at 08D1
 *   3C62  the same from 08D1 and 0909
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
    push(r, ret);
    if (f(r) != ret)
        psion_fault(ret, "king tables returned elsewhere");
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

static uint16_t add16(struct psion_regs *r, uint16_t a, uint16_t b)
{
    uint32_t s = (uint32_t)a + b;
    flags16(r, (uint16_t)s, s > 0xFFFF);
    return (uint16_t)s;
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

static void mem8(struct psion_regs *r, uint16_t a,
                 uint8_t (*op)(struct psion_regs *, uint8_t, uint8_t), uint8_t v)
{
    WB(a, op(r, RB(a), v));
}

static void mem_inc(struct psion_regs *r, uint16_t a) { WB(a, inc8(r, RB(a))); }
static void mem_dec(struct psion_regs *r, uint16_t a) { WB(a, dec8(r, RB(a))); }

/* mov al,[a]; and al,28h; cmp al,28h: a pawn (the bits 28h). */
static int pawn_at(struct psion_regs *r, uint16_t a)
{
    uint8_t al = RB(a) & 0x28;
    set_lo(&r->ax, al);
    sub8(r, al, 0x28);
    return r->zf;
}

static uint8_t lodsb(struct psion_regs *r)
{
    uint8_t v = RB(r->si);
    r->si = (uint16_t)(r->si + (r->df ? -1 : 1));
    return v;
}

/* 3B2A: the list at SI into the table at 6200. */
static uint32_t list_into_table(struct psion_regs *r)
{
    r->bx = 0x6200;
    uint8_t al = lodsb(r);
    set_lo(&r->ax, al);
    flags8(r, hi(r->dx), 0);
    int black = hi(r->dx) & 0x80;
    do {
        uint8_t bl = RB(r->si);
        r->si = inc16(r, r->si);
        if (black) {
            bl ^= hi(r->dx);
            flags8(r, bl, 0);
            set_lo(&r->bx, bl);
            mem8(r, (uint16_t)(r->bx + 0x10), sub8, al);
        } else {
            set_lo(&r->bx, bl);
            mem8(r, r->bx, add8, al);
        }
        al = lodsb(r);
        set_lo(&r->ax, al);
        flags8(r, al, 0);
    } while (al != 0);
    return pop(r);
}

/* 3B22 */
uint32_t psion_king_list_a(struct psion_regs *r)
{
    r->si = 0x087F;
    return list_into_table(r);
}

/* 3B27 */
uint32_t psion_king_list_b(struct psion_regs *r)
{
    r->si = 0x088C;
    return list_into_table(r);
}

/* 3B53: the score of the list at SI. */
static uint32_t list_score(struct psion_regs *r)
{
    r->bx = 0x5B00;
    set_hi(&r->ax, 0);
    for (;;) {
        uint8_t al = lodsb(r);
        set_lo(&r->ax, al);
        flags8(r, al, 0);
        if (al == 0)
            break;
        set_lo(&r->cx, al);
        uint8_t bl = RB(r->si);
        r->si = inc16(r, r->si);
        bl ^= hi(r->dx);
        flags8(r, bl, 0);
        set_lo(&r->bx, bl);
        if (pawn_at(r, r->bx)) {
            /* The pawn in place: the value less one; the second pair
             * skipped. */
            r->cx = dec16(r, r->cx);
            set_hi(&r->ax, add8(r, hi(r->ax), lo(r->cx)));
            r->si = inc16(r, r->si);
            r->si = inc16(r, r->si);
            continue;
        }
        al = lodsb(r);
        set_lo(&r->ax, al);
        set_lo(&r->cx, al);
        bl = RB(r->si);
        r->si = inc16(r, r->si);
        bl ^= hi(r->dx);
        flags8(r, bl, 0);
        set_lo(&r->bx, bl);
        if (pawn_at(r, r->bx))
            set_hi(&r->ax, add8(r, hi(r->ax), lo(r->cx)));
    }
    set_hi(&r->ax, sub8(r, hi(r->ax), 9));
    return pop(r);
}

/* 3B4B */
uint32_t psion_king_score_a(struct psion_regs *r)
{
    r->si = 0x087F;
    return list_score(r);
}

/* 3B50 */
uint32_t psion_king_score_b(struct psion_regs *r)
{
    r->si = 0x088C;
    return list_score(r);
}

/* The files ahead of a pawn: from BP by the step CX, 2 (then 1 after a
 * pawn) off (white, sub) or on (black, add) the tables at SI and DI. */
static uint32_t files_ahead(struct psion_regs *r,
                            uint8_t (*op)(struct psion_regs *, uint8_t, uint8_t))
{
    r->bx = r->bp;
    set_hi(&r->ax, 2);
    for (;;) {
        r->bx = add16(r, r->bx, r->cx);
        uint8_t al = RB(r->bx);
        set_lo(&r->ax, al);
        flags8(r, al, 0);
        if (al != 0 && EVEN(al))
            return pop(r);
        mem8(r, (uint16_t)(r->bx + r->si), op, hi(r->ax));
        mem8(r, (uint16_t)(r->bx + r->di), op, hi(r->ax));
        al &= 0x28;
        set_lo(&r->ax, al);
        sub8(r, al, 0x28);
        if (r->zf) {
            set_hi(&r->ax, dec8(r, hi(r->ax)));
            if (hi(r->ax) == 0)
                return pop(r);
        }
    }
}

/* 3BD5 */
uint32_t psion_files_ahead_white(struct psion_regs *r)
{
    return files_ahead(r, sub8);
}

/* 3C3C */
uint32_t psion_files_ahead_black(struct psion_regs *r)
{
    return files_ahead(r, add8);
}

/* 3BA5 */
uint32_t psion_shelter_pawn_white(struct psion_regs *r)
{
    set_lo(&r->ax, 2);
    mem8(r, (uint16_t)(r->bp + 0xA10), sub8, 2);
    mem8(r, (uint16_t)(r->bp + 0x810), sub8, 2);
    mem8(r, (uint16_t)(r->bp + 0x610), sub8, 2);
    mem8(r, (uint16_t)(r->bp + 0x910), sub8, 2);
    mem8(r, (uint16_t)(r->bp + 0x5F0), sub8, 2);
    mem_dec(r, (uint16_t)(r->bp + 0x5D0));
    r->di = 0x0A10;
    r->si = 0x0910;
    r->cx = 0xFFE0;
    call(r, 0x3BCB, psion_files_ahead_white);
    r->si = 0x0810;
    r->cx = dec16(r, r->cx);
    r->cx = dec16(r, r->cx);
    call(r, 0x3BD3, psion_files_ahead_white);
    set_lo(&r->cx, 0xE2);
    return psion_files_ahead_white(r);
}

/* 3C0C */
uint32_t psion_shelter_pawn_black(struct psion_regs *r)
{
    set_lo(&r->ax, 2);
    mem8(r, (uint16_t)(r->bp + 0xA00), add8, 2);
    mem8(r, (uint16_t)(r->bp + 0x800), add8, 2);
    mem8(r, (uint16_t)(r->bp + 0x600), add8, 2);
    mem8(r, (uint16_t)(r->bp + 0x900), add8, 2);
    mem8(r, (uint16_t)(r->bp + 0x620), add8, 2);
    mem_inc(r, (uint16_t)(r->bp + 0x640));
    r->di = 0x0A00;
    r->si = 0x0900;
    r->cx = 0x20;
    call(r, 0x3C32, psion_files_ahead_black);
    r->si = 0x0800;
    set_lo(&r->cx, 0x22);
    call(r, 0x3C3A, psion_files_ahead_black);
    set_lo(&r->cx, 0x1E);
    return psion_files_ahead_black(r);
}

/* 3B9B, 3C02: the three pawns from BP. */
static uint32_t shelter(struct psion_regs *r, uint16_t ret1, uint16_t ret2,
                        uint32_t (*pawn)(struct psion_regs *))
{
    call(r, ret1, pawn);
    r->bp = inc16(r, r->bp);
    r->bp = inc16(r, r->bp);
    call(r, ret2, pawn);
    r->bp = inc16(r, r->bp);
    r->bp = inc16(r, r->bp);
    return pawn(r);
}

/* 3B8B */
uint32_t psion_shelter_white_a(struct psion_regs *r)
{
    mem_dec(r, 0x6196);
    r->bp = 0x5BC0;
    return shelter(r, 0x3B9E, 0x3BA3, psion_shelter_pawn_white);
}

/* 3B94 */
uint32_t psion_shelter_white_b(struct psion_regs *r)
{
    mem_dec(r, 0x6198);
    r->bp = 0x5BCA;
    return shelter(r, 0x3B9E, 0x3BA3, psion_shelter_pawn_white);
}

/* 3BF2 */
uint32_t psion_shelter_black_a(struct psion_regs *r)
{
    mem_inc(r, 0x6166);
    r->bp = 0x5B20;
    return shelter(r, 0x3C05, 0x3C0A, psion_shelter_pawn_black);
}

/* 3BFB */
uint32_t psion_shelter_black_b(struct psion_regs *r)
{
    mem_inc(r, 0x6168);
    r->bp = 0x5B2A;
    return shelter(r, 0x3C05, 0x3C0A, psion_shelter_pawn_black);
}

/* 3AC8 */
uint32_t psion_castled_white(struct psion_regs *r)
{
    flags8(r, lo(r->bx) & 0x08, 0);
    if (!(lo(r->bx) & 0x08)) {
        call(r, 0x3AF4, psion_shelter_white_a);
        return psion_king_list_a(r);
    }
    call(r, 0x3AD0, psion_shelter_white_b);
    if (!pawn_at(r, 0x5BCC)) {
        set_lo(&r->ax, 2);
        mem8(r, 0x62CE, add8, 2);
        mem8(r, 0x62CA, add8, 2);
        mem_inc(r, 0x63CC);
        mem_inc(r, 0x61AA);
        mem8(r, 0x62BA, sub8, 2);
    }
    return psion_king_list_b(r);
}

/* 3AF6 */
uint32_t psion_castled_black(struct psion_regs *r)
{
    flags8(r, lo(r->bx) & 0x08, 0);
    if (!(lo(r->bx) & 0x08)) {
        call(r, 0x3B22, psion_shelter_black_a);
        return psion_king_list_a(r);
    }
    call(r, 0x3AFE, psion_shelter_black_b);
    if (!pawn_at(r, 0x5B2C)) {
        set_lo(&r->ax, 2);
        mem8(r, 0x623E, sub8, 2);
        mem8(r, 0x623A, sub8, 2);
        mem_dec(r, 0x633C);
        mem_dec(r, 0x615A);
        mem8(r, 0x624A, add8, 2);
    }
    return psion_king_list_b(r);
}

/* 3C5A */
uint32_t psion_king_table_a(struct psion_regs *r)
{
    r->bp = 0x08D1;
    r->si = 0x0921;
    set_lo(&r->dx, 0x64);
    r->di = 0x6600;
    return psion_piece_table(r);
}

/* 3C62 */
uint32_t psion_king_table_b(struct psion_regs *r)
{
    r->bp = 0x0909;
    r->si = 0x08D1;
    set_lo(&r->dx, 0x64);
    r->di = 0x6600;
    return psion_piece_table(r);
}
