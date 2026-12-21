/* Richard Lang's set-up of the evaluation before a search (Psion Chess
 * 2.13, 0259:3679..377C, 398F..3AC7, 3C59..3D54, 3F77..3F9C and
 * 3FE5..40E9, 4107..411C), rewritten by hand from the lifted code
 * (tools/lift.py).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * 3679 counts the material on the board and chooses the game's phase by
 * it, then builds the evaluation's tables for that phase (engine/
 * tables.c, kings.c and pawns.c):
 *
 *   material above 33h      the opening: 377D, 3869, then the kings'
 *                           and pawns' tables (398F)
 *   above 27h (2Ch without  the middle game: 377D, 386E, 398F
 *     a queen)
 *   above 23h               3911, 3C62, 38BF, 3F77, the file tables
 *                           (4113)
 *   with pawns              390A, 38B7, 3C5A, 3FE5 (the passed pawns),
 *                           the file tables (4107)
 *   without pawns           3621, then the kings' tables of the ending
 *                           (3C70)
 *
 * and keeps what it counted: 7050 (the minor pieces of each side, from
 * -1: white's in the low byte), 7052 (the balance), 7054 (the style: who
 * is ahead: 0, 1 white, FFh black), 7056 (where the last minor piece
 * was), 7058 (the pawns, and 7059 the kinds: 20h pawns, 40h pieces, 80h
 * a queen), 714A (the phase, 0..4) and the phase's bits in 5A72 (40h,
 * 20h, and the low bits).
 *
 * Only the search's driver (0FFD) calls 3679 (setup_evaluation()).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

static void add8(struct psion_position *eng, uint16_t a, uint8_t v) { set_eval8(eng, a, (uint8_t)(eval8(eng, a) + v)); }

/* 3679..36FC: the material of the position. Returns the material (the
 * sum of the values by the table at 0846, a minor piece 3), and in
 * *kinds 7058's word. */
static uint8_t count_material(struct psion_searcher *eng, uint16_t *kinds)
{
    int sq = 0;
    uint16_t minors = 0xFFFF;           /* white's low byte, black's high */
    uint8_t material = 0, balance = 0;
    uint16_t cx = 0;
    for (;;) {
        uint8_t code = CELL(eng, sq).piece;
        sq += 2;
        if (code == 0)
            continue;
        if (psion_parity[code]) {
            /* 368D: the end of a rank (the bytes beside the board) */
            sq += 0x0E;
            code = CELL(eng, sq).piece;
            sq += 2;
            if (code == 0)
                continue;
            if (psion_parity[code])
                break;                  /* the end of the board */
        }
        /* 3697: the piece's value by its kind */
        uint8_t v = data8((uint16_t)(0x0846 + ((code & 0x38) >> 3)));
        if (v == 0)
            continue;
        if (v & 0x80) {
            /* a minor piece: counted, its place kept (the board
             * address after it, as Lang's); 3 */
            COUNTS(eng)->last_minor = (uint16_t)sq;
            if (code & 0x80)
                minors = (uint16_t)(minors + 0x0100);
            else
                minors = (uint16_t)((minors & 0xFF00) | (uint8_t)(minors + 1));
            v = 3;
        }
        material = (uint8_t)(material + v);
        balance = (code & 0x80) ? (uint8_t)(balance - v) : (uint8_t)(balance + v);
        if (v == 1) {
            cx = (uint16_t)((cx + 1) | 0x2000);         /* a pawn */
        } else {
            cx |= 0x4000;
            if (v == 9)
                cx |= 0x8000;                           /* a queen */
        }
    }
    COUNTS(eng)->balance = (uint8_t)(balance);
    COUNTS(eng)->pawns = (uint8_t)cx;
    COUNTS(eng)->kinds = (uint8_t)(cx >> 8);
    COUNTS(eng)->minors = (uint16_t)(minors);
    VARS(eng)->phase = 1;
    COUNTS(eng)->style = (uint8_t)(balance == 0 ? 0 : (balance & 0x80) ? 1 : 0xFF);
    *kinds = cx;
    return material;
}

