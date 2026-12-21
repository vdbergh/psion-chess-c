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
 * moved by the style (by v/16, at most 10). Returns v as moved; dx the
 * negation as moved. */
static uint16_t value_rows(struct psion_searcher *sr, uint16_t *at, uint16_t v, uint16_t *dx)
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
    *dx = neg;
    return v;
}

/* The pieces' values into their tables, then the kings' moves' values, and
 * the pawns' last ranks, cleared. */
static uint16_t piece_values(struct psion_searcher *sr, uint16_t *dx)
{
    uint16_t at = 0x6100, si = 0x082E, v = 0x48;
    do {
        v = value_rows(sr, &at, v, dx);
        v = (uint16_t)((v & 0xFF00) | data8(si++));
    } while (v != 0);
    PSTATE(sr)->king_white = 0;
    PSTATE(sr)->king_black = 0;
    for (int k = 0; k < 16; k++) {
        set_eval16(sr, (uint16_t)(0x6200 + 2 * k), 0);
        set_eval16(sr, (uint16_t)(0x62E0 + 2 * k), 0);
    }
    return si;
}

void setup_piece_values(struct psion_searcher *sr)
{
    uint16_t dx;
    piece_values(sr, &dx);
}

/* For the game: the pieces' values, with the style 0. */
void piece_values_plain(struct psion_searcher *sr)
{
    COUNTS(sr)->style = 0;
    setup_piece_values(sr);
}

/* A table of 8 ranks at `table`
 * (its low byte 0): at file j of rank k, rows[j] + ranks[k] + base + the
 * style; at the mirrored square (F0h - 20h k + 2j), minus that and dh
 * (less twice the style). */
void setup_piece_table(struct psion_searcher *sr, uint16_t rows, uint16_t ranks, uint16_t table, uint8_t base, uint8_t dh)
{
    if ((uint8_t)table != 0)
        psion_fault(0x3958, "set-up: a table not at a page");
    uint8_t style = COUNTS(sr)->style;
    uint8_t dl = (uint8_t)(base + style);
    dh = (uint8_t)(dh - 2 * style);
    for (int k = 0; k < 8; k++) {
        uint8_t rank = (uint8_t)(data8((uint16_t)(ranks + k)) + dl);
        for (int j = 0; j < 8; j++) {
            uint8_t v = (uint8_t)(data8((uint16_t)(rows + j)) + rank);
            set_eval8(sr, (uint16_t)(table + 0x20 * k + 2 * j), v);
            set_eval8(sr, (uint16_t)(table + 0xF0 - 0x20 * k + 2 * j), (uint8_t)-(uint8_t)(v + dh));
        }
    }
}

/* The bishops' values: with a pair of bishops, white's 2 more, black's 2
 * more. */
static void piece_table_castling(struct psion_searcher *sr, uint16_t rows, uint16_t ranks, uint16_t table, uint8_t base)
{
    uint16_t dx = base;
    uint16_t rights = COUNTS(sr)->minors;
    if ((uint8_t)rights)
        dx = (uint16_t)(dx + 0xFE02);
    if (rights >> 8)
        dx = (uint16_t)(dx + 0x0200);
    setup_piece_table(sr, rows, ranks, table, (uint8_t)dx, (uint8_t)(dx >> 8));
}

/* The knights', bishops', rooks' and queens' tables. */
void setup_piece_tables(struct psion_searcher *sr, uint16_t rows, uint16_t ranks)
{
    setup_piece_table(sr, rows, ranks, 0x6100, 0x47, 0);
    piece_table_castling(sr, 0x08B9, 0x08C1, 0x6300, 0x48);
    setup_piece_table(sr, 0x08A9, 0x08B1, 0x6400, 0x7C, 0);
    setup_piece_table(sr, 0x08B9, 0x08C9, 0x6500, 0xDD, 0);
}

/* A centre pawn on its first square s: the bishop in front of it is worth v
 * less (black's, then white's). */
static void pawn_bonus(struct psion_position *pos, int s, uint8_t v)
{
    if ((CELL(pos, s).piece & 0x28) == 0x28)
        add8(pos, (uint16_t)(0x6330 + s), v);
}

static void pawn_malus(struct psion_position *pos, int s, uint8_t v)
{
    if ((CELL(pos, s).piece & 0x28) == 0x28)
        add8(pos, (uint16_t)(0x62E0 + s), (uint8_t)-v);
}

/* The bits all set in the piece on the square s. */
static int has(struct psion_position *pos, int s, uint8_t bits) { return (CELL(pos, s).piece & bits) == bits; }

