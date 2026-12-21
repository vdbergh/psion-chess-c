/* Richard Lang's set-up of the evaluation's tables before a search (Psion
 * Chess 2.13, 0259:361C..3678 and 377D..398E), rewritten by hand from
 * the lifted code (tools/lift.py).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The tables are indexed by the square (the low byte of its address in
 * the word board at 5B00: 0x88, two bytes a square, 16 words a rank); a white entry at
 * T+n has its black counterpart, negated, at T+F0h-n's rank. The style
 * (7054: 0, 1 when white is ahead, FFh when black is) shifts some values
 * towards the side ahead.
 *
 *   361C  3621 with the style 0, for the game loop
 *         (piece_values_plain())
 *   3621  the piece values at 6100 (the words from 082E, each by rows of
 *         eight squares: 3648), then 5A62, 5A64 and the tables at 6200
 *         and 62E0 cleared
 *   377D  3911, then in the opening (7260 below 15h) the corrections for
 *         the pieces still on their squares, and those for the pawns on
 *         5BC6.. and 5B26..
 *   3869  the square tables of 6200 from 08D9 (3896), then the
 *         corrections from 084C (and, mirrored, for black)
 *   386E  the same from 08E1
 *   38B7  3896 from 08F1, then 2 and 4 added in the rows by the files
 *         of the pawn masks 5A53/5A55 (and negated, 5A5C/5A5A: 38F1)
 *   38BF  the same from 08E9 with 1 and 3
 *   390A  the tables of the pieces at 6100, 6300, 6400 and 6500 (3958,
 *         3942) from the rows and ranks at 08D1..
 *   3911  the same from 08A1.. and 0899..
 *   3958  a table of 8 ranks: for each square the row's value + the
 *         rank's + a base and the style; and its negation, mirrored
 *   3C5A  the king's table at 6600 (3958) from the rows at 0921 and the
 *         ranks at 08D1 (engine/kings.c)
 *   3C62  the same from 08D1 and 0909
 *
 * Only the set-up (engine/setup.c) calls these, but 361C, which the game
 * loop calls (piece_values_plain()).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

static void add8(struct psion_position *eng, uint16_t a, uint8_t v) { set_eval8(eng, a, (uint8_t)(eval8(eng, a) + v)); }

/* 3648: eight rows of eight words v and eight of -v at *at, v first
 * moved by the style (by v/16, at most 10). Returns v as moved; dx the
 * negation as moved. */
static uint16_t value_rows(struct psion_searcher *eng, uint16_t *at, uint16_t v, uint16_t *dx)
{
    uint16_t neg = (uint16_t)-v;
    uint16_t step = (uint16_t)(v >> 4);
    if ((uint8_t)step > 0x0A)
        step = (uint16_t)((step & 0xFF00) | 0x0A);
    uint8_t style = COUNTS(eng)->style;
    if (style) {
        if (style & 0x80)
            step = (uint16_t)-step;
        v = (uint16_t)(v + step);
        neg = (uint16_t)(neg + step);
    }
    for (int row = 0; row < 8; row++) {
        for (int k = 0; k < 8; k++, *at = (uint16_t)(*at + 2))
            set_eval16(eng, *at, v);
        for (int k = 0; k < 8; k++, *at = (uint16_t)(*at + 2))
            set_eval16(eng, *at, neg);
    }
    *dx = neg;
    return v;
}

/* 3621. Returns where the list of values at 082E ended (SI) and the
 * last DX of 3648, for 361C. */
static uint16_t piece_values(struct psion_searcher *eng, uint16_t *dx)
{
    uint16_t at = 0x6100, si = 0x082E, v = 0x48;
    do {
        v = value_rows(PSION_SEARCH(eng), &at, v, dx);
        v = (uint16_t)((v & 0xFF00) | data8(si++));
    } while (v != 0);
    PSTATE(eng)->king_white = 0;
    PSTATE(eng)->king_black = 0;
    for (int k = 0; k < 16; k++) {
        set_eval16(eng, (uint16_t)(0x6200 + 2 * k), 0);
        set_eval16(eng, (uint16_t)(0x62E0 + 2 * k), 0);
    }
    return si;
}

void setup_piece_values(struct psion_searcher *eng)
{
    uint16_t dx;
    piece_values(PSION_SEARCH(eng), &dx);
}

/* 361C for the game loop: the pieces' values, with the style 0. */
void piece_values_plain(struct psion_searcher *eng)
{
    COUNTS(eng)->style = 0;
    setup_piece_values(PSION_SEARCH(eng));
}

/* 3958 (3942 with the castling rights): a table of 8 ranks at `table`
 * (its low byte 0): at file j of rank k, rows[j] + ranks[k] + base + the
 * style; at the mirrored square (F0h - 20h k + 2j), minus that and dh
 * (less twice the style). */
