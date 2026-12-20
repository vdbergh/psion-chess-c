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
 * in Lang's code, with the routines it calls (engine/helpers.c, board.c,
 * book.c, display.c and the search). Lang's registers and the machine
 * stack are gone (phase 8, docs/porting/plan.md): what a key comes to is its
 * byte with Lang's zero and sign flags (struct key), and what his code
 * kept on the stack while waiting at the promotion prompt is kept in
 * `prompt`.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#include <stdio.h>
#include <string.h>
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

#define RB(a) psion_ui8(eng, (uint16_t)(a))

/* Psion's keys, as its keyboard routine gives them (5B2C: letters in
 * upper case). */
#define KEY_ENTER 0x1E
#define KEY_F3 0x14

#define state (eng->loop_state)  /* PSION_GAME_... */

/* Where the loop goes on (the labels of Lang's code it jumps to). */
enum label { E_START, E_NEW, E_23FA, E_2405, E_240B, E_241D, E_24A6,
             E_244D, E_2591, E_2594, E_2597, E_25ED, E_2606, E_25D4 };

/* What 055C returns for a key: AL, and the zero and sign flags. */
struct key {
    uint8_t al;
    int zf, sf;
};

static struct key key_of(uint8_t al)
{
    struct key r = { al, al == 0, (al & 0x80) != 0 };
    return r;
}

/* The entry of the move typed (05FD: DI), and of Psion's move with
 * whether the search found one (244D: SI, ZF clear). */
#define typed (eng->typed)
#define psion_entry (eng->entry)
#define psion_found (eng->found)

/* What Lang's code keeps on the stack at the promotion prompt: the first
 * of the move's entries, the time of the search, and the to-square's
 * place in the game's board with the piece that was shown there. */
#define prompt (eng->prompt)

static int loop(struct psion_engine *eng, enum label e);

/* 0CF3, the wait at the end of a game, from its call (at 259E) to its
 * first keyboard poll: the king that lost (both at a stalemate or a
 * draw) is taken off the board shown, which is put back when a key
 * comes. */
static int game_over_wait(struct psion_engine *eng)
{
    uint8_t king = (uint8_t)SQUARE_OF(0, 15);       /* the kings' squares */
    if (STATE->mode & 1) {
        game_board_clear(eng, king);
        king = (uint8_t)SQUARE_OF(1, 15);
    } else if (STATE->side & 0x80) {
        king = (uint8_t)SQUARE_OF(1, 15);
    }
    game_board_clear(eng, king);
    show_board(eng);
    /* 0D55: a pause (713F = 0 all the while), then the poll (055C). */
    VARS->clock_on = 0;
    return PSION_GAME_OVER;
}

/* 0861: the keys that act at once. Of these only '$' (403C, a new game:
 * 08DC, which goes on at 23D1) is used; returns 1 for it. */
static int key_at_once(struct psion_engine *eng, uint8_t k)
{
    if (psion_text_in_use)
        clear_text(eng);
    if (k == RB(0x403C)) {
        /* 08DC: a new game. */
        GAME->two_player = (uint8_t)(GAME->two_player & 0x80);
        uint8_t searching = STATE->own_search;
        if (searching) {
            uint16_t at = GAME->history_end;
            if (!(searching & 0x80))
                at = (uint16_t)(at - 1);
            HIST(at) = 0;
        }
        if (GAME->start_ply != 0)
            HIST(HISTORY_FIRST) = 0;
        VARS->replay = 0;
        DISPLAY->redraw = 1;
        return 1;
    }
    if (k == RB(0x4039)) {
        uint8_t mode = STATE->mode;
        if (mode == 0 || (mode & 0x80))
            psion_fault(0x08CD, "key not supported (quit)");
    }
    if (k == RB(0x403A) || k == RB(0x4054) || k == RB(0x4055))
        psion_fault(0x0861, "key not supported");
    return 0;
}

/* What a key read by 055C comes to: */
enum input { IN_RET,      /* 055C returns (struct key) */
             IN_NEW,      /* a new game ('$') */
             IN_PROMPT }; /* waiting at the promotion prompt */

/* 0596: sub al,al and return. */
static enum input none(struct key *r)
{
    *r = key_of(0);
    return IN_RET;
}

/* 0606: ILLEGAL MOVE */
static enum input illegal(struct psion_engine *eng, struct key *r)
{
    clear_text(eng);
    show_message(eng, 0x0A);
    return none(r);
}

/* 05FD: the move typed found (its entry) or not (0); al the to-square. */
static enum input move_found(struct psion_engine *eng, uint16_t entry, uint8_t al, struct key *r)
{
    if (!entry)
        return illegal(eng, r);
    typed = entry;
    *r = key_of((uint8_t)(al | 0x80));
    return IN_RET;
}

