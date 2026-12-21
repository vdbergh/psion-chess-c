/* Richard Lang's set-up of the tables for the pawns (Psion Chess 2.13,
 * 0259:3D55..3F76, 3F9D..3FE4, 40EA..4185), rewritten by hand from the
 * lifted code (tools/lift.py).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The squares are Lang's square bytes (psion_vars.h: in his code their
 * addresses in the word board at 5B00), the tables reached at their
 * base + the square (see engine/tables.c); a byte of even parity on the board, not 0, is a
 * piece other than a pawn or the edge; a pawn has the bits 28h, and
 * bit 7 for black.
 *
 *   3D55  from a list (a value a square, ending in 0, negated for
 *         black): the value added at the table + the square, and at its
 *         three images by the rotation of its low byte by 4 and its xor
 *         with EEh; the square two on for each
 *   3D74  the pairs of squares of a list (a word; then three bytes,
 *         squares to compare the king's with): if the king is on one of
 *         them, 10 more in 6300 and 10 less in 6310 at both squares of
 *         the pair; tried again for the mirrored king and pair
 *   3DA7  a pawn's neighbours: 1 (or -1 for black) more at the tables
 *         0B20/0700 (0AF0/0710 for black) around it, as far as the
 *         squares beside it are empty or hold pawns
 *   3E00  a passed pawn (no enemy pawn ahead of it, or beside the
 *         squares ahead): its value by the distance of the enemy king
 *         and by 7059, the squares ahead of it, its neighbours, and the
 *         squares of the table at 0876 around the square in front of it
 *   3F9D  the square, unless it holds a piece other than a pawn, or a
 *         pawn beside a pawn: v added in the table, and beside it as
 *         far as the squares there are empty or hold pawns
 *   40EA  the tables at 6C00, 6B00 and 6A00, indexed by a byte of eight
 *         files' bits: 6C00 by the groups of adjacent bits (a value for
 *         a group's first bit, 2 more for each further one), 6B00 and
 *         6A00 (4148) from the values per file for the kings' wings
 *         (0929 or 0931) and at 0950
 *   4148  a table by a byte of eight files' bits: the values per file
 *         for each group of adjacent bits, less the value for each gap
 *         between groups, less one more after the first; at least 0
 *
 * Only the set-up (engine/setup.c) calls these.
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

static void add8(struct psion_position *eng, uint16_t a, uint8_t v) { set_eval8(eng, a, (uint8_t)(eval8(eng, a) + v)); }

/* A piece other than a pawn, or the edge. */
static int piece(uint8_t code) { return code != 0 && psion_parity[code]; }
static int pawn(struct psion_position *eng, uint8_t code) { return (code & 0x28) == 0x28; }

static uint8_t ror4(uint8_t b) { return (uint8_t)(b >> 4 | b << 4); }

/* 3D55: returns the square after the list's. */
uint16_t setup_pawn_pattern(struct psion_position *eng, uint16_t list, uint16_t table, uint16_t sq, int black)
{
    uint8_t v;
    do {
        v = data8(list++);
        if (black)
            v = (uint8_t)-v;
        uint16_t at = sq;
        add8(eng, (uint16_t)(at + table), v);
        at = (uint16_t)((at & 0xFF00) | ror4((uint8_t)at));
        add8(eng, (uint16_t)(at + table), v);
        at ^= 0xEE;
        add8(eng, (uint16_t)(at + table), v);
        at = (uint16_t)((at & 0xFF00) | ror4((uint8_t)at));
        add8(eng, (uint16_t)(at + table), v);
        sq = (uint16_t)(sq + 2);
    } while (v != 0);
    return sq;
}

/* 3D74 */
void setup_pawn_pairs(struct psion_position *eng, uint16_t list, uint8_t king)
{
    uint16_t pair = data16(list);
    list = (uint16_t)(list + 2);
    for (;;) {
        if (king == data8(list) || king == data8((uint16_t)(list + 1)) ||
            king == data8((uint16_t)(list + 2)))
            break;
        king ^= 0xEE;
        pair ^= 0xEEEE;
        if (!(pair & 0x8000))
            return;
    }
    /* 3D8C */
    add8(eng, (uint16_t)(0x6300 + (uint8_t)pair), 0x0A);
    add8(eng, (uint16_t)(0x6310 + (uint8_t)pair), (uint8_t)-0x0A);
    add8(eng, (uint16_t)(0x6300 + (pair >> 8)), 0x0A);
    add8(eng, (uint16_t)(0x6310 + (pair >> 8)), (uint8_t)-0x0A);
}