/* 4026..4084 (white), 408A..40E8 (black): for each file whose bit (in
 * `files`, a bit a file with a pawn of the side) and the next file's are
 * clear (the next's only, after a file with a pawn), the file walked
 * from the side's second rank: 2 more at 6210h (2 less at 6200h for
 * black) + the square for each square, until two of the side's pawns beside it or on
 * it, or two squares short of the edge (FFh); a pawn of the side on it
 * adds 2 at the squares diagonally ahead of it too, unless the edge. */
static void open_files(struct psion_position *eng, uint8_t files, int black)
{
    int sq = black ? 0xC0 : 0x20;
    uint8_t pawn = black ? 0x28 : 0xA8;
    int step = black ? -0x20 : 0x20;
    int test = 1;                       /* 4026/408A: the test of two bits */
    for (;;) {
        if (!(test && !(files & 0x03)) && !(files & 0x01)) {
            int at = sq;
            int left = 2;
            for (;;) {
                if ((CELL(eng, at - 2).piece & 0xB8) == pawn && --left == 0)
                    break;
                if ((CELL(eng, at + 2).piece & 0xB8) == pawn && --left == 0)
                    break;
                if ((CELL(eng, at).piece & 0xB8) == pawn) {
                    if (black) {
                        if (CELL(eng, at - 0x3E).piece != 0xFF)
                            add8(eng, (uint16_t)(0x61E2 + at), (uint8_t)-2);
                        if (CELL(eng, at - 0x42).piece != 0xFF)
                            add8(eng, (uint16_t)(0x61DE + at), (uint8_t)-2);
                    } else {
                        if (CELL(eng, at + 0x3E).piece != 0xFF)
                            add8(eng, (uint16_t)(0x622E + at), 2);
                        if (CELL(eng, at + 0x42).piece != 0xFF)
                            add8(eng, (uint16_t)(0x6232 + at), 2);
                    }
                    if (--left == 0)
                        break;
                }
                add8(eng, (uint16_t)((black ? 0x6200 : 0x6210) + at), black ? (uint8_t)-2 : 2);
                at += step;
                if (CELL(eng, at + 2 * step).piece == 0xFF)
                    break;
            }
        }
        sq += 2;
        if (sq & 0x10)
            break;
        int out = files & 0x01;
        files = (uint8_t)(files >> 1);
        test = !out;
    }
}

/* 3FE8: each pawn on the board: its neighbours (3DA7) or, with
 * `passed`, whether it is passed (3E00); then 400C: the open files by
 * the pawn masks (5A52..5A5D: white's in the low bytes). */
static void each_pawn(struct psion_searcher *eng, int passed)
{
    int sq = -2;
    uint8_t code = 0;
    for (;;) {
        /* 3FF9: the next occupied square (a byte of even parity, not 0,
         * ends a rank: then the next rank) */
        sq += 2;
        code = (uint8_t)(code | CELL(eng, sq).piece);
        if (code == 0)
            continue;
        if (psion_parity[code]) {
            sq += 0x10;
            code = CELL(eng, sq).piece;
            if (code == 0)
                continue;
            if (psion_parity[code])
                break;
        }
        if ((code & 0x28) == 0x28) {
            if (passed)
                setup_passed_pawn(PSION_SEARCH(eng), sq, code & 0x80);
            else
                setup_pawn_neighbours(PSION_POS(eng), sq, code & 0x80);
        }
        code = 0;
    }
    uint16_t masks = 0;
    for (int k = 2; k < 0x0E; k += 2)
        masks |= (uint16_t)(POSV(eng)->pawn_files[k] | POSV(eng)->pawn_files[k + 1] << 8);
    open_files(PSION_POS(eng), (uint8_t)masks, 0);
    open_files(PSION_POS(eng), (uint8_t)(masks >> 8), 1);
}

