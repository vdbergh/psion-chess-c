/* Richard Lang's game loop (Psion Chess 2.13), rewritten by hand from the
 * lifted code (engine/lifted.c): what Psion does between its searches.
 *
 *   23B5..2660  the loop: a new game, a move played, whose turn it is,
 *               the call of the search (244A) and Psion's move, the
 *               user's turn (the legal moves and the book's hint), and
 *               the input loop with its key table
 *   055C..0631  the input: a key, and a move typed with the cursor and
 *               Enter (on the from-square, then on the to-square)
 *   0703..079F  the promotion prompt
 *   0861..08DB  the keys that act at once (here only '$', 08DC: a new
 *               game)
 *   0CF3..0D6B  the wait after the end of a game
 *   2621..28CF  the key handlers: set-up mode, two-player mode, Psion's
 *               move, take back
 *   036F, 0378  easy mode, the level
 *
 * Psion's user interface is not here: there is no keyboard, and the
 * places where Lang's code polls it for a key are where these functions
 * return to the caller (the adapter), which gives the next key by
 * calling the function for it. Everything else the loop does, it does as
 * in Lang's code, with the routines it calls (also those that only show
 * something: they remain the lifted ones, and their calls into Psion's
 * compiled code are the adapter's host functions). The memory, the stack
 * and the registers are left as Lang's code leaves them (with the
 * adapter giving the same keys at the same places as it did through
 * Psion's keyboard poll: see docs/harness.md).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#include <stdio.h>
#include "psion_engine.h"
#include "handwritten.h"

#define RB(a) psion_rb((uint16_t)(a))
#define RW(a) psion_rw((uint16_t)(a))
#define WB(a, v) psion_wb((uint16_t)(a), (uint8_t)(v))
#define WW(a, v) psion_ww((uint16_t)(a), (uint16_t)(v))

/* Psion's keys, as its keyboard routine gives them (5B2C: letters in
 * upper case). */
#define KEY_ENTER 0x1E
#define KEY_F3 0x14

static struct psion_regs g;          /* Lang's registers (during the
                                        search, those of the search) */
static int state;                    /* PSION_GAME_... */

/* Where the loop goes on (the labels of Lang's code it jumps to). */
enum entry { E_START, E_NEW, E_23FA, E_2405, E_240B, E_241D, E_24A6,
             E_244D, E_2591, E_2594, E_2597, E_25ED, E_2606, E_25D4 };

static uint8_t al(void) { return (uint8_t)g.ax; }
static uint8_t ah(void) { return (uint8_t)(g.ax >> 8); }
static void set_al(uint8_t v) { g.ax = (uint16_t)((g.ax & 0xFF00) | v); }
static void set_ah(uint8_t v) { g.ax = (uint16_t)((g.ax & 0x00FF) | v << 8); }
static void set_bl(uint8_t v) { g.bx = (uint16_t)((g.bx & 0xFF00) | v); }
static void set_bh(uint8_t v) { g.bx = (uint16_t)((g.bx & 0x00FF) | v << 8); }

/* The flags of a logical operation (or, and, xor, test) on a byte. */
static void flags8(uint8_t v)
{
    g.cf = 0;
    g.zf = v == 0;
    g.sf = v >> 7;
    g.pf = psion_parity[v];
}

/* The flags of cmp a,b on bytes. */
static void cmp8(uint8_t a, uint8_t b)
{
    uint8_t d = (uint8_t)(a - b);
    g.cf = a < b;
    g.zf = d == 0;
    g.sf = d >> 7;
    g.pf = psion_parity[d];
}

/* sub ax,ax / sub al,al */
static void zero_flags(void)
{
    g.cf = 0;
    g.zf = 1;
    g.sf = 0;
    g.pf = 1;
}

static void push(uint16_t v)
{
    g.sp = (uint16_t)(g.sp - 2);
    WW(g.sp, v);
}

static uint16_t pop(void)
{
    uint16_t v = RW(g.sp);
    g.sp = (uint16_t)(g.sp + 2);
    return v;
}

/* call entry, returning to ret. */
static void call(uint16_t entry, uint16_t ret)
{
    psion_lifted_call(entry, ret, &g);
}

/* A stub into Psion's compiled code (the adapter's host function). */
static void host(uint16_t addr)
{
    if (!psion_host_call(addr, &g))
        psion_fault(addr, "unknown host address");
}

/* mov sp,947C: the game loop starts again with an empty stack. */
static void stack_reset(void)
{
    g.sp = 0x947C;
    psion_stack_reset();
}

static int loop(enum entry e);