/* 3DA7: the pawn on the square sq; the tables by square: its own
 * (65F0h black, 6620h white) and the side's (6210h, 6200h). */
void setup_pawn_neighbours(struct psion_position *eng, int sq, int black)
{
    uint16_t own = black ? 0x65F0 : 0x6620;
    uint16_t side = black ? 0x6210 : 0x6200;
    uint8_t v = black ? 0xFF : 0x01;
    add8(eng, (uint16_t)(own + sq), v);
    if (!piece(CELL(eng, sq - 2).piece)) {
        add8(eng, (uint16_t)(own + sq - 2), v);
        add8(eng, (uint16_t)(side + sq - 2), v);
        if (eval8(eng, (uint16_t)(side + sq + 0x1E)))
            add8(eng, (uint16_t)(side + sq + 0x1E), v);
        if (eval8(eng, (uint16_t)(side + sq - 0x22)))
            add8(eng, (uint16_t)(side + sq - 0x22), v);
        if (piece(CELL(eng, sq + 2).piece))
            return;
    }
    /* 3DE6 */
    add8(eng, (uint16_t)(own + sq + 2), v);
    add8(eng, (uint16_t)(side + sq + 2), v);
    if (eval8(eng, (uint16_t)(side + sq + 0x22)))
        add8(eng, (uint16_t)(side + sq + 0x22), v);
    if (eval8(eng, (uint16_t)(side + sq - 0x1E)))
        add8(eng, (uint16_t)(side + sq - 0x1E), v);
}

/* An enemy pawn (by `side`: 00h white, 80h black). */
static int enemy_pawn(struct psion_position *eng, uint8_t code, uint8_t side)
{
    return ((code ^ side) & 0x80) && pawn(eng, code);
}

/* A square on the board's rows (not the guards). */
static int on_rows(int sq) { return sq >= 0 && sq < 0x100; }