/* 39B7..39EC (white) and 39FD..3A34 (black): the king not castled (not
 * moved): the lists' scores (3B50, 3B4B) into the king's table at
 * 66EC/66E4 (black: 661C/6614, less), the lists themselves (3B27, and
 * 3B22 when its score is the better), and 5A62/5A64: the larger score
 * less 8 (at least 0), plus 4 (negated for black). */
static void king_not_castled(struct psion_searcher *eng, int black)
{
    uint8_t side = black ? 0xE0 : 0;
    uint8_t b = setup_king_score_b(PSION_POS(eng), side);
    add8(PSION_POS(eng), black ? 0x661C : 0x66EC, black ? (uint8_t)-b : b);
    if (!(b & 0x80))
        setup_king_list_b(PSION_POS(eng), side);
    uint8_t a = (uint8_t)(setup_king_score_a(PSION_POS(eng), side) - 2);
    add8(PSION_POS(eng), black ? 0x6614 : 0x66E4, black ? (uint8_t)-a : a);
    a = (uint8_t)(a + 8);
    uint8_t best = (uint8_t)(b + 8);
    if (!(best > a)) {
        setup_king_list_a(PSION_POS(eng), side);
        best = a;
    }
    int8_t v = (int8_t)(best - 8);
    if (v < 0)
        v = 0;
    uint16_t w = (uint16_t)(int16_t)(int8_t)(v + 4);
    if (black)
        PSTATE(eng)->king_black = (uint16_t)((uint16_t)-w);
    else
        PSTATE(eng)->king_white = (uint16_t)(w);
}

/* 3A7B..3AC1: the corners: 2, 3 and 4 at 6270.. for a rook on its
 * corner (bit 1 of the corner's code), less for black's. */
static void corners(struct psion_position *eng)
{
    static const struct { int sq; int16_t a, b, c; int black; } k[4] = {
        { 0x00, 0x00, 0x20, 0x40, 0 },
        { 0x0E, 0x0E, 0x2E, 0x4E, 0 },
        { 0xE0, 0x10, -0x10, -0x30, 1 },
        { 0xEE, 0x1E, -0x02, -0x22, 1 },
    };
    for (int i = 0; i < 4; i++) {
        if (!(CELL(eng, k[i].sq).piece & 0x02))
            continue;
        int s = k[i].black ? -1 : 1;
        add8(PSION_POS(eng), (uint16_t)(0x6270 + k[i].a), (uint8_t)(s * 2));
        add8(PSION_POS(eng), (uint16_t)(0x6270 + k[i].b), (uint8_t)(s * 3));
        add8(PSION_POS(eng), (uint16_t)(0x6270 + k[i].c), (uint8_t)(s * 4));
    }
}

/* 398F: the kings' and pawns' tables of the opening and the middle
 * game. */
static void kings_and_pawns(struct psion_searcher *eng)
{
    PSTATE(eng)->king_white = 1;
    PSTATE(eng)->king_black = 0xFFFF;
    setup_piece_table(PSION_SEARCH(eng), 0x0901, 0x08F9, 0x6600, 0x64, 0);
    int wk = SQUARE_OF(eng, 0, 15), bk = SQUARE_OF(eng, 1, 15);
    if (CELL(eng, wk).piece & 0x04)
        setup_castled_white(PSION_POS(eng), wk);
    else
        king_not_castled(PSION_SEARCH(eng), 0);
    if (CELL(eng, bk).piece & 0x04)
        setup_castled_black(PSION_POS(eng), bk, 0xE0);
    else
        king_not_castled(PSION_SEARCH(eng), 1);
    setup_file_tables(PSION_POS(eng));
    /* 3A38: both kings moved, on different wings: the pawn storms (the
     * lists at 0834 or 083D: pairs of squares, 2 or 3 (5A72 bit 6) less
     * at the first in 6200, more at the second + 10h); else the rooks
     * in their corners. */
    if ((CELL(eng, bk).piece & 0x04) && (CELL(eng, wk).piece & 0x04) && ((wk ^ bk) & 0x08)) {
        uint16_t list = (bk & 0x08) ? 0x083D : 0x0834;
        uint8_t v = (PSTATE(eng)->side & 0x40) ? 3 : 2;
        for (;;) {
            uint8_t sq = data8(list++);
            if (sq == 0)
                break;
            add8(PSION_POS(eng), (uint16_t)(0x6200 | sq), (uint8_t)-v);
            sq = data8(list++);
            add8(PSION_POS(eng), (uint16_t)((0x6200 | sq) + 0x10), v);
        }
    } else {
        corners(PSION_POS(eng));
    }
    each_pawn(PSION_SEARCH(eng), 0);                       /* 3AC2 */
}

