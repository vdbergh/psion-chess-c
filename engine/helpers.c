/* Small helpers of Richard Lang's search (Psion Chess 2.13, 0259:0D49..
 * 0D8B and 28D2..2973), rewritten by hand from the lifted
 * code (tools/lift.py).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 *   0D80  a square of the word board (5B00, 0x88, two bytes a square)
 *         as 0..63: AL = (AL/2 & 7) + (AL/4 & 38h)
 *   0D74  the other way round: AL = (2*AL & 0Eh) + (4*AL & E0h)
 *   0D49  clear the square AL (of the word board) in the copy at 5A00
 *   28D2  one ply deeper: the move at SI (two words) to 5A6E, the side
 *         to move (5A72) changed, the ply (7260) counted, and the next
 *         entry of the per-ply flags (7264); 5A73 counts the plies
 *         since the last one with any of the flags 1111h
 *   28FC  the tables at 6800, 6900 (the square's rank and file
 *         properties, from the table at 06EC) and 6D00 (whether a byte
 *         is a square of the 0x88 board)
 *   2937  the start of a search: the ply and the side to move saved
 *         (7256, 7258), the per-ply flags reset, and the board copied
 *         to 7216
 *   2953  the board copied to 5A00
 *   2956  the board copied to DI (64 bytes, rank by rank)
 *
 * The string instructions follow the direction flag, as in Lang's code.
 * The memory, the registers and the flags at the return are those of
 * Lang's code. (Checked call by call against the lifted code until phase 8.)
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

/* A near call from hand-written code to hand-written code. */
static void call(struct psion_regs *r, uint16_t ret, uint32_t (*f)(struct psion_regs *))
{
    (void)ret;
    if (f(r) != HAND_RET)
        psion_fault(ret, "helper returned elsewhere");
}

/* The flags of results (CF as given). */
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

/* add on bytes, with its flags */
static uint8_t add8(struct psion_regs *r, uint8_t a, uint8_t b)
{
    unsigned s = (unsigned)a + b;
    flags8(r, (uint8_t)s, s > 0xFF);
    return (uint8_t)s;
}

/* shr by one, with its flags */
static uint8_t shr8(struct psion_regs *r, uint8_t a)
{
    flags8(r, (uint8_t)(a >> 1), a & 1);
    return (uint8_t)(a >> 1);
}

static int step(const struct psion_regs *r) { return r->df ? -1 : 1; }

/* 0D80 */
uint32_t psion_square_64(struct psion_regs *r)
{
    uint8_t al = shr8(r, lo(r->ax));
    uint8_t ah = shr8(r, al);
    r->ax = (uint16_t)((ah << 8 | al) & 0x3807);
    flags16(r, r->ax, 0);
    set_lo(&r->ax, add8(r, lo(r->ax), hi(r->ax)));
    return HAND_RET;
}

/* 0D74 */
uint32_t psion_square_board(struct psion_regs *r)
{
    uint8_t al = add8(r, lo(r->ax), lo(r->ax));
    uint8_t ah = add8(r, al, al);
    r->ax = (uint16_t)((ah << 8 | al) & 0xE00E);
    flags16(r, r->ax, 0);
    set_lo(&r->ax, add8(r, lo(r->ax), hi(r->ax)));
    return HAND_RET;
}

/* 0D49 */
uint32_t psion_clear_copy_square(struct psion_regs *r)
{
    call(r, 0x0D4C, psion_square_64);
    r->bx = 0x5A00;
    set_lo(&r->bx, add8(r, lo(r->bx), lo(r->ax)));
    set_mem8(r->bx, 0);
    return HAND_RET;
}