/* 0CF3, the wait at the end of a game, from its call (at 259E) to its
 * first keyboard poll: the king that lost (both at a stalemate or a
 * draw) is taken off the board shown, which is put back when a key
 * comes. */
static int game_over_wait(void)
{
    push(0x25A1);
    g.cx = 0x10;
    push(g.cx);
    uint8_t mode = RB(0x5A6A);  /* ror al,1: CF the low bit */
    set_al(RB(0x675E));
    if (mode & 1) {
        call(0x0D49, 0x0D04);
        set_al(RB(0x67DE));
    } else if (RB(0x5A72) & 0x80) {
        set_al(RB(0x67DE));
    }
    call(0x0D49, 0x0D13);
    call(0x0416, 0x0D16);
    /* 0D55: a pause (713F = 0 all the while), then the poll (055C). */
    push(0x0D19);
    g.cx = 0x13;
    push(g.cx);
    WB(0x713F, 0);
    g.cx = 0;
    push(0x0D66);
    return PSION_GAME_OVER;
}

/* 0861: the keys that act at once. Of these only '$' (403C, a new game:
 * 08DC, which goes on at 23D1) is used; returns 1 for it. Else the
 * flags are those of the last comparison. */
static int key_at_once(void)
{
    if (RB(0x71A3)) {
        push(g.ax);
        call(0x0499, 0x086C);
        g.ax = pop();
    }
    uint8_t k = al();
    if (k == RB(0x403C)) {
        /* 08DC: a new game. */
        WB(0x7262, RB(0x7262) & 0x80);
        g.ax = 0;
        uint8_t searching = RB(0x5A6B);
        if (searching) {
            g.di = RW(0x7264);
            if (!(searching & 0x80))
                g.di = (uint16_t)(g.di - 2);
            WW(g.di, g.ax);
            g.di = (uint16_t)(g.di + 2);
        }
        if (g.ax != RW(0x7256))
            WW(0x7276, g.ax);
        WB(0x7146, al());
        g.ax++;
        WB(0x0357, al());
        return 1;
    }
    if (k == RB(0x4039)) {
        uint8_t mode = RB(0x5A6A);
        if (mode == 0 || (mode & 0x80))
            psion_fault(0x08CD, "key not supported (quit)");
    }
    if (k == RB(0x403A) || k == RB(0x4054) || k == RB(0x4055))
        psion_fault(0x0861, "key not supported");
    cmp8(k, RB(0x4055));
    return 0;
}

/* What a key read by 055C comes to: */
enum input { IN_RET,      /* 055C returns: AL and the flags as it leaves them */
             IN_NEW,      /* a new game ('$') */
             IN_PROMPT }; /* waiting at the promotion prompt */

/* 0596: sub al,al and return. */
static enum input none(void)
{
    set_al(0);
    zero_flags();
    return IN_RET;
}

/* 0606: ILLEGAL MOVE */
static enum input illegal(void)
{
    call(0x0499, 0x0609);
    set_al(0x0A);
    call(0x04BA, 0x060E);
    call(0x09CA, 0x0611);
    return none();
}

/* 05FD: the move typed found (DX its entry) or not. */
static enum input move_found(void)
{
    if (!g.dx)
        return illegal();
    g.di = g.dx;
    set_al(al() | 0x80);
    flags8(al());
    return IN_RET;
}

/* 0703, the promotion prompt, from its call (05FA) to its keyboard poll
 * (075C): the pawn is shown as the piece on the square it moves to. DX
 * and DI are the first and second of its entries in the list of moves,
 * AX the move (from-square high, to-square low). */
static enum input promotion_prompt(void)
{
    push(0x05FD);
    push(g.dx);
    push(RW(0x5A7C));
    push(g.ax);
    call(0x0BC3, 0x070C);
    call(0x09C6, 0x070F);
    call(0x0499, 0x0712);
    g.ax = pop();
    g.bx = 0x5A00;
    g.di = g.bx;
    g.dx = (uint16_t)((g.dx & 0x00FF) | ah() << 8);
    call(0x0D80, 0x071D);
    set_bl((uint8_t)(g.bx + al()));
    set_al((uint8_t)(g.dx >> 8));
    call(0x0D80, 0x0724);
    set_ah(0);
    g.di = (uint16_t)(g.di + g.ax);
    set_al(RB(g.di));
    set_ah(RB(g.bx));
    set_al((uint8_t)((al() & 0x80) | 0x08));
    WB(g.bx, al());
    push(g.bx);
    push(g.ax);
    call(0x0416, 0x0737);
    call(0x09C2, 0x073A);
    g.dx = 0x10 - 1;
    push(g.dx);
    set_al(0x0B);               /* PROMOTE TO Q,R,B,N ? */
    call(0x04BA, 0x0756);
    g.cx = 0;
    return IN_PROMPT;
}

