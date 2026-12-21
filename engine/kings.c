/* Richard Lang's set-up of the tables around the kings (Psion Chess
 * 2.13, 0259:3AC8..3C58 and 3C5A..3C6F), rewritten by hand from the
 * lifted code (tools/lift.py).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The squares are Lang's square bytes (psion_vars.h: in his code their
 * addresses in the word board at 5B00), and the tables are reached at
 * their base + the square (see engine/tables.c); `side` is 00h for white
 * and E0h for black, xored into a white square to get black's.
 *
 *   3AC8  the white king castled (or moved: bit 2 of its code; the king
 *         at `king`, bit 3 its wing): its shelter (3B94 or 3B8B), then
 *         the corrections of the list at 088C or 087F (3B27, 3B22), and
 *         more when the pawn on 5BCC has moved
 *   3AF6  the same for black (3BFB or 3BF2, 5B2C)
 *   3B22  the list at 087F: pairs of a value and a square, ending in 0,
 *         added to the table at 6200 (white) or subtracted at the
 *         mirrored square +10h (black)
 *   3B27  the same with the list at 088C
 *   3B4B  what the list at 087F scores for the pawns in place, less 9
 *         (pairs: a value and a square, or a square whose pawn gives one
 *         less, then a second value and square)
 *   3B50  the same with the list at 088C
 *   3B8B  the white king's shelter on the queen's side (5BC0..): the
 *         pawns' squares and the squares ahead of them less (3BA5)
 *   3B94  the same on the king's side (5BCA..)
 *   3BA5  for the pawn's square: 2 less in five tables, 1 in a sixth,
 *         and along the three files ahead (3BD5)
 *   3BD5  from the square by a step, until a piece other than a pawn,
 *         or a second pawn: 2 less at two tables from each square
 *   3BF2  the black king's shelter on the queen's side (5B20..), adding
 *   3BFB  the same on the king's side (5B2A..)
 *   3C5A  the king's table at 6600 (3958) from the rows at 0921 and the
 *         ranks at 08D1
 *   3C62  the same from 08D1 and 0909
 *
 * Only the set-up (engine/setup.c) calls these.
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

static void add8(struct psion_position *eng, uint16_t a, uint8_t v) { set_eval8(eng, a, (uint8_t)(eval8(eng, a) + v)); }

/* A pawn (bits 28h) on the square. */
static int pawn_at(struct psion_position *eng, int s) { return (CELL(eng, s).piece & 0x28) == 0x28; }

/* 3B2A: the list into the table at 6200. */
static void list_into_table(struct psion_position *eng, uint16_t list, uint8_t side)
{
    uint8_t v = data8(list++);
    do {
        uint8_t sq = data8(list++);
        if (side & 0x80)
            add8(eng, (uint16_t)((0x6200 | (uint8_t)(sq ^ side)) + 0x10), (uint8_t)-v);
        else
            add8(eng, (uint16_t)(0x6200 | sq), v);
        v = data8(list++);
    } while (v != 0);
}

void setup_king_list_a(struct psion_position *eng, uint8_t side) { list_into_table(eng, 0x087F, side); }   /* 3B22 */
void setup_king_list_b(struct psion_position *eng, uint8_t side) { list_into_table(eng, 0x088C, side); }   /* 3B27 */

/* 3B53: the score of the list for the side's pawns in place. */
static uint8_t list_score(struct psion_position *eng, uint16_t list, uint8_t side)
{
    uint8_t score = 0;
    for (;;) {
        uint8_t v = data8(list++);
        if (v == 0)
            break;
        uint8_t sq = (uint8_t)(data8(list++) ^ side);
        if (pawn_at(eng, sq)) {
            score = (uint8_t)(score + v - 1);
            list = (uint16_t)(list + 2);
            continue;
        }
        v = data8(list++);
        sq = (uint8_t)(data8(list++) ^ side);
        if (pawn_at(eng, sq))
            score = (uint8_t)(score + v);
    }
    return (uint8_t)(score - 9);
}

uint8_t setup_king_score_a(struct psion_position *eng, uint8_t side) { return list_score(eng, 0x087F, side); } /* 3B4B */
uint8_t setup_king_score_b(struct psion_position *eng, uint8_t side) { return list_score(eng, 0x088C, side); } /* 3B50 */

/* 3BD5 (white: less), 3C3C (black: more): the file from the square s
 * by the step: 2 in the tables t1 and t2 (by square) at each square, 1
 * after a pawn, until a piece (or a second pawn; the guards stop it). */
