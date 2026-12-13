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
 *   material (dl) above 33h   the opening: 377D, 3869, then the kings'
 *                             and pawns' tables (398F)
 *   above 27h (2Ch with a     the middle game: 377D, 386E, 398F
 *     queen)
 *   above 23h                 3911, 3C62, 38BF, 3F77, the file tables
 *                             (4113)
 *   with pawns                390A, 38B7, 3C5A, 3FE5 (the passed
 *                             pawns), the file tables (4107)
 *   without pawns             3621, then the kings' tables of the
 *                             ending (3C70)
 *
 * and keeps what it counted: 7050 (the minor pieces of each side, from
 * -1), 7052 (the balance), 7054 (who is ahead: 0, 1 white, FFh black),
 * 7056 (where the last minor piece was), 7058 (CL the pawns, CH their
 * kinds: 20h pawns, 40h pieces, 80h a queen), 714A (the phase, 0..4)
 * and the phase's bits in 5A72 (40h, 20h, and the low bits).
 *
 * Only the search's driver (0FFD) calls 3679, and it reads none of the
 * registers 3679 leaves (but SP and DF): it is checked at each call on
 * memory (tools/lift.py, HANDWRITTEN). The routines it calls take Lang's
 * registers, which this code gives them as his did.
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

static uint8_t lo(uint16_t x) { return (uint8_t)x; }
static uint8_t hi(uint16_t x) { return (uint8_t)(x >> 8); }
static void set_lo(uint16_t *x, uint8_t v) { *x = (uint16_t)((*x & 0xFF00) | v); }
static void set_hi(uint16_t *x, uint8_t v) { *x = (uint16_t)((*x & 0x00FF) | v << 8); }

static void flags8(struct psion_regs *r, uint8_t res)
{
    r->cf = 0;
    r->zf = res == 0;
    r->sf = res >> 7;
    r->pf = psion_parity[res];
}

static void add8(uint16_t a, uint8_t v) { set8(a, (uint8_t)(get8(a) + v)); }

/* A call of a routine rewritten by hand. */
static void call(struct psion_regs *r, uint32_t (*f)(struct psion_regs *), uint16_t at)
{
    if (f(r) != HAND_RET)
        psion_fault(at, "set-up: a routine returned elsewhere");
}

/* 36DC..: the material of the position (see the header). Returns the
 * material in AL and the balance in AH (AX), CX the pawns and kinds. */
static void count_material(struct psion_regs *r)
{
    uint16_t si = 0x5B00, last = 0;
    uint16_t bp = 0xFFFF;               /* the minor pieces: AL white, AH black */
    uint8_t dl = 0, dh = 0;             /* the material, the balance */
    uint16_t cx = 0;
    for (;;) {
        last = get16(si);
        uint8_t code = (uint8_t)last;
        si = (uint16_t)(si + 2);
        if (code == 0)
            continue;
        if (psion_parity[code]) {
            /* 368D: the end of a rank (the bytes beside the board) */
            si = (uint16_t)(si + 0x0E);
            last = get16(si);
            code = (uint8_t)last;
            si = (uint16_t)(si + 2);
            if (code == 0)
                continue;
            if (psion_parity[code])
                break;                  /* the end of the board */
        }
        /* 3697: the piece's value by its kind (the table at 0846) */
        uint8_t v = get8((uint16_t)(0x0846 + ((code & 0x38) >> 3)));
        if (v == 0)
            continue;
        if (v & 0x80) {
            /* a minor piece: counted, its place kept; 3 */
            set16(0x7056, si);
            if (code & 0x80)
                bp = (uint16_t)(bp + 0x0100);
            else
                bp = (uint16_t)((bp & 0xFF00) | (uint8_t)(bp + 1));
            v = 3;
        }
        dl = (uint8_t)(dl + v);
        dh = (code & 0x80) ? (uint8_t)(dh - v) : (uint8_t)(dh + v);
        if (v == 1) {
            cx = (uint16_t)((cx + 1) | 0x2000);         /* a pawn */
        } else {
            cx |= 0x4000;
            if (v == 9)
                cx |= 0x8000;                           /* a queen */
        }
    }
    set8(0x7052, dh);
    set16(0x7058, cx);
    set16(0x7050, bp);
    uint8_t ahead = dh == 0 ? 0 : (dh & 0x80) ? 1 : 0xFF;
    set16(0x714A, 1);
    set8(0x7054, ahead);
    r->ax = (uint16_t)(dh << 8 | dl);
    r->dx = (uint16_t)((last & 0xFF00) | ahead);
    r->cx = cx;
    r->bx = 0x0846;
    r->bp = bp;
    r->si = si;
}

