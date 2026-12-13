/* Richard Lang's make and unmake of a move (Psion Chess 2.13, 0259:
 * 1BEE..1EA1 and 1FB8..2069), rewritten by hand from the lifted code
 * (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * Make (1C5C) takes the move in DX (DH from, DL to: the low bytes of the
 * squares' addresses in the word board at 5B00, with the bits 11h for
 * the special moves) and its entry in the move list at SI. For each
 * square it changes it keeps the old contents in an undo stack (Lang
 * kept them on the machine stack, below the caller's SP: docs/stack.md,
 * pattern 3), and it keeps the piece lists (6740, the pieces' squares;
 * 6700/6720, their evaluation and move-generation handlers), the attack
 * tables (1F16, 1F4A), the balance (5A42, from the tables at 0744) and
 * the move history (7264+7076). BP at the end: 0 if the move is illegal
 * (then it is taken back, or was not made), else 2, or the result of
 * 1A51 for a move that repeats the one two plies before.
 *
 * Before making it, when the side to move is in check (5A71), the move
 * must answer the check (1C22..1C5B, 1BEE..1C21): if not, BP = 0 and an
 * ordinary return.
 *
 * Unmake (1FB8) takes the last make's records off the undo stack, back to
 * the saved balance, restoring the squares, the piece lists and the
 * attack tables. Make goes on into it (1FBC) to take back an illegal
 * move.
 *
 * The control flow follows Lang's code: the labels are the addresses.
 * The registers, the flags and memory but for the stack are those of
 * Lang's code; checked over whole searches by tests/handdiff.sh (not
 * call by call any more: the undo records are no longer where the
 * lifted code puts them).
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
        psion_fault(ret, "make: a routine returned elsewhere");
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

static uint8_t log8(struct psion_regs *r, uint8_t res) { flags8(r, res, 0); return res; }
static uint16_t log16(struct psion_regs *r, uint16_t res) { flags16(r, res, 0); return res; }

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

/* xchg word [a],reg */
static void xchg_mem(uint16_t a, uint16_t *reg)
{
    uint16_t m = RW(a);
    WW(a, *reg);
    *reg = m;
}

static uint16_t lodsw(struct psion_regs *r)
{
    uint16_t v = RW(r->si);
    r->si = (uint16_t)(r->si + (r->df ? -2 : 2));
    return v;
}

static uint16_t cbw(uint8_t al) { return (uint16_t)(int16_t)(int8_t)al; }

/* The undo stack (Lang kept it on the machine stack, below the
 * caller's SP: docs/stack.md, pattern 3). Each make adds a block: the
 * balance 5A42, then for each square it changes its old contents and
 * address, with a 0 word between records (the same words Lang pushed).
 * Unmake takes the block off. A block is tied to the SP of the make that
 * added it: a make at the same or a higher SP finds the blocks above it
 * abandoned (the game loop starts again with SP = 947C, leaving the
 * moves of the game made) and drops them. */
#define UNDO_WORDS 4096
#define UNDO_BLOCKS 512
static uint16_t undo[UNDO_WORDS];
static int nundo;
static struct { uint16_t sp; int base; } blocks[UNDO_BLOCKS];
static int nblocks;

static void upush(uint16_t v)
{
    if (nundo >= UNDO_WORDS)
        psion_fault(0x1C5C, "undo stack full");
    undo[nundo++] = v;
}

static uint16_t upop(void)
{
    if (nundo <= 0)
        psion_fault(0x1FB8, "undo stack empty");
    return undo[--nundo];
}

static void begin_block(const struct psion_regs *r)
{
    while (nblocks > 0 && blocks[nblocks - 1].sp <= r->sp)
        nundo = blocks[--nblocks].base;
    if (nblocks >= UNDO_BLOCKS)
        psion_fault(0x1C5C, "too many undo blocks");
    blocks[nblocks].sp = r->sp;
    blocks[nblocks].base = nundo;
    nblocks++;
}

static void end_block(void)
{
    if (nblocks <= 0)
        psion_fault(0x1FB8, "no undo block");
    nblocks--;
    nundo = blocks[nblocks].base;
}

/* The undo records: from 1FBC on, restore squares until a non-zero flag
 * word (the saved balance). */
