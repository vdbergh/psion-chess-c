/* Richard Lang's updates of the attack tables (Psion Chess 2.13,
 * 0259:1EA4..1FB7: the entries 1F16 and 1F4A), rewritten by hand from
 * the lifted code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * Make and unmake call these for a piece that appears on or leaves a
 * square: 1F16 adds the piece's attacks to the tables, 1F4A takes them
 * away. Lang passed the square in AL and the piece's kind in AH and in
 * the flags of AH; by the kind the attacks are:
 *
 * - steps to the 8 neighbouring squares (the counts in the high bits:
 *   C0h is -40h), from the table at 5E03 (white) or 5F83 (black), with
 *   one more square for the king's side;
 * - the knight's 8 jumps, from 5E24 (white) or 5FA4 (black), counted
 *   one each;
 * - a pawn's two captures, from 5DDE (white) or 5F9E (black), and its
 *   bit in the pawn-file masks at 5A50.. (the bit of the file, from the
 *   table at 065C, also in 5A61; a mask per rank and side: for black,
 *   the square with bit 4 set).
 *
 * The tables have rows of 20h bytes, files two bytes apart: a square's
 * entry is the table's base + the square & EEh. Only make and unmake
 * call these; they return where Lang's code leaves BX (make and unmake
 * leave it to their callers, which read it).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

static void add(uint16_t a, uint8_t v) { set8(a, (uint8_t)(get8(a) + v)); }

/* 1EC2: the 8 neighbours of the square's entry */
static void neighbours(uint16_t at, uint8_t v)
{
    static const int16_t off[8] = { 0, -4, 0x1C, 0x1E, 0x20, -0x20, -0x22, -0x24 };
    for (int i = 0; i < 8; i++)
        add((uint16_t)(at + off[i]), v);
}

/* 1FA0: the knight's 8 jumps */
static void jumps(uint16_t at, uint8_t v)
{
    static const int16_t off[8] = { 0, -0x48, -0x8, -0x40, 0x1E, -0x66, 0x1A, -0x62 };
    for (int i = 0; i < 8; i++)
        add((uint16_t)(at + off[i]), v);
}

/* 1F28: a pawn's two captures, and its bit in the file masks (toggled:
 * the same for adding and taking away). */
static uint16_t pawn(uint16_t at, uint8_t square, uint8_t v)
{
    add(at, v);
    add((uint16_t)(at + 4), v);
    uint8_t s = (uint8_t)(square >> 1 | square << 7);   /* ror 1 */
    uint8_t bit = data8((uint16_t)(0x065C + (s & 0x07)));
    set8(0x5A61, bit);
    uint16_t mask = (uint16_t)(0x5A50 + ((s & 0x78) >> 3));
    set8(mask, get8(mask) ^ bit);
    return mask;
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

/* 1F16: add the attacks of the piece of the kind on the square. */
uint16_t psion_attacks_add(uint8_t square, uint8_t kind)
{
    uint8_t sq = square & 0xEE;
    int black = (kind & 0x80) != 0;
    switch (attacker(kind)) {
    case KNIGHT:                        /* 1F72, 1F96 */
        jumps((uint16_t)((black ? 0x5FA4 : 0x5E24) + sq), 0x01);
        return (uint16_t)((black ? 0x5FA4 : 0x5E24) + sq);
    case STEPS:                         /* 1EA4, 1EB4 */
        if (black) {
            add((uint16_t)(0x5F83 + sq - 0x182), 0xC0);
            neighbours((uint16_t)(0x5F83 + sq), 0xC0);
        } else {
            add((uint16_t)(0x5E03 + sq + 0x17E), 0xC0);
            neighbours((uint16_t)(0x5E03 + sq), 0xC0);
        }
        return (uint16_t)((black ? 0x5F83 : 0x5E03) + sq);
    case PAWN:                          /* 1F08, 1F1E */
        return pawn((uint16_t)((black ? 0x5F9E : 0x5DDE) + sq), black ? sq | 0x10 : sq, 0x40);
    }
    return 0;
}

/* 1F4A: take away the attacks of the piece of the kind on the square. */
uint16_t psion_attacks_remove(uint8_t square, uint8_t kind)
{
    uint8_t sq = square & 0xEE;
    int black = (kind & 0x80) != 0;
    switch (attacker(kind)) {
    case KNIGHT:                        /* 1F7E, 1F8A */
        jumps((uint16_t)((black ? 0x5FA4 : 0x5E24) + sq), 0xFF);
        return (uint16_t)((black ? 0x5FA4 : 0x5E24) + sq);
    case STEPS:                         /* 1EEC, 1EDA */
        if (black) {
            set16((uint16_t)(0x5F83 + sq - 0x2F3), 0);
            add((uint16_t)(0x5F83 + sq - 0x182), 0x40);
            neighbours((uint16_t)(0x5F83 + sq), 0x40);
        } else {
            set16((uint16_t)(0x5E03 + sq - 0x183), 0);
            add((uint16_t)(0x5E03 + sq + 0x17E), 0x40);
            neighbours((uint16_t)(0x5E03 + sq), 0x40);
        }
        return (uint16_t)((black ? 0x5F83 : 0x5E03) + sq);
    case PAWN:                          /* 1F64, 1F52 */
        return pawn((uint16_t)((black ? 0x5F9E : 0x5DDE) + sq), black ? sq | 0x10 : sq, 0xC0);
    }
    return 0;
}