/* 3FE8: the routine at BP for each pawn on the board (SI its square, the
 * flags of its code: SF black), then 400C. */
static void each_pawn(struct psion_regs *r);

/* 3A7B..3AC1: the corners: 4, 3, 2 at 6270.. for a rook on its square
 * (bit 1 of the four corners' codes), less for black. */
static void corners(struct psion_regs *r)
{
    r->ax = (uint16_t)(0x0400 | lo(r->ax));
    r->cx = 0x0302;
    r->bx = 0x6270;
    static const struct { uint16_t sq; int16_t a, b, c; int sign; } k[4] = {
        { 0x5B00, 0x00, 0x20, 0x40, 1 },
        { 0x5B0E, 0x0E, 0x2E, 0x4E, 1 },
        { 0x5BE0, 0x10, -0x10, -0x30, -1 },
        { 0x5BEE, 0x1E, -0x02, -0x22, -1 },
    };
    for (int i = 0; i < 4; i++) {
        uint8_t al = get8(k[i].sq) & 0x02;
        set_lo(&r->ax, al);
        if (al == 0)
            continue;
        int s = k[i].sign;
        add8((uint16_t)(0x6270 + k[i].a), (uint8_t)(s * 2));
        add8((uint16_t)(0x6270 + k[i].b), (uint8_t)(s * 3));
        add8((uint16_t)(0x6270 + k[i].c), (uint8_t)(s * 4));
    }
}

/* 39B7..39EC (white) and 39FD..3A34 (black): the king not castled: its
 * lists' scores (3B50, 3B4B) into the king tables and 5A62/5A64. */
static void king_not_castled(struct psion_regs *r, int black)
{
    call(r, psion_king_score_b, black ? 0x3A00 : 0x39BA);
    uint16_t a = black ? 0x661C : 0x66EC;
    set8(a, black ? (uint8_t)(get8(a) - hi(r->ax)) : (uint8_t)(get8(a) + hi(r->ax)));
    uint16_t t = r->cx;
    r->cx = r->ax;
    r->ax = t;
    if (!(hi(r->cx) & 0x80))
        call(r, psion_king_list_b, black ? 0x3A0C : 0x39C6);
    call(r, psion_king_score_a, black ? 0x3A0F : 0x39C9);
    set_hi(&r->ax, (uint8_t)(hi(r->ax) - 2));
    a = black ? 0x6614 : 0x66E4;
    set8(a, black ? (uint8_t)(get8(a) - hi(r->ax)) : (uint8_t)(get8(a) + hi(r->ax)));
    set_hi(&r->ax, (uint8_t)(hi(r->ax) + 8));
    set_hi(&r->cx, (uint8_t)(hi(r->cx) + 8));
    if (!(hi(r->cx) > hi(r->ax))) {
        uint16_t saved = r->ax;
        call(r, psion_king_list_a, black ? 0x3A24 : 0x39DE);
        r->cx = saved;
    }
    int8_t al = (int8_t)(hi(r->cx) - 8);
    if (al < 0)
        al = 0;
    al = (int8_t)(al + 4);
    r->ax = (uint16_t)(int16_t)al;
    if (black) {
        r->ax = (uint16_t)-r->ax;
        set16(0x5A64, r->ax);
    } else {
        set16(0x5A62, r->ax);
    }
}