/* 3E00: the passed pawn on the square sq. */
void setup_passed_pawn(struct psion_searcher *eng, int sq, int black)
{
    int step = black ? 0x20 : -0x20;
    uint8_t side = black ? 0x80 : 0x00;
    int front = sq + step;
    int at = sq;
    uint8_t dist = 0;                   /* twice the squares to the edge */
    uint8_t weight;
    int blocked = 0;
    for (;;) {
        dist = (uint8_t)(dist + 2);
        at += step;
        if (!on_rows(at))
            break;
        uint8_t c = CELL(eng, at).piece;
        if (enemy_pawn(PSION_POS(eng), c, side)) {
            blocked = 1;
            break;
        }
        c = CELL(eng, at + 2).piece;
        if (!psion_parity[c] && enemy_pawn(PSION_POS(eng), c, side)) {
            blocked = 1;
            break;
        }
        c = CELL(eng, at - 2).piece;
        if (!psion_parity[c] && enemy_pawn(PSION_POS(eng), c, side)) {
            blocked = 1;
            break;
        }
    }
    if (blocked) {
        weight = 2;                     /* 3E4F */
    } else {
        /* 3E54: the enemy king's distance to the last square, against
         * the pawn's to it. */
        at -= step;
        uint8_t king = (uint8_t)SQUARE_OF(eng, 0, 15);
        if (!(CELL(eng, sq).piece & 0x80))
            king = (uint8_t)SQUARE_OF(eng, 1, 15);
        uint8_t files = (uint8_t)((at & 0x0E) - (king & 0x0E));
        if (files & 0x80)
            files = (uint8_t)-files;
        uint8_t ranks = (uint8_t)(((king & 0xE0) >> 4) - (((uint8_t)at & 0xE0) >> 4));
        if (ranks & 0x80)
            ranks = (uint8_t)-ranks;
        uint8_t far = ranks >= files ? ranks : files;
        /* 3E87: the value: 1, or 2 (5 without bit 6 of 7059: no
         * pieces) when the king is too far. */
        uint8_t kinds = COUNTS(eng)->kinds;
        uint8_t v = 1;
        if (dist < far)
            v = (kinds & 0x40) ? 2 : 5;
        weight = ((uint8_t)(dist - 7) & 0x80) ? 4 : 3;
        /* 3EA1: the pawn's square, and the squares behind it (the
         * tables at 6200, 6400, by square). */
        at = sq;
        if (!(CELL(eng, sq).piece & 0x80)) {
            add8(PSION_POS(eng), (uint16_t)(0x6200 + sq), (uint8_t)-v);
            if (!(kinds & 0x40))
                front -= 0x20;
            for (;;) {
                at += 0x20;
                if (!on_rows(at))
                    break;
                add8(PSION_POS(eng), (uint16_t)(0x6400 + at), 3);
                add8(PSION_POS(eng), (uint16_t)(0x6410 + at), (uint8_t)-2);
            }
        } else {
            add8(PSION_POS(eng), (uint16_t)(0x6210 + sq), v);
            if (!(kinds & 0x40))
                front += 0x20;
            for (;;) {
                at -= 0x20;
                if (!on_rows(at))
                    break;
                add8(PSION_POS(eng), (uint16_t)(0x6410 + at), (uint8_t)-3);
                add8(PSION_POS(eng), (uint16_t)(0x6400 + at), 2);
            }
        }
    }
    /* 3EE6: the neighbours. */
    if (!(CELL(eng, sq).piece & 0x80)) {
        if (CELL(eng, sq + 0x40).piece != 0xFF) {
            if (CELL(eng, sq + 2).piece != 0xFF) {
                add8(PSION_POS(eng), (uint16_t)(0x6202 + sq), 1);
                if (eval8(eng, (uint16_t)(0x61E2 + sq)))
                    add8(PSION_POS(eng), (uint16_t)(0x61E2 + sq), 2);
            }
            if (CELL(eng, sq - 2).piece != 0xFF) {
                add8(PSION_POS(eng), (uint16_t)(0x61FE + sq), 1);
                if (eval8(eng, (uint16_t)(0x61DE + sq)))
                    add8(PSION_POS(eng), (uint16_t)(0x61DE + sq), 2);
            }
        }
        add8(PSION_POS(eng), (uint16_t)(0x65E0 + sq), (uint8_t)-weight);
    } else {
        if (CELL(eng, sq - 0x40).piece != 0xFF) {
            if (CELL(eng, sq + 2).piece != 0xFF) {
                add8(PSION_POS(eng), (uint16_t)(0x6212 + sq), (uint8_t)-1);
                if (eval8(eng, (uint16_t)(0x6232 + sq)))
                    add8(PSION_POS(eng), (uint16_t)(0x6232 + sq), (uint8_t)-2);
            }
            if (CELL(eng, sq - 2).piece != 0xFF) {
                add8(PSION_POS(eng), (uint16_t)(0x620E + sq), (uint8_t)-1);
                if (eval8(eng, (uint16_t)(0x622E + sq)))
                    add8(PSION_POS(eng), (uint16_t)(0x622E + sq), (uint8_t)-2);
            }
        }
        add8(PSION_POS(eng), (uint16_t)(0x6630 + sq), weight);
    }
    /* 3F4E: around the square in front, by the steps at 0876; one more
     * for the last of the passed pawns (7058). The tables at 6600 and
     * 6610. */
    COUNTS(eng)->pawns = (uint8_t)((uint8_t)(COUNTS(eng)->pawns - 1));
    if (COUNTS(eng)->pawns == 0)
        weight = (uint8_t)(weight + 1);
    uint16_t steps = 0x0876;
    int d = 0;
    do {
        int a = front + d;
        if (CELL(eng, a).piece != 0xFF) {
            add8(PSION_POS(eng), (uint16_t)(0x6600 + a), weight);
            add8(PSION_POS(eng), (uint16_t)(0x6610 + a), (uint8_t)-weight);
        }
        d = (int8_t)data8(steps++);
    } while (d != 0);
}

