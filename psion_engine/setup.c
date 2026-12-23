/* Richard Lang's set-up of the evaluation before a search (Psion Chess
 * 2.13).
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * setup_evaluation() counts the material on the board and chooses the
 * game's phase by it, then builds the evaluation's tables for that phase
 * (psion_engine/tables.c, kings.c and pawns.c):
 *
 *   material above 33h      the opening
 *   above 27h (2Ch without  the middle game
 *     a queen)
 *   above 23h               the late middle game
 *   with pawns              the ending: the passed pawns
 *   without pawns           the ending: the kings
 *
 * and keeps what it counted (struct counts), the phase, and the phase's
 * bits in the state's side (40h, 20h, and the low bits).
 */
#include "psion_engine.h"
#include "eval.h"
#include "vars_searcher.h"

static void add8(struct psion_position *pos, uint16_t a, uint8_t v) { set_eval8(pos, a, (uint8_t)(eval8(pos, a) + v)); }

/* The material of the position. Returns the material (the sum of the values
 * by kind, a knight or a bishop 3), and in *kinds the counts' pawns and kinds
 * as a word. */
static uint8_t count_material(struct psion_searcher *sr, uint16_t *kinds)
{
    int sq = 0;
    uint16_t minors = 0xFFFF;           /* white's low byte, black's high */
    uint8_t material = 0, balance = 0;
    uint16_t counts = 0;
    for (;;) {
        uint8_t code = CELL(sr, sq).piece;
        sq += 2;
        if (code == 0)
            continue;
        if (psion_parity(code)) {
            /* The end of a rank (the bytes beside the board) */
            sq += 0x0E;
            code = CELL(sr, sq).piece;
            sq += 2;
            if (code == 0)
                continue;
            if (psion_parity(code))
                break;                  /* the end of the board */
        }
        /* The piece's value by its kind */
        uint8_t v = data8((uint16_t)(DATA_MATERIAL + ((code & 0x38) >> 3)));
        if (v == 0)
            continue;
        if (v & 0x80) {
            /* a bishop: counted, its place kept (the square after it); 3 */
            COUNTS(sr)->last_minor = (uint16_t)sq;
            if (code & 0x80)
                minors = (uint16_t)(minors + 0x0100);
            else
                minors = (uint16_t)((minors & 0xFF00) | (uint8_t)(minors + 1));
            v = 3;
        }
        material = (uint8_t)(material + v);
        balance = (code & 0x80) ? (uint8_t)(balance - v) : (uint8_t)(balance + v);
        if (v == 1) {
            counts = (uint16_t)((counts + 1) | 0x2000);         /* a pawn */
        } else {
            counts |= 0x4000;
            if (v == 9)
                counts |= 0x8000;                           /* a queen */
        }
    }
    COUNTS(sr)->balance = (uint8_t)(balance);
    COUNTS(sr)->pawns = (uint8_t)counts;
    COUNTS(sr)->kinds = (uint8_t)(counts >> 8);
    COUNTS(sr)->minors = (uint16_t)(minors);
    VARS(sr)->phase = 1;
    COUNTS(sr)->style = (uint8_t)(balance == 0 ? 0 : (balance & 0x80) ? 1 : 0xFF);
    *kinds = counts;
    return material;
}

/* The files where a side has no pawn (`files`, a bit a file; nor on the next
 * file, unless the one before has one): the other side's pawns are worth 2
 * less on each square from their second rank on, until two of them beside it
 * or on it, or two squares short of the edge (FFh); one on it takes 2 at the
 * squares diagonally ahead of it too, unless the edge. `black`: whose files. */