/* 398F: the kings' and pawns' tables of the opening and the middle game. */
static void kings_and_pawns(struct psion_regs *r)
{
    set16(0x5A62, 1);
    set16(0x5A64, 0xFFFF);
    r->ax = 0xFFFF;
    r->si = 0x0901;
    r->bp = 0x08F9;
    set_lo(&r->dx, 0x64);
    r->di = 0x6600;
    call(r, psion_piece_table, 0x39A7);
    set_hi(&r->dx, 0);
    r->bx = get16(0x675E);
    if (get8(r->bx) & 0x04)
        call(r, psion_castled_white, 0x39B5);
    else
        king_not_castled(r, 0);
    set_hi(&r->dx, 0xE0);
    r->bx = get16(0x67DE);
    if (get8(r->bx) & 0x04)
        call(r, psion_castled_black, 0x39FB);
    else
        king_not_castled(r, 1);
    call(r, psion_file_tables, 0x3A38);
    /* 3A38: both kings castled, on different wings: the pawn storms
     * (the lists at 0834 or 083D: pairs of squares, 2 or 3 (5A72 bit 6)
     * less at the first in 6200, more at the second + 10h). */
    r->ax = get16(0x675E);
    r->bx = get16(0x67DE);
    uint16_t wk = r->ax, bk = r->bx;
    if ((get8(bk) & 0x04) && (r->di = wk, get8(wk) & 0x04) && ((wk ^ bk) & 0x08)) {
        r->si = (bk & 0x08) ? 0x083D : 0x0834;
        r->bx = 0x6200;
        uint8_t ah = (get8(V_SIDE) & 0x40) ? 3 : 2;
        for (;;) {
            uint8_t al = get8(r->si++);
            r->ax = (uint16_t)(ah << 8 | al);
            if (al == 0)
                break;
            r->bx = (uint16_t)(0x6200 | al);
            set8(r->bx, (uint8_t)(get8(r->bx) - ah));
            al = get8(r->si++);
            r->bx = (uint16_t)(0x6200 | al);
            set8((uint16_t)(r->bx + 0x10), (uint8_t)(get8((uint16_t)(r->bx + 0x10)) + ah));
        }
    } else {
        corners(r);
    }
    /* 3AC2: each pawn's neighbours (3DA7) */
    r->bp = 0x3DA7;
    each_pawn(r);
}

/* 3C70: the ending without pawns: the kings' tables at 6600/6610 by the
 * balance (7052), the winning king driven to the edge, and with a minor
 * piece and the king (6), the corner of its colour. */
static void ending(struct psion_regs *r, uint16_t material)
{
    r->si = 0x0911;
    r->di = 0x6600;
    r->bx = 0x6610;
    uint8_t al = (uint8_t)(get8(0x7052) + 0x80);
    set_lo(&r->ax, al);
    r->bp = get16(0x67DE);
    uint16_t table = r->di;             /* pushed at 3C82 */
    if (!(al > 0x83)) {
        if (al > 0x7C) {
            /* 3C59: about even: the king's table of 3C5A */
            set_lo(&r->ax, (uint8_t)material);
            set_hi(&r->ax, hi(material));
            call(r, psion_king_table_a, 0x3C5A);
            return;
        }
        table = r->bx;
        r->bp = get16(0x675E);
    }
    uint16_t king = r->bp;              /* pushed at 3C91 */
    set_hi(&r->dx, al);
    set_lo(&r->dx, 0x64);
    set_lo(&r->cx, 8);
    r->bp = r->si;
    do {
        set_hi(&r->cx, 8);
        set_hi(&r->ax, get8(r->bp));
        r->bp++;
        do {
            al = (uint8_t)(get8(r->si++) + hi(r->ax));
            if (al == 0)
                al = 6;
            if (hi(r->dx) & 0x80) {
                set8(r->di, (uint8_t)((al >> 2) + lo(r->dx)));
                r->di = (uint16_t)(r->di + 2);
            } else {
                set8(r->di, (uint8_t)(al + lo(r->dx)));
                r->di = (uint16_t)(r->di + 2);
                al = (uint8_t)(al >> 2);
            }
            al = (uint8_t)-(uint8_t)(al + lo(r->dx));
            set_lo(&r->ax, al);
            set8(r->bx, al);
            r->bx = (uint16_t)(r->bx + 2);
            set_hi(&r->cx, (uint8_t)(hi(r->cx) - 1));
        } while (hi(r->cx) != 0);
        r->bx = (uint16_t)(r->bx + 0x10);
        r->di = (uint16_t)(r->di + 0x10);
        r->si = (uint16_t)(r->si - 8);
        set_lo(&r->cx, (uint8_t)(lo(r->cx) - 1));
    } while (lo(r->cx) != 0);
    /* 3CD8: the losing king's square: 4 more (or 4 less when negative)
     * in the winner's table, at 44h/A4h (+6 for the king's wing). */
    al = 0x44;
    r->bx = king;
    set_lo(&r->dx, lo(r->bx));
    if (lo(r->bx) & 0x80)
        al = 0xA4;
    if (lo(r->bx) & 0x08)
        al = (uint8_t)(al + 6);
    r->di = table;
    r->ax = r->bx;
    r->bx = al;
    uint16_t a = (uint16_t)(r->bx + r->di);
    uint16_t w = (uint16_t)(get16(a) + 4);
    set16(a, w);
    if (w & 0x8000)
        set16(a, (uint16_t)(w - 8));
    /* 3CF6: a minor piece and the king (material 6) against the bare
     * king: the corner of the piece's colour. */
    r->ax = material;
    if (lo(r->ax) != 6)
        return;
    al = get8(0x7052);
    set_lo(&r->ax, al);
    set_hi(&r->dx, al);
    r->di ^= 0x10;
    if (al != 6 && al != 0xFA)
        return;
    r->ax = get16(0x7050);
    if ((lo(r->ax) & hi(r->ax)) != 0) {
        set_lo(&r->ax, lo(r->ax) & hi(r->ax));
        return;
    }
    set_lo(&r->ax, 0);
    r->bx ^= 0x22;
    add8((uint16_t)(r->bx + 0x6100), 2);
    add8((uint16_t)(r->bx + 0x6110), (uint8_t)-2);
    set_lo(&r->ax, get8(0x7056));
    r->ax = (uint16_t)(r->ax - 1);
    set_hi(&r->ax, lo(r->ax));
    set_lo(&r->cx, 4);
    set_lo(&r->ax, (uint8_t)((lo(r->ax) >> 4) ^ hi(r->ax)));
    uint16_t si = r->si;
    if (lo(r->ax) & 0x02) {
        r->bx = 0x00E0;
        r->si = 0x0862;
    } else {
        r->bx = 0;
        r->si = 0x0867;
    }
    set_lo(&r->ax, lo(r->ax) & 0x02);
    flags8(r, lo(r->ax));
    call(r, psion_pawn_pairs, 0x3D40);
    set_lo(&r->cx, 4);
    r->si = 0x086C;
    uint16_t bx = r->bx;
    call(r, psion_pawn_pattern, 0x3D49);
    r->bx = bx;
    set_lo(&r->bx, lo(r->bx) ^ 0x22);
    r->si = 0x0873;
    call(r, psion_pawn_pattern, 0x3D53);
    r->si = si;
}