/* 0599: Enter, with the cursor on a square: the from-square of a move
 * (kept in 7144, plus 1), or its to-square. */
static enum input enter(void)
{
    if (al() != RB(0x4038)) {
        flags8(al());
        return IN_RET;
    }
    if (RB(0x5A6A))
        return none();
    set_al(RB(0x0352));
    if (al() & 0xC0)
        return none();
    call(0x0D74, 0x05B0);
    set_ah(RB(0x7144));
    if (!ah()) {
        /* 0614: a from-square: a legal move from it? */
        g.di = 0x7C32;
        for (;;) {
            g.di = (uint16_t)(g.di - 4);
            g.bx = (uint16_t)(0xEEEE & RW(g.di));
            if (!g.bx)
                return illegal();
            if (al() == (uint8_t)(g.bx >> 8))
                break;
        }
        g.ax++;
        WB(0x7144, al());
        host(0x3542);
        call(0x09C6, 0x062F);
        return none();
    }
    g.ax &= 0xEEEE;
    g.dx = 0;
    g.di = 0x7C32;
    for (;;) {
        g.di = (uint16_t)(g.di - 4);
        g.bx = (uint16_t)(0xEEEE & RW(g.di));
        if (!g.bx)
            return move_found();
        if (g.ax == g.bx) {
            if (g.dx)
                return promotion_prompt();
            g.dx = g.di;
            continue;
        }
        if (al() == (uint8_t)(g.bx >> 8)) {
            /* 05D2: the square of another piece that can move: that
             * one is chosen instead (or none, if it is the same). */
            push(g.ax);
            call(0x0BC3, 0x05D6);
            g.ax = pop();
            push(g.ax);
            call(0x0D80, 0x05DB);
            g.bx = 0;
            host(0x3536);
            g.ax = pop();
            if (al() != ah()) {
                g.ax++;
                WB(0x7144, al());
                host(0x3542);
            }
            call(0x09C6, 0x05EF);
            g.ax = 0;
            zero_flags();
            return IN_RET;
        }
    }
}

/* 055C after the keyboard poll, with a key (its caller's return address
 * on the stack, which this pops for IN_RET). */
static enum input input(uint8_t key)
{
    g.ax = key;
    g.df = 0;
    flags8(key);
    push(0x0567);
    if (key_at_once())
        return IN_NEW;
    pop();
    uint8_t mode = RB(0x5A6A);
    enum input in;
    if (mode & 0x80) {
        flags8(al());
        in = IN_RET;
    } else if (mode == 0) {
        in = enter();
    } else {
        /* 0572: in set-up mode, a piece's letter (or 0: none) puts it
         * on the square of the cursor (5A80). */
        uint16_t di = 0x0358;
        for (;;) {
            set_bl(RB(di));
            di++;
            if (!(uint8_t)g.bx) {
                flags8(al());
                in = IN_RET;
                break;
            }
            if (al() == (uint8_t)g.bx) {
                push(g.ax);
                set_al(RB(0x0352));
                if (al() & 0xC0) {
                    g.ax = pop();
                    in = none();
                    break;
                }
                call(0x0D74, 0x058B);
                WB(0x5A80, al());
                set_al(al() | 0x80);
                flags8(al());
                g.ax = pop();
                in = IN_RET;
                break;
            }
        }
        g.di = di;
    }
    if (in == IN_RET)
        pop();
    return in;
}

/* The key handlers (the key tables at 0682, 0694 and 06BF). Each is
 * called from 25D2 (its return address 25D4 on the stack) and returns
 * where the loop goes on: E_25D4 after its ret, or where it jumps. */

/* 2706, '2': two-player mode (Psion makes no move of its own). */
static enum entry two_player(void)
{
    WB(0x7262, 0x80);
    set_al(0x81);
    pop();
    return E_25D4;
}

/* 273B, 'C': Psion moves for the side to move. */
static enum entry compute(void)
{
    set_al(0);
    WB(0x7262, 0);
    call(0x09C6, 0x2743);
    WB(0x725C, 0xFF);
    return E_24A6;
}

/* 038C, the end of 036F and 0378. */
static enum entry level_shown(void)
{
    set_al(0x81);
    g.cx = RW(0x7260);
    if (g.cx)
        WB(0x725C, al());
    pop();
    return E_25D4;
}

/* 036F, 'E': easy mode (no pondering) on or off. (Its je jumps on the
 * flags of the key table's comparison: always.) */
