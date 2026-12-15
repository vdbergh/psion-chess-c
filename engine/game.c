/* Richard Lang's game loop (Psion Chess 2.13), rewritten by hand from the
 * lifted code (tools/lift.py): what Psion does between its searches.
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
 *   0632, 0B7B  during a search: the keyboard poll (MOVE-NOW), the clock
 *
 * Psion's user interface is not here: there is no keyboard, and the
 * places where Lang's code polls it for a key are where these functions
 * return to the caller (the adapter), which gives the next key by
 * calling the function for it. Everything else the loop does, it does as
 * in Lang's code, with the routines it calls: those with Lang's
 * registers (the routines rewritten by hand that keep them: make, the
 * evaluation, the move generator, the search and the helpers), and the
 * readable C ones (the board's set-up, the book, what is shown:
 * engine/board.c, book.c, display.c). Its memory is what Lang's code
 * leaves, but for the dead stack below SP (the C routines push nothing),
 * with the adapter giving the same keys at the same places as it did
 * through Psion's keyboard poll (see docs/harness.md). It keeps Lang's
 * registers (g) where the routines it calls take them.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#include <stdio.h>
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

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
enum label { E_START, E_NEW, E_23FA, E_2405, E_240B, E_241D, E_24A6,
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

/* call entry (returning to ret in Lang's code): a routine of Lang's that
 * still takes his registers. */