/* 3C70: the ending without pawns: the kings' tables at 6600 (white) and
 * 6610 (black) from the rows at 0911, by the balance (7052): a quarter
 * of the values for the side behind; about even, 3C5A. Then the losing
 * king's square, and with a minor piece and the king (material 6)
 * against the bare king, the corner of the piece's colour. */
static void ending(struct psion_searcher *eng, uint8_t material)
{
    uint8_t bal = (uint8_t)(COUNTS(eng)->balance + 0x80);
    uint16_t table;
    int king = SQUARE_OF(eng, 1, 15);
    if (bal > 0x83) {
        table = 0x6600;
    } else if (bal > 0x7C) {
        setup_king_table_a(PSION_SEARCH(eng));           /* 3C59 */
        return;
    } else {
        table = 0x6610;
        king = SQUARE_OF(eng, 0, 15);
    }
    for (int k = 0; k < 8; k++) {
        uint8_t rank = data8((uint16_t)(0x0911 + k));
        for (int j = 0; j < 8; j++) {
            uint8_t v = (uint8_t)(data8((uint16_t)(0x0911 + j)) + rank);
            if (v == 0)
                v = 6;
            uint8_t quarter = (uint8_t)(v >> 2);
            uint8_t w = (bal & 0x80) ? quarter : v;     /* 6600 */
            uint8_t b = (bal & 0x80) ? v : quarter;     /* 6610 */
            set_eval8(eng, (uint16_t)(0x6600 + 0x20 * k + 2 * j), (uint8_t)(w + 0x64));
            set_eval8(eng, (uint16_t)(0x6610 + 0x20 * k + 2 * j), (uint8_t)-(uint8_t)(b + 0x64));
        }
    }
    /* 3CD8: the losing king's square: 4 more (or 4 less when negative)
     * in the winner's table, at 44h/A4h (+6 for the king's wing). */
    uint8_t off = (king & 0x80) ? 0xA4 : 0x44;
    if (king & 0x08)
        off = (uint8_t)(off + 6);
    uint16_t a = (uint16_t)(table + off);
    uint16_t w = (uint16_t)(eval16(eng, a) + 4);
    set_eval16(eng, a, w);
    if (w & 0x8000)
        set_eval16(eng, a, (uint16_t)(w - 8));
    /* 3CF6 */
    if (material != 6)
        return;
    uint8_t balance = COUNTS(eng)->balance;
    if (balance != 6 && balance != 0xFA)
        return;
    uint16_t minors = COUNTS(eng)->minors;
    if (((uint8_t)minors & (uint8_t)(minors >> 8)) != 0)
        return;
    add8(PSION_POS(eng), (uint16_t)((off ^ 0x22) + 0x6100), 2);
    add8(PSION_POS(eng), (uint16_t)((off ^ 0x22) + 0x6110), (uint8_t)-2);
    /* The colour of the minor piece's square (7056, after it). */
    uint8_t s = (uint8_t)(COUNTS(eng)->last_minor - 1);
    uint8_t colour = (uint8_t)((s >> 4) ^ s) & 0x02;
    uint16_t corner = colour ? 0x00E0 : 0x0000;
    setup_pawn_pairs(PSION_POS(eng), colour ? 0x0862 : 0x0867, (uint8_t)king);
    uint16_t t = (uint16_t)(table ^ 0x10);
    setup_pawn_pattern(PSION_POS(eng), 0x086C, t, corner, balance & 0x80);
    setup_pawn_pattern(PSION_POS(eng), 0x0873, t, (uint16_t)(corner ^ 0x22), balance & 0x80);
}