void setup_opening_tables(struct psion_searcher *sr)
{
    setup_piece_tables(sr, 0x08A1, 0x0899);
    uint16_t early = (uint16_t)(0x15 - GAME(sr)->ply);
    if (!(early & 0x8000)) {
        /* The opening: the knights and bishops out, the centre pawns. */
        VARS(sr)->phase = 0;
        add8(PSION_POS(sr), 0x616C, (uint8_t)-2);
        add8(PSION_POS(sr), 0x6162, (uint8_t)-2);
        add8(PSION_POS(sr), 0x619C, 2);
        add8(PSION_POS(sr), 0x6192, 2);
        add8(PSION_POS(sr), 0x6362, (uint8_t)-1);
        add8(PSION_POS(sr), 0x6392, 1);
        add8(PSION_POS(sr), 0x638E, 1);
        add8(PSION_POS(sr), 0x637E, (uint8_t)-1);
        early >>= 1;
        if (has(PSION_POS(sr), 0xE6, 0x13)) {
            add8(PSION_POS(sr), 0x61AA, 2);
            add8(PSION_POS(sr), 0x65E6, (uint8_t)early);
        }
        if (has(PSION_POS(sr), 0x06, 0x13)) {
            add8(PSION_POS(sr), 0x615A, (uint8_t)-2);
            add8(PSION_POS(sr), 0x6516, (uint8_t)-(uint8_t)early);
        }
    }
    /* The pieces on their squares. */
    if (has(PSION_POS(sr), 0xE4, 0x18)) {
        add8(PSION_POS(sr), 0x65C6, (uint8_t)-3);
        add8(PSION_POS(sr), 0x61C6, (uint8_t)-3);
    }
    if (has(PSION_POS(sr), 0xEA, 0x18)) {
        add8(PSION_POS(sr), 0x65C8, (uint8_t)-3);
        add8(PSION_POS(sr), 0x61C8, (uint8_t)-3);
    }
    if (has(PSION_POS(sr), 0x04, 0x18)) {
        add8(PSION_POS(sr), 0x6536, 3);
        add8(PSION_POS(sr), 0x6136, 3);
    }
    if (has(PSION_POS(sr), 0x0A, 0x18)) {
        add8(PSION_POS(sr), 0x6538, 3);
        add8(PSION_POS(sr), 0x6138, 3);
    }
    add8(PSION_POS(sr), 0x63C2, 3);
    add8(PSION_POS(sr), 0x63CC, 3);
    add8(PSION_POS(sr), 0x6332, (uint8_t)-3);
    add8(PSION_POS(sr), 0x633C, (uint8_t)-3);
    /* The pawns. */
    pawn_malus(PSION_POS(sr), 0xC6, 2);
    pawn_malus(PSION_POS(sr), 0xC8, 2);
    pawn_bonus(PSION_POS(sr), 0x26, 2);
    add8(PSION_POS(sr), 0x64E0, 1);
    add8(PSION_POS(sr), 0x64EE, 1);
    add8(PSION_POS(sr), 0x6410, (uint8_t)-1);
    add8(PSION_POS(sr), 0x641E, (uint8_t)-1);
    pawn_bonus(PSION_POS(sr), 0x28, 2);
}

/* The pawns' values from `rows`: a signed byte a rank, as eight words, and
 * its negation for the mirrored rank. */
static void square_table(struct psion_position *pos, uint16_t rows)
{
    for (int k = 0; k < 8; k++) {
        uint16_t v = (uint16_t)(int16_t)(int8_t)data8((uint16_t)(rows + k));
        for (int j = 0; j < 8; j++) {
            set_eval16(pos, (uint16_t)(0x6200 + 0x20 * k + 2 * j), v);
            set_eval16(pos, (uint16_t)(0x62F0 - 0x20 * k + 2 * j), (uint16_t)-v);
        }
    }
}

/* The pawns' values from `rows`, then the corrections of a list (a value,
 * then squares; ending in 0) for white and, mirrored and negated, for black. */
void setup_square_tables(struct psion_position *pos, uint16_t rows)
{
    square_table(pos, rows);
    for (int black = 0; black < 2; black++) {
        uint16_t si = 0x084C;
        uint8_t v = data8(si++);
        do {
            uint8_t sq = data8(si++);
            if (black)
                add8(pos, (uint16_t)(0x6200 | (uint8_t)(sq ^ 0xF0)), (uint8_t)-v);
            else
                add8(pos, (uint16_t)(0x6200 | sq), v);
            v = data8(si++);
        } while (v != 0);
    }
}

/* Dl added at row + 2n for each file n of the eight (the bits of
 * `bits`) whose bit and the next one's are clear, unless the one before
 * had its bit set. */
static void rows_by_bits(struct psion_position *pos, uint16_t row, uint8_t bits, uint8_t dl)
{
    int test = 1;
    for (int n = 0;; n++) {
        if (test && (bits & 0x03) == 0)
            add8(pos, row, dl);
        if (n == 7)
            break;
        row = (uint16_t)(row + 2);
        test = !(bits & 0x01);
        bits = (uint8_t)(bits >> 1);
    }
}

/* The pawns' values from `rows`, then dl and dh added in two ranks by the
 * files without white pawns, and subtracted by those without black pawns. */
void setup_square_tables_bits(struct psion_position *pos, uint16_t rows, uint8_t dl, uint8_t dh)
{
    square_table(pos, rows);
    const uint8_t *files = POSV(pos)->pawn_files;
    uint8_t bits = files[3];
    rows_by_bits(pos, 0x6240, bits, dl);
    bits |= files[5];
    rows_by_bits(pos, 0x6260, bits, dh);
    bits = files[0x0C];
    rows_by_bits(pos, 0x62B0, bits, (uint8_t)-dl);
    bits |= files[0x0A];
    rows_by_bits(pos, 0x6290, bits, (uint8_t)-dh);
}