/* 0703, the promotion prompt, from its call (05FA) to its keyboard poll
 * (075C): the pawn is shown as the piece on the square it moves to.
 * first is the first of its entries in the list of moves, move the move
 * (from-square high, to-square low). */
static enum input promotion_prompt(struct psion_engine *eng, uint16_t first, uint16_t move)
{
    prompt.first = first;
    prompt.search_time = STATE->search_time;
    unselect(PSION_SEARCH(eng));
    clear_text(eng);
    int to = square_index((uint8_t)move);
    int from = square_index((uint8_t)(move >> 8));
    prompt.to = to;
    prompt.piece = GAME_BOARD(to);
    GAME_BOARD(to) = (uint8_t)((GAME_BOARD(from) & 0x80) | 0x08);
    show_board(eng);
    show_message(eng, 0x0B);                 /* PROMOTE TO Q,R,B,N ? */
    return IN_PROMPT;
}

/* 0599: Enter, with the cursor on a square: the from-square of a move
 * (kept in 7144, plus 1), or its to-square. */
static enum input enter(struct psion_engine *eng, uint8_t key, struct key *r)
{
    if (key != RB(0x4038)) {
        *r = key_of(key);
        return IN_RET;
    }
    if (STATE->mode)
        return none(r);
    uint8_t cursor = DISPLAY->cursor;
    if (cursor & 0xC0)
        return none(r);
    uint8_t sq = index_square(cursor);
    uint8_t chosen = VARS->chosen;
    if (!chosen) {
        /* 0614: a from-square: a legal move from it? */
        for (uint16_t at = USER_LIST_TOP;;) {
            at = (uint16_t)(at - 4);
            uint16_t m = (uint16_t)(0xEEEE & entry_move(at));
            if (!m)
                return illegal(eng, r);
            if (sq == (uint8_t)(m >> 8))
                break;
        }
        VARS->chosen = (uint8_t)(sq + 1);
        return none(r);
    }
    uint16_t move = (uint16_t)((chosen << 8 | sq) & 0xEEEE);
    uint8_t to = (uint8_t)move, from = (uint8_t)(move >> 8);
    uint16_t first = 0;
    for (uint16_t at = USER_LIST_TOP;;) {
        at = (uint16_t)(at - 4);
        uint16_t m = (uint16_t)(0xEEEE & entry_move(at));
        if (!m)
            return move_found(eng, first, to, r);
        if (move == m) {
            if (first)
                return promotion_prompt(eng, first, move);
            first = at;
            continue;
        }
        if (to == (uint8_t)(m >> 8)) {
            /* 05D2: the square of another piece that can move: that
             * one is chosen instead (or none, if it is the same). */
            unselect(PSION_SEARCH(eng));
            if (to != from)
                VARS->chosen = (uint8_t)(to + 1);
            *r = key_of(0);
            return IN_RET;
        }
    }
}

/* 055C after the keyboard poll, with a key. */
static enum input input(struct psion_engine *eng, uint8_t key, struct key *r)
{
    if (key_at_once(eng, key))
        return IN_NEW;
    uint8_t mode = STATE->mode;
    if (mode & 0x80) {
        *r = key_of(key);
        return IN_RET;
    }
    if (mode == 0)
        return enter(eng, key, r);
    /* 0572: in set-up mode, a piece's letter (or 0: none) puts it on the
     * square of the cursor (5A80); the key comes back with the sign flag
     * set. */
    for (uint16_t at = 0x0358;; at++) {
        uint8_t letter = RB(at);
        if (!letter) {
            *r = key_of(key);
            return IN_RET;
        }
        if (key == letter) {
            uint8_t cursor = DISPLAY->cursor;
            if (cursor & 0xC0)
                return none(r);
            STATE->entry.to = index_square(cursor);
            r->al = key;
            r->zf = 0;
            r->sf = 1;
            return IN_RET;
        }
    }
}

/* The key handlers (the key tables at 0682, 0694 and 06BF). Each is
 * called from 25D2 with the key, and returns where the loop goes on:
 * E_25D4 after its ret, or where it jumps. */

/* 2706, '2': two-player mode (Psion makes no move of its own). */
static enum label two_player(struct psion_searcher *eng)
{
    GAME->two_player = 0x80;
    return E_25D4;
}

/* 273B, 'C': Psion moves for the side to move. */
static enum label compute(struct psion_searcher *eng)
{
    GAME->two_player = 0;
    GAME->shown = 0xFF;
    return E_24A6;
}