static void call(uint16_t entry, uint16_t ret)
{
    uint32_t res;
    (void)ret;
    switch (entry) {
    case 0x0D49: res = psion_clear_copy_square(&g); break;
    case 0x0D74: res = psion_square_board(&g); break;
    case 0x0D80: res = psion_square_64(&g); break;
    case 0x0E84: res = psion_time_used(&g); break;
    case 0x1B1D: res = psion_gives_check(&g); break;
    case 0x1C5C:
#ifdef PSION_TRACE
        psion_trace(0x1C5C, &g);
#endif
        res = psion_make(&g);
        break;
    case 0x28D2: res = psion_next_ply(&g); break;
    case 0x28FC: res = psion_square_tables(&g); break;
    case 0x2937: res = psion_search_start(&g); break;
    case 0x2953: res = psion_copy_board_5A00(&g); break;
    case 0x2974: res = psion_evaluate(&g); break;
    case 0x30B0: res = psion_gen_moves(&g); break;
    case 0x361C: res = psion_piece_values_plain(&g); break;
    case 0x41A1: res = psion_repetition_twice(&g); break;
    default: res = 0;
    }
    if (res != HAND_RET)
        psion_fault(entry, "routine called from the game loop returned elsewhere");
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

static int loop(enum label e);

/* 0CF3, the wait at the end of a game, from its call (at 259E) to its
 * first keyboard poll: the king that lost (both at a stalemate or a
 * draw) is taken off the board shown, which is put back when a key
 * comes. */
static int game_over_wait(void)
{
    push(0x25A1);
    g.cx = 0x10;
    push(g.cx);
    uint8_t mode = STATE->mode;  /* ror al,1: CF the low bit */
    set_al((uint8_t)SQUARE_OF(0, 15));      /* the kings' squares */
    if (mode & 1) {
        call(0x0D49, 0x0D04);
        set_al((uint8_t)SQUARE_OF(1, 15));
    } else if (STATE->side & 0x80) {
        set_al((uint8_t)SQUARE_OF(1, 15));
    }
    call(0x0D49, 0x0D13);
    show_board();
    /* 0D55: a pause (713F = 0 all the while), then the poll (055C). */
    push(0x0D19);
    g.cx = 0x13;
    push(g.cx);
    VARS->clock_on = 0;
    g.cx = 0;
    push(0x0D66);
    return PSION_GAME_OVER;
}

/* 0861: the keys that act at once. Of these only '$' (403C, a new game:
 * 08DC, which goes on at 23D1) is used; returns 1 for it. Else the
 * flags are those of the last comparison. */
static int key_at_once(void)
{
    if (psion_text_in_use) {
        push(g.ax);
        clear_text();
        g.ax = pop();
    }
    uint8_t k = al();
    if (k == RB(0x403C)) {
        /* 08DC: a new game. */
        GAME->two_player = (uint8_t)(GAME->two_player & 0x80);
        g.ax = 0;
        uint8_t searching = STATE->own_search;
        if (searching) {
            g.di = GAME->history_end;
            if (!(searching & 0x80))
                g.di = (uint16_t)(g.di - 2);
            set_hist16(g.di, g.ax);
            g.di = (uint16_t)(g.di + 2);
        }
        if (g.ax != GAME->start_ply)
            set_hist16(0x7276, g.ax);
        VARS->replay = (uint8_t)(al());
        g.ax++;
        DISPLAY->redraw = al();
        return 1;
    }
    if (k == RB(0x4039)) {
        uint8_t mode = STATE->mode;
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
    clear_text();
    set_al(0x0A);
    show_message(al());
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
    push(STATE->search_time);
    push(g.ax);
    unselect();
    clear_text();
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
    set_al(mem8(g.di));
    set_ah(mem8(g.bx));
    set_al((uint8_t)((al() & 0x80) | 0x08));
    set_mem8(g.bx, al());
    push(g.bx);
    push(g.ax);
    show_board();
    g.dx = 0x10 - 1;
    push(g.dx);
    set_al(0x0B);               /* PROMOTE TO Q,R,B,N ? */
    show_message(al());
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
    if (STATE->mode)
        return none();
    set_al(DISPLAY->cursor);
    if (al() & 0xC0)
        return none();
    call(0x0D74, 0x05B0);
    set_ah(VARS->chosen);
    if (!ah()) {
        /* 0614: a from-square: a legal move from it? */
        g.di = 0x7C32;
        for (;;) {
            g.di = (uint16_t)(g.di - 4);
            g.bx = (uint16_t)(0xEEEE & ml16(g.di));
            if (!g.bx)
                return illegal();
            if (al() == (uint8_t)(g.bx >> 8))
                break;
        }
        g.ax++;
        VARS->chosen = (uint8_t)(al());
        host(0x3542);
        return none();
    }
    g.ax &= 0xEEEE;
    g.dx = 0;
    g.di = 0x7C32;
    for (;;) {
        g.di = (uint16_t)(g.di - 4);
        g.bx = (uint16_t)(0xEEEE & ml16(g.di));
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
            unselect();
            g.ax = pop();
            push(g.ax);
            call(0x0D80, 0x05DB);
            g.bx = 0;
            host(0x3536);
            g.ax = pop();
            if (al() != ah()) {
                g.ax++;
                VARS->chosen = (uint8_t)(al());
                host(0x3542);
            }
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
    uint8_t mode = STATE->mode;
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
                set_al(DISPLAY->cursor);
                if (al() & 0xC0) {
                    g.ax = pop();
                    in = none();
                    break;
                }
                call(0x0D74, 0x058B);
                STATE->entry_move = (uint16_t)((STATE->entry_move & 0xFF00) | al());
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
static enum label two_player(void)
{
    GAME->two_player = 0x80;
    set_al(0x81);
    pop();
    return E_25D4;
}

/* 273B, 'C': Psion moves for the side to move. */
static enum label compute(void)
{
    set_al(0);
    GAME->two_player = 0;
    GAME->shown = 0xFF;
    return E_24A6;
}

/* 038C, the end of 036F and 0378. */
static enum label level_shown(void)
{
    set_al(0x81);
    g.cx = GAME->ply;
    if (g.cx)
        GAME->shown = (uint8_t)(al());
    pop();
    return E_25D4;
}

/* 036F, 'E': easy mode (no pondering) on or off. (Its je jumps on the
 * flags of the key table's comparison: always.) */
static enum label easy(void)
{
    GAME->easy = (uint8_t)(~GAME->easy);
    return level_shown();
}

/* 0378, 'L': the next level. */
static enum label next_level(void)
{
    set_al(GAME->level);
    if (al() & 0x80) {
        set_al((uint8_t)(al() + 4));
        if (al() == 0xA0)
            set_al(0);
    } else {
        g.ax++;
        if (al() > 0x0D)
            set_al(0x80);
    }
    GAME->level = (uint8_t)(al());
    call(0x0E84, 0x038C);
    return level_shown();
}

/* 270E, F3: set-up mode. */
static enum label setup_mode(void)
{
    clear_line();
    unselect();
    GAME->shown = 2;
    g.ax = STATE->side;
    COUNTS->style = al();
    COUNTS->changed = ah();
    STATE->mode = 3;
    show_status();
    g.ax = 0;
    zero_flags();
    pop();
    return E_25D4;
}

/* 265E: the board has been changed in set-up mode. */
static enum label setup_changed(void)
{
    COUNTS->changed = 3;
    show_board();
    STATE->mode = 3;
    set_al(0x80);
    pop();
    return E_25D4;
}

/* 2654, 'E' in set-up mode: an empty board. */
static enum label setup_clear(void)
{
    g.di = 0x5A00;
    g.ax = 0;
    for (g.cx = 0x20; g.cx; g.cx--) {
        set_mem16(g.di, 0);
        g.di = (uint16_t)(g.di + 2);
    }
    return setup_changed();
}

/* 266F, 'C' in set-up mode: the other colour. */
static enum label setup_colour(void)
{
    COUNTS->style = (uint8_t)(~COUNTS->style);
    GAME->user = (uint8_t)(~GAME->user);
    set_al(0x81);
    pop();
    return E_25D4;
}

/* 2621: a piece's letter in set-up mode (AL), for the square in 5A80. */
static enum label setup_piece(void)
{
    g.di = 0x06DD;
    for (;;) {
        g.di++;
        g.dx = (uint16_t)((g.dx & 0xFF00) | RB(g.di));
        if (!(uint8_t)g.dx)
            break;
        if (al() == (uint8_t)g.dx) {
            uint8_t v = (uint8_t)((COUNTS->style & 0x80) + RB(g.di + 7));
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
    int8_t s = (int8_t)(uint8_t)STATE->entry_move;
    s = (int8_t)(s >> 1);
    set_ah((uint8_t)(7 & s));
    s = (int8_t)(s >> 1);
    set_al((uint8_t)((uint8_t)(s & 0x38) + ah()));
    g.bx = 0x5A00;
    set_bl((uint8_t)(g.bx + al()));
    set_mem8(g.bx, (uint8_t)g.dx);
    return setup_changed();
}

/* 26E0: ILLEGAL POSITION (set-up mode 1), and the input loop again. */
static enum label illegal_position(void)
{
    set_al(1);
    COUNTS->changed = 1;
    STATE->mode = 1;
    stack_reset();
    return E_2591;
}

/* 267A, F3 (or Esc) in set-up mode: back to the game, with the position
 * set up if it was changed. */
static enum label setup_done(void)
{
    g.ax = (uint16_t)(COUNTS->style | COUNTS->changed << 8);
    if (!ah() && !((al() ^ STATE->side) & 0x80)) {
        STATE->mode = 0;
        return E_2405;
    }
    STATE->mode = 0;
    g.ax = (uint16_t)(COUNTS->style | COUNTS->changed << 8);
    GAME->user = (uint8_t)(al());
    STATE->side = (uint8_t)(al());
    g.ax = (al() & 0x80) ? 0x15 : 0x14;
    GAME->ply = (uint16_t)(g.ax);
    if (!setup_board())
        return illegal_position();
    g.si = 0x5A6E;                      /* the move made last, cleared */
    g.ax = 0;
    STATE->last_move = 0;
    STATE->last_checker = STATE->last_flags = 0;
    call(0x1B1D, 0x26BE);
    set_al(STATE->last_flags);
    if (al() & 0x80)
        return illegal_position();      /* the side not to move in check */
    g.ax = 0;
    set_hist16(0x7276, 0);
    STATE->last_move = 0;
    STATE->last_checker = STATE->last_flags = 0;
    STATE->side = (uint8_t)(~STATE->side);
    call(0x1B1D, 0x26D6);
    STATE->side = (uint8_t)(~STATE->side);
    call(0x0E84, 0x26DD);
    return E_23FA;
}

/* 28AF: a move played again, recorded in the game (0C26) when the replay
 * says so (7054: 0 or 2). */
static void replayed(void)
{
    uint8_t how = COUNTS->style;
    if (how == 0 || how == 2) {
        g.dx = hist16(g.si);
        record_move(g.si, g.dx);
    }
}

/* 278D, 'T': take back a move: the game is played again from its start
 * (7216) up to the move before the last. */
static enum label take_back(void)
{
    g.dx = (uint16_t)((g.dx & 0xFF00) | 1);
    g.di = (uint16_t)(GAME->history_end - 2);
    g.ax = (uint16_t)(hist16(g.di) + 1);
    if (!g.ax) {
        /* 278A: no move to take back. */
        set_al(2);
        pop();
        return E_25D4;
    }
    GAME->shown = 2;
    STATE->takeback_end = (uint16_t)(g.di);
    COUNTS->style = (uint8_t)((uint8_t)g.dx);
    STATE->mode = 0;
    g.ax = 0x7276;
    GAME->history_end = (uint16_t)(g.ax);
    g.ax = (uint16_t)(g.ax - g.di);
    push(g.ax);
    g.di = 0x5A00;
    g.si = 0x7216;
    for (g.cx = 0x20; g.cx; g.cx--) {
        set_mem16(g.di, mem16(g.si));
        g.di = (uint16_t)(g.di + 2);
        g.si = (uint16_t)(g.si + 2);
    }
    GAME->ply = (uint16_t)(GAME->start_ply);
    STATE->side = (uint8_t)(GAME->start_side);
    g.ax = 0;
    STATE->reversible = 0;
    g.di = 0x5A6E;
    push(g.di);
    STATE->last_move = 0;
    STATE->last_checker = STATE->last_flags = 0;
    g.di = 0x5A72;
    if (!setup_board())
        return illegal_position();
    g.si = pop();
    STATE->side = (uint8_t)(~STATE->side);
    call(0x1B1D, 0x27E5);
    STATE->side = (uint8_t)(~STATE->side);
    g.ax = pop();
    if (!g.ax) {
        unselect();
    } else {
        unselect();
        for (;;) {
            /* 280C: the next move of the game. */
            VARS->clock_on = 0;
            g.si = GAME->history_end;
            g.ax = hist16(g.si);
            g.si = (uint16_t)(g.si + 2);
            set_al(al() & 0xEF);
            stack_reset();
            if (!COUNTS->style)
                psion_fault(0x281B, "replay with the keyboard not supported");
            g.si = 0x5A80;              /* the game loop's entry */
            STATE->entry_move = g.ax;
            g.dx = g.ax;
            g.ax = 0;
            STATE->entry_info = 0;
            call(0x1C5C, 0x2858);
            call(0x1B1D, 0x285B);
            g.ax = (uint16_t)(GAME->history_end + 2 - STATE->takeback_end);
            if (!g.ax) {
                call(0x28D2, 0x2886);
                replayed();
                break;
            }
            g.ax = (uint16_t)(g.ax + 0x10);
            call(0x28D2, 0x287B);
            replayed();
        }
    }
    /* 2889 */
    VARS->replay = 0;
    set_al(COUNTS->style);
    if (al() & 0x80) {
        set_al((STATE->side & 0x80) ? 0 : 0xFF);
        GAME->user = (uint8_t)(al());
        call(0x2953, 0x28A9);
        show_board();
        return E_241D;
    }
    set_al((STATE->side & 0x80) ? 0xFF : 0);
    GAME->user = (uint8_t)(al());
    return E_2405;
}

/* 25D2: call bx, the handler of the key in AL. */
static enum label handler(uint16_t bx)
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
    if (STATE->mode & 0x80) {
        GAME->two_player = (uint8_t)(GAME->two_player & 0x80);
        di = 0x0691;
    }
    return dispatch(di);
}

/* The game loop, from the label e on, until Psion waits for a key or is
 * about to search. Returns the state (PSION_GAME_...). */
static int loop(enum label e)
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
    for (int sq = -GUARD; sq < 0x100 + GUARD; sq += 2)
        set_cell(sq, 0xFFFF);           /* the board, all off */
    g.cx = 0;
    g.di = 0x5C46;
    g.ax = 0xFFFF;
    call(0x361C, 0x23C3);
    GAME->level = 3;
    call(0x28FC, 0x23CB);
    if (!new_board())
        goto L26E0;
L23D1:
    /* A new game: the start position. */
    if (!new_board())
        goto L26E0;
    call(0x0E84, 0x23D7);
    set_al(GAME->analysis | GAME->two_player);
    flags8(al());
    GAME->shown = (uint8_t)(al());
    set_ply_word(2);
    LIST_BASE(2) = 0x9074;
    set_ml16(0x9074, 0);
    set_ml16(0x9076, 0);
    g.ax = 0;
    zero_flags();
    g.di = 0x9078;
    GAME->user = 0;
L23FA:
    call(0x2937, 0x2400);
    set_al(0);
    STATE->reversible = 0;
L2405:
    call(0x2953, 0x2408);
    show_board();
L240B:
    /* A move has been played. */
    clear_line();
L240E:
    unselect();
    LINE(2)[1] = 0;
    VARS->shown_line[0] = 0;
    g.ax = 0xFFFF;
    g.zf = 0;
    g.sf = 1;
    g.pf = 1;
    set_ml16(0x7E74, 0xFFFF);
L241D:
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
        set_al(STATE->side);
        uint16_t t = g.ax;
        g.ax = g.bx;
        g.bx = t;
        set_al(GAME->user ^ (uint8_t)g.bx);
        flags8(al());
        int user = !g.sf;
        set_al(GAME->two_player);
        if (user)
            goto L24AD;
        flags8(al());
        if (g.sf)
            goto L24A6;
    }
    /* Psion's turn. */
    STATE->unused_5a7e = 0x46;
    set_al(0xFF);
    STATE->own_search = 0xFF;
    VARS->clock_on = 0xFF;
    show_thinking();
    return PSION_GAME_SEARCH;
L244D:
    /* The search has returned: Psion plays its move (SI its entry). */
    if (g.zf)
        goto L247A;
    g.ax = 0;
    zero_flags();
    VARS->clock_on = 0;
    set_ml16(0x7C78, 0);
    set_ml16(0x7C7A, 0);
    g.di = 0x7C7C;
    g.si = (uint16_t)(g.si - 0x1FC);
    for (g.cx = 0xFE; g.cx; g.cx--) {
        set_ml16(g.di, ml16(g.si));
        g.di = (uint16_t)(g.di + 2);
        g.si = (uint16_t)(g.si + 2);
    }
    g.dx = ml16(g.si);
    call(0x1C5C, 0x246A);
    call(0x28D2, 0x246D);
    set_hist16(g.di, g.ax);
    g.dx = ml16(g.si);
    record_move(g.si, g.dx);
    goto L241D;
L247A:
    /* No move. */
    if (!(STATE->step & 3)) {
        show_message_0C();
        GAME->user = (uint8_t)(~GAME->user);
        goto L240E;
    }
    set_al(0x82);
    goto L2490;
L248E:
    /* The user has no legal move: mate (80) or stalemate (81). */
    set_al(0x80);
L2490:
    if (!(STATE->last_flags & 0x80))
        g.ax++;
L2498:
    /* The game is over. */
    STATE->mode = (uint8_t)(al());
    STATE->own_search = 0;
    unselect();
    goto L2591;
L24A6:
    GAME->user = (uint8_t)(~GAME->user);
    goto L240B;
L24AD:
    set_al(al() & 0x7F);
    if (al())
        goto L24A6;
    /* The user's turn: the legal moves (list at 7C32), then the move
     * expected (70A4) or the book's: the hint (7C34). */
    STATE->own_search = 0;
    show_status();
    LIST_BASE(2) = 0x7C32;
    call(0x30B0, 0x24C2);
    LIST_BASE(2) = 0x9074;
    g.di = GAME->history_end;
    push(hist16(g.di));
    push(g.di);
    /* 0D8C: the root moves scored (0D92, with 1633 for the root's ply). */
    g.ax = 0x1633;
    PLY_ROUTINE(2) = g.ax;
    if (psion_subsearch(&g) != HAND_RET)
        psion_fault(0x24CF, "the root list returned elsewhere");
    set_search_time(0);
    VARS->clock_on = 1;
    g.di = pop();
    set_hist16(g.di, pop());
    if (g.zf)
        goto L248E;
    g.dx = LINE(2)[1];
    push(g.si);
    for (;;) {
        g.si = (uint16_t)(g.si - 4);
        g.cx = ml16(g.si);
        if (!g.cx)
            goto L2547;
        if (g.cx == g.dx)
            break;
    }
    if (!GAME->level)
        goto L2547;
    if ((GAME->level & 0x80) || GAME->easy)
        goto L254F;
    psion_fault(0x2502, "Psion's pondering (easy mode off) is not supported");
L2547:
    g.si = pop();
    book_move(g.si);
    g.dx = ml16(g.si - 4);
    push(g.si);
L254F:
    g.si = pop();
    set_ml16(0x7C34, g.dx);
    goto L2597;
L26E0:
    illegal_position();
L2591:
L2594:
    show_status();
L2597:
    /* The input loop: the next key. */
    set_al(STATE->mode);
    flags8(al());
    if (g.sf)
        return game_over_wait();
    if (!g.zf)
        goto L25ED;
    VARS->random = (uint16_t)(VARS->random + 1);
    push(0x25AC);
    return PSION_GAME_INPUT;
L25ED:
    VARS->clock_on = 0;
    push(0x25F5);
    return PSION_GAME_SETUP;
L2606:
    /* A move typed (DI its entry). */
    g.si = g.di;
    g.dx = ml16(g.si);
    call(0x1C5C, 0x260D);
    move_typed();
    call(0x2974, 0x2614);
    call(0x28D2, 0x2617);
    set_hist16(g.di, g.ax);
    g.dx = ml16(g.si);
    record_move(g.si, g.dx);
    goto L240B;
L25D4:
    /* After a key's handler: AL said what to show (only the drawing
     * differs). */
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
        STATE->mode = 3;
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
        show_board();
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
        set_mem8(g.bx, (uint8_t)(g.dx >> 8));
        set_search_time(pop());
        g.dx = pop();
        g.di = 0x035F;
        for (;;) {
            g.di++;
            set_bl(RB(g.di));
            if (!(uint8_t)g.bx || al() == (uint8_t)g.bx)
                break;
        }
        set_al(RB(g.di + 4));
        /* 078B: the move with the piece's bits in its from-square, made
         * once from the first of the move's entries; then down the list
         * to the entry that is that move (079B jumps back to the
         * compare, not to the making). */
        g.di = g.dx;
        g.bx = ml16(g.di);
        set_bh((uint8_t)(((g.bx >> 8) & 0xEE) | al()));
        while (g.bx != ml16(g.di))
            g.di = (uint16_t)(g.di - 4);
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
    if (psion_engine_data_offset != 0x0360)
        psion_fault(0x23B5, "engine/data.c does not start at 0360");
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
    DISPLAY->cursor = (uint8_t)square;
    return key(KEY_ENTER);
}

int psion_game_setup_put(int square, uint8_t piece)
{
    if (state != PSION_GAME_SETUP)
        return state;
    DISPLAY->cursor = (uint8_t)square;
    return key(piece);
}

int psion_game_search(void)
{
    if (state != PSION_GAME_SEARCH)
        return state;
    uint32_t res = psion_search_driver(&g);
    if (res != HAND_RET) {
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

uint8_t psion_game_level(void) { return GAME->level; }
void psion_game_set_level(uint8_t level) { GAME->level = (uint8_t)(level); }
int psion_game_easy_on(void) { return GAME->easy != 0; }
int psion_game_two_player_on(void) { return GAME->two_player == 0x80; }
uint16_t psion_game_ply(void) { return GAME->ply; }
uint8_t psion_game_iteration(void) { return STATE->step; }

uint8_t psion_game_square(int file, int rank)
{
    return CELL((7 - rank) * 0x20 + file * 2).piece;
}

void psion_game_add_random(uint16_t n)
{
    VARS->random = (uint16_t)(VARS->random + n);
}

void psion_game_move_now(void)
{
    GAME->two_player = 0;
    STATE->time_up = 1;
}

void psion_game_set_times(uint16_t target, uint16_t limit, uint16_t spent)
{
    STATE->time_normal = (uint16_t)(target);
    STATE->time_most = (uint16_t)(limit);
    VARS->pondered = (uint16_t)(spent);
    STATE->search_time = 0;
}

/* 0B7B, Psion's clock, once per Psion's second (in Psion, from the timer
 * interrupt; it saves all registers): while the clock runs (713F), the
 * time of the search (5A7C) counts up; at a timed level, in Psion's
 * own search, reaching the most time for the move (5A7A) is "time up"
 * (5A6D), unless the iteration's step says not yet (5A67 bit 7) or the
 * level is Infinite. (The rest draws the clock.) */
void psion_game_clock_tick(void)
{
    if (!VARS->clock_on)
        return;
    set_search_time((uint16_t)(STATE->search_time + 1));
    if ((STATE->own_search & 0x80) && STATE->search_time == STATE->time_most &&
        !(STATE->step & 0x80) && GAME->level != 0x0D)
        STATE->time_up = 1;
}

/* 0632: the keyboard poll of the search. The adapter gives only MOVE-NOW
 * (403D, 'M'): no longer two-player mode, and time up (5A6D). Psion's
 * other keys there (the hint, the analysis display; and a move typed
 * while Psion ponders) are not supported. */
void search_keyboard(struct psion_regs *r)
{
    struct psion_regs t = *r;
    if (!psion_host_call(0x35CD, &t))
        psion_fault(0x35CD, "unknown host address");
    uint8_t k = (uint8_t)t.ax;
    if (!k)
        return;
    /* 0861 */
    if (psion_text_in_use)
        clear_text();
    if (k == RB(0x403C) || k == RB(0x4039) || k == RB(0x403A) ||
        k == RB(0x4054) || k == RB(0x4055))
        psion_fault(0x0861, "key not supported in a search");
    if (STATE->time_up)
        return;
    if (!(STATE->own_search & 0x80))
        psion_fault(0x0678, "a key while Psion ponders is not supported");
    if (k == RB(0x4047) || k == RB(0x4051))
        psion_fault(0x064B, "key not supported in a search");
    if (k == RB(0x403D)) {
        GAME->two_player = 0;
        STATE->time_up = 1;
    }
}