static uint32_t unmake_records(struct psion_regs *r)
{
L_1FBC:
    r->di = upop();                     /* the square's address */
    r->dx = r->di;
    r->cx = upop();                     /* its old contents */
    WW(r->di, r->cx);
    r->bx = 0x6740;
    set_lo(&r->bx, add8(r, lo(r->bx), hi(r->cx)));
    xchg_mem(r->bx, &r->di);            /* the piece's square in its list */
    r->ax = r->di;
    sub8(r, hi(r->ax), hi(r->dx));
    if (r->zf)
        goto L_1FF0;
    /* A captured piece comes back: its handlers from the table at 073E,
     * and its attacks. */
    r->di = 0x073E;
    r->cx = log16(r, r->cx & 0xB8);
    r->di = add16(r, r->di, r->cx);
    xchg(&r->di, &r->si);
    r->ax = lodsw(r);
    WW(r->bx - 0x40, r->ax);
    r->ax = lodsw(r);
    WW(r->bx - 0x20, r->ax);
    r->ax = lodsw(r);
    r->si = r->di;
    log8(r, hi(r->ax));
    if (hi(r->ax) == 0)
        goto L_2011;
    set_lo(&r->ax, lo(r->dx));
    call(r, 0x1FEE, psion_attacks_add);
    goto L_2011;
L_1FF0:
    /* The piece that moved goes back: off its square. */
    set_hi(&r->dx, lo(r->ax));
    r->ax = 0;
    flags16(r, 0, 0);
    xchg_mem(r->di, &r->ax);
    set_lo(&r->ax, sub8(r, lo(r->ax), lo(r->cx)));
    if (!r->zf)
        goto L_201D;
L_1FFA:
    set_lo(&r->ax, log8(r, (uint8_t)(lo(r->ax) | RB(r->bx + 0x21))));
    if (lo(r->ax) == 0)
        goto L_2011;
    set_hi(&r->ax, lo(r->ax));
    set_lo(&r->ax, hi(r->dx));
    set_lo(&r->cx, hi(r->ax));
    call(r, 0x2008, psion_attacks_remove);
    set_lo(&r->ax, lo(r->dx));
    set_hi(&r->ax, lo(r->cx));
    log8(r, hi(r->ax));
    call(r, 0x2011, psion_attacks_add);
L_2011:
    r->ax = upop();
    log16(r, r->ax);
    if (r->ax == 0)
        goto L_1FBC;
    WW(0x5A42, r->ax);
    end_block();
    return pop(r);
L_201D:
    /* A promotion taken back: the pawn's handlers again, and the end of
     * the side's piece list (5A48/5A4A) if it was the queen's slot. */
    r->ax = 0;
    flags16(r, 0, 0);
    log8(r, lo(r->cx) & 0x04);
    if (!(lo(r->cx) & 0x04))
        goto L_1FFA;
    set_hi(&r->ax, log8(r, (uint8_t)(hi(r->ax) | RB(r->bx + 0x21))));
    if (hi(r->ax) != 0) {
        set_lo(&r->ax, hi(r->dx));
        push(r, r->bx);
        call(r, 0x202F, psion_attacks_remove);
        r->bx = pop(r);
    }
    r->di = r->si;
    r->si = 0x073E;
    r->cx = log16(r, r->cx & 0xB8);
    r->si = add16(r, r->si, r->cx);
    r->ax = lodsw(r);
    WW(r->bx - 0x40, r->ax);
    r->ax = lodsw(r);
    WW(r->bx - 0x20, r->ax);
    r->ax = lodsw(r);
    WW(r->bx + 0x20, r->ax);
    r->bx = sub16(r, r->bx, 0x40);
    r->si = 0x5A48;
    sub16(r, r->bx, RW(r->si));
    if (!r->zf) {
        r->si = inc16(r, r->si);
        r->si = inc16(r, r->si);
        sub16(r, r->bx, RW(r->si));
        if (!r->zf)
            goto L_2060;
    }
    do {
        r->bx = inc16(r, r->bx);
        r->bx = inc16(r, r->bx);
        sub16(r, r->ax, RW(r->bx + 0x60));
    } while (r->zf);
    WW(r->si, r->bx);
L_2060:
    r->si = r->di;
    set_lo(&r->ax, lo(r->dx));
    log8(r, hi(r->ax));
    call(r, 0x2069, psion_attacks_add);
    goto L_2011;
}

/* 1FB8 */
uint32_t psion_unmake(struct psion_regs *r)
{
    
    return unmake_records(r);
}

/* 1C1F: the move does not answer the check. */
static uint32_t not_legal(struct psion_regs *r)
{
    r->bp = 0;
    flags16(r, 0, 0);
    return pop(r);
}