/* 3F77: the pawns' files (3F9D) for both sides, then 3DA7 for each
 * pawn. */
static void pawn_files(struct psion_regs *r)
{
    r->di = 0x0700;
    set_hi(&r->ax, 0x03);
    r->bx = (uint16_t)(get16(0x675E) - 0x20);
    call(r, psion_pawn_file, 0x3F86);
    r->dx = (uint16_t)-r->dx;
    r->di = 0x0710;
    set_hi(&r->ax, 0xFD);
    r->bx = (uint16_t)(get16(0x67DE) + 0x20);
    call(r, psion_pawn_file, 0x3F97);
    r->bp = 0x3DA7;
    each_pawn(r);
}

/* 4026..4084 (white), 408A..40E8 (black): for each file with a pawn of
 * the side (the bits of DL) whose neighbour file has none, the pawn's
 * file ahead of it: CH more at +710h (less, black) for each square up
 * to the next pawn; a pawn of the side beside or two of them end it. */
static void open_files(struct psion_regs *r, int black)
{
    uint16_t bx = black ? 0x5BC0 : 0x5B20;
    uint8_t dl = lo(r->dx);
    uint8_t cl = lo(r->cx), ch = hi(r->cx);
    uint8_t pawn = black ? 0x28 : 0xA8;
    int step = black ? -0x20 : 0x20;
    int test = 1;                       /* 4026/408A: the test of two bits */
    for (;;) {
        if (!(test && !(dl & 0x03)) && !(dl & 0x01)) {
            uint16_t at = bx;
            int left = 2;
            for (;;) {
                if ((get8((uint16_t)(at - 2)) & 0xB8) == pawn && --left == 0)
                    break;
                if ((get8((uint16_t)(at + 2)) & 0xB8) == pawn && --left == 0)
                    break;
                if ((get8(at) & 0xB8) == pawn) {
                    if (black) {
                        if (get8((uint16_t)(at - 0x3E)) != cl)
                            add8((uint16_t)(at + 0x6E2), (uint8_t)-ch);
                        if (get8((uint16_t)(at - 0x42)) != cl)
                            add8((uint16_t)(at + 0x6DE), (uint8_t)-ch);
                    } else {
                        if (get8((uint16_t)(at + 0x3E)) != cl)
                            add8((uint16_t)(at + 0x72E), ch);
                        if (get8((uint16_t)(at + 0x42)) != cl)
                            add8((uint16_t)(at + 0x732), ch);
                    }
                    if (--left == 0)
                        break;
                }
                add8((uint16_t)(at + (black ? 0x700 : 0x710)), black ? (uint8_t)-ch : ch);
                at = (uint16_t)(at + step);
                if (get8((uint16_t)(at + 2 * step)) == cl)
                    break;
            }
        }
        bx = (uint16_t)(bx + 2);
        if (bx & 0x10)
            break;
        int out = dl & 0x01;
        dl = (uint8_t)(dl >> 1);
        test = !out;
    }
    r->bx = bx;
    set_lo(&r->dx, dl);
}

