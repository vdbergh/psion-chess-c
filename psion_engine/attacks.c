/* Richard Lang's updates of the attack tables (Psion Chess 2.13).
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * Make and unmake call these for a piece that appears on or leaves a
 * square. By the piece's kind its attacks are:
 *
 * - steps to the 8 neighbouring squares, in the steps' byte of the side's
 *   attack counts (ATTACKS: the counts in the high bits, C0h is -40h), and
 *   the king's own square in the other side's;
 * - the knight's 8 jumps, in the near byte, counted one each;
 * - a pawn's two captures, in the near byte (40h each), and its bit in the
 *   pawn-file masks (POSV()->pawn_files; a mask per rank and side).
 *
 * Both return a number that make and unmake pass on (see psion_engine/makemove.c,
 * struct left).
 */
#include "psion_engine.h"
#include "board.h"
#include "vars_position.h"

/* The pieces' attacks on the squares around s: the steps (the king's
 * and its neighbours, the odd byte) and the knight's jumps (the even
 * byte), in Lang's order. */
static const int8_t steps[8] = { 2, -2, 0x1E, 0x20, 0x22, -0x1E, -0x20, -0x22 };
static const int8_t jumps[8] = { 0x24, -0x24, 0x1C, -0x1C, 0x42, -0x42, 0x3E, -0x3E };

static void neighbours(struct psion_position *pos, int black, int s, uint8_t v)
{
    for (int i = 0; i < 8; i++)
        ATTACKS(pos, black, s + steps[i]).steps += v;
}

static void knight(struct psion_position *pos, int black, int s, uint8_t v)
{
    for (int i = 0; i < 8; i++)
        ATTACKS(pos, black, s + jumps[i]).near += v;
}

/* A pawn's two captures, and its bit in the file masks (toggled:
 * the same for adding and taking away). */
static uint16_t pawn(struct psion_position *pos, int black, int s, uint8_t v)
{
    int ahead = black ? 0x20 : -0x20;
    ATTACKS(pos, black, s + ahead - 2).near += v;
    ATTACKS(pos, black, s + ahead + 2).near += v;
    uint8_t square = (uint8_t)(black ? s | 0x10 : s);
    uint8_t r = (uint8_t)(square >> 1 | square << 7);   /* ror 1 */
    uint8_t bit = data8((uint16_t)(DATA_FILE_BIT + (r & 0x07)));
    POSV(pos)->last_file = bit;
    int mask = (r & 0x78) >> 3;         /* the rank's and side's mask */
    POSV(pos)->pawn_files[mask] ^= bit;
    return (uint16_t)(0x5A50 + mask);   /* see struct left, psion_engine/makemove.c */
}

enum attacker { KNIGHT, STEPS, PAWN };

/* The kind's attacks, by its sign and parity (as Lang's flags). */
static enum attacker attacker(uint8_t kind)
{
    if (kind & 0x80) {
        if (!psion_parity(kind))
            return KNIGHT;
        return psion_parity((uint8_t)(kind + 1)) ? PAWN : STEPS;
    }
    if (psion_parity(kind))
        return KNIGHT;
    return kind == 1 ? PAWN : STEPS;
}

/* The number make and unmake pass on (see struct left, psion_engine/makemove.c): in
 * Lang's code the address its table was reached from. */
static uint16_t base(int black, enum attacker k, int s)
{
    static const uint16_t at[3][2] = {
        { 0x5E24, 0x5FA4 },             /* KNIGHT */
        { 0x5E03, 0x5F83 },             /* STEPS */
    };
    return (uint16_t)(at[k][black] + s);
}

/* Add the attacks of the piece of the kind on the square. */
uint16_t psion_attacks_add(struct psion_position *pos, uint8_t square, uint8_t kind)
{
    int s = square & 0xEE;
    int black = (kind & 0x80) != 0;
    enum attacker k = attacker(kind);
    switch (k) {
    case KNIGHT:
        knight(pos, black, s, 0x01);
        return base(black, k, s);
    case STEPS:                         /* the king's square
                                           counts in the other side's table */
        ATTACKS(pos, !black, s).steps += 0xC0;
        neighbours(pos, black, s, 0xC0);
        return base(black, k, s);
    case PAWN:
        return pawn(pos, black, s, 0x40);
    }
    return 0;
}

/* Take away the attacks of the piece of the kind on the square. */
uint16_t psion_attacks_remove(struct psion_position *pos, uint8_t square, uint8_t kind)
{
    int s = square & 0xEE;
    int black = (kind & 0x80) != 0;
    enum attacker k = attacker(kind);
    switch (k) {
    case KNIGHT:
        knight(pos, black, s, 0xFF);
        return base(black, k, s);
    case STEPS:                         /* also the sliders'
                                           attacks on the square, cleared */
        RAYS(pos, black, s).first = RAYS(pos, black, s).xray = 0;
        ATTACKS(pos, !black, s).steps += 0x40;
        neighbours(pos, black, s, 0x40);
        return base(black, k, s);
    case PAWN:
        return pawn(pos, black, s, 0xC0);
    }
    return 0;
}