static uint32_t make_move(struct psion_regs *r);

/* 1C22: in check (5A71): the move must take the checker (5A70), block
 * its line, or move the king (5A6E: the checker's line is not where the
 * king goes). Entered with the flags of add al,al. */
static uint32_t answer_check(struct psion_regs *r)
{
    if (!r->sf) {
        uint8_t b = log8(r, (uint8_t)(RB(r->si + 3) | 0x20));
        WB(r->si + 3, b);
    }
    r->bx = 0x5BEE;
    set_lo(&r->bx, log8(r, lo(r->bx) & hi(r->dx)));
    set_lo(&r->ax, RB(r->bx));
    log8(r, lo(r->ax) & 0x3A);
    if ((lo(r->ax) & 0x3A) == 0)
        return make_move(r);            /* the king moves */
    xchg(&r->cx, &r->ax);
    set_lo(&r->ax, RB(0x5A70));
    log8(r, lo(r->ax) & 0x01);
    if (lo(r->ax) & 0x01)
        return not_legal(r);            /* a double check */
    set_lo(&r->ax, log8(r, lo(r->ax) & 0xEE));
    set_lo(&r->bx, lo(r->ax));
    r->bp = r->bx;
    set_lo(&r->bx, log8(r, (uint8_t)(0xEE & lo(r->dx))));
    sub8(r, lo(r->bx), lo(r->dx));
    if (r->zf)
        goto L_1BEE;
    sub8(r, lo(r->ax), lo(r->bx));
    if (r->zf)
        return make_move(r);            /* it takes the checker */
    set_hi(&r->ax, log8(r, RB(r->bx)));
    if (hi(r->ax) != 0)
        return not_legal(r);
    sub8(r, lo(r->ax), RB(0x5A6E));
    if (r->zf)
        return make_move(r);            /* en passant of the checker */
    r->bp = 0;
    flags16(r, 0, 0);
    return pop(r);
L_1BEE:
    /* Does the move block the checker's line to the king? */
    r->di = 0x055C;
    r->ax = RW(0x67DE);
    log8(r, lo(r->cx));
    if (!(lo(r->cx) & 0x80))
        set_lo(&r->ax, RB(0x675E));
    r->bx = sub16(r, r->bx, r->ax);
    set_lo(&r->cx, log8(r, RB(r->bx + 0x055C)));
    if (lo(r->cx) == 0)
        return not_legal(r);
    r->bp = sub16(r, r->bp, r->ax);
    sub8(r, lo(r->cx), RB(r->bp + 0x055C));
    if (!r->zf)
        return not_legal(r);
    r->bx = add16(r, r->bx, r->ax);
    xchg(&r->di, &r->ax);
    set_lo(&r->ax, lo(r->cx));
    r->ax = cbw(lo(r->ax));
    set_lo(&r->cx, sub8(r, lo(r->cx), lo(r->cx)));
    for (;;) {
        r->di = add16(r, r->di, r->ax);
        sub16(r, r->di, r->bx);
        if (r->zf)
            return make_move(r);
        set_lo(&r->cx, log8(r, (uint8_t)(lo(r->cx) | RB(r->di))));
        if (lo(r->cx) != 0)
            return not_legal(r);
    }
}

/* 1E1B: illegal: take it back. */
static uint32_t take_back(struct psion_regs *r)
{
    r->bp = 0;
    flags16(r, 0, 0);
    return unmake_records(r);
}

