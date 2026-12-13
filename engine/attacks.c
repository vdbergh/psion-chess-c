/* Richard Lang's updates of the attack tables (Psion Chess 2.13,
 * 0259:1EA4..1FB7: the entries 1F16 and 1F4A), rewritten by hand from
 * the lifted code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * Make and unmake call these for a piece that appears on or leaves a
 * square: 1F16 adds the piece's attacks to the tables, 1F4A takes them
 * away. The square is in AL; the piece's kind is in the flags SF and PF
 * that the caller leaves (from its piece code) and in AH:
 *
 * - steps to the 8 neighbouring squares (the counts in the high bits:
 *   C0h is -40h), from the table at 5E03 (white) or 5F83 (black), with
 *   one more square for the king's side;
 * - the knight's 8 jumps, from 5E24 (white) or 5FA4 (black), counted
 *   one each;
 * - a pawn's two captures, from 5DDE (white) or 5F9E (black), and its
 *   bit in the pawn-file masks at 5A50.. (with 5A61 cleared or set
 *   through the table at 065C).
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

/* add byte [a],v, with the flags it leaves. */
static void add_byte(struct psion_regs *r, uint16_t a, uint8_t v)
{
    unsigned sum = RB(a) + v;
    uint8_t res = (uint8_t)sum;
    WB(a, res);
    r->cf = sum > 0xFF;
    r->zf = res == 0;
    r->sf = res >> 7;
    r->pf = psion_parity[res];
}

/* 1EC2: the 8 neighbours of the square at bx (in the table's layout:
 * rows of 20h bytes, files two bytes apart). */
static void neighbours(struct psion_regs *r, uint8_t v)
{
    static const int16_t off[8] = { 0, -4, 0x1C, 0x1E, 0x20, -0x20, -0x22, -0x24 };
    for (int i = 0; i < 8; i++)
        add_byte(r, (uint16_t)(r->bx + off[i]), v);
}

/* 1FA0: the knight's 8 jumps from the square at bx. */
static void jumps(struct psion_regs *r, uint8_t v)
{
    static const int16_t off[8] = { 0, -0x48, -0x8, -0x40, 0x1E, -0x66, 0x1A, -0x62 };
    for (int i = 0; i < 8; i++)
        add_byte(r, (uint16_t)(r->bx + off[i]), v);
}

/* 1F28: a pawn's two captures, and its bit in the file masks. */
static void pawn(struct psion_regs *r, uint8_t v)
{
    add_byte(r, r->bx, v);
    add_byte(r, (uint16_t)(r->bx + 4), v);
    uint8_t al = (uint8_t)r->ax;
    al = (uint8_t)(al >> 1 | al << 7);              /* ror al,1 */
    uint8_t ah = 0x78 & al;
    al = RB(0x065C + (al & 0x07));                  /* the bit of the file */
    WB(0x5A61, al);
    ah = (uint8_t)(ah >> 3 | ah << 5);              /* ror ah,1 three times */
    r->bx = (uint16_t)(0x5A00 | (uint8_t)(0x50 + ah));
    r->ax = (uint16_t)(ah << 8 | al);
    uint8_t res = RB(r->bx) ^ al;
    WB(r->bx, res);
    r->cf = 0;
    r->zf = res == 0;
    r->sf = res >> 7;
    r->pf = psion_parity[res];
}

/* Where the piece's entry in a table is: base + the square (& EEh). */
static void at(struct psion_regs *r, uint16_t base)
{
    r->ax &= 0x00EE;
    r->bx = (uint16_t)(base + r->ax);
}

static uint32_t ret(struct psion_regs *r)
{
    uint16_t t = RW(r->sp);
    r->sp = (uint16_t)(r->sp + 2);
    return t;
}