static void open_files(struct psion_position *pos, uint8_t files, int black)
{
    int sq = black ? 0xC0 : 0x20;
    uint8_t pawn = black ? 0x28 : 0xA8;
    int step = black ? -0x20 : 0x20;
    int test = 1;                       /* the test of two bits */
    for (;;) {
        if (!(test && !(files & 0x03)) && !(files & 0x01)) {
            int at = sq;
            int left = 2;
            for (;;) {
                if ((CELL(pos, at - 2).piece & PIECE_KIND) == pawn && --left == 0)
                    break;
                if ((CELL(pos, at + 2).piece & PIECE_KIND) == pawn && --left == 0)
                    break;
                if ((CELL(pos, at).piece & PIECE_KIND) == pawn) {
                    if (black) {
                        if (CELL(pos, at - 0x3E).piece != 0xFF)
                            add8(pos, AT(PAWNS, WHITE, at - 0x1E), (uint8_t)-2);
                        if (CELL(pos, at - 0x42).piece != 0xFF)
                            add8(pos, AT(PAWNS, WHITE, at - 0x22), (uint8_t)-2);
                    } else {
                        if (CELL(pos, at + 0x3E).piece != 0xFF)
                            add8(pos, AT(PAWNS, BLACK, at + 0x1E), 2);
                        if (CELL(pos, at + 0x42).piece != 0xFF)
                            add8(pos, AT(PAWNS, BLACK, at + 0x22), 2);
                    }
                    if (--left == 0)
                        break;
                }
                add8(pos, AT(PAWNS, !black, at), black ? (uint8_t)-2 : 2);
                at += step;
                if (CELL(pos, at + 2 * step).piece == 0xFF)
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

/* Each pawn on the board: its neighbours or, with `passed`, whether it is
 * passed; then the open files by the pawn masks (white's in the low bytes). */
static void each_pawn(struct psion_searcher *sr, int passed)
{
    int sq = -2;
    uint8_t code = 0;
    for (;;) {
        /* The next occupied square (a byte of even parity, not 0,
         * ends a rank: then the next rank) */
        sq += 2;
        code = (uint8_t)(code | CELL(sr, sq).piece);
        if (code == 0)
            continue;
        if (psion_parity(code)) {
            sq += 0x10;
            code = CELL(sr, sq).piece;
            if (code == 0)
                continue;
            if (psion_parity(code))
                break;
        }
        if (is_pawn(code)) {
            if (passed)
                setup_passed_pawn(sr, sq, code & 0x80);
            else
                setup_pawn_neighbours(PSION_POS(sr), sq, code & 0x80);
        }
        code = 0;
    }
    uint16_t masks = 0;
    for (int k = 2; k < 0x0E; k += 2)
        masks |= (uint16_t)(POSV(sr)->pawn_files[k] | POSV(sr)->pawn_files[k + 1] << 8);
    open_files(PSION_POS(sr), (uint8_t)masks, 0);
    open_files(PSION_POS(sr), (uint8_t)(masks >> 8), 1);
}

/* The king not castled (not moved): the shelters' scores into the kings'
 * values where it would castle to, the lists themselves (the queen's side's
 * only when its score is the better), and the value of the king's move: the
 * larger score less 8 (at least 0), plus 4 (negated for black). */
static void king_not_castled(struct psion_searcher *sr, int black)
{
    uint8_t side = black ? 0xE0 : 0;
    uint8_t b = setup_king_score_b(PSION_POS(sr), side);
    add8(PSION_POS(sr), black ? AT(KINGS, BLACK, SQ('g', 8)) : AT(KINGS, WHITE, SQ('g', 1)), black ? (uint8_t)-b : b);
    if (!(b & 0x80))
        setup_king_list_b(PSION_POS(sr), side);
    uint8_t a = (uint8_t)(setup_king_score_a(PSION_POS(sr), side) - 2);
    add8(PSION_POS(sr), black ? AT(KINGS, BLACK, SQ('c', 8)) : AT(KINGS, WHITE, SQ('c', 1)), black ? (uint8_t)-a : a);
    a = (uint8_t)(a + 8);
    uint8_t best = (uint8_t)(b + 8);
    if (!(best > a)) {
        setup_king_list_a(PSION_POS(sr), side);
        best = a;
    }
    int8_t v = (int8_t)(best - 8);
    if (v < 0)
        v = 0;
    uint16_t w = (uint16_t)(int16_t)(int8_t)(v + 4);
    if (black)
        PSTATE(sr)->king_black = (uint16_t)((uint16_t)-w);
    else
        PSTATE(sr)->king_white = (uint16_t)(w);
}

/* A rook in its corner: its file's pawn is worth less the further it goes (2,
 * 3, 4). */
static void corners(struct psion_position *pos)
{
    static const struct { int rook; int black; int pawn; int step; } k[4] = {
        { SQ('a', 8), BLACK, SQ('a', 5), 0x20 },
        { SQ('h', 8), BLACK, SQ('h', 5), 0x20 },
        { SQ('a', 1), WHITE, SQ('a', 4), -0x20 },
        { SQ('h', 1), WHITE, SQ('h', 4), -0x20 },
    };
    for (int i = 0; i < 4; i++) {
        if (!(CELL(pos, k[i].rook).piece & 0x02))
            continue;
        for (int n = 0; n < 3; n++)
            add8(pos, AT(PAWNS, k[i].black, k[i].pawn + n * k[i].step),
                 (uint8_t)(k[i].black ? 2 + n : -(2 + n)));
    }
}

/* The kings' and pawns' tables of the opening and the middle
 * game. */
static void kings_and_pawns(struct psion_searcher *sr)
{
    PSTATE(sr)->king_white = 1;
    PSTATE(sr)->king_black = 0xFFFF;
    setup_piece_table(sr, DATA_KING_FILES, DATA_KING_RANKS, KINGS, 0x64, 0);
    int wk = SQUARE_OF(sr, 0, 15), bk = SQUARE_OF(sr, 1, 15);
    if (CELL(sr, wk).piece & 0x04)
        setup_castled_white(PSION_POS(sr), wk);
    else
        king_not_castled(sr, 0);
    if (CELL(sr, bk).piece & 0x04)
        setup_castled_black(PSION_POS(sr), bk, 0xE0);
    else
        king_not_castled(sr, 1);
    setup_file_tables(PSION_POS(sr));
    /* Both kings moved, on different wings: the pawn storms (a list of pairs
     * of squares: 2 or 3 less at the first in white's pawns' values, more at
     * the second in black's); else the rooks in their corners. */
    if ((CELL(sr, bk).piece & 0x04) && (CELL(sr, wk).piece & 0x04) && ((wk ^ bk) & 0x08)) {
        uint16_t list = (bk & 0x08) ? DATA_STORM_KINGSIDE : DATA_STORM_QUEENSIDE;
        uint8_t v = (PSTATE(sr)->side & 0x40) ? 3 : 2;
        for (;;) {
            uint8_t sq = data8(list++);
            if (sq == 0)
                break;
            add8(PSION_POS(sr), AT(PAWNS, WHITE, sq), (uint8_t)-v);
            sq = data8(list++);
            add8(PSION_POS(sr), AT(PAWNS, BLACK, sq), v);
        }
    } else {
        corners(PSION_POS(sr));
    }
    each_pawn(sr, 0);
}

/* The ending without pawns: the kings' values from the rows of the data, by
 * the balance: a quarter of the values for the side behind; about even,
 * setup_king_table_a(). Then the losing king's square, and with a bishop and
 * a knight against the bare king, the corners of the bishop's colour. */
static void ending(struct psion_searcher *sr, uint8_t material)
{
    uint8_t bal = (uint8_t)(COUNTS(sr)->balance + 0x80);
    uint16_t table;
    int king = SQUARE_OF(sr, 1, 15);
    if (bal > 0x83) {
        table = KINGS;
    } else if (bal > 0x7C) {
        setup_king_table_a(sr);
        return;
    } else {
        table = KINGS + BLACK_HALF;
        king = SQUARE_OF(sr, 0, 15);
    }
    for (int k = 0; k < 8; k++) {
        uint8_t rank = data8((uint16_t)(DATA_KING_EDGE + k));
        for (int j = 0; j < 8; j++) {
            uint8_t v = (uint8_t)(data8((uint16_t)(DATA_KING_EDGE + j)) + rank);
            if (v == 0)
                v = 6;
            uint8_t quarter = (uint8_t)(v >> 2);
            uint8_t w = (bal & 0x80) ? quarter : v;
            uint8_t b = (bal & 0x80) ? v : quarter;
            set_eval8(sr, AT(KINGS, WHITE, 0x20 * k + 2 * j), (uint8_t)(w + 0x64));
            set_eval8(sr, AT(KINGS, BLACK, 0x20 * k + 2 * j), (uint8_t)-(uint8_t)(b + 0x64));
        }
    }
    /* The losing king's square: 4 more (or 4 less when negative)
     * in the winner's table, at 44h/A4h (+6 for the king's wing). */
    uint8_t off = (king & 0x80) ? 0xA4 : 0x44;
    if (king & 0x08)
        off = (uint8_t)(off + 6);
    uint16_t a = (uint16_t)(table + off);
    uint16_t w = (uint16_t)(eval16(sr, a) + 4);
    set_eval16(sr, a, w);
    if (w & 0x8000)
        set_eval16(sr, a, (uint16_t)(w - 8));

    if (material != 6)
        return;
    uint8_t balance = COUNTS(sr)->balance;
    if (balance != 6 && balance != 0xFA)
        return;
    uint16_t minors = COUNTS(sr)->minors;
    if (((uint8_t)minors & (uint8_t)(minors >> 8)) != 0)
        return;
    add8(PSION_POS(sr), AT(KNIGHTS, WHITE, off ^ 0x22), 2);
    add8(PSION_POS(sr), AT(KNIGHTS, BLACK, off ^ 0x22), (uint8_t)-2);
    /* The colour of the bishop's square (last_minor is the one after it). */
    uint8_t s = (uint8_t)(COUNTS(sr)->last_minor - 1);
    uint8_t colour = (uint8_t)((s >> 4) ^ s) & 0x02;
    uint16_t corner = colour ? 0x00E0 : 0x0000;
    setup_pawn_pairs(PSION_POS(sr), colour ? DATA_CORNERS_A : DATA_CORNERS_B, (uint8_t)king);
    uint16_t t = (uint16_t)(table ^ BLACK_HALF);
    setup_pawn_pattern(PSION_POS(sr), DATA_CORNER_EDGE, t, corner, balance & 0x80);
    setup_pawn_pattern(PSION_POS(sr), DATA_CORNER_EDGE_2, t, (uint16_t)(corner ^ 0x22), balance & 0x80);
}

/* The files ahead of the kings for both sides, then each pawn's neighbours. */
static void pawn_files(struct psion_searcher *sr)
{
    setup_pawn_file(PSION_POS(sr), SQUARE_OF(sr, 0, 15) - 0x20, PAWNS, 0x03);
    setup_pawn_file(PSION_POS(sr), SQUARE_OF(sr, 1, 15) + 0x20, PAWNS + BLACK_HALF, 0xFD);
    each_pawn(sr, 0);
}

/* The evaluation set up for the search: its tables by the
 * material and the phase of the game. */
void setup_evaluation(struct psion_searcher *sr)
{
    uint16_t kinds;
    uint8_t material = count_material(sr, &kinds);
    PSTATE(sr)->side = (uint8_t)(PSTATE(sr)->side & 0x80);
    if (material > 0x33) {
        /* the opening */
        setup_opening_tables(sr);
        setup_square_tables(PSION_POS(sr), DATA_PAWNS_OPENING);
        kings_and_pawns(sr);
        return;
    }
    VARS(sr)->phase++;
    PSTATE(sr)->side = (uint8_t)(PSTATE(sr)->side | 0x40);
    if (material > 0x27 && (material > 0x2C || (kinds & 0x8000))) {
        /* the middle game */
        setup_opening_tables(sr);
        setup_square_tables(PSION_POS(sr), DATA_PAWNS_MIDDLE);
        kings_and_pawns(sr);
        return;
    }

    VARS(sr)->phase++;
    PSTATE(sr)->side = (uint8_t)(PSTATE(sr)->side | 0x20);
    PSTATE(sr)->king_white = 0;
    PSTATE(sr)->king_black = 0;
    if (material > 0x23) {
        setup_piece_tables(sr, DATA_FILES_MINOR, DATA_RANKS_MINOR);
        setup_king_table_b(sr);
        setup_square_tables_bits(PSION_POS(sr), DATA_PAWNS_LATE, 0x03, 0x01);
        pawn_files(sr);
        setup_file_tables_at(PSION_POS(sr), 5, DATA_FILES_LATE, DATA_FILES_LATE, DATA_GAPS);
        return;
    }

    VARS(sr)->phase++;
    if (material <= 0x19)
        PSTATE(sr)->side = (uint8_t)((uint8_t)(PSTATE(sr)->side + 1));
    if (kinds & 0x2000) {
        /* with pawns */
        setup_piece_tables(sr, DATA_CENTRE, DATA_CENTRE);
        setup_square_tables_bits(PSION_POS(sr), DATA_PAWNS_ENDING, 0x04, 0x02);
        setup_king_table_a(sr);
        each_pawn(sr, 1);                   /* the passed pawns */
        setup_file_tables_at(PSION_POS(sr), 6, DATA_FILES_ENDING, DATA_FILES_ENDING, DATA_GAPS_ENDING);
        return;
    }
    /* without pawns */
    VARS(sr)->phase = 0;
    PSTATE(sr)->side = (uint8_t)((uint8_t)(PSTATE(sr)->side + 1));
    setup_piece_values(sr);
    ending(sr, material);
}
