/* Richard Lang's test whether a square is attacked (Psion Chess 2.13,
 * 0259:1B1D..1BED: the entries 1B1D, 1B46, 1B4B, 1B69 and 1B6F),
 * rewritten by hand from the lifted code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The test walks a side's list of piece squares (the words at [slot+40h]
 * of the piece lists, see docs/stack.md, pattern 2) and asks for each
 * piece whether it attacks the target square BX. The table at 055C/055D,
 * indexed by the piece's square minus the target, gives the step along
 * which the piece could attack (055C) and the piece types that can
 * (055D). A slider's line is followed to see whether it is blocked.
 *
 * It returns ZF clear if a piece attacks the square, with DL the low
 * byte of its slot's address (and SI where the walk stopped, in AX, so
 * that 1B6F can go on to a second attacker), or ZF set if none does.
 *
 * The entries:
 *   1B46  the square in AX; whose pieces from the colour on it
 *   1B4B  the same, with the colour in ZF and the square in BX
 *   1B69  the list from AX (its head; 40h on is the squares)
 *   1B6F  the squares from AX, after the piece in CL (for a second one)
 *   1B1D  whether the move at SI gives check, and double check: flags
 *         written into its move-list entry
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

static void flags8(struct psion_regs *r, uint8_t res)
{
    r->cf = 0;
    r->zf = res == 0;
    r->sf = res >> 7;
    r->pf = EVEN(res);
}

/* The end of a walk: pop ax; xchg si,ax; ret. */
static uint32_t leave(struct psion_regs *r)
{
    r->ax = pop(r);
    uint16_t t = r->si;
    r->si = r->ax;
    r->ax = t;
    return HAND_RET;
}

/* 1BA8: no piece attacks the square. */
static uint32_t none(struct psion_regs *r)
{
    set_lo(&r->ax, 0);
    flags8(r, 0);
    return leave(r);
}

/* The walk over the squares from SI, from 1B76 (next = 0) or from 1B71
 * (next = 1: first the test whether the list goes on). */
static uint32_t walk(struct psion_regs *r, int next)
{
    for (;;) {
        if (next) {
            /* 1B71: a slot whose piece has none of the bits 3Ah ends the
             * list. */
            uint8_t cl = (uint8_t)(r->cx & 0x3A);
            set_lo(&r->cx, cl);
            if (cl == 0)
                return none(r);
        }
        next = 1;
        /* 1B76 */
        r->cx = 0;
        uint16_t sq = RW(r->si);
        r->si = (uint16_t)(r->si + 2);
        r->ax = r->di;
        r->di = sq;
        uint8_t cl = RB(r->di);
        set_lo(&r->cx, cl);
        if (EVEN(cl)) {
            next = 0;           /* jp 1B76: an empty slot */
            continue;
        }
        r->di = (uint16_t)(r->di - r->bx);
        uint8_t ch = RB(r->di + 0x055D);
        set_hi(&r->cx, ch);
        if (ch == 0)
            continue;
        ch &= cl;
        set_hi(&r->cx, ch);
        if (ch == 0)
            continue;
        ch &= 0x13;
        set_hi(&r->cx, ch);
        if (ch == 0) {
            /* 1BC2: a knight (no step) or a pawn (a step). */
            uint8_t al = RB(r->di + 0x055C);
            set_lo(&r->ax, al);
            if (al != 0) {
                /* 1BAD: a pawn attacks only forwards: the step's sign
                 * against its colour. */
                if (!(cl & 0x08)) {
                    next = 0;
                    continue;
                }
                al ^= cl;
                set_lo(&r->ax, al);
                if (al & 0x40) {
                    next = 0;
                    continue;
                }
                al &= 0x03;
                set_lo(&r->ax, al);
                flags8(r, al);
                if (al == 0) {
                    next = 0;
                    continue;
                }
                set_lo(&r->dx, RB(r->si - 2));
                return leave(r);
            }
            if (cl & 0x08) {
                next = 0;
                continue;
            }
            goto attacked;
        }
        ch = (uint8_t)(ch - 1);
        set_hi(&r->cx, ch);
        if (ch == 0) {
            /* 1BD7: the king: only if the square is not defended. */
            uint8_t al = (cl & 0x80) ? RB(r->bx + 0x300) : RB(r->bx + 0x480);
            set_lo(&r->ax, al);
            if (al != 0)
                return none(r);
            set_lo(&r->dx, RB(r->si - 2));
            r->ax = (uint16_t)(r->ax + 1);              /* inc ax: CF kept (0) */
            r->cf = 0;
            r->zf = r->ax == 0;
            r->sf = (uint8_t)(r->ax >> 15);
            r->pf = EVEN(r->ax);
            return leave(r);
        }
        /* 1B93: a slider: follow its line from the piece to the square. */
        r->ax = (uint16_t)(int16_t)(int8_t)RB(r->di + 0x055C);
        r->di = (uint16_t)(r->di + r->bx);
        set_hi(&r->cx, 0);
        for (;;) {
            r->di = (uint16_t)(r->di - r->ax);
            if (r->bx == r->di) {
                set_lo(&r->ax, (uint8_t)r->ax);
                goto attacked;
            }
            uint8_t b = RB(r->di);
            set_hi(&r->cx, b);
            if (b != 0)
                break;          /* blocked */
        }
        next = 0;
        continue;
attacked:
        /* 1BCF */
        set_lo(&r->dx, RB(r->si - 2));
        {
            uint8_t al = (uint8_t)(r->ax | 1);
            set_lo(&r->ax, al);
            flags8(r, al);
        }
        return leave(r);
    }
}