/* 1C63: make the move. */
static uint32_t make_move(struct psion_regs *r)
{
    begin_block(r);
    upush(RW(0x5A42));
    r->bx = 0x5BEE;
    log8(r, lo(r->dx) & 0x11);
    if ((lo(r->dx) & 0x11) == 0)
        goto L_1CC6;
    /* A capture (or a special move): the captured piece off its square,
     * en passant from beside the to-square. */
    WB(r->si + 3, log8(r, (uint8_t)(RB(r->si + 3) | 0x20)));
    set_lo(&r->bx, log8(r, lo(r->bx) & lo(r->dx)));
    r->bp = r->bx;
    r->cx = 0;
    flags16(r, 0, 0);
    r->cx = log16(r, (uint16_t)(r->cx | RW(r->bx)));
    if (r->cx == 0) {
        r->ax = r->dx;
        set_lo(&r->ax, log8(r, lo(r->ax) & 0x0E));
        set_lo(&r->bx, 0xE0);
        set_lo(&r->bx, log8(r, lo(r->bx) & hi(r->ax)));
        set_lo(&r->bx, add8(r, lo(r->bx), lo(r->ax)));
        xchg_mem(r->bx, &r->cx);
    }
    upush(r->cx);
    upush(r->bx);
    xchg(&r->bx, &r->ax);
    r->bx = 0x6740;
    set_lo(&r->bx, add8(r, lo(r->bx), hi(r->cx)));
    WW(r->bx, 0x5ABA);
    WW(r->bx - 0x40, 0x2989);
    WW(r->bx - 0x20, 0x30DA);
    r->cx = log16(r, r->cx & 0xB8);
    r->di = 0x0744;
    r->di = add16(r, r->di, r->cx);
    r->bx = RW(r->di);
    set_lo(&r->bx, add8(r, lo(r->bx), lo(r->ax)));
    r->cx = RW(r->bx);
    WW(0x5A42, sub16(r, RW(0x5A42), r->cx));
    xchg(&r->cx, &r->ax);
    r->ax = 0;
    flags16(r, 0, 0);
    upush(r->ax);
    set_hi(&r->ax, log8(r, (uint8_t)(hi(r->ax) | RB(r->di - 1))));
    if (hi(r->ax) != 0) {
        set_lo(&r->ax, lo(r->cx));
        call(r, 0x1CC4, psion_attacks_remove);
    }
    r->bx = r->cx;
L_1CC6:
    r->ax = log16(r, r->dx & 0xEEEE);
    r->cx = 0;
    flags16(r, 0, 0);
L_1CCD:
    /* The piece from its square to the new one. */
    set_lo(&r->bx, hi(r->ax));
    xchg_mem(r->bx, &r->cx);
    upush(r->cx);
    upush(r->bx);
    r->bp = r->bx;
    r->bx = 0x6740;
    set_lo(&r->bx, add8(r, lo(r->bx), hi(r->cx)));
    WB(r->bx, lo(r->ax));
    set_lo(&r->cx, log8(r, (uint8_t)(lo(r->cx) | 0x04)));
    if (r->pf)
        set_lo(&r->cx, log8(r, (uint8_t)(lo(r->cx) ^ 0x40)));
    xchg(&r->bp, &r->bx);
    set_lo(&r->bx, lo(r->ax));
    WW(r->bx, r->cx);
    r->cx = log16(r, r->cx & 0xB8);
    r->di = 0x0744;
    r->di = add16(r, r->di, r->cx);
    r->bx = RW(r->di);
    set_lo(&r->bx, add8(r, lo(r->bx), lo(r->ax)));
    r->cx = RW(r->bx);
    set_lo(&r->bx, sub8(r, lo(r->bx), lo(r->ax)));
    set_lo(&r->bx, add8(r, lo(r->bx), hi(r->ax)));
    log16(r, r->cx);
    if (r->cx != 0)
        goto L_1D7A;
    /* 1D01: a promotion: the pawn's value off, the new piece's on. */
    r->cx = RW(r->bx);
    WW(0x5A42, sub16(r, RW(0x5A42), r->cx));
    set_lo(&r->ax, hi(r->ax));
    set_hi(&r->ax, RB(r->di - 1));
    log8(r, hi(r->ax));
    call(r, 0x1D11, psion_attacks_remove);
    set_lo(&r->ax, RB(r->si + 1));
    r->di = sub16(r, r->di, 0x18);
    set_hi(&r->ax, 0x57);
    set_lo(&r->ax, log8(r, lo(r->ax) & 0x11));
    if (lo(r->ax) != 0) {
        set_hi(&r->ax, 0x1C);
        r->di = add16(r, r->di, 0x08);
        log8(r, lo(r->ax) & 0x01);
        if (lo(r->ax) & 0x01) {
            set_hi(&r->ax, 0x0E);
            r->di = sub16(r, r->di, 0x10);
            set_lo(&r->ax, sub8(r, lo(r->ax), 0x11));
            if (lo(r->ax) == 0) {
                r->di = add16(r, r->di, 0x18);
                set_lo(&r->ax, RB(r->bp));
                set_hi(&r->ax, RB(r->di - 1));
                log8(r, hi(r->ax));
                call(r, 0x1D3D, psion_attacks_add);
                set_hi(&r->ax, 0x64);
            }
        }
    }
    /* 1D3F */
    r->bx = RW(r->bp);
    r->bp = sub16(r, r->bp, 0x40);
    r->cx = r->si;
    r->si = 0x5A48;
    log8(r, lo(r->bx));
    if (lo(r->bx) & 0x80) {
        set_hi(&r->ax, log8(r, (uint8_t)(hi(r->ax) ^ 0x84)));
        r->si = inc16(r, r->si);
        r->si = inc16(r, r->si);
    }
    sub16(r, r->bp, RW(r->si));
    if (r->cf)
        WW(r->si, r->bp);
    WB(r->bx, hi(r->ax));
    r->si = r->di;
    set_hi(&r->bx, sub8(r, hi(r->bx), hi(r->bx)));
    r->df = 1;
    r->ax = lodsw(r);
    r->bx = add16(r, r->bx, r->ax);
    r->bx = RW(r->bx);
    WW(0x5A42, add16(r, RW(0x5A42), r->bx));
    r->ax = lodsw(r);
    WW(r->bp + 0x60, r->ax);
    r->ax = lodsw(r);
    WW(r->bp + 0x20, r->ax);
    r->ax = lodsw(r);
    WW(r->bp, r->ax);
    r->df = 0;
    r->si = r->cx;
    goto L_1DBC;
L_1D7A:
    /* An ordinary move: the balance by the piece's tables, its attacks
     * moved. */
    r->cx = sub16(r, r->cx, RW(r->bx));
    WW(0x5A42, add16(r, RW(0x5A42), r->cx));
    r->ax = 0;
    flags16(r, 0, 0);
    set_hi(&r->ax, log8(r, (uint8_t)(hi(r->ax) | RB(r->di - 1))));
    if (hi(r->ax) == 0)
        goto L_1DBF;
    set_lo(&r->ax, hi(r->dx));
    set_lo(&r->cx, hi(r->ax));
    call(r, 0x1D8E, psion_attacks_remove);
    set_lo(&r->ax, lo(r->dx));
    set_hi(&r->ax, lo(r->cx));
    log8(r, hi(r->ax));
    call(r, 0x1D97, psion_attacks_add);
    set_lo(&r->ax, lo(r->cx));
    set_lo(&r->ax, log8(r, lo(r->ax) & 0x03));
    if (r->pf)
        goto L_1DBF;
    sub8(r, lo(r->ax), 0x02);
    if (r->zf)
        goto L_1E20;                    /* the king */
    /* A pawn: its double steps and its moves to the 7th/2nd rank mark
     * the entry (bit 5). */
    r->ax = 0xE0E0;
    r->ax = log16(r, r->ax & r->dx);
    sub16(r, r->ax, 0x80A0);
    if (!r->zf) {
        sub16(r, r->ax, 0x6040);
        if (!r->zf) {
            sub8(r, lo(r->ax), 0x20);
            if (!r->zf) {
                sub8(r, lo(r->ax), 0xC0);
                if (!r->zf)
                    goto L_1DBC;
            }
        }
    }
    WB(r->si + 3, log8(r, (uint8_t)(RB(r->si + 3) | 0x20)));
L_1DBC:
    set_lo(&r->dx, log8(r, (uint8_t)(lo(r->dx) | 0x10)));
L_1DBF:
    /* Is the own king now attacked along the line through the square
     * the piece left? */
    r->bx = 0;
    flags16(r, 0, 0);
    r->cx = 0xEE;
    set_lo(&r->cx, log8(r, lo(r->cx) & hi(r->dx)));
    set_lo(&r->ax, RB(0x5A72));
    set_hi(&r->bx, log8(r, (uint8_t)(hi(r->bx) | lo(r->ax))));
    set_lo(&r->ax, RB(0x675E));
    if (r->sf)
        set_lo(&r->ax, RB(0x67DE));
    set_hi(&r->ax, sub8(r, hi(r->ax), hi(r->ax)));
    r->cx = sub16(r, r->cx, r->ax);
    r->di = 0x055C;
    r->di = add16(r, r->di, r->cx);
    set_lo(&r->bx, log8(r, (uint8_t)(lo(r->bx) | RB(r->di))));
    if (lo(r->bx) != 0)
        goto L_1DFD;
L_1DE0:
    /* Legal: the move into the history; a move back of the move two
     * plies before is looked at (1E68). */
    r->ax = RW(0x7264);
    r->ax = add16(r, r->ax, RW(0x7076));
    xchg(&r->di, &r->ax);
    WW(r->di - 2, r->dx);
    r->dx = (uint16_t)(r->dx << 8 | r->dx >> 8);
    sub16(r, r->dx, RW(r->di - 6));
    if (r->zf)
        goto L_1E68;
L_1DF2:
    r->ax = 2;
    WB(0x5A68, lo(r->ax));
    xchg(&r->bp, &r->ax);
    return pop(r);
L_1DFD:
    xchg(&r->bx, &r->ax);
    set_hi(&r->cx, hi(r->ax));
    r->ax = cbw(lo(r->ax));
    r->bx = add16(r, r->bx, 0x5B00);
    set_lo(&r->cx, sub8(r, lo(r->cx), lo(r->cx)));
    do {
        r->bx = add16(r, r->bx, r->ax);
        set_lo(&r->cx, log8(r, (uint8_t)(lo(r->cx) | RB(r->bx))));
    } while (lo(r->cx) == 0);
    if (r->pf)
        goto L_1DE0;
    set_hi(&r->cx, log8(r, (uint8_t)(hi(r->cx) ^ lo(r->cx))));
    if (!(hi(r->cx) & 0x80))
        goto L_1DE0;
    set_lo(&r->cx, log8(r, lo(r->cx) & 0x12));
    set_lo(&r->cx, log8(r, lo(r->cx) & RB(r->di + 1)));
    if (lo(r->cx) == 0)
        goto L_1DE0;
    return take_back(r);
L_1E20:
    /* The king: not to an attacked square; castling: not out of or
     * through check, and the rook's move as a second record. */
    r->bx = 0x5BEE;
    set_lo(&r->bx, log8(r, lo(r->bx) & lo(r->dx)));
    r->bp = r->dx;
    log8(r, lo(r->cx));
    if (!(lo(r->cx) & 0x80)) {
        r->ax = RW(0x5A4A);
        call(r, 0x1E31, psion_attacked_list);
        if (!r->zf)
            return take_back(r);
        r->ax = RW(0x5A62);
    } else {
        r->ax = RW(0x5A48);
        call(r, 0x1E3E, psion_attacked_list);
        if (!r->zf)
            return take_back(r);
        r->ax = RW(0x5A64);
    }
    WW(0x5A42, sub16(r, RW(0x5A42), r->ax));
    r->dx = r->bp;
    log8(r, hi(r->dx) & 0x01);
    if (!(hi(r->dx) & 0x01))
        goto L_1DE0;
    WW(0x5A42, add16(r, RW(0x5A42), r->ax));
    set_lo(&r->cx, 0x80);
    log8(r, lo(r->dx) & 0x08);
    if (lo(r->dx) & 0x08) {
        r->bx = dec16(r, r->bx);
        r->bx = dec16(r, r->bx);
        set_lo(&r->cx, log8(r, lo(r->cx) & RB(r->bx + 2)));
        call(r, 0x1E61, psion_attacked_side);
        r->ax = 0x04FE;
        if (!r->zf)
            return take_back(r);
    } else {
        r->bx = inc16(r, r->bx);
        r->bx = inc16(r, r->bx);
        set_lo(&r->cx, log8(r, lo(r->cx) & RB(r->bx - 2)));
        call(r, 0x1E95, psion_attacked_side);
        if (!r->zf)
            return take_back(r);
        r->ax = 0xF702;
    }
    r->dx = r->bp;
    r->ax = add16(r, r->ax, r->bp);
    r->cx = 0;
    flags16(r, 0, 0);
    upush(r->cx);
    goto L_1CCD;
L_1E68:
    r->ax = RW(r->di - 4);
    log16(r, r->ax & 0x1111);
    if (r->ax & 0x1111)
        goto L_1DF2;
    r->ax = (uint16_t)(r->ax << 8 | r->ax >> 8);
    xchg(&r->dx, &r->ax);
    WB(0x5A72, (uint8_t)~RB(0x5A72));
    call(r, 0x1E7A, psion_move_possible);
    r->ax = 0xFF02;
    if (r->zf)
        set_hi(&r->ax, 0);
    WB(0x5A72, (uint8_t)~RB(0x5A72));
    WB(0x5A68, lo(r->ax));
    xchg(&r->bp, &r->ax);
    return pop(r);
}

/* 1C5C */
uint32_t psion_make(struct psion_regs *r)
{
    uint8_t al = RB(0x5A71);
    set_lo(&r->ax, al);
    unsigned s = (unsigned)al + al;
    flags8(r, (uint8_t)s, s > 0xFF);
    set_lo(&r->ax, (uint8_t)s);
    if (r->cf)
        return answer_check(r);
    return make_move(r);
}
