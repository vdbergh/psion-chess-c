/* Richard Lang's set-up of the tables around the kings (Psion Chess 2.13).
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * `side` is 00h for white and E0h for black, xored into a white square to
 * get black's.
 *
 * A king that has castled (or moved) gets the values of its shelter: the
 * pawns' squares in front of its wing and the squares ahead of them, for
 * the other side's pieces. A king that has not gets the scores of the
 * shelters it could castle into.
 */
#include "psion_engine.h"
#include "eval.h"
#include "vars_position.h"

static void add8(struct psion_position *pos, uint16_t a, uint8_t v) { set_eval8(pos, a, (uint8_t)(eval8(pos, a) + v)); }

/* A pawn (bits 28h) on the square. */
static int pawn_at(struct psion_position *pos, int s) { return is_pawn(CELL(pos, s).piece); }

/* The list (pairs of a value and a square, ending in 0) into the pawns'
 * values: added for white, or subtracted at the mirrored square for black. */
static void list_into_table(struct psion_position *pos, uint16_t list, uint8_t side)
{
    uint8_t v = data_shelters[list++];
    do {
        uint8_t sq = data_shelters[list++];
        if (side & 0x80)
            add8(pos, AT(PAWNS, BLACK, (uint8_t)(sq ^ side)), (uint8_t)-v);
        else
            add8(pos, AT(PAWNS, WHITE, sq), v);
        v = data_shelters[list++];
    } while (v != 0);
}

void setup_king_list_a(struct psion_position *pos, uint8_t side) { list_into_table(pos, DATA_SHELTER_QUEENSIDE, side); }
void setup_king_list_b(struct psion_position *pos, uint8_t side) { list_into_table(pos, DATA_SHELTER_KINGSIDE, side); }

/* What the list scores for the side's pawns in place, less 9 (pairs: a value
 * and a square, or a square whose pawn gives one less, then a second value
 * and square). */
static uint8_t list_score(struct psion_position *pos, uint16_t list, uint8_t side)
{
    uint8_t score = 0;
    for (;;) {
        uint8_t v = data_shelters[list++];
        if (v == 0)
            break;
        uint8_t sq = (uint8_t)(data_shelters[list++] ^ side);
        if (pawn_at(pos, sq)) {
            score = (uint8_t)(score + v - 1);
            list = (uint16_t)(list + 2);
            continue;
        }
        v = data_shelters[list++];
        sq = (uint8_t)(data_shelters[list++] ^ side);
        if (pawn_at(pos, sq))
            score = (uint8_t)(score + v);
    }
    return (uint8_t)(score - 9);
}

uint8_t setup_king_score_a(struct psion_position *pos, uint8_t side) { return list_score(pos, DATA_SHELTER_QUEENSIDE, side); }
uint8_t setup_king_score_b(struct psion_position *pos, uint8_t side) { return list_score(pos, DATA_SHELTER_KINGSIDE, side); }

/* The file from the square s by the step: 2 (less for white, more for black)
 * in the tables t1 and t2 at each square, 1 after a pawn, until a piece (or a
 * second pawn; the guards stop it). */
static void file_ahead(struct psion_position *pos, int s, int step, uint16_t t1, uint16_t t2, int black)
{
    uint8_t v = 2;
    for (;;) {
        s += step;
        uint8_t code = CELL(pos, s).piece;
        if (code != 0 && psion_parity(code))
            return;
        add8(pos, (uint16_t)(t1 + s), black ? v : (uint8_t)-v);
        add8(pos, (uint16_t)(t2 + s), black ? v : (uint8_t)-v);
        if (is_pawn(code) && --v == 0)
            return;
    }
}

/* A shelter pawn's square s: 2 (less for white, more for black) in five
 * tables and 1 in a sixth, and along the three files ahead. */