void setup_piece_table(struct psion_searcher *eng, uint16_t rows, uint16_t ranks, uint16_t table, uint8_t base, uint8_t dh)
{
    if ((uint8_t)table != 0)
        psion_fault(0x3958, "set-up: a table not at a page");
    uint8_t style = COUNTS(eng)->style;
    uint8_t dl = (uint8_t)(base + style);
    dh = (uint8_t)(dh - 2 * style);
    for (int k = 0; k < 8; k++) {
        uint8_t rank = (uint8_t)(data8((uint16_t)(ranks + k)) + dl);
        for (int j = 0; j < 8; j++) {
            uint8_t v = (uint8_t)(data8((uint16_t)(rows + j)) + rank);
            set_eval8(eng, (uint16_t)(table + 0x20 * k + 2 * j), v);
            set_eval8(eng, (uint16_t)(table + 0xF0 - 0x20 * k + 2 * j), (uint8_t)-(uint8_t)(v + dh));
        }
    }
}

/* 3942: dh 2 less for white's castling rights (7050 low byte, and DL 2
 * more), 2 more for black's. */
static void piece_table_castling(struct psion_searcher *eng, uint16_t rows, uint16_t ranks, uint16_t table, uint8_t base)
{
    uint16_t dx = base;
    uint16_t rights = COUNTS(eng)->minors;
    if ((uint8_t)rights)
        dx = (uint16_t)(dx + 0xFE02);
    if (rights >> 8)
        dx = (uint16_t)(dx + 0x0200);
    setup_piece_table(PSION_SEARCH(eng), rows, ranks, table, (uint8_t)dx, (uint8_t)(dx >> 8));
}

/* 390A, 3911 (3917): the pieces' tables at 6100, 6300, 6400, 6500. */
void setup_piece_tables(struct psion_searcher *eng, uint16_t rows, uint16_t ranks)
{
    setup_piece_table(PSION_SEARCH(eng), rows, ranks, 0x6100, 0x47, 0);
    piece_table_castling(PSION_SEARCH(eng), 0x08B9, 0x08C1, 0x6300, 0x48);
    setup_piece_table(PSION_SEARCH(eng), 0x08A9, 0x08B1, 0x6400, 0x7C, 0);
    setup_piece_table(PSION_SEARCH(eng), 0x08B9, 0x08C9, 0x6500, 0xDD, 0);
}

/* 384B, 385A: the pawn (bits 28h) on the square s: v more at 6330h + s,
 * or less at 62E0h + s (the table at 6300, by square). */
static void pawn_bonus(struct psion_position *eng, int s, uint8_t v)
{
    if ((CELL(eng, s).piece & 0x28) == 0x28)
        add8(PSION_POS(eng), (uint16_t)(0x6330 + s), v);
}

static void pawn_malus(struct psion_position *eng, int s, uint8_t v)
{
    if ((CELL(eng, s).piece & 0x28) == 0x28)
        add8(PSION_POS(eng), (uint16_t)(0x62E0 + s), (uint8_t)-v);
}

/* The bits all set in the piece on the square s. */
static int has(struct psion_position *eng, int s, uint8_t bits) { return (CELL(eng, s).piece & bits) == bits; }