/* 038C, the end of 036F and 0378. */
static enum label level_shown(struct psion_searcher *eng)
{
    if (GAME->ply)
        GAME->shown = 0x81;
    return E_25D4;
}

/* 036F, 'E': easy mode (no pondering) on or off. */
static enum label easy(struct psion_searcher *eng)
{
    GAME->easy = (uint8_t)(~GAME->easy);
    return level_shown(PSION_SEARCH(eng));
}

/* 0378, 'L': the next level. */
static enum label next_level(struct psion_searcher *eng)
{
    uint8_t level = GAME->level;
    if (level & 0x80) {
        level = (uint8_t)(level + 4);
        if (level == 0xA0)
            level = 0;
    } else {
        level++;
        if (level > 0x0D)
            level = 0x80;
    }
    GAME->level = level;
    time_used(PSION_SEARCH(eng));
    return level_shown(PSION_SEARCH(eng));
}

/* 270E, F3: set-up mode. */
static enum label setup_mode(struct psion_engine *eng)
{
    clear_line(eng);
    unselect(PSION_SEARCH(eng));
    GAME->shown = 2;
    COUNTS->style = STATE->side;
    COUNTS->changed = 0;
    STATE->mode = 3;
    show_status(eng);
    return E_25D4;
}

/* 265E: the board has been changed in set-up mode. */
static enum label setup_changed(struct psion_engine *eng)
{
    COUNTS->changed = 3;
    show_board(eng);
    STATE->mode = 3;
    return E_25D4;
}

/* 2654, 'E' in set-up mode: an empty board. */
static enum label setup_clear(struct psion_engine *eng)
{
    for (int k = 0; k < 0x40; k++)
        GAME_BOARD(k) = 0;
    return setup_changed(eng);
}

/* 266F, 'C' in set-up mode: the other colour. */
static enum label setup_colour(struct psion_searcher *eng)
{
    COUNTS->style = (uint8_t)(~COUNTS->style);
    GAME->user = (uint8_t)(~GAME->user);
    return E_25D4;
}

/* 2621: a piece's letter in set-up mode (or none), on the square in
 * 5A80. */
static enum label setup_piece(struct psion_engine *eng, uint8_t key)
{
    uint8_t piece = 0;
    for (uint16_t at = 0x06DE;; at++) {
        uint8_t letter = RB(at);
        if (!letter)
            break;
        if (key == letter) {
            uint8_t v = (uint8_t)((COUNTS->style & 0x80) + RB(at + 7));
            if (psion_parity[v])
                v |= 0x40;
            piece = v;
            break;
        }
    }
    /* 263C: the square, from the search board's offset to 0..63. */
    GAME_BOARD(square_index(STATE->entry.to)) = piece;
    return setup_changed(eng);
}

/* mov sp,947C: the game loop starts again with an empty stack (the
 * search's frames and the undo records with it). */
static void stack_reset(struct psion_engine *eng)
{
    psion_stack_reset(eng);
}

/* 26E0: ILLEGAL POSITION (set-up mode 1), and the input loop again. */
static enum label illegal_position(struct psion_engine *eng)
{
    COUNTS->changed = 1;
    STATE->mode = 1;
    stack_reset(eng);
    return E_2591;
}

/* The move made last (5A6E) cleared. */
static void no_last_move(struct psion_searcher *eng)
{
    set_emove(&STATE->last, 0);
    STATE->last.target = STATE->last.flags = 0;
}

/* 267A, F3 (or Esc) in set-up mode: back to the game, with the position
 * set up if it was changed. */
static enum label setup_done(struct psion_engine *eng)
{
    if (!COUNTS->changed && !((COUNTS->style ^ STATE->side) & 0x80)) {
        STATE->mode = 0;
        return E_2405;
    }
    STATE->mode = 0;
    uint8_t colour = COUNTS->style;
    GAME->user = colour;
    STATE->side = colour;
    GAME->ply = (colour & 0x80) ? 0x15 : 0x14;
    if (!setup_board(eng))
        return illegal_position(eng);
    no_last_move(PSION_SEARCH(eng));
    gives_check(PSION_SEARCH(eng), 0x5A6E);
    if (STATE->last.flags & 0x80)
        return illegal_position(eng);      /* the side not to move in check */
    HIST(HISTORY_FIRST) = 0;
    no_last_move(PSION_SEARCH(eng));
    STATE->side = (uint8_t)(~STATE->side);
    gives_check(PSION_SEARCH(eng), 0x5A6E);
    STATE->side = (uint8_t)(~STATE->side);
    time_used(PSION_SEARCH(eng));
    return E_23FA;
}