static void shelter_pawn(struct psion_position *pos, int s, int black)
{
    if (black) {
        add8(pos, AT(QUEENS, WHITE, s), 2);
        add8(pos, AT(BISHOPS, WHITE, s), 2);
        add8(pos, AT(KNIGHTS, WHITE, s), 2);
        add8(pos, AT(ROOKS, WHITE, s), 2);
        add8(pos, AT(KNIGHTS, WHITE, s + 0x20), 2);
        add8(pos, AT(KNIGHTS, WHITE, s + 0x40), 1);
        file_ahead(pos, s, 0x20, ROOKS, QUEENS, 1);
        file_ahead(pos, s, 0x22, BISHOPS, QUEENS, 1);
        file_ahead(pos, s, 0x1E, BISHOPS, QUEENS, 1);
    } else {
        add8(pos, AT(QUEENS, BLACK, s), (uint8_t)-2);
        add8(pos, AT(BISHOPS, BLACK, s), (uint8_t)-2);
        add8(pos, AT(KNIGHTS, BLACK, s), (uint8_t)-2);
        add8(pos, AT(ROOKS, BLACK, s), (uint8_t)-2);
        add8(pos, AT(KNIGHTS, BLACK, s - 0x20), (uint8_t)-2);
        add8(pos, AT(KNIGHTS, BLACK, s - 0x40), (uint8_t)-1);
        file_ahead(pos, s, -0x20, ROOKS + BLACK_HALF, QUEENS + BLACK_HALF, 0);
        file_ahead(pos, s, -0x22, BISHOPS + BLACK_HALF, QUEENS + BLACK_HALF, 0);
        file_ahead(pos, s, -0x1E, BISHOPS + BLACK_HALF, QUEENS + BLACK_HALF, 0);
    }
}

/* The three pawns of the shelter from the square
 * first. */
static void shelter(struct psion_position *pos, int first, uint16_t corner, int black)
{
    add8(pos, corner, black ? 1 : (uint8_t)-1);
    for (int k = 0; k < 3; k++)
        shelter_pawn(pos, first + 2 * k, black);
}

void setup_castled_white(struct psion_position *pos, int king)
{
    if (!(king & 0x08)) {
        shelter(pos, SQ('a', 2), AT(KNIGHTS, BLACK, SQ('d', 4)), 0);
        setup_king_list_a(pos, 0);
        return;
    }
    shelter(pos, SQ('f', 2), AT(KNIGHTS, BLACK, SQ('e', 4)), 0);
    if (!pawn_at(pos, SQ('g', 2))) {
        add8(pos, AT(PAWNS, WHITE, SQ('h', 2)), 2);
        add8(pos, AT(PAWNS, WHITE, SQ('f', 2)), 2);
        add8(pos, AT(BISHOPS, WHITE, SQ('g', 2)), 1);
        add8(pos, AT(KNIGHTS, WHITE, SQ('f', 3)), 1);
        add8(pos, AT(PAWNS, BLACK, SQ('f', 3)), (uint8_t)-2);
    }
    setup_king_list_b(pos, 0);
}

void setup_castled_black(struct psion_position *pos, int king, uint8_t side)
{
    if (!(king & 0x08)) {
        shelter(pos, SQ('a', 7), AT(KNIGHTS, WHITE, SQ('d', 5)), 1);
        setup_king_list_a(pos, side);
        return;
    }
    shelter(pos, SQ('f', 7), AT(KNIGHTS, WHITE, SQ('e', 5)), 1);
    if (!pawn_at(pos, SQ('g', 7))) {
        add8(pos, AT(PAWNS, BLACK, SQ('h', 7)), (uint8_t)-2);
        add8(pos, AT(PAWNS, BLACK, SQ('f', 7)), (uint8_t)-2);
        add8(pos, AT(BISHOPS, BLACK, SQ('g', 7)), (uint8_t)-1);
        add8(pos, AT(KNIGHTS, BLACK, SQ('f', 6)), (uint8_t)-1);
        add8(pos, AT(PAWNS, WHITE, SQ('f', 6)), 2);
    }
    setup_king_list_b(pos, side);
}

/* The kings' values (setup_piece_table()): of the ending, of the late middle
 * game. */
void setup_king_table_a(struct psion_searcher *sr)
{
    setup_piece_table(sr, DATA_KING_FILES_ENDING, DATA_CENTRE, KINGS, 0x64, 0);
}

void setup_king_table_b(struct psion_searcher *sr)
{
    setup_piece_table(sr, DATA_CENTRE, DATA_KING_RANKS_LATE, KINGS, 0x64, 0);
}