/* 377D */
void setup_opening_tables(struct psion_searcher *eng)
{
    setup_piece_tables(PSION_SEARCH(eng), 0x08A1, 0x0899);
    uint16_t early = (uint16_t)(0x15 - GAME(eng)->ply);
    if (!(early & 0x8000)) {
        /* The opening: the knights and bishops out, the centre pawns. */
        VARS(eng)->phase = 0;
        add8(PSION_POS(eng), 0x616C, (uint8_t)-2);
        add8(PSION_POS(eng), 0x6162, (uint8_t)-2);
        add8(PSION_POS(eng), 0x619C, 2);
        add8(PSION_POS(eng), 0x6192, 2);
        add8(PSION_POS(eng), 0x6362, (uint8_t)-1);
        add8(PSION_POS(eng), 0x6392, 1);
        add8(PSION_POS(eng), 0x638E, 1);
        add8(PSION_POS(eng), 0x637E, (uint8_t)-1);
        early >>= 1;
        if (has(PSION_POS(eng), 0xE6, 0x13)) {
            add8(PSION_POS(eng), 0x61AA, 2);
            add8(PSION_POS(eng), 0x65E6, (uint8_t)early);
        }
        if (has(PSION_POS(eng), 0x06, 0x13)) {
            add8(PSION_POS(eng), 0x615A, (uint8_t)-2);
            add8(PSION_POS(eng), 0x6516, (uint8_t)-(uint8_t)early);
        }
    }
    /* 37D5: the pieces on their squares. */
    if (has(PSION_POS(eng), 0xE4, 0x18)) {
        add8(PSION_POS(eng), 0x65C6, (uint8_t)-3);
        add8(PSION_POS(eng), 0x61C6, (uint8_t)-3);
    }
    if (has(PSION_POS(eng), 0xEA, 0x18)) {
        add8(PSION_POS(eng), 0x65C8, (uint8_t)-3);
        add8(PSION_POS(eng), 0x61C8, (uint8_t)-3);
    }
    if (has(PSION_POS(eng), 0x04, 0x18)) {
        add8(PSION_POS(eng), 0x6536, 3);
        add8(PSION_POS(eng), 0x6136, 3);
    }
    if (has(PSION_POS(eng), 0x0A, 0x18)) {
        add8(PSION_POS(eng), 0x6538, 3);
        add8(PSION_POS(eng), 0x6138, 3);
    }
    add8(PSION_POS(eng), 0x63C2, 3);
    add8(PSION_POS(eng), 0x63CC, 3);
    add8(PSION_POS(eng), 0x6332, (uint8_t)-3);
    add8(PSION_POS(eng), 0x633C, (uint8_t)-3);
    /* The pawns. */
    pawn_malus(PSION_POS(eng), 0xC6, 2);
    pawn_malus(PSION_POS(eng), 0xC8, 2);
    pawn_bonus(PSION_POS(eng), 0x26, 2);
    add8(PSION_POS(eng), 0x64E0, 1);
    add8(PSION_POS(eng), 0x64EE, 1);
    add8(PSION_POS(eng), 0x6410, (uint8_t)-1);
    add8(PSION_POS(eng), 0x641E, (uint8_t)-1);
    pawn_bonus(PSION_POS(eng), 0x28, 2);
}

/* 3896: the table at 6200 from `rows`: a signed byte a rank, as eight
 * words, and its negation for the mirrored rank. */
static void square_table(struct psion_position *eng, uint16_t rows)
{
    for (int k = 0; k < 8; k++) {
        uint16_t v = (uint16_t)(int16_t)(int8_t)data8((uint16_t)(rows + k));
        for (int j = 0; j < 8; j++) {
            set_eval16(eng, (uint16_t)(0x6200 + 0x20 * k + 2 * j), v);
            set_eval16(eng, (uint16_t)(0x62F0 - 0x20 * k + 2 * j), (uint16_t)-v);
        }
    }
}

/* 3869, 386E (3871): the table at 6200 from `rows`, then the corrections
 * of the list at 084C (a value, then squares; ending in 0) for white and,
 * mirrored and negated, for black. */
void setup_square_tables(struct psion_position *eng, uint16_t rows)
{
    square_table(eng, rows);
    for (int black = 0; black < 2; black++) {
        uint16_t si = 0x084C;
        uint8_t v = data8(si++);
        do {
            uint8_t sq = data8(si++);
            if (black)
                add8(eng, (uint16_t)(0x6200 | (uint8_t)(sq ^ 0xF0)), (uint8_t)-v);
            else
                add8(eng, (uint16_t)(0x6200 | sq), v);
            v = data8(si++);
        } while (v != 0);
    }
}

/* 38F1: dl added at row + 2n for each file n of the eight (the bits of
 * `bits`) whose bit and the next one's are clear, unless the one before
 * had its bit set. */
static void rows_by_bits(struct psion_position *eng, uint16_t row, uint8_t bits, uint8_t dl)
{
    int test = 1;
    for (int n = 0;; n++) {
        if (test && (bits & 0x03) == 0)
            add8(PSION_POS(eng), row, dl);
        if (n == 7)
            break;
        row = (uint16_t)(row + 2);
        test = !(bits & 0x01);
        bits = (uint8_t)(bits >> 1);
    }
}

/* 38B7, 38BF (38C5): the table at 6200 from `rows`, then dl and dh
 * added in the rows by the files without white pawns (5A53, 5A55), and
 * subtracted by those without black pawns (5A5C, 5A5A). */
void setup_square_tables_bits(struct psion_position *eng, uint16_t rows, uint8_t dl, uint8_t dh)
{
    square_table(eng, rows);
    const uint8_t *files = POSV(eng)->pawn_files;        /* 5A50.. */
    uint8_t bits = files[3];
    rows_by_bits(PSION_POS(eng), 0x6240, bits, dl);
    bits |= files[5];
    rows_by_bits(PSION_POS(eng), 0x6260, bits, dh);
    bits = files[0x0C];
    rows_by_bits(PSION_POS(eng), 0x62B0, bits, (uint8_t)-dl);
    bits |= files[0x0A];
    rows_by_bits(PSION_POS(eng), 0x6290, bits, (uint8_t)-dh);
}
