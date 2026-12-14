/* Richard Lang's set-up of the evaluation before a search (Psion Chess
 * 2.13, 0259:3679..377C, 398F..3AC7, 3C59..3D54, 3F77..3F9C and
 * 3FE5..40E9, 4107..411C), rewritten by hand from the lifted code
 * (engine/lifted.c).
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
 * Only the search's driver (0FFD) calls 3679, and it reads none of the
 * registers 3679 leaves (but SP and DF, which it keeps): it is checked
 * at each call on memory (tools/lift.py, HANDWRITTEN).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

static void add8(uint16_t a, uint8_t v) { set_eval8(a, (uint8_t)(eval8(a) + v)); }

/* 3679..36FC: the material of the position. Returns the material (the
 * sum of the values by the table at 0846, a minor piece 3), and in
 * *kinds 7058's word. */
static uint8_t count_material(uint16_t *kinds)
{
    uint16_t sq = 0x5B00;
    uint16_t minors = 0xFFFF;           /* white's low byte, black's high */
    uint8_t material = 0, balance = 0;
    uint16_t cx = 0;
    for (;;) {
        uint8_t code = (uint8_t)pos16(sq);      /* lodsw, as Lang's */
        sq = (uint16_t)(sq + 2);
        if (code == 0)
            continue;
        if (psion_parity[code]) {
            /* 368D: the end of a rank (the bytes beside the board) */
            sq = (uint16_t)(sq + 0x0E);
            code = (uint8_t)pos16(sq);
            sq = (uint16_t)(sq + 2);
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
            /* a minor piece: counted, its place kept; 3 */
            COUNTS->last_minor = (uint16_t)(sq);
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
    COUNTS->balance = (uint8_t)(balance);
    set_var16(0x7058, cx);
    COUNTS->minors = (uint16_t)(minors);
    VARS->phase = 1;
    COUNTS->style = (uint8_t)(balance == 0 ? 0 : (balance & 0x80) ? 1 : 0xFF);
    *kinds = cx;
    return material;
}

/* 4026..4084 (white), 408A..40E8 (black): for each file whose bit (in
 * `files`, a bit a file with a pawn of the side) and the next file's are
 * clear (the next's only, after a file with a pawn), the file walked
 * from the side's second rank: 2 more at +710h (2 less at +700h for
 * black) for each square, until two of the side's pawns beside it or on
 * it, or two squares short of the edge (FFh); a pawn of the side on it
 * adds 2 at the squares diagonally ahead of it too, unless the edge. */
static void open_files(uint8_t files, int black)
{
    uint16_t sq = black ? 0x5BC0 : 0x5B20;
    uint8_t pawn = black ? 0x28 : 0xA8;
    int16_t step = black ? -0x20 : 0x20;
    int test = 1;                       /* 4026/408A: the test of two bits */
    for (;;) {
        if (!(test && !(files & 0x03)) && !(files & 0x01)) {
            uint16_t at = sq;
            int left = 2;
            for (;;) {
                if ((pos8((uint16_t)(at - 2)) & 0xB8) == pawn && --left == 0)
                    break;
                if ((pos8((uint16_t)(at + 2)) & 0xB8) == pawn && --left == 0)
                    break;
                if ((pos8(at) & 0xB8) == pawn) {
                    if (black) {
                        if (pos8((uint16_t)(at - 0x3E)) != 0xFF)
                            add8((uint16_t)(at + 0x6E2), (uint8_t)-2);
                        if (pos8((uint16_t)(at - 0x42)) != 0xFF)
                            add8((uint16_t)(at + 0x6DE), (uint8_t)-2);
                    } else {
                        if (pos8((uint16_t)(at + 0x3E)) != 0xFF)
                            add8((uint16_t)(at + 0x72E), 2);
                        if (pos8((uint16_t)(at + 0x42)) != 0xFF)
                            add8((uint16_t)(at + 0x732), 2);
                    }
                    if (--left == 0)
                        break;
                }
                add8((uint16_t)(at + (black ? 0x700 : 0x710)), black ? (uint8_t)-2 : 2);
                at = (uint16_t)(at + step);
                if (pos8((uint16_t)(at + 2 * step)) == 0xFF)
                    break;
            }
        }
        sq = (uint16_t)(sq + 2);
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
static void each_pawn(int passed)
{
    uint16_t sq = 0x5AFE;
    uint8_t code = 0;
    for (;;) {
        /* 3FF9: the next occupied square (a byte of even parity, not 0,
         * ends a rank: then the next rank) */
        sq = (uint16_t)(sq + 2);
        code = (uint8_t)(code | pos8(sq));
        if (code == 0)
            continue;
        if (psion_parity[code]) {
            sq = (uint16_t)(sq + 0x10);
            code = pos8(sq);
            if (code == 0)
                continue;
            if (psion_parity[code])
                break;
        }
        if ((code & 0x28) == 0x28) {
            if (passed)
                setup_passed_pawn(sq, code & 0x80);
            else
                setup_pawn_neighbours(sq, code & 0x80);
        }
        code = 0;
    }
    uint16_t masks = 0;
    for (uint16_t a = 0x5A52; a < 0x5A5E; a += 2)
        masks |= pawn16(a);
    open_files((uint8_t)masks, 0);
    open_files((uint8_t)(masks >> 8), 1);
}

/* 39B7..39EC (white) and 39FD..3A34 (black): the king not castled (not
 * moved): the lists' scores (3B50, 3B4B) into the king's table at
 * 66EC/66E4 (black: 661C/6614, less), the lists themselves (3B27, and
 * 3B22 when its score is the better), and 5A62/5A64: the larger score
 * less 8 (at least 0), plus 4 (negated for black). */
static void king_not_castled(int black)
{
    uint8_t side = black ? 0xE0 : 0;
    uint8_t b = setup_king_score_b(side);
    add8(black ? 0x661C : 0x66EC, black ? (uint8_t)-b : b);
    if (!(b & 0x80))
        setup_king_list_b(side);
    uint8_t a = (uint8_t)(setup_king_score_a(side) - 2);
    add8(black ? 0x6614 : 0x66E4, black ? (uint8_t)-a : a);
    a = (uint8_t)(a + 8);
    uint8_t best = (uint8_t)(b + 8);
    if (!(best > a)) {
        setup_king_list_a(side);
        best = a;
    }
    int8_t v = (int8_t)(best - 8);
    if (v < 0)
        v = 0;
    uint16_t w = (uint16_t)(int16_t)(int8_t)(v + 4);
    if (black)
        STATE->king_black = (uint16_t)((uint16_t)-w);
    else
        STATE->king_white = (uint16_t)(w);
}

/* 3A7B..3AC1: the corners: 2, 3 and 4 at 6270.. for a rook on its
 * corner (bit 1 of the corner's code), less for black's. */
static void corners(void)
{
    static const struct { uint16_t sq; int16_t a, b, c; int black; } k[4] = {
        { 0x5B00, 0x00, 0x20, 0x40, 0 },
        { 0x5B0E, 0x0E, 0x2E, 0x4E, 0 },
        { 0x5BE0, 0x10, -0x10, -0x30, 1 },
        { 0x5BEE, 0x1E, -0x02, -0x22, 1 },
    };
    for (int i = 0; i < 4; i++) {
        if (!(pos8(k[i].sq) & 0x02))
            continue;
        int s = k[i].black ? -1 : 1;
        add8((uint16_t)(0x6270 + k[i].a), (uint8_t)(s * 2));
        add8((uint16_t)(0x6270 + k[i].b), (uint8_t)(s * 3));
        add8((uint16_t)(0x6270 + k[i].c), (uint8_t)(s * 4));
    }
}

/* 398F: the kings' and pawns' tables of the opening and the middle
 * game. */
static void kings_and_pawns(void)
{
    STATE->king_white = 1;
    STATE->king_black = 0xFFFF;
    setup_piece_table(0x0901, 0x08F9, 0x6600, 0x64, 0);
    uint16_t wk = pos16(0x675E), bk = pos16(0x67DE);
    if (pos8(wk) & 0x04)
        setup_castled_white(wk);
    else
        king_not_castled(0);
    if (pos8(bk) & 0x04)
        setup_castled_black(bk, 0xE0);
    else
        king_not_castled(1);
    setup_file_tables();
    /* 3A38: both kings moved, on different wings: the pawn storms (the
     * lists at 0834 or 083D: pairs of squares, 2 or 3 (5A72 bit 6) less
     * at the first in 6200, more at the second + 10h); else the rooks
     * in their corners. */
    if ((pos8(bk) & 0x04) && (pos8(wk) & 0x04) && ((wk ^ bk) & 0x08)) {
        uint16_t list = (bk & 0x08) ? 0x083D : 0x0834;
        uint8_t v = (STATE->side & 0x40) ? 3 : 2;
        for (;;) {
            uint8_t sq = get8(list++);
            if (sq == 0)
                break;
            add8((uint16_t)(0x6200 | sq), (uint8_t)-v);
            sq = get8(list++);
            add8((uint16_t)((0x6200 | sq) + 0x10), v);
        }
    } else {
        corners();
    }
    each_pawn(0);                       /* 3AC2 */
}

/* 3C70: the ending without pawns: the kings' tables at 6600 (white) and
 * 6610 (black) from the rows at 0911, by the balance (7052): a quarter
 * of the values for the side behind; about even, 3C5A. Then the losing
 * king's square, and with a minor piece and the king (material 6)
 * against the bare king, the corner of the piece's colour. */
static void ending(uint8_t material)
{
    uint8_t bal = (uint8_t)(COUNTS->balance + 0x80);
    uint16_t table, king = pos16(0x67DE);       /* read first, as Lang's */
    if (bal > 0x83) {
        table = 0x6600;
    } else if (bal > 0x7C) {
        setup_king_table_a();           /* 3C59 */
        return;
    } else {
        table = 0x6610;
        king = pos16(0x675E);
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
            set_eval8((uint16_t)(0x6600 + 0x20 * k + 2 * j), (uint8_t)(w + 0x64));
            set_eval8((uint16_t)(0x6610 + 0x20 * k + 2 * j), (uint8_t)-(uint8_t)(b + 0x64));
        }
    }
    /* 3CD8: the losing king's square: 4 more (or 4 less when negative)
     * in the winner's table, at 44h/A4h (+6 for the king's wing). */
    uint8_t off = (king & 0x80) ? 0xA4 : 0x44;
    if (king & 0x08)
        off = (uint8_t)(off + 6);
    uint16_t a = (uint16_t)(table + off);
    uint16_t w = (uint16_t)(eval16(a) + 4);
    set_eval16(a, w);
    if (w & 0x8000)
        set_eval16(a, (uint16_t)(w - 8));
    /* 3CF6 */
    if (material != 6)
        return;
    uint8_t balance = COUNTS->balance;
    if (balance != 6 && balance != 0xFA)
        return;
    uint16_t minors = COUNTS->minors;
    if (((uint8_t)minors & (uint8_t)(minors >> 8)) != 0)
        return;
    add8((uint16_t)((off ^ 0x22) + 0x6100), 2);
    add8((uint16_t)((off ^ 0x22) + 0x6110), (uint8_t)-2);
    /* The colour of the minor piece's square (7056, after it). */
    uint8_t s = (uint8_t)(var8(0x7056) - 1);
    uint8_t colour = (uint8_t)((s >> 4) ^ s) & 0x02;
    uint16_t corner = colour ? 0x00E0 : 0x0000;
    setup_pawn_pairs(colour ? 0x0862 : 0x0867, (uint8_t)king);
    uint16_t t = (uint16_t)(table ^ 0x10);
    setup_pawn_pattern(0x086C, t, corner, balance & 0x80);
    setup_pawn_pattern(0x0873, t, (uint16_t)(corner ^ 0x22), balance & 0x80);
}

/* 3F77: the pawns' files (3F9D) for both sides, then 3DA7 for each
 * pawn. */
static void pawn_files(void)
{
    setup_pawn_file((uint16_t)(pos16(0x675E) - 0x20), 0x0700, 0x03);
    setup_pawn_file((uint16_t)(pos16(0x67DE) + 0x20), 0x0710, 0xFD);
    each_pawn(0);
}

static void inc_word(uint16_t a) { set_var16(a, (uint16_t)(var16(a) + 1)); }

/* 3679 */
uint32_t psion_setup(struct psion_regs *r)
{
    (void)r;
    uint16_t kinds;
    uint8_t material = count_material(&kinds);
    STATE->side = (uint8_t)(STATE->side & 0x80);
    if (material > 0x33) {
        /* the opening */
        setup_opening_tables();
        setup_square_tables(0x08D9);
        kings_and_pawns();
        return HAND_RET;
    }
    inc_word(0x714A);
    STATE->side = (uint8_t)(STATE->side | 0x40);
    if (material > 0x27 && (material > 0x2C || (kinds & 0x8000))) {
        /* the middle game */
        setup_opening_tables();
        setup_square_tables(0x08E1);
        kings_and_pawns();
        return HAND_RET;
    }
    /* 372D */
    inc_word(0x714A);
    STATE->side = (uint8_t)(STATE->side | 0x20);
    STATE->king_white = 0;
    STATE->king_black = 0;
    if (material > 0x23) {
        setup_piece_tables(0x08A1, 0x0899);
        setup_king_table_b();
        setup_square_tables_bits(0x08E9, 0x03, 0x01);
        pawn_files();
        setup_file_tables_at(5, 0x0939, 0x0939, 0x0950);        /* 4113 */
        return HAND_RET;
    }
    /* 3750 */
    inc_word(0x714A);
    if (material <= 0x19)
        STATE->side = (uint8_t)((uint8_t)(STATE->side + 1));
    if (kinds & 0x2000) {
        /* with pawns */
        setup_piece_tables(0x08D1, 0x08D1);
        setup_square_tables_bits(0x08F1, 0x04, 0x02);
        setup_king_table_a();
        each_pawn(1);                   /* 3FE5: the passed pawns */
        setup_file_tables_at(6, 0x0941, 0x0941, 0x0948);        /* 4107 */
        return HAND_RET;
    }
    /* without pawns */
    VARS->phase = 0;
    STATE->side = (uint8_t)((uint8_t)(STATE->side + 1));
    setup_piece_values();
    ending(material);
    return HAND_RET;
}