/* 28AF: a move played again (its entry at `entry`), recorded in the game
 * (0C26) when the replay says so (7054: 0 or 2). */
static void replayed(struct psion_engine *eng, uint16_t entry)
{
    uint8_t how = COUNTS->style;
    if (how == 0 || how == 2) {
        uint16_t move = entry_move(entry);  /* Lang's code reads it
                                               through the history's
                                               address register: 5A80 */
        record_move(eng, entry, move);
    }
}

/* 278D, 'T': take back a move: the game is played again from its start
 * (7216) up to the move before the last. */
static enum label take_back(struct psion_engine *eng)
{
    uint16_t last = (uint16_t)(GAME->history_end - 1);
    if ((uint16_t)(HIST(last) + 1) == 0)
        return E_25D4;                  /* 278A: no move to take back */
    GAME->shown = 2;
    STATE->takeback_end = last;
    COUNTS->style = 1;                  /* the replay's kind */
    STATE->mode = 0;
    GAME->history_end = HISTORY_FIRST;
    int moves = last != HISTORY_FIRST;  /* moves to play again */
    for (int k = 0; k < 0x40; k++)
        GAME_BOARD(k) = psion_o_start_position[k];
    GAME->ply = (uint16_t)(GAME->start_ply);
    STATE->side = (uint8_t)(GAME->start_side);
    STATE->reversible = 0;
    no_last_move(PSION_SEARCH(eng));
    if (!setup_board(eng))
        return illegal_position(eng);
    STATE->side = (uint8_t)(~STATE->side);
    gives_check(PSION_SEARCH(eng), 0x5A6E);
    STATE->side = (uint8_t)(~STATE->side);
    unselect(PSION_SEARCH(eng));
    if (moves) {
        for (;;) {
            /* 280C: the next move of the game, in the game loop's entry
             * (5A80). */
            VARS->clock_on = 0;
            uint16_t move = (uint16_t)(HIST(GAME->history_end) & 0xFFEF);
            stack_reset(eng);
            if (!COUNTS->style)
                psion_fault(0x281B, "replay with the keyboard not supported");
            set_emove(&STATE->entry, move);
            set_einfo(&STATE->entry, 0);
            uint16_t tried;
            make_move(PSION_SEARCH(eng), 0x5A80, move, &tried);
            gives_check(PSION_SEARCH(eng), 0x5A80);
            int last_one = GAME->history_end + 1 == STATE->takeback_end;
            next_ply(PSION_SEARCH(eng), 0x5A80);
            replayed(eng, 0x5A80);
            if (last_one)
                break;
        }
    }
    /* 2889 */
    VARS->replay = 0;
    if (COUNTS->style & 0x80) {
        GAME->user = (STATE->side & 0x80) ? 0 : 0xFF;
        copy_board(PSION_POS(eng), psion_o_game_board);
        show_board(eng);
        return E_241D;
    }
    GAME->user = (STATE->side & 0x80) ? 0xFF : 0;
    return E_2405;
}

/* 25D2: call the handler of the key. */
static enum label handler(struct psion_engine *eng, uint16_t at, uint8_t key)
{
    switch (at) {
    case 0x2706: return two_player(PSION_SEARCH(eng));
    case 0x273B: return compute(PSION_SEARCH(eng));
    case 0x036F: return easy(PSION_SEARCH(eng));
    case 0x0378: return next_level(PSION_SEARCH(eng));
    case 0x278D: return take_back(eng);
    case 0x270E: return setup_mode(eng);
    case 0x2654: return setup_clear(eng);
    case 0x266F: return setup_colour(PSION_SEARCH(eng));
    case 0x267A: return setup_done(eng);
    case 0x2621: return setup_piece(eng, key);
    }
    psion_fault(at, "key handler not supported");
}

/* 25C2: the key looked up in the key table before `at` (3 bytes an
 * entry: the key, its handler). */
static int dispatch(struct psion_engine *eng, uint16_t at, uint8_t key)
{
    for (;;) {
        at = (uint16_t)(at + 3);
        uint8_t k = RB(at);
        if (!k)
            return loop(eng, E_2594);
        if (key == k)
            return loop(eng, handler(eng, psion_ui16(eng, (uint16_t)(at + 1)), key));
    }
}

/* 25AC: what the input loop does with what 055C returned. */
static int input_done(struct psion_engine *eng, struct key r)
{
    if (r.zf)
        return loop(eng, E_2597);
    if (r.sf)
        return loop(eng, E_2606);
    uint16_t at = 0x067F;
    if (STATE->mode & 0x80) {
        GAME->two_player = (uint8_t)(GAME->two_player & 0x80);
        at = 0x0691;
    }
    return dispatch(eng, at, r.al);
}