/* 3F77: the pawns' files (3F9D) for both sides, then 3DA7 for each
 * pawn. */
static void pawn_files(struct psion_searcher *eng)
{
    setup_pawn_file(PSION_POS(eng), SQUARE_OF(eng, 0, 15) - 0x20, 0x6200, 0x03);
    setup_pawn_file(PSION_POS(eng), SQUARE_OF(eng, 1, 15) + 0x20, 0x6210, 0xFD);
    each_pawn(PSION_SEARCH(eng), 0);
}

/* 3679: the evaluation set up for the search: its tables by the
 * material and the phase of the game. */
void setup_evaluation(struct psion_searcher *eng)
{
    uint16_t kinds;
    uint8_t material = count_material(PSION_SEARCH(eng), &kinds);
    PSTATE(eng)->side = (uint8_t)(PSTATE(eng)->side & 0x80);
    if (material > 0x33) {
        /* the opening */
        setup_opening_tables(PSION_SEARCH(eng));
        setup_square_tables(PSION_POS(eng), 0x08D9);
        kings_and_pawns(PSION_SEARCH(eng));
        return;
    }
    VARS(eng)->phase++;
    PSTATE(eng)->side = (uint8_t)(PSTATE(eng)->side | 0x40);
    if (material > 0x27 && (material > 0x2C || (kinds & 0x8000))) {
        /* the middle game */
        setup_opening_tables(PSION_SEARCH(eng));
        setup_square_tables(PSION_POS(eng), 0x08E1);
        kings_and_pawns(PSION_SEARCH(eng));
        return;
    }
    /* 372D */
    VARS(eng)->phase++;
    PSTATE(eng)->side = (uint8_t)(PSTATE(eng)->side | 0x20);
    PSTATE(eng)->king_white = 0;
    PSTATE(eng)->king_black = 0;
    if (material > 0x23) {
        setup_piece_tables(PSION_SEARCH(eng), 0x08A1, 0x0899);
        setup_king_table_b(PSION_SEARCH(eng));
        setup_square_tables_bits(PSION_POS(eng), 0x08E9, 0x03, 0x01);
        pawn_files(PSION_SEARCH(eng));
        setup_file_tables_at(PSION_POS(eng), 5, 0x0939, 0x0939, 0x0950);        /* 4113 */
        return;
    }
    /* 3750 */
    VARS(eng)->phase++;
    if (material <= 0x19)
        PSTATE(eng)->side = (uint8_t)((uint8_t)(PSTATE(eng)->side + 1));
    if (kinds & 0x2000) {
        /* with pawns */
        setup_piece_tables(PSION_SEARCH(eng), 0x08D1, 0x08D1);
        setup_square_tables_bits(PSION_POS(eng), 0x08F1, 0x04, 0x02);
        setup_king_table_a(PSION_SEARCH(eng));
        each_pawn(PSION_SEARCH(eng), 1);                   /* 3FE5: the passed pawns */
        setup_file_tables_at(PSION_POS(eng), 6, 0x0941, 0x0941, 0x0948);        /* 4107 */
        return;
    }
    /* without pawns */
    VARS(eng)->phase = 0;
    PSTATE(eng)->side = (uint8_t)((uint8_t)(PSTATE(eng)->side + 1));
    setup_piece_values(PSION_SEARCH(eng));
    ending(PSION_SEARCH(eng), material);
}