/* 28D2 */
uint32_t psion_next_ply(struct psion_regs *r)
{
    push(r, r->si);
    /* The entry at SI into the move made last (5A6E; the direction flag
     * is always clear here). */
    uint16_t info = ENTRY(r->si)->info;
    STATE->last_move = ENTRY(r->si)->move;
    STATE->last_checker = (uint8_t)info;
    STATE->last_flags = (uint8_t)(info >> 8);
    r->si = (uint16_t)(r->si + 4);
    r->di = 0x5A72;
    uint8_t side = (uint8_t)(STATE->side ^ 0x80);
    STATE->side = (uint8_t)(side);
    flags8(r, side, 0);
    uint16_t ply = (uint16_t)(GAME->ply + 1);
    GAME->ply = (uint16_t)(ply);
    flags16(r, ply, r->cf);
    uint8_t since = (uint8_t)(STATE->reversible + 1);
    STATE->reversible = (uint8_t)(since);
    flags8(r, since, r->cf);
    r->ax = 0;
    r->di = GAME->history_end;
    uint16_t t = hist16(r->di) & 0x1111;
    if (t != 0)
        STATE->reversible = 0;
    r->di = (uint16_t)(r->di + 2);
    flags16(r, r->di, 0);
    GAME->history_end = (uint16_t)(r->di);
    r->si = pop(r);
    return HAND_RET;
}

/* 28FC */
uint32_t psion_square_tables(struct psion_regs *r)
{
    r->bx = 0x6800;
    r->di = 0x6D00;
    for (;;) {
        /* 2923: 6D00+n is zero for the squares of the 0x88 board (the
         * bits 88h of n, 2n and n/2 clear). */
        uint8_t bl = lo(r->bx);
        uint8_t al = (uint8_t)(bl << 1);
        uint8_t ah = (uint8_t)(bl >> 1);
        set_hi(&r->ax, ah);
        al = (uint8_t)~(al | bl | ah);
        set_lo(&r->ax, al);
        set_eval8(r->di, al);
        r->di = (uint16_t)(r->di + step(r));
        bl = (uint8_t)(bl + 1);
        set_lo(&r->bx, bl);
        flags8(r, bl, 0);
        if (bl == 0)
            return HAND_RET;
        /* 2904: the first entry of 06EC (three bytes: a mask, a value
         * and a property) whose mask has a bit of n; the first is
         * skipped for n of the form C0h+x. */
        r->si = 0x06EC;
        if ((bl & 0xC0) == 0xC0)
            r->si = (uint16_t)(r->si + 3);
        for (;;) {
            al = data8(r->si);
            r->si = (uint16_t)(r->si + step(r));
            if (al & bl)
                break;
            r->si = (uint16_t)(r->si + 2);
        }
        al = data8(r->si);
        r->si = (uint16_t)(r->si + step(r));
        set_eval8(r->bx + 0x100, (uint8_t)(bl - al));
        al = data8(r->si);
        r->si = (uint16_t)(r->si + step(r));
        set_lo(&r->ax, al);
        set_eval8(r->bx, al);
    }
}

/* 2956 */
uint32_t psion_copy_board(struct psion_regs *r)
{
    int sq = 0;                         /* SI: the board's square, a8 on */
    for (r->cx = 8; r->cx != 0; r->cx = (uint16_t)(r->cx - 1)) {
        for (int i = 0; i < 8; i++) {
            set_mem8(r->di, CELL(sq).piece);
            sq += step(r) + 1;
            r->di = (uint16_t)(r->di + step(r));
        }
        sq += 0x10;
        uint32_t si = (uint32_t)(BOARD_AT + sq);
        flags16(r, (uint16_t)si, si > 0xFFFF);
    }
    return HAND_RET;
}

/* 2953 */
uint32_t psion_copy_board_5A00(struct psion_regs *r)
{
    r->di = 0x5A00;
    return psion_copy_board(r);
}

/* 2937 */
uint32_t psion_search_start(struct psion_regs *r)
{
    GAME->start_ply = (uint16_t)(GAME->ply);
    GAME->start_side = (uint8_t)(STATE->side);
    r->ax = 0xFFFF;
    r->di = 0x7274;
    set_hist16(r->di, r->ax);
    r->di = (uint16_t)(r->di + 2 * step(r));
    GAME->history_end = (uint16_t)(r->di);
    r->di = 0x7216;
    return psion_copy_board(r);
}