/* inc ah / dec ah: the flags it leaves (CF kept). */
static uint8_t step_ah(struct psion_regs *r, int d)
{
    uint8_t ah = (uint8_t)((r->ax >> 8) + d);
    r->ax = (uint16_t)((r->ax & 0x00FF) | ah << 8);
    r->zf = ah == 0;
    r->sf = ah >> 7;
    r->pf = psion_parity[ah];
    return ah;
}

/* 1F16: add the attacks of the piece on the square AL. */
uint32_t psion_attacks_add(struct psion_regs *r)
{
    if (r->sf) {
        if (!r->pf) {                   /* 1F72: a black knight */
            at(r, 0x5FA4);
            r->ax = (uint16_t)(0x01 << 8 | (r->ax & 0xFF));
            jumps(r, 0x01);
        } else if (step_ah(r, 1), !r->pf) {
            at(r, 0x5F83);              /* 1EA4: black, steps */
            add_byte(r, (uint16_t)(r->bx - 0x182), 0xC0);
            r->ax = (uint16_t)(0xC0 << 8 | (r->ax & 0xFF));
            neighbours(r, 0xC0);
        } else {
            at(r, 0x5F9E);              /* 1F08: a black pawn */
            r->ax |= 0x10;
            r->ax = (uint16_t)(0x40 << 8 | (r->ax & 0xFF));
            pawn(r, 0x40);
        }
    } else if (r->pf) {                 /* 1F96: a white knight */
        at(r, 0x5E24);
        r->ax = (uint16_t)(0x01 << 8 | (r->ax & 0xFF));
        jumps(r, 0x01);
    } else if (step_ah(r, -1), !r->zf) {
        at(r, 0x5E03);                  /* 1EB4: white, steps */
        add_byte(r, (uint16_t)(r->bx + 0x17E), 0xC0);
        r->ax = (uint16_t)(0xC0 << 8 | (r->ax & 0xFF));
        neighbours(r, 0xC0);
    } else {
        at(r, 0x5DDE);                  /* 1F1E: a white pawn */
        r->ax = (uint16_t)(0x40 << 8 | (r->ax & 0xFF));
        pawn(r, 0x40);
    }
    return ret(r);
}

/* 1F4A: take away the attacks of the piece on the square AL. */
uint32_t psion_attacks_remove(struct psion_regs *r)
{
    if (r->sf) {
        if (!r->pf) {                   /* 1F7E: a black knight */
            at(r, 0x5FA4);
            r->ax = (uint16_t)(0xFF << 8 | (r->ax & 0xFF));
            jumps(r, 0xFF);
        } else if (step_ah(r, 1), !r->pf) {
            at(r, 0x5F83);              /* 1EEC: black, steps */
            r->ax = 0;
            WW(r->bx - 0x2F3, 0);
            r->ax = 0x4000;
            add_byte(r, (uint16_t)(r->bx - 0x182), 0x40);
            neighbours(r, 0x40);
        } else {
            at(r, 0x5F9E);              /* 1F64: a black pawn */
            r->ax |= 0x10;
            r->ax = (uint16_t)(0xC0 << 8 | (r->ax & 0xFF));
            pawn(r, 0xC0);
        }
    } else if (r->pf) {                 /* 1F8A: a white knight */
        at(r, 0x5E24);
        r->ax = (uint16_t)(0xFF << 8 | (r->ax & 0xFF));
        jumps(r, 0xFF);
    } else if (step_ah(r, -1), !r->zf) {
        at(r, 0x5E03);                  /* 1EDA: white, steps */
        r->ax = 0;
        WW(r->bx - 0x183, 0);
        r->ax = 0x4000;
        add_byte(r, (uint16_t)(r->bx + 0x17E), 0x40);
        neighbours(r, 0x40);
    } else {
        at(r, 0x5DDE);                  /* 1F52: a white pawn */
        r->ax = (uint16_t)(0xC0 << 8 | (r->ax & 0xFF));
        pawn(r, 0xC0);
    }
    return ret(r);
}