/* The game loop, from the label e on, until Psion waits for a key or is
 * about to search. Returns the state (PSION_GAME_...). */
static int loop(struct psion_engine *eng, enum label e)
{
    uint8_t al;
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
        set_cell(PSION_POS(eng), sq, 0xFFFF);           /* the board, all off */
    piece_values_plain(PSION_SEARCH(eng));
    GAME->level = 3;
    square_tables(PSION_POS(eng));
    if (!new_board(eng))
        goto L26E0;
L23D1:
    /* A new game: the start position. */
    if (!new_board(eng))
        goto L26E0;
    time_used(PSION_SEARCH(eng));
    GAME->shown = (uint8_t)(GAME->analysis | GAME->two_player);
    set_ply_word(PSION_SEARCH(eng), 2);
    LIST_BASE(2) = 0x9074;
    set_ml16(PSION_SEARCH(eng), 0x9074, 0);
    set_ml16(PSION_SEARCH(eng), 0x9076, 0);
    GAME->user = 0;
L23FA:
    search_start(eng);
    STATE->reversible = 0;
L2405:
    copy_board(PSION_POS(eng), psion_o_game_board);
    show_board(eng);
L240B:
    /* A move has been played. */
    clear_line(eng);
L240E:
    unselect(PSION_SEARCH(eng));
    LINE(2)[1] = 0;
    VARS->shown_line[0] = 0;
    psion_kept[KEPT_MARK] = 0xFFFF;
L241D:
    stack_reset(eng);
    if (repeated_twice(PSION_SEARCH(eng))) {
        /* A draw by repetition (or the 50 moves). */
        al = 0xFF;
        goto L2498;
    }
    /* Whose turn: Psion's if the side to move (5A72) is not the user's
     * (725B), unless in two-player mode (7262 = 80). */
    if (!((GAME->user ^ STATE->side) & 0x80))
        goto L24AD;
    if (GAME->two_player & 0x80)
        goto L24A6;
    /* Psion's turn. */
    STATE->unused_5a7e = 0x46;
    STATE->own_search = 0xFF;
    VARS->clock_on = 0xFF;
    show_thinking(eng);
    return PSION_GAME_SEARCH;
L244D:
    /* The search has returned: Psion plays its move. */
    if (!psion_found)
        goto L247A;
    {
        uint16_t si = psion_entry;
        VARS->clock_on = 0;
        psion_kept[0] = psion_kept[1] = 0;
        /* The list's 1FCh bytes below the move to 7C7C (the move list
         * kept for the next search). */
        for (unsigned k = 0; k < 0x1FC; k += 2)
            psion_kept[2 + k / 2] = ml16(PSION_SEARCH(eng), (uint16_t)(si - 0x1FC + k));
        uint16_t tried;
        make_move(PSION_SEARCH(eng), si, entry_move(si), &tried);
        HIST(next_ply(PSION_SEARCH(eng), si)) = 0;
        record_move(eng, si, entry_move(si));
    }
    goto L241D;
L247A:
    /* No move. */
    if (!(STATE->step & 3)) {
        show_message_0C();
        GAME->user = (uint8_t)(~GAME->user);
        goto L240E;
    }
    al = 0x82;
    goto L2490;
L248E:
    /* The user has no legal move: mate (80) or stalemate (81). */
    al = 0x80;
L2490:
    if (!(STATE->last.flags & 0x80))
        al++;
L2498:
    /* The game is over. */
    STATE->mode = al;
    STATE->own_search = 0;
    unselect(PSION_SEARCH(eng));
    goto L2591;
L24A6:
    GAME->user = (uint8_t)(~GAME->user);
    goto L240B;
L24AD:
    if (GAME->two_player & 0x7F)
        goto L24A6;
    {
        /* The user's turn: the legal moves (list at 7C32), then the move
         * expected (70A4) or the book's: the hint (7C34). */
        STATE->own_search = 0;
        show_status(eng);
        LIST_BASE(2) = USER_LIST_TOP;
        uint16_t list = gen_moves_except(PSION_SEARCH(eng), 0, 0);
        LIST_BASE(2) = 0x9074;
        uint16_t end = GAME->history_end;
        uint16_t kept = HIST(end);
        /* 0D8C: the root moves scored (0D92, with 1633 for the root's
         * ply). */
        PLY_ROUTINE(2) = 0x1633;
        uint16_t best;
        if (!root_scores(PSION_SEARCH(eng), list, &best))
            psion_fault(0x24CF, "the root list returned elsewhere");
        set_search_time(PSION_SEARCH(eng), 0);
        VARS->clock_on = 1;
        HIST(end) = kept;
        if (best == 0)
            goto L248E;
        uint16_t hint = LINE(2)[1];
        uint16_t at = list;
        for (;;) {
            at = (uint16_t)(at - 4);
            uint16_t m = entry_move(at);
            if (!m)
                break;
            if (m == hint) {
                if (!GAME->level)
                    break;
                if ((GAME->level & 0x80) || GAME->easy)
                    goto L254F;
                psion_fault(0x2502, "Psion's pondering (easy mode off) is not supported");
            }
        }
        /* 2547 */
        book_move(eng, list);
        hint = entry_move(list - 4);
    L254F:
        set_ml16(PSION_SEARCH(eng), USER_HINT, hint);
    }
    goto L2597;
L26E0:
    illegal_position(eng);
L2591:
L2594:
    show_status(eng);
L2597:
    /* The input loop: the next key. */
    if (STATE->mode & 0x80)
        return game_over_wait(eng);
    if (STATE->mode)
        goto L25ED;
    VARS->random = (uint16_t)(VARS->random + 1);
    return PSION_GAME_INPUT;
L25ED:
    VARS->clock_on = 0;
    return PSION_GAME_SETUP;
L2606:
    /* A move typed (its entry). */
    {
        uint16_t si = typed;
        uint16_t tried;
        make_move(PSION_SEARCH(eng), si, entry_move(si), &tried);
        move_typed(PSION_SEARCH(eng));
        struct eval ev;
        evaluation(PSION_SEARCH(eng), si, &ev);
        HIST(next_ply(PSION_SEARCH(eng), si)) = 0;
        record_move(eng, si, entry_move(si));
    }
    goto L240B;
L25D4:
    /* After a key's handler (AL said what to show: only the drawing
     * differs). */
    goto L2594;
}