static enum entry easy(void)
{
    WB(0x725E, ~RB(0x725E));
    return level_shown();
}

/* 0378, 'L': the next level. */
static enum entry next_level(void)
{
    set_al(RB(0x725A));
    if (al() & 0x80) {
        set_al((uint8_t)(al() + 4));
        if (al() == 0xA0)
            set_al(0);
    } else {
        g.ax++;
        if (al() > 0x0D)
            set_al(0x80);
    }
    WB(0x725A, al());
    call(0x0E84, 0x038C);
    return level_shown();
}

/* 270E, F3: set-up mode. */
static enum entry setup_mode(void)
{
    call(0x0494, 0x2711);
    call(0x0BC3, 0x2714);
    call(0x09C6, 0x2717);
    WB(0x725C, 2);
    g.ax = RB(0x5A72);
    WW(0x7054, g.ax);
    WB(0x5A6A, 3);
    call(0x095A, 0x272C);
    g.ax = 0;
    zero_flags();
    pop();
    return E_25D4;
}

/* 265E: the board has been changed in set-up mode. */
static enum entry setup_changed(void)
{
    WB(0x7055, 3);
    call(0x09C6, 0x2666);
    call(0x0416, 0x2669);
    call(0x0AFE, 0x266C);
    WB(0x5A6A, 3);
    set_al(0x80);
    pop();
    return E_25D4;
}

/* 2654, 'E' in set-up mode: an empty board. */
static enum entry setup_clear(void)
{
    g.di = 0x5A00;
    g.ax = 0;
    for (g.cx = 0x20; g.cx; g.cx--) {
        WW(g.di, 0);
        g.di = (uint16_t)(g.di + 2);
    }
    return setup_changed();
}

/* 266F, 'C' in set-up mode: the other colour. */
static enum entry setup_colour(void)
{
    WB(0x7054, ~RB(0x7054));
    WB(0x725B, ~RB(0x725B));
    set_al(0x81);
    pop();
    return E_25D4;
}

/* 2621: a piece's letter in set-up mode (AL), for the square in 5A80. */
static enum entry setup_piece(void)
{
    g.di = 0x06DD;
    for (;;) {
        g.di++;
        g.dx = (uint16_t)((g.dx & 0xFF00) | RB(g.di));
        if (!(uint8_t)g.dx)
            break;
        if (al() == (uint8_t)g.dx) {
            uint8_t v = (uint8_t)((RB(0x7054) & 0x80) + RB(g.di + 7));
            if (psion_parity[v])
                v |= 0x40;
            set_al(v);
            uint16_t t = g.dx;
            g.dx = g.ax;
            g.ax = t;
            break;
        }
    }
    /* 263C: the square, from the search board's offset to 0..63. */
    int8_t s = (int8_t)RB(0x5A80);
    s = (int8_t)(s >> 1);
    set_ah((uint8_t)(7 & s));
    s = (int8_t)(s >> 1);
    set_al((uint8_t)((uint8_t)(s & 0x38) + ah()));
    g.bx = 0x5A00;
    set_bl((uint8_t)(g.bx + al()));
    WB(g.bx, (uint8_t)g.dx);
    return setup_changed();
}

/* 267A, F3 (or Esc) in set-up mode: back to the game, with the position
 * set up if it was changed. */
static enum entry setup_done(void)
{
    g.ax = RW(0x7054);
    if (!ah() && !((al() ^ RB(0x5A72)) & 0x80)) {
        WB(0x5A6A, 0);
        call(0x09C6, 0x268F);
        return E_2405;
    }
    call(0x0AFE, 0x2695);
    WB(0x5A6A, 0);
    g.ax = RW(0x7054);
    WB(0x725B, al());
    WB(0x5A72, al());
    g.ax = (al() & 0x80) ? 0x15 : 0x14;
    WW(0x7260, g.ax);
    call(0x3407, 0x26B1);
    g.si = 0x5A6E;
    g.ax = 0;
    WW(g.si, 0);
    WW(g.si + 2, 0);
    call(0x1B1D, 0x26BE);
    set_al(RB(g.si + 3));
    if (al() & 0x80) {
        /* 26E0: the side not to move is in check: ILLEGAL POSITION
         * (set-up mode 1). */
        set_al(1);
        WB(0x7055, 1);
        WB(0x5A6A, 1);
        call(0x09CA, 0x26EB);
        stack_reset();
        return E_2591;
    }
    g.ax = 0;
    WW(0x7276, 0);
    WW(g.si, 0);
    WW(g.si + 2, 0);
    WB(0x5A72, ~RB(0x5A72));
    call(0x1B1D, 0x26D6);
    WB(0x5A72, ~RB(0x5A72));
    call(0x0E84, 0x26DD);
    return E_23FA;
}