/* 3F9D: at the square sq, in the table (by square). */
void setup_pawn_file(struct psion_position *eng, int sq, uint16_t table, uint8_t v)
{
    uint8_t c = CELL(eng, sq).piece;
    if (c != 0) {
        if (psion_parity[c])
            return;                     /* a piece */
        if (pawn(PSION_POS(eng), c)) {
            /* A pawn: not beside another pawn. */
            uint8_t right = CELL(eng, sq + 2).piece;
            if (right != 0 && (psion_parity[right] || pawn(PSION_POS(eng), right))) {
                uint8_t left = CELL(eng, sq - 2).piece;
                if (left != 0 && (psion_parity[left] || pawn(PSION_POS(eng), left)))
                    return;
            }
        }
    }
    /* 3FC7 */
    if (!eval8(eng, (uint16_t)(table + sq)))
        return;
    add8(eng, (uint16_t)(table + sq), v);
    uint8_t t = CELL(eng, sq + 2).piece;
    if (t == 0 || !psion_parity[t])
        add8(eng, (uint16_t)(table + sq + 2), v);
    t = CELL(eng, sq - 2).piece;
    if (t == 0 || !psion_parity[t])
        add8(eng, (uint16_t)(table + sq - 2), v);
}

/* 4148 */
static void file_groups(struct psion_position *eng, uint16_t table, uint16_t values, uint16_t gaps)
{
    for (unsigned c = 0; c < 256; c++) {
        uint8_t bits = (uint8_t)c, sum = 0, gap = 0;
        uint16_t f = 0;
        int out;
#define SHIFT() (out = bits & 1, bits = (uint8_t)(bits >> 1))
        for (;;) {
            /* 4151: skip the clear bits */
            SHIFT();
            if (out)
                break;
            if (!bits)
                goto done;
            f++;
        }
        for (;;) {
            /* 415A: a group: its first file */
            sum = (uint8_t)(sum + data8((uint16_t)(values + f)));
            f++;
            SHIFT();
            if (out) {
                /* 416A: its other files */
                do {
                    sum = (uint8_t)(sum + data8((uint16_t)(values + f)));
                    f++;
                    SHIFT();
                } while (out);
                if (!bits)
                    goto done;
                f++;                    /* 4157 */
            } else {
                /* the gap after a single file */
                sum = (uint8_t)(sum - gap - data8((uint16_t)(gaps + f)));
                gap = 1;
                f++;
            }
            for (;;) {
                SHIFT();
                if (out)
                    break;
                if (!bits)
                    goto done;
                f++;
            }
        }
#undef SHIFT
done:
        set_eval8(eng, (uint16_t)(table + c), (sum & 0x80) ? 0 : sum);
    }
}

/* 411D: the table at 6C00 (by the groups of bits: `first` for a
 * group's first bit, 2 more for each further one, one bit after each
 * group skipped), then 6B00 from `white` and 6A00 from `black` (4148),
 * the gaps at `gaps`. */
void setup_file_tables_at(struct psion_position *eng, uint8_t first, uint16_t white, uint16_t black, uint16_t gaps)
{
    for (unsigned c = 0; c < 256; c++) {
        uint8_t bits = (uint8_t)c, sum = 0;
        for (;;) {
            int out = bits & 1;
            bits = (uint8_t)(bits >> 1);
            if (out) {
                for (;;) {
                    sum = (uint8_t)(sum + first);       /* 4128 */
                    out = bits & 1;
                    bits = (uint8_t)(bits >> 1);
                    if (!out)
                        break;
                    sum = (uint8_t)(sum + 2);
                }
                continue;
            }
            if (!bits)
                break;
        }
        set_eval8(eng, (uint16_t)(0x6C00 + c), sum);
    }
    file_groups(eng, 0x6B00, white, gaps);
    file_groups(eng, 0x6A00, black, gaps);
}

/* 40EA: by the kings' wings (bit 3 of their squares). */
void setup_file_tables(struct psion_position *eng)
{
    uint16_t white = (SQUARE_OF(eng, 0, 15) & 0x08) ? 0x0929 : 0x0931;
    uint16_t black = (SQUARE_OF(eng, 1, 15) & 0x08) ? 0x0929 : 0x0931;
    setup_file_tables_at(eng, 4, white, black, 0x0950);
}