/* The key at the poll where the loop waits. */
static int key(struct psion_engine *eng, uint8_t k)
{
    struct key r;
    enum input in;
    switch (state) {
    case PSION_GAME_INPUT:
        in = input(eng, k, &r);
        if (in == IN_NEW)
            return state = loop(eng, E_NEW);
        if (in == IN_PROMPT)
            return state = PSION_GAME_PROMOTION;
        return state = input_done(eng, r);
    case PSION_GAME_SETUP:
        in = input(eng, k, &r);
        if (in == IN_NEW)
            return state = loop(eng, E_NEW);
        /* 25F5 */
        if (r.zf)
            return state = loop(eng, E_25ED);
        STATE->mode = 3;
        if (!r.sf)
            return state = dispatch(eng, 0x06BC, r.al);
        return state = loop(eng, handler(eng, 0x2621, r.al));
    case PSION_GAME_OVER:
        in = input(eng, k, &r);
        if (in == IN_NEW)
            return state = loop(eng, E_NEW);
        /* 0D66 .. 0D48: the board shown again, back to 25A1 with AH 0
         * (the sign flag clear). */
        copy_board(PSION_POS(eng), psion_o_game_board);
        show_board(eng);
        r.sf = 0;
        return state = input_done(eng, r);
    case PSION_GAME_PROMOTION: {
        /* 075C: the piece. */
        if (k != RB(0x405A) && key_at_once(eng, k))
            return state = loop(eng, E_NEW);
        GAME_BOARD(prompt.to) = prompt.piece;
        set_search_time(PSION_SEARCH(eng), prompt.search_time);
        uint16_t at = 0x035F;
        uint8_t letter;
        do {
            at++;
            letter = RB(at);
        } while (letter && k != letter);
        uint8_t bits = RB(at + 4);
        /* 078B: the move with the piece's bits in its from-square, made
         * once from the first of the move's entries; then down the list
         * to the entry that is that move (079B jumps back to the
         * compare, not to the making). */
        uint16_t entry = prompt.first;
        uint16_t move = entry_move(entry);
        move = (uint16_t)((move & 0x00FF) | (((move >> 8) & 0xEE) | bits) << 8);
        while (move != entry_move(entry))
            entry = (uint16_t)(entry - 4);
        move_found(eng, entry, bits, &r);
        return state = input_done(eng, r);
    }
    }
    return state;
}

int psion_game_start(struct psion_engine *eng)
{
    if (psion_engine_data_offset != 0x0360)
        psion_fault(0x23B5, "engine/data.c does not start at 0360");
    return state = loop(eng, E_START);
}

int psion_game_state(struct psion_engine *eng)
{
    return state;
}

/* A command key, where the loop waits for one (`when`: a mask of the
 * states, 1 << PSION_GAME_...). */