/* 278D, 'T': take back a move: the game is played again from its start
 * (7216) up to the move before the last. */
static enum entry take_back(void)
{
    g.dx = (uint16_t)((g.dx & 0xFF00) | 1);
    g.di = (uint16_t)(RW(0x7264) - 2);
    g.ax = (uint16_t)(RW(g.di) + 1);
    if (!g.ax) {
        /* 278A: no move to take back. */
        set_al(2);
        pop();
        return E_25D4;
    }
    WB(0x725C, 2);
    WW(0x5A74, g.di);
    WB(0x7054, (uint8_t)g.dx);
    WB(0x5A6A, 0);
    g.ax = 0x7276;
    WW(0x7264, g.ax);
    g.ax = (uint16_t)(g.ax - g.di);
    push(g.ax);
    g.di = 0x5A00;
    g.si = 0x7216;
    for (g.cx = 0x20; g.cx; g.cx--) {
        WW(g.di, RW(g.si));
        g.di = (uint16_t)(g.di + 2);
        g.si = (uint16_t)(g.si + 2);
    }
    WW(0x7260, RW(0x7256));
    WB(0x5A72, RB(0x7258));
    g.ax = 0;
    WB(0x5A73, 0);
    g.di = 0x5A6E;
    push(g.di);
    WW(0x5A6E, 0);
    WW(0x5A70, 0);
    g.di = 0x5A72;
    call(0x0AFE, 0x27DA);
    call(0x3407, 0x27DD);
    g.si = pop();
    WB(0x5A72, ~RB(0x5A72));
    call(0x1B1D, 0x27E5);
    WB(0x5A72, ~RB(0x5A72));
    g.ax = pop();
    if (!g.ax) {
        call(0x0BC3, 0x27F1);
    } else {
        call(0x0BC3, 0x280C);
        for (;;) {
            /* 280C: the next move of the game. */
            WB(0x713F, 0);
            g.si = RW(0x7264);
            g.ax = RW(g.si);
            g.si = (uint16_t)(g.si + 2);
            set_al(al() & 0xEF);
            stack_reset();
            if (!RB(0x7054))
                psion_fault(0x281B, "replay with the keyboard not supported");
            g.si = 0x5A80;
            WW(g.si, g.ax);
            g.dx = g.ax;
            g.ax = 0;
            WW(0x5A82, 0);
            call(0x1C5C, 0x2858);
            call(0x1B1D, 0x285B);
            g.ax = (uint16_t)(RW(0x7264) + 2 - RW(0x5A74));
            if (!g.ax) {
                call(0x09AA, 0x2883);
                call(0x28D2, 0x2886);
                call(0x28AF, 0x2889);
                break;
            }
            g.ax = (uint16_t)(g.ax + 0x10);
            if (!(g.ax & 0x8000))
                call(0x09AA, 0x2878);
            call(0x28D2, 0x287B);
            call(0x28AF, 0x287E);
        }
    }
    /* 2889 */
    WB(0x7146, 0);
    set_al(RB(0x7054));
    if (al() & 0x80) {
        set_al((RB(0x5A72) & 0x80) ? 0 : 0xFF);
        WB(0x725B, al());
        call(0x09C6, 0x28A6);
        call(0x2953, 0x28A9);
        call(0x0416, 0x28AC);
        return E_241D;
    }
    set_al((RB(0x5A72) & 0x80) ? 0xFF : 0);
    WB(0x725B, al());
    call(0x09C6, 0x28CF);
    return E_2405;
}

/* 25D2: call bx, the handler of the key in AL. */
static enum entry handler(uint16_t bx)
{
    push(0x25D4);
    switch (bx) {
    case 0x2706: return two_player();
    case 0x273B: return compute();
    case 0x036F: return easy();
    case 0x0378: return next_level();
    case 0x278D: return take_back();
    case 0x270E: return setup_mode();
    case 0x2654: return setup_clear();
    case 0x266F: return setup_colour();
    case 0x267A: return setup_done();
    case 0x2621: return setup_piece();
    }
    psion_fault(bx, "key handler not supported");
    return E_2591;
}

/* 25C2: the key in AL looked up in the key table at DI (3 bytes an entry:
 * the key, its handler). */
static int dispatch(uint16_t di)
{
    for (;;) {
        di = (uint16_t)(di + 3);
        set_bl(RB(di));
        if (!(uint8_t)g.bx) {
            g.di = di;
            call(0x09CA, 0x25EB);
            return loop(E_2594);
        }
        cmp8(al(), (uint8_t)g.bx);
        g.bx = RW(di + 1);
        if (g.zf) {
            g.di = di;
            return loop(handler(g.bx));
        }
    }
}

