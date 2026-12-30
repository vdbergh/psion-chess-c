/* Richard Lang's set-up of the evaluation's tables before a search (Psion
 * Chess 2.13).
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * Each kind of piece has a table of values by square (0x88, two bytes a
 * square, 16 words a rank): white's in the left half of each row, black's,
 * negated and mirrored, in the right half (+ 10h). The style
 * (COUNTS()->style: 0, 1 when white is ahead, FFh when black is) shifts
 * some values towards the side ahead.
 */
#include "psion_engine.h"
#include "eval.h"
#include "vars_searcher.h"

static void add8(struct psion_position *pos, uint16_t a, uint8_t v) { set_eval8(pos, a, (uint8_t)(eval8(pos, a) + v)); }

/* Eight rows of eight words v and eight of -v at *at, v first
 * moved by the style (by v/16, at most 10). Returns v as moved. */
static uint16_t value_rows(struct psion_searcher *sr, uint16_t *at, uint16_t v)
{
    uint16_t neg = (uint16_t)-v;
    uint16_t step = (uint16_t)(v >> 4);
    if ((uint8_t)step > 0x0A)
        step = (uint16_t)((step & 0xFF00) | 0x0A);
    uint8_t style = COUNTS(sr)->style;
    if (style) {
        if (style & 0x80)
            step = (uint16_t)-step;
        v = (uint16_t)(v + step);
        neg = (uint16_t)(neg + step);
    }
    for (int row = 0; row < 8; row++) {
        for (int k = 0; k < 8; k++, *at = (uint16_t)(*at + 2))
            set_eval16(sr, *at, v);
        for (int k = 0; k < 8; k++, *at = (uint16_t)(*at + 2))
            set_eval16(sr, *at, neg);
    }
    return v;
}

/* The pieces' values into their tables, then the kings' moves' values, and
 * the pawns' last ranks, cleared. */
void setup_piece_values(struct psion_searcher *sr)
{
    uint16_t at = KNIGHTS, src = DATA_PIECE_VALUES, v = 0x48;
    do {
        v = value_rows(sr, &at, v);
        v = (uint16_t)((v & 0xFF00) | data_piece_values[src++]);
    } while (v != 0);
    PSTATE(sr)->king_white = 0;
    PSTATE(sr)->king_black = 0;
    for (int k = 0; k < 16; k++) {
        set_eval16(sr, AT(PAWNS, WHITE, 2 * k), 0);
        set_eval16(sr, AT(PAWNS, WHITE, 0xE0 + 2 * k), 0);
    }
}

/* For the game: the pieces' values, with the style 0. */
void piece_values_plain(struct psion_searcher *sr)
{
    COUNTS(sr)->style = 0;
    setup_piece_values(sr);
}

/* A table of 8 ranks at `table`
 * (its low byte 0): at file j of rank k, rows[j] + ranks[k] + base + the
 * style; at the mirrored square (F0h - 20h k + 2j), minus that and
 * `mirrored` (less twice the style). */
void setup_piece_table(struct psion_searcher *sr, uint16_t rows, uint16_t ranks, uint16_t table, uint8_t base,
                       uint8_t mirrored)
{
    if ((uint8_t)table != 0)
        searcher_fault(sr, "set-up: a table not at a page");
    uint8_t style = COUNTS(sr)->style;
    uint8_t add = (uint8_t)(base + style);
    mirrored = (uint8_t)(mirrored - 2 * style);
    for (int k = 0; k < 8; k++) {
        uint8_t rank = (uint8_t)(data_rows[ranks + k] + add);
        for (int j = 0; j < 8; j++) {
            uint8_t v = (uint8_t)(data_rows[rows + j] + rank);
            set_eval8(sr, (uint16_t)(table + 0x20 * k + 2 * j), v);
            set_eval8(sr, (uint16_t)(table + 0xF0 - 0x20 * k + 2 * j), (uint8_t)-(uint8_t)(v + mirrored));
        }
    }
}

/* The bishops' values: with a pair of bishops (or, a quirk, none), white's 2
 * more, black's 2 more. */
static void bishop_table(struct psion_searcher *sr, uint16_t rows, uint16_t ranks, uint16_t table, uint8_t base)
{
    /* base low, the mirrored squares' extra high, as one word. */
    uint16_t both = base;
    uint16_t bishops = COUNTS(sr)->minors;
    if ((uint8_t)bishops)
        both = (uint16_t)(both + 0xFE02);
    if (bishops >> 8)
        both = (uint16_t)(both + 0x0200);
    setup_piece_table(sr, rows, ranks, table, (uint8_t)both, (uint8_t)(both >> 8));
}