static int command(struct psion_engine *eng, uint8_t k, unsigned when)
{
    if (!(when & 1u << state))
        return state;
    return key(eng, k);
}

#define PLAYING (1u << PSION_GAME_INPUT | 1u << PSION_GAME_OVER)
#define SETTING_UP (1u << PSION_GAME_SETUP)

int psion_game_new(struct psion_engine *eng) { return command(eng, '$', PLAYING | SETTING_UP); }
int psion_game_two_player(struct psion_engine *eng) { return command(eng, '2', PLAYING); }
int psion_game_compute(struct psion_engine *eng) { return command(eng, 'C', PLAYING); }
int psion_game_easy(struct psion_engine *eng) { return command(eng, 'E', PLAYING); }
int psion_game_next_level(struct psion_engine *eng) { return command(eng, 'L', PLAYING | SETTING_UP); }
int psion_game_take_back(struct psion_engine *eng) { return command(eng, 'T', PLAYING); }
int psion_game_setup_mode(struct psion_engine *eng) { return command(eng, KEY_F3, PLAYING | SETTING_UP); }
int psion_game_setup_clear(struct psion_engine *eng) { return command(eng, 'E', SETTING_UP); }
int psion_game_setup_colour(struct psion_engine *eng) { return command(eng, 'C', SETTING_UP); }
int psion_game_promote(struct psion_engine *eng, uint8_t piece)
{
    return command(eng, piece, 1u << PSION_GAME_PROMOTION);
}

int psion_game_enter(struct psion_engine *eng, int square)
{
    if (state != PSION_GAME_INPUT)
        return state;
    DISPLAY->cursor = (uint8_t)square;
    return key(eng, KEY_ENTER);
}

int psion_game_setup_put(struct psion_engine *eng, int square, uint8_t piece)
{
    if (state != PSION_GAME_SETUP)
        return state;
    DISPLAY->cursor = (uint8_t)square;
    return key(eng, piece);
}

/* The entry of a move in the user's list, as Enter on its squares finds
 * it (0599) and the promotion prompt (075C): the move from `from` to `to`
 * (squares of the word board); for a promotion the piece's key letter
 * (0 or 'Q' for a queen). 0 if there is none. */
static uint16_t user_entry(struct psion_engine *eng, uint8_t from, uint8_t to, uint8_t piece)
{
    uint16_t move = (uint16_t)((from << 8 | to) & 0xEEEE);
    uint16_t first = 0;
    int promotion = 0;
    for (uint16_t at = USER_LIST_TOP;;) {
        at = (uint16_t)(at - 4);
        uint16_t m = (uint16_t)(0xEEEE & entry_move(at));
        if (!m)
            break;
        if (m == move) {
            if (first) {
                promotion = 1;
                break;
            }
            first = at;
        }
    }
    if (!promotion)
        return first;
    /* The letters at 0360 (a queen's is not among them: the bits after
     * the table's end are the queen's). */
    uint16_t at = 0x035F;
    uint8_t letter;
    do {
        at++;
        letter = RB(at);
    } while (letter && piece != letter);
    uint8_t bits = RB(at + 4);
    uint16_t entry = first;
    uint16_t m = entry_move(entry);
    m = (uint16_t)((m & 0x00FF) | (((m >> 8) & 0xEE) | bits) << 8);
    while (m != entry_move(entry)) {
        entry = (uint16_t)(entry - 4);
        if (!entry_move(entry))
            return 0;
    }
    return entry;
}

int psion_game_set_position(struct psion_engine *eng, const struct psion_setup *setup,
                            const struct psion_move *moves, int n)
{
    if (state == PSION_GAME_SEARCH)
        psion_fault(0x23D1, "a new game during a search");
    /* '$' (0861, 08DC): a new game. */
    key_at_once(eng, RB(0x403C));
    state = loop(eng, E_NEW);
    /* '2' (2706): two-player mode. */
    GAME->two_player = 0x80;
    state = loop(eng, E_25D4);
    if (setup) {
        /* F3 (270E), the pieces as set-up mode puts them (2621: the
         * letter's code with the colour being set up, its parity bit),
         * the colour to move, F3 again (267A). */
        setup_mode(eng);
        for (int k = 0; k < 0x40; k++) {
            if (setup->keep[k])
                continue;
            uint8_t piece = 0;
            char c = setup->piece[k];
            if (c) {
                uint8_t key = (uint8_t)(c & ~0x20);   /* upper case */
                uint8_t colour = (c & 0x20) ? 0x80 : 0;
                uint16_t at = 0x06DE;
                for (;; at++) {
                    uint8_t letter = RB(at);
                    if (!letter)
                        return -1;
                    if (key == letter)
                        break;
                }
                piece = (uint8_t)(colour + RB(at + 7));
                if (psion_parity[piece])
                    piece |= 0x40;
            }
            GAME_BOARD(k) = piece;
        }
        /* Changed (265E) if a key was typed for a square. */
        COUNTS->changed = 0;
        for (int k = 0; k < 0x40; k++)
            if (!setup->keep[k])
                COUNTS->changed = 3;
        COUNTS->style = setup->white ? 0 : 0xFF;
        state = loop(eng, setup_done(eng));
        if (state == PSION_GAME_SETUP)
            return -1;                  /* ILLEGAL POSITION (26E0) */
    }
    for (int i = 0; i < n; i++) {
        if (state != PSION_GAME_INPUT)
            return i;
        uint16_t entry = user_entry(eng, index_square(moves[i].from),
                                    index_square(moves[i].to),
                                    moves[i].promotion);
        if (!entry)
            return i;
        typed = entry;
        state = loop(eng, E_2606);
    }
    return n;
}