/* 25AC: what the input loop does with what 055C returned. */
static int input_done(void)
{
    if (g.zf)
        return loop(E_2597);
    if (g.sf)
        return loop(E_2606);
    uint16_t di = 0x067F;
    if (RB(0x5A6A) & 0x80) {
        WB(0x7262, RB(0x7262) & 0x80);
        di = 0x0691;
    }
    return dispatch(di);
}

/* The game loop, from the label e on, until Psion waits for a key or is
 * about to search. Returns the state (PSION_GAME_...). */
static int loop(enum entry e)
{
    switch (e) {
    case E_START: goto L23B5;
    case E_NEW: goto L23D1;
    case E_23FA: goto L23FA;
    case E_2405: goto L2405;
    case E_240B: goto L240B;
    case E_241D: goto L241D;
    case E_24A6: goto L24A6;
    case E_244D: goto L244D;
    case E_2591: goto L2591;
    case E_2594: goto L2594;
    case E_2597: goto L2597;
    case E_25ED: goto L25ED;
    case E_2606: goto L2606;
    case E_25D4: goto L25D4;
    }
L23B5:
    /* A game: the tables at 5ABA.., the evaluation's, level 3. */
    for (g.cx = 0xC6, g.di = 0x5ABA; g.cx; g.cx--) {
        WW(g.di, 0xFFFF);
        g.di = (uint16_t)(g.di + 2);
    }
    g.ax = 0xFFFF;
    call(0x361C, 0x23C3);
    WB(0x725A, 3);
    call(0x28FC, 0x23CB);
    call(0x33D9, 0x23CE);
    call(0x04C7, 0x23D1);
L23D1:
    /* A new game: the start position. */
    call(0x33D9, 0x23D4);
    call(0x0E84, 0x23D7);
    set_al(RB(0x7259) | RB(0x7262));
    flags8(al());
    WB(0x725C, al());
    call(0x0AFE, 0x23E4);
    WW(0x7076, 2);
    WW(0x7078, 0x9074);
    WW(0x9074, 0);
    WW(0x9076, 0);
    g.ax = 0;
    zero_flags();
    g.di = 0x9078;
    WB(0x725B, 0);
    call(0x0D6C, 0x23FA);
L23FA:
    call(0x09C6, 0x23FD);
    call(0x2937, 0x2400);
    set_al(0);
    WB(0x5A73, 0);
L2405:
    call(0x2953, 0x2408);
    call(0x0416, 0x240B);
L240B:
    /* A move has been played. */
    call(0x0494, 0x240E);
L240E:
    call(0x0BC3, 0x2411);
    WW(0x70A4, 0);
    WW(0x7152, 0);
    g.ax = 0xFFFF;
    g.zf = 0;
    g.sf = 1;
    g.pf = 1;
    WW(0x7E74, 0xFFFF);
L241D:
    call(0x0907, 0x2420);
    stack_reset();
    call(0x41A1, 0x2426);
    if (g.zf) {
        /* A draw by repetition (or the 50 moves). */
        set_al(0xFF);
        goto L2498;
    }
    {
        /* Whose turn: Psion's if the side to move (5A72) is not the
         * user's (725B), unless in two-player mode (7262 = 80). */
        set_al(RB(0x5A72));
        uint16_t t = g.ax;
        g.ax = g.bx;
        g.bx = t;
        set_al(RB(0x725B) ^ (uint8_t)g.bx);
        flags8(al());
        int user = !g.sf;
        set_al(RB(0x7262));
        if (user)
            goto L24AD;
        flags8(al());
        if (g.sf)
            goto L24A6;
    }
    /* Psion's turn. */
    WB(0x5A7E, 0x46);
    set_al(0xFF);
    WB(0x5A6B, 0xFF);
    WB(0x713F, 0xFF);
    call(0x0974, 0x244A);
    return PSION_GAME_SEARCH;
L244D:
    /* The search has returned: Psion plays its move (SI its entry). */
    if (g.zf)
        goto L247A;
    g.ax = 0;
    zero_flags();
    WB(0x713F, 0);
    WW(0x7C78, 0);
    WW(0x7C7A, 0);
    g.di = 0x7C7C;
    g.si = (uint16_t)(g.si - 0x1FC);
    for (g.cx = 0xFE; g.cx; g.cx--) {
        WW(g.di, RW(g.si));
        g.di = (uint16_t)(g.di + 2);
        g.si = (uint16_t)(g.si + 2);
    }
    call(0x0981, 0x2465);
    g.dx = RW(g.si);
    call(0x1C5C, 0x246A);
    call(0x28D2, 0x246D);
    WW(g.di, g.ax);
    g.dx = RW(g.si);
    call(0x0C26, 0x2474);
    goto L241D;
L247A:
    /* No move. */
    if (!(RB(0x5A67) & 3)) {
        call(0x0B01, 0x2488);
        WB(0x725B, ~RB(0x725B));
        goto L240E;
    }
    set_al(0x82);
    goto L2490;
L248E:
    /* The user has no legal move: mate (80) or stalemate (81). */
    set_al(0x80);
L2490:
    if (!(RB(0x5A71) & 0x80))
        g.ax++;
L2498:
    /* The game is over. */
    WB(0x5A6A, al());
    WB(0x5A6B, 0);
    call(0x0BC3, 0x24A3);
    goto L2591;
L24A6:
    WB(0x725B, ~RB(0x725B));
    goto L240B;
L24AD:
    set_al(al() & 0x7F);
    if (al())
        goto L24A6;
    /* The user's turn: the legal moves (list at 7C32), then the move
     * expected (70A4) or the book's: the hint (7C34). */
    WB(0x5A6B, 0);
    call(0x095A, 0x24B9);
    WW(0x7078, 0x7C32);
    call(0x30B0, 0x24C2);
    WW(0x7078, 0x9074);
    g.di = RW(0x7264);
    push(RW(g.di));
    push(g.di);
    if (psion_lifted_call_res(0x0D8C, 0x24D2, &g) != 0x24D2)
        psion_fault(0x24CF, "the root list returned elsewhere");
    WW(0x5A7C, 0);
    WB(0x713F, 1);
    g.di = pop();
    WW(g.di, pop());
    if (g.zf)
        goto L248E;
    g.dx = RW(0x70A4);
    push(g.si);
    for (;;) {
        g.si = (uint16_t)(g.si - 4);
        g.cx = RW(g.si);
        if (!g.cx)
            goto L2547;
        if (g.cx == g.dx)
            break;
    }
    if (!RB(0x725A))
        goto L2547;
    if ((RB(0x725A) & 0x80) || RB(0x725E))
        goto L254F;
    psion_fault(0x2502, "Psion's pondering (easy mode off) is not supported");
L2547:
    g.si = pop();
    call(0x4249, 0x254B);
    g.dx = RW(g.si - 4);
    push(g.si);
L254F:
    g.si = pop();
    WW(0x7C34, g.dx);
    goto L2597;
L2591:
    call(0x09D0, 0x2594);
L2594:
    call(0x04CD, 0x2597);
L2597:
    /* The input loop: the next key. */
    set_al(RB(0x5A6A));
    flags8(al());
    if (g.sf)
        return game_over_wait();
    if (!g.zf)
        goto L25ED;
    WW(0x714E, RW(0x714E) + 1);
    push(0x25AC);
    return PSION_GAME_INPUT;
L25ED:
    WB(0x713F, 0);
    push(0x25F5);
    return PSION_GAME_SETUP;
L2606:
    /* A move typed (DI its entry). */
    g.si = g.di;
    g.dx = RW(g.si);
    call(0x1C5C, 0x260D);
    call(0x0987, 0x2610);
    call(0x2974, 0x2614);
    call(0x28D2, 0x2617);
    WW(g.di, g.ax);
    g.dx = RW(g.si);
    call(0x0C26, 0x261E);
    goto L240B;
L25D4:
    /* After a key's handler: what to show. */
    flags8(al());
    if (g.sf) {
        if (g.pf)
            call(0x09C6, 0x25DD);
        goto L2591;
    }
    if (g.zf)
        goto L2594;
    if (g.pf)
        call(0x09CA, 0x25EB);
    else
        call(0x09C6, 0x25E6);
    goto L2594;
}

