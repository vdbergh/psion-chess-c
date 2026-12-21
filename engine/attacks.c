/* Richard Lang's updates of the attack tables (Psion Chess 2.13,
 * 0259:1EA4..1FB7: the entries 1F16 and 1F4A), rewritten by hand from
 * the lifted code (tools/lift.py).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * Make and unmake call these for a piece that appears on or leaves a
 * square: 1F16 adds the piece's attacks to the tables, 1F4A takes them
 * away. Lang passed the square in AL and the piece's kind in AH and in
 * the flags of AH; by the kind the attacks are:
 *
 * - steps to the 8 neighbouring squares, in the odd byte of the side's
 *   attack counts (ATTACKS: the counts in the high bits, C0h is -40h),
 *   and the king's own square in the other side's;
 * - the knight's 8 jumps, in the even byte, counted one each;
 * - a pawn's two captures, in the even byte (40h each), and its bit in
 *   the pawn-file masks at 5A50.. (the bit of the file, from the table
 *   at 065C, also in 5A61; a mask per rank and side: for black, the
 *   square with bit 4 set).
 *
 * Lang's code reaches the counts from a base per kind of piece and side
 * (5E03, 5E24, 5DDE for white, 5F83, 5FA4, 5F9E for black) + the piece's
 * square: these are the tables at 5E00 and 5F80 + the attacked square,
 * which is how they are written here. Only make and unmake call these;
 * they return where Lang's code leaves BX (make and unmake leave it to
 * their callers, which read it).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

/* The pieces' attacks on the squares around s: the steps (the king's
 * and its neighbours, the odd byte) and the knight's jumps (the even
 * byte), in Lang's order. */
static const int8_t steps[8] = { 2, -2, 0x1E, 0x20, 0x22, -0x1E, -0x20, -0x22 };
static const int8_t jumps[8] = { 0x24, -0x24, 0x1C, -0x1C, 0x42, -0x42, 0x3E, -0x3E };

/* 1EC2 */
static void neighbours(struct psion_position *pos, int black, int s, uint8_t v)
{
    for (int i = 0; i < 8; i++)
        ATTACKS(pos, black, s + steps[i]).steps += v;
}

/* 1FA0 */
static void knight(struct psion_position *pos, int black, int s, uint8_t v)
{
    for (int i = 0; i < 8; i++)
        ATTACKS(pos, black, s + jumps[i]).near += v;
}

/* 1F28: a pawn's two captures, and its bit in the file masks (toggled:
 * the same for adding and taking away). */
static uint16_t pawn(struct psion_position *pos, int black, int s, uint8_t v)
{
    int ahead = black ? 0x20 : -0x20;
    ATTACKS(pos, black, s + ahead - 2).near += v;
    ATTACKS(pos, black, s + ahead + 2).near += v;
    uint8_t square = (uint8_t)(black ? s | 0x10 : s);
    uint8_t r = (uint8_t)(square >> 1 | square << 7);   /* ror 1 */
    uint8_t bit = data8((uint16_t)(0x065C + (r & 0x07)));
    POSV(pos)->last_file = bit;
    int mask = (r & 0x78) >> 3;         /* the rank's and side's mask */
    POSV(pos)->pawn_files[mask] ^= bit;
    return (uint16_t)(0x5A50 + mask);   /* its address: Lang's BX */
}

enum attacker { KNIGHT, STEPS, PAWN };

/* The kind's attacks, by its sign and parity (as Lang's flags). */
static enum attacker attacker(uint8_t kind)
{
    if (kind & 0x80) {
        if (!psion_parity[kind])
            return KNIGHT;
        return psion_parity[(uint8_t)(kind + 1)] ? PAWN : STEPS;
    }
    if (psion_parity[kind])
        return KNIGHT;
    return kind == 1 ? PAWN : STEPS;
}

/* What Lang's code leaves in BX: the address its tables were reached
 * from (a table's base + the square). */
static uint16_t base(int black, enum attacker k, int s)
{
    static const uint16_t at[3][2] = {
        { 0x5E24, 0x5FA4 },             /* KNIGHT */
        { 0x5E03, 0x5F83 },             /* STEPS */
    };
    return (uint16_t)(at[k][black] + s);
}

/* 1F16: add the attacks of the piece of the kind on the square. */
uint16_t psion_attacks_add(struct psion_position *pos, uint8_t square, uint8_t kind)
{
    int s = square & 0xEE;
    int black = (kind & 0x80) != 0;
    enum attacker k = attacker(kind);
    switch (k) {
    case KNIGHT:                        /* 1F72, 1F96 */
        knight(pos, black, s, 0x01);
        return base(black, k, s);
    case STEPS:                         /* 1EA4, 1EB4: the king's square
                                           counts in the other side's table */
        ATTACKS(pos, !black, s).steps += 0xC0;
        neighbours(pos, black, s, 0xC0);
        return base(black, k, s);
    case PAWN:                          /* 1F08, 1F1E */
        return pawn(pos, black, s, 0x40);
    }
    return 0;
}

/* 1F4A: take away the attacks of the piece of the kind on the square. */
uint16_t psion_attacks_remove(struct psion_position *pos, uint8_t square, uint8_t kind)
{
    int s = square & 0xEE;
    int black = (kind & 0x80) != 0;
    enum attacker k = attacker(kind);
    switch (k) {
    case KNIGHT:                        /* 1F7E, 1F8A */
        knight(pos, black, s, 0xFF);
        return base(black, k, s);
    case STEPS:                         /* 1EEC, 1EDA: also the sliders'
                                           attacks on the square, cleared */
        RAYS(pos, black, s).first = RAYS(pos, black, s).xray = 0;
        ATTACKS(pos, !black, s).steps += 0x40;
        neighbours(pos, black, s, 0x40);
        return base(black, k, s);
    case PAWN:                          /* 1F64, 1F52 */
        return pawn(pos, black, s, 0xC0);
    }
    return 0;
}