int psion_game_think(struct psion_engine *eng, uint16_t *move)
{
    if (state != PSION_GAME_INPUT && state != PSION_GAME_OVER)
        return -1;
    if (state == PSION_GAME_OVER) {
        /* 0D48: the board shown again, as for any key there. */
        copy_board(PSION_POS(eng), psion_o_game_board);
        show_board(eng);
    }
    /* 'C' (273B). */
    state = loop(eng, compute(PSION_SEARCH(eng)));
    if (state != PSION_GAME_SEARCH)
        return -1;
    psion_found = search_driver(eng, &psion_entry);
    state = PSION_GAME_SEARCHED;
    if (!psion_found)
        return 0;
    *move = entry_move(psion_entry);
    return 1;
}

int psion_game_search(struct psion_engine *eng)
{
    if (state != PSION_GAME_SEARCH)
        return state;
    /* 244A: the search: whether it found a move, and its entry. */
    psion_found = search_driver(eng, &psion_entry);
    return state = PSION_GAME_SEARCHED;
}

int psion_game_play(struct psion_engine *eng)
{
    if (state != PSION_GAME_SEARCHED)
        return state;
    return state = loop(eng, E_244D);
}

uint8_t psion_game_level(struct psion_engine *eng) { return GAME->level; }
void psion_game_set_level(struct psion_engine *eng, uint8_t level) { GAME->level = (uint8_t)(level); }
int psion_game_easy_on(struct psion_engine *eng) { return GAME->easy != 0; }
void psion_game_set_easy(struct psion_engine *eng, int on) { GAME->easy = on ? 0xFF : 0; }
int psion_game_two_player_on(struct psion_engine *eng) { return GAME->two_player == 0x80; }
uint16_t psion_game_ply(struct psion_engine *eng) { return GAME->ply; }
uint8_t psion_game_iteration(struct psion_engine *eng) { return STATE->step; }

uint8_t psion_game_square(struct psion_engine *eng, int file, int rank)
{
    return CELL((7 - rank) * 0x20 + file * 2).piece;
}

void psion_game_add_random(struct psion_engine *eng, uint16_t n)
{
    VARS->random = (uint16_t)(VARS->random + n);
}

void psion_game_set_random(struct psion_engine *eng, uint16_t n)
{
    VARS->random = n;
}

void psion_game_clear_killers(struct psion_engine *eng)
{
    /* All 0 in the image (psion_engine_load()). */
    memset(SEARCH->killer, 0, sizeof SEARCH->killer);
}

void psion_game_move_now(struct psion_engine *eng)
{
    GAME->two_player = 0;
    STATE->time_up = 1;
}

void psion_game_set_times(struct psion_engine *eng, uint16_t target, uint16_t limit, uint16_t spent)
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
void psion_game_clock_tick(struct psion_engine *eng)
{
    if (!VARS->clock_on)
        return;
    set_search_time(PSION_SEARCH(eng), (uint16_t)(STATE->search_time + 1));
    if ((STATE->own_search & 0x80) && STATE->search_time == STATE->time_most &&
        !(STATE->step & 0x80) && GAME->level != 0x0D)
        STATE->time_up = 1;
}

/* 0632: the keyboard poll of the search. The adapter's only key there was
 * MOVE-NOW (403D, 'M'), now psion_game_move_now(), which it calls from
 * the poll; Psion's other keys there (the hint, the analysis display; and
 * a move typed while Psion ponders) are not supported. (The key also
 * cleared Psion's text line, 0861, which only the screen shows.) */
void search_keyboard(void)
{
    psion_host_poll();
}