/* The key at the poll where the loop waits. */
static int key(uint8_t k)
{
    enum input in;
    switch (state) {
    case PSION_GAME_INPUT:
        in = input(k);
        if (in == IN_NEW)
            return state = loop(E_NEW);
        if (in == IN_PROMPT)
            return state = PSION_GAME_PROMOTION;
        return state = input_done();
    case PSION_GAME_SETUP:
        in = input(k);
        if (in == IN_NEW)
            return state = loop(E_NEW);
        /* 25F5 */
        if (g.zf)
            return state = loop(E_25ED);
        WB(0x5A6A, 3);
        g.di = 0x06BC;
        if (!g.sf)
            return state = dispatch(g.di);
        g.bx = 0x2621;
        return state = loop(handler(g.bx));
    case PSION_GAME_OVER:
        in = input(k);
        if (in == IN_NEW)
            return state = loop(E_NEW);
        /* 0D66 .. 0D48, back to 25A1 */
        g.cx = pop();
        pop();
        g.cx = pop();
        set_ah(0);
        push(g.ax);
        call(0x2953, 0x0D42);
        call(0x0416, 0x0D45);
        g.ax = pop();
        g.cf = 0;
        g.zf = g.ax == 0;
        g.sf = g.ax >> 15;
        g.pf = psion_parity[(uint8_t)g.ax];
        pop();
        return state = input_done();
    case PSION_GAME_PROMOTION:
        /* 075C: the piece. */
        g.ax = k;
        g.df = 0;
        flags8(k);
        if (k == RB(0x405A)) {
            flags8(al());
        } else {
            push(0x076E);
            if (key_at_once())
                return state = loop(E_NEW);
            pop();
        }
        g.dx = pop();
        g.dx = pop();
        g.bx = pop();
        WB(g.bx, (uint8_t)(g.dx >> 8));
        WW(0x5A7C, pop());
        g.dx = pop();
        g.di = 0x035F;
        for (;;) {
            g.di++;
            set_bl(RB(g.di));
            if (!(uint8_t)g.bx || al() == (uint8_t)g.bx)
                break;
        }
        set_al(RB(g.di + 4));
        g.di = g.dx;
        for (;;) {
            g.bx = RW(g.di);
            set_bh((uint8_t)(((g.bx >> 8) & 0xEE) | al()));
            if (g.bx == RW(g.di))
                break;
            g.di = (uint16_t)(g.di - 4);
        }
        g.dx = g.di;
        pop();
        in = move_found();
        pop();
        return state = input_done();
    }
    return state;
}