static void each_pawn(struct psion_regs *r)
{
    /* 3FE8 */
    r->si = 0x5AFE;
    uint8_t al = 0;
    for (;;) {
        /* 3FF9: the next occupied square (a byte of even parity, not 0,
         * ends a rank: then the next rank) */
        r->si = (uint16_t)(r->si + 2);
        al = (uint8_t)(al | get8(r->si));
        if (al == 0)
            continue;
        if (psion_parity[al]) {
            r->si = (uint16_t)(r->si + 0x10);
            al = get8(r->si);
            if (al == 0)
                continue;
            if (psion_parity[al])
                break;
        }
        /* 3FED: a pawn: the routine at BP */
        if ((al & 0x28) == 0x28) {
            al = (uint8_t)((al & 0x28) | get8(r->si));
            set_lo(&r->ax, al);
            flags8(r, al);
            call(r, r->bp == 0x3DA7 ? psion_pawn_neighbours : psion_passed_pawn, 0x3FF7);
        }
        al = 0;
    }
    set_lo(&r->ax, al);
    /* 400C: the files with pawns (the masks at 5A52..5A5D, by colour). */
    r->dx = 0;
    for (uint16_t a = 0x5A52; a < 0x5A5E; a += 2)
        r->dx |= get16(a);
    r->si = 0x5A5E;
    r->ax = get16(0x5A5C);
    r->cx = 0x02FF;
    open_files(r, 0);
    set_lo(&r->dx, hi(r->dx));
    open_files(r, 1);
}

static void inc_word(uint16_t a) { set16(a, (uint16_t)(get16(a) + 1)); }

/* 3679 */
uint32_t psion_setup(struct psion_regs *r)
{
    count_material(r);
    uint8_t material = lo(r->ax);
    r->si = V_SIDE;
    set8(V_SIDE, get8(V_SIDE) & 0x80);
    if (material > 0x33) {
        /* the opening */
        call(r, psion_opening_tables, 0x370B);
        call(r, psion_square_tables_a, 0x370E);
        kings_and_pawns(r);
        return HAND_RET;
    }
    inc_word(0x714A);
    set8(V_SIDE, get8(V_SIDE) | 0x40);
    if (material > 0x27 && (material > 0x2C || (hi(r->cx) & 0x80))) {
        /* the middle game */
        call(r, psion_opening_tables, 0x3727);
        call(r, psion_square_tables_b, 0x372A);
        kings_and_pawns(r);
        return HAND_RET;
    }
    /* 372D */
    inc_word(0x714A);
    set8(V_SIDE, get8(V_SIDE) | 0x20);
    set16(0x5A62, 0);
    set16(0x5A64, 0);
    r->di = 0x5A66;
    r->bx = 0;
    if (material > 0x23) {
        call(r, psion_piece_tables_b, 0x3744);
        call(r, psion_king_table_b, 0x3747);
        call(r, psion_square_tables_d, 0x374A);
        pawn_files(r);
        /* 4113 */
        set_lo(&r->dx, 5);
        r->bp = 0x0939;
        r->si = r->bp;
        r->bx = 0x0950;
        return psion_file_tables_411D(r);
    }
    /* 3750 */
    inc_word(0x714A);
    if (material <= 0x19)
        set8(V_SIDE, (uint8_t)(get8(V_SIDE) + 1));
    if (hi(r->cx) & 0x20) {
        /* with pawns */
        call(r, psion_piece_tables_a, 0x3771);
        call(r, psion_square_tables_c, 0x3774);
        call(r, psion_king_table_a, 0x3777);
        r->bp = 0x3E00;                 /* 3FE5: the passed pawns */
        each_pawn(r);
        /* 4107 */
        set_lo(&r->dx, 6);
        r->bp = 0x0941;
        r->si = r->bp;
        r->bx = 0x0948;
        return psion_file_tables_411D(r);
    }
    /* without pawns */
    set16(0x714A, 0);
    set8(V_SIDE, (uint8_t)(get8(V_SIDE) + 1));
    uint16_t saved = r->ax;
    call(r, psion_piece_values, 0x376B);
    ending(r, saved);
    return HAND_RET;
}