/* The knights', bishops', rooks' and queens' tables. */
void setup_piece_tables(struct psion_searcher *sr, uint16_t rows, uint16_t ranks)
{
    setup_piece_table(sr, rows, ranks, KNIGHTS, 0x47, 0);
    bishop_table(sr, DATA_FILES_BISHOP, DATA_RANKS_BISHOP, BISHOPS, 0x48);
    setup_piece_table(sr, DATA_FILES_ROOK, DATA_RANKS_ROOK, ROOKS, 0x7C, 0);
    setup_piece_table(sr, DATA_FILES_BISHOP, DATA_RANKS_QUEEN, QUEENS, 0xDD, 0);
}

/* A centre pawn on its first square s: the bishop in front of it is worth v
 * less (black's, then white's). */
static void pawn_bonus(struct psion_position *pos, int s, uint8_t v)
{
    if (is_pawn(CELL(pos, s).piece))
        add8(pos, AT(BISHOPS, BLACK, s + 0x20), v);
}

static void pawn_malus(struct psion_position *pos, int s, uint8_t v)
{
    if (is_pawn(CELL(pos, s).piece))
        add8(pos, AT(BISHOPS, WHITE, s - 0x20), (uint8_t)-v);
}

/* The bits all set in the piece on the square s. */
static int has(struct psion_position *pos, int s, uint8_t bits) { return (CELL(pos, s).piece & bits) == bits; }

void setup_opening_tables(struct psion_searcher *sr)
{
    setup_piece_tables(sr, DATA_FILES_MINOR, DATA_RANKS_MINOR);
    uint16_t early = (uint16_t)(0x15 - (GAME(sr)->ply + sr->ply_offset));
    if (!(early & 0x8000)) {
        /* The opening: the knights and bishops out, the centre pawns. */
        VARS(sr)->phase = 0;
        add8(PSION_POS(sr), AT(KNIGHTS, WHITE, SQ('g', 5)), (uint8_t)-2);
        add8(PSION_POS(sr), AT(KNIGHTS, WHITE, SQ('b', 5)), (uint8_t)-2);
        add8(PSION_POS(sr), AT(KNIGHTS, BLACK, SQ('g', 4)), 2);
        add8(PSION_POS(sr), AT(KNIGHTS, BLACK, SQ('b', 4)), 2);
        add8(PSION_POS(sr), AT(BISHOPS, WHITE, SQ('b', 5)), (uint8_t)-1);
        add8(PSION_POS(sr), AT(BISHOPS, BLACK, SQ('b', 4)), 1);
        add8(PSION_POS(sr), AT(BISHOPS, WHITE, SQ('h', 4)), 1);
        add8(PSION_POS(sr), AT(BISHOPS, BLACK, SQ('h', 5)), (uint8_t)-1);
        early >>= 1;
        if (has(PSION_POS(sr), SQ('d', 1), 0x13)) {
            add8(PSION_POS(sr), AT(KNIGHTS, WHITE, SQ('f', 3)), 2);
            add8(PSION_POS(sr), AT(QUEENS, WHITE, SQ('d', 1)), (uint8_t)early);
        }
        if (has(PSION_POS(sr), SQ('d', 8), 0x13)) {
            add8(PSION_POS(sr), AT(KNIGHTS, BLACK, SQ('f', 6)), (uint8_t)-2);
            add8(PSION_POS(sr), AT(QUEENS, BLACK, SQ('d', 8)), (uint8_t)-(uint8_t)early);
        }
    }
    /* The pieces on their squares. */
    if (has(PSION_POS(sr), SQ('c', 1), 0x18)) {
        add8(PSION_POS(sr), AT(QUEENS, WHITE, SQ('d', 2)), (uint8_t)-3);
        add8(PSION_POS(sr), AT(KNIGHTS, WHITE, SQ('d', 2)), (uint8_t)-3);
    }
    if (has(PSION_POS(sr), SQ('f', 1), 0x18)) {
        add8(PSION_POS(sr), AT(QUEENS, WHITE, SQ('e', 2)), (uint8_t)-3);
        add8(PSION_POS(sr), AT(KNIGHTS, WHITE, SQ('e', 2)), (uint8_t)-3);
    }
    if (has(PSION_POS(sr), SQ('c', 8), 0x18)) {
        add8(PSION_POS(sr), AT(QUEENS, BLACK, SQ('d', 7)), 3);
        add8(PSION_POS(sr), AT(KNIGHTS, BLACK, SQ('d', 7)), 3);
    }
    if (has(PSION_POS(sr), SQ('f', 8), 0x18)) {
        add8(PSION_POS(sr), AT(QUEENS, BLACK, SQ('e', 7)), 3);
        add8(PSION_POS(sr), AT(KNIGHTS, BLACK, SQ('e', 7)), 3);
    }
    add8(PSION_POS(sr), AT(BISHOPS, WHITE, SQ('b', 2)), 3);
    add8(PSION_POS(sr), AT(BISHOPS, WHITE, SQ('g', 2)), 3);
    add8(PSION_POS(sr), AT(BISHOPS, BLACK, SQ('b', 7)), (uint8_t)-3);
    add8(PSION_POS(sr), AT(BISHOPS, BLACK, SQ('g', 7)), (uint8_t)-3);
    /* The pawns. */
    pawn_malus(PSION_POS(sr), SQ('d', 2), 2);
    pawn_malus(PSION_POS(sr), SQ('e', 2), 2);
    pawn_bonus(PSION_POS(sr), SQ('d', 7), 2);
    add8(PSION_POS(sr), AT(ROOKS, WHITE, SQ('a', 1)), 1);
    add8(PSION_POS(sr), AT(ROOKS, WHITE, SQ('h', 1)), 1);
    add8(PSION_POS(sr), AT(ROOKS, BLACK, SQ('a', 8)), (uint8_t)-1);
    add8(PSION_POS(sr), AT(ROOKS, BLACK, SQ('h', 8)), (uint8_t)-1);
    pawn_bonus(PSION_POS(sr), SQ('e', 7), 2);
}