int psion_game_start(void)
{
    struct psion_regs z = {0};
    g = z;
    /* SP and BP as start-up leaves them at 0368. */
    g.sp = 0x988A;
    g.bp = 0x988C;
    return state = loop(E_START);
}

int psion_game_state(void)
{
    return state;
}

/* A command key, where the loop waits for one (`when`: a mask of the
 * states, 1 << PSION_GAME_...). */
static int command(uint8_t k, unsigned when)
{
    if (!(when & 1u << state))
        return state;
    return key(k);
}

#define PLAYING (1u << PSION_GAME_INPUT | 1u << PSION_GAME_OVER)
#define SETTING_UP (1u << PSION_GAME_SETUP)

int psion_game_new(void) { return command('$', PLAYING | SETTING_UP); }
int psion_game_two_player(void) { return command('2', PLAYING); }
int psion_game_compute(void) { return command('C', PLAYING); }
int psion_game_easy(void) { return command('E', PLAYING); }
int psion_game_next_level(void) { return command('L', PLAYING | SETTING_UP); }
int psion_game_take_back(void) { return command('T', PLAYING); }
int psion_game_setup_mode(void) { return command(KEY_F3, PLAYING | SETTING_UP); }
int psion_game_setup_clear(void) { return command('E', SETTING_UP); }
int psion_game_setup_colour(void) { return command('C', SETTING_UP); }
int psion_game_promote(uint8_t piece)
{
    return command(piece, 1u << PSION_GAME_PROMOTION);
}

int psion_game_enter(int square)
{
    if (state != PSION_GAME_INPUT)
        return state;
    WB(0x0352, square);
    return key(KEY_ENTER);
}

int psion_game_setup_put(int square, uint8_t piece)
{
    if (state != PSION_GAME_SETUP)
        return state;
    WB(0x0352, square);
    return key(piece);
}

int psion_game_search(void)
{
    if (state != PSION_GAME_SEARCH)
        return state;
    uint32_t res = psion_lifted_call_res(0x0FFD, 0x244D, &g);
    if (res != 0x244D) {
        char buf[64];
        snprintf(buf, sizeof buf, "the search returned to %05X", (unsigned)res);
        psion_fault(0x244A, buf);
    }
    return state = PSION_GAME_SEARCHED;
}

int psion_game_play(void)
{
    if (state != PSION_GAME_SEARCHED)
        return state;
    return state = loop(E_244D);
}

void psion_game_clock_tick(void)
{
    /* As the timer interrupt: on the engine's stack below SP, with all
     * registers kept (the handler at 00E1 saves them). In the port it
     * comes at a keyboard poll of the search: SP is the search's there
     * (the registers the search works on are g). */
    struct psion_regs t = g;
    psion_engine_call(0x0B7B, &t);
}