/* 1B69: the list whose head is AX. */
uint32_t psion_attacked_list(struct psion_regs *r)
{
    set_lo(&r->ax, (uint8_t)(r->ax + 0x40));
    uint16_t t = r->si;
    r->si = r->ax;
    r->ax = t;
    push(r, r->ax);
    return walk(r, 0);
}

/* 1B6F: go on from the squares at AX, after the piece in CL. */
uint32_t psion_attacked_more(struct psion_regs *r)
{
    uint16_t t = r->si;
    r->si = r->ax;
    r->ax = t;
    push(r, r->ax);
    return walk(r, 1);
}

/* 1B4B: the square in BX; ZF set if the piece on it is white (then
 * black's pieces are asked). */
uint32_t psion_attacked_side(struct psion_regs *r)
{
    uint8_t cl;
    if (!r->zf) {
        r->ax = RW(0x5A48);
        cl = RB(r->bx + 0x300);
        set_lo(&r->cx, cl);
        if (cl == 0)
            return psion_attacked_list(r);
        r->ax = RW(0x5A44);
    } else {
        cl = (uint8_t)(r->cx | RB(r->bx + 0x480));
        set_lo(&r->cx, cl);
        r->ax = RW(0x5A46);
        if (cl == 0) {
            r->ax = RW(0x5A4A);
            return psion_attacked_list(r);
        }
    }
    /* 1B6B */
    uint16_t t = r->si;
    r->si = r->ax;
    r->ax = t;
    push(r, r->ax);
    return walk(r, 0);
}

/* 1B46: the square in AX. */
uint32_t psion_attacked(struct psion_regs *r)
{
    uint16_t t = r->bx;
    r->bx = r->ax;
    r->ax = t;
    uint8_t cl = (uint8_t)(0x80 & RB(r->bx));
    set_lo(&r->cx, cl);
    r->zf = cl == 0;
    r->sf = cl >> 7;
    r->pf = EVEN(cl);
    r->cf = 0;
    return psion_attacked_side(r);
}

/* A near call from hand-written code to one of the entries above. */
static void call(struct psion_regs *r, uint16_t ret, uint32_t (*f)(struct psion_regs *))
{
    (void)ret;
    if (f(r) != HAND_RET)
        psion_fault(ret, "attack test returned elsewhere");
}

/* 1B1D: does the move whose entry is at SI give check? The king of the
 * side not to move (5A72) is looked at. */
uint32_t psion_gives_check(struct psion_regs *r)
{
    uint8_t al = RB(0x5A72);
    r->ax = RW(0x67DE);
    if (al & 0x80)
        set_lo(&r->ax, RB(0x675E));
    call(r, 0x1B2D, psion_attacked);
    if (r->zf) {
        WB(r->si + 2, 1);
        return HAND_RET;
    }
    /* Check: flag it, note the attacker, and look for a second one. */
    {
        uint8_t res = (uint8_t)(RB(r->si + 3) | 0x80);
        WB(r->si + 3, res);
        flags8(r, res);
    }
    WB(r->si + 2, (uint8_t)r->dx);
    call(r, 0x1B3E, psion_attacked_more);
    if (r->zf)
        return HAND_RET;
    WB(r->si + 2, 1);
    return HAND_RET;
}