/* The pawns' values from `rows`: a signed byte a rank, as eight words, and
 * its negation for the mirrored rank. */
static void square_table(struct psion_position *pos, uint16_t rows)
{
    for (int k = 0; k < 8; k++) {
        uint16_t v = (uint16_t)(int16_t)(int8_t)data_rows[rows + k];
        for (int j = 0; j < 8; j++) {
            set_eval16(pos, AT(PAWNS, WHITE, 0x20 * k + 2 * j), v);
            set_eval16(pos, AT(PAWNS, BLACK, 0xE0 - 0x20 * k + 2 * j), (uint16_t)-v);
        }
    }
}

/* The pawns' values from `rows`, then the corrections of a list (a value,
 * then squares; ending in 0) for white and, mirrored and negated, for black. */
void setup_square_tables(struct psion_position *pos, uint16_t rows)
{
    square_table(pos, rows);
    for (int black = 0; black < 2; black++) {
        uint16_t src = DATA_CENTRE_PAWNS;
        uint8_t v = data_centre_pawns[src++];
        do {
            uint8_t sq = data_centre_pawns[src++];
            if (black)
                add8(pos, AT(PAWNS, WHITE, (uint8_t)(sq ^ 0xF0)), (uint8_t)-v);
            else
                add8(pos, AT(PAWNS, WHITE, sq), v);
            v = data_centre_pawns[src++];
        } while (v != 0);
    }
}

/* `add` added at row + 2n for each file n of the eight (the bits of
 * `bits`) whose bit and the next one's are clear, unless the one before
 * had its bit set. */
static void rows_by_bits(struct psion_position *pos, uint16_t row, uint8_t bits, uint8_t add)
{
    int test = 1;
    for (int n = 0;; n++) {
        if (test && (bits & 0x03) == 0)
            add8(pos, row, add);
        if (n == 7)
            break;
        row = (uint16_t)(row + 2);
        test = !(bits & 0x01);
        bits = (uint8_t)(bits >> 1);
    }
}

/* The pawns' values from `rows`, then `sixth` and `fifth` added on those
 * ranks (white's; the third and fourth for black, subtracted) by the files
 * without pawns of the side. */
void setup_square_tables_bits(struct psion_position *pos, uint16_t rows, uint8_t sixth, uint8_t fifth)
{
    square_table(pos, rows);
    const uint8_t *files = POSV(pos)->pawn_files;
    uint8_t bits = files[3];
    rows_by_bits(pos, AT(PAWNS, WHITE, SQ('a', 6)), bits, sixth);
    bits |= files[5];
    rows_by_bits(pos, AT(PAWNS, WHITE, SQ('a', 5)), bits, fifth);
    bits = files[0x0C];
    rows_by_bits(pos, AT(PAWNS, BLACK, SQ('a', 3)), bits, (uint8_t)-sixth);
    bits |= files[0x0A];
    rows_by_bits(pos, AT(PAWNS, BLACK, SQ('a', 4)), bits, (uint8_t)-fifth);
}