static void file_ahead(struct psion_position *eng, int s, int step, uint16_t t1, uint16_t t2, int black)
{
    uint8_t v = 2;
    for (;;) {
        s += step;
        uint8_t code = CELL(eng, s).piece;
        if (code != 0 && psion_parity[code])
            return;
        add8(PSION_POS(eng), (uint16_t)(t1 + s), black ? v : (uint8_t)-v);
        add8(PSION_POS(eng), (uint16_t)(t2 + s), black ? v : (uint8_t)-v);
        if ((code & 0x28) == 0x28 && --v == 0)
            return;
    }
}

/* 3BA5, 3C0C: a shelter pawn's square s. The tables are by square
 * (6100.., black's half at + 0, white's at + 10h). */
static void shelter_pawn(struct psion_position *eng, int s, int black)
{
    if (black) {
        add8(eng, (uint16_t)(0x6500 + s), 2);
        add8(eng, (uint16_t)(0x6300 + s), 2);
        add8(eng, (uint16_t)(0x6100 + s), 2);
        add8(eng, (uint16_t)(0x6400 + s), 2);
        add8(eng, (uint16_t)(0x6120 + s), 2);
        add8(eng, (uint16_t)(0x6140 + s), 1);
        file_ahead(PSION_POS(eng), s, 0x20, 0x6400, 0x6500, 1);
        file_ahead(PSION_POS(eng), s, 0x22, 0x6300, 0x6500, 1);
        file_ahead(PSION_POS(eng), s, 0x1E, 0x6300, 0x6500, 1);
    } else {
        add8(eng, (uint16_t)(0x6510 + s), (uint8_t)-2);
        add8(eng, (uint16_t)(0x6310 + s), (uint8_t)-2);
        add8(eng, (uint16_t)(0x6110 + s), (uint8_t)-2);
        add8(eng, (uint16_t)(0x6410 + s), (uint8_t)-2);
        add8(eng, (uint16_t)(0x60F0 + s), (uint8_t)-2);
        add8(eng, (uint16_t)(0x60D0 + s), (uint8_t)-1);
        file_ahead(PSION_POS(eng), s, -0x20, 0x6410, 0x6510, 0);
        file_ahead(PSION_POS(eng), s, -0x22, 0x6310, 0x6510, 0);
        file_ahead(PSION_POS(eng), s, -0x1E, 0x6310, 0x6510, 0);
    }
}

/* 3B8B, 3B94, 3BF2, 3BFB: the three pawns of the shelter from the square
 * first. */
static void shelter(struct psion_position *eng, int first, uint16_t corner, int black)
{
    add8(PSION_POS(eng), corner, black ? 1 : (uint8_t)-1);
    for (int k = 0; k < 3; k++)
        shelter_pawn(PSION_POS(eng), first + 2 * k, black);
}

/* 3AC8 */
void setup_castled_white(struct psion_position *eng, int king)
{
    if (!(king & 0x08)) {
        shelter(PSION_POS(eng), 0xC0, 0x6196, 0);
        setup_king_list_a(eng, 0);
        return;
    }
    shelter(PSION_POS(eng), 0xCA, 0x6198, 0);
    if (!pawn_at(PSION_POS(eng), 0xCC)) {
        add8(eng, 0x62CE, 2);
        add8(eng, 0x62CA, 2);
        add8(eng, 0x63CC, 1);
        add8(eng, 0x61AA, 1);
        add8(eng, 0x62BA, (uint8_t)-2);
    }
    setup_king_list_b(eng, 0);
}

/* 3AF6 */
void setup_castled_black(struct psion_position *eng, int king, uint8_t side)
{
    if (!(king & 0x08)) {
        shelter(PSION_POS(eng), 0x20, 0x6166, 1);
        setup_king_list_a(eng, side);
        return;
    }
    shelter(PSION_POS(eng), 0x2A, 0x6168, 1);
    if (!pawn_at(PSION_POS(eng), 0x2C)) {
        add8(eng, 0x623E, (uint8_t)-2);
        add8(eng, 0x623A, (uint8_t)-2);
        add8(eng, 0x633C, (uint8_t)-1);
        add8(eng, 0x615A, (uint8_t)-1);
        add8(eng, 0x624A, 2);
    }
    setup_king_list_b(eng, side);
}

/* 3C5A, 3C62: the king's table at 6600 (engine/tables.c, 3958). */
void setup_king_table_a(struct psion_searcher *eng)
{
    setup_piece_table(PSION_SEARCH(eng), 0x0921, 0x08D1, 0x6600, 0x64, 0);
}

void setup_king_table_b(struct psion_searcher *eng)
{
    setup_piece_table(PSION_SEARCH(eng), 0x08D1, 0x0909, 0x6600, 0x64, 0);
}
