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
 * stack are gone (phase 8, docs/porting/plan.md): what a key comes to is a
 * byte and what it is (struct key: Lang's zero and sign flags), and what his code
 * kept on the stack while waiting at the promotion prompt is kept in
 * `prompt`.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#include <stdio.h>
#include <string.h>
#include "psion_engine.h"
#include "board.h"
#include "moves.h"
#include "eval.h"
#include "search.h"
#include "schedule.h"
#include "game.h"
#include "vars_engine.h"

#define RB(eng, a) psion_ui8(eng, (uint16_t)(a))

/* What is left of Lang's display routines (0416..0CCA): the drawing is
 * gone, and so is the screen's state (the text line, the flag to draw
 * the board again), which nothing read. These remain for their effects
 * on the game, and for Psion's messages (35C0), which the interactive
 * mode shows. */

/* 0494, without the text line: the line shown for the analysis
 * cleared. */
static void clear_line(struct psion_engine *eng)
{
    VARS(eng)->shown_line[0] = 0;
}

/* 04CD: the status line: YOUR MOVE, THINKING, set-up mode, ILLEGAL
 * POSITION, the end of the game. */
static void show_status(struct psion_engine *eng)
{
    uint8_t mode = LOOPV(eng)->mode;
    if (mode == 0) {
        if (STATE(eng)->own_search & 0x80)
            psion_host_message(1);      /* THINKING */
        else if (VARS(eng)->replay & 0x80)
            psion_host_message(7);
        else
            psion_host_message(0);      /* YOUR MOVE */
        return;
    }
    if (!(mode & 0x80)) {
        /* Set-up mode: SET-UP POSITION WHITE or BLACK; 1, ILLEGAL
         * POSITION. */
        psion_host_message(COUNTS(eng)->style & 0x80 ? 6 : 5);
        if (mode == 1)
            psion_host_message(8);
        return;
    }
    if (VARS(eng)->replay & 0x80) {
        psion_host_message(7);
        return;
    }
    /* The end of the game (psion_game_end()). */
    psion_host_message((uint8_t)psion_game_end(eng));
    clear_line(eng);
}

/* 0BC3: no from-square chosen (7144). */
static void unselect(struct psion_searcher *sr)
{
    VARS(sr)->chosen = 0;
}

/* 0987: a move typed: no from-square chosen, and the default time per
 * move (7266) moved towards the time the user took (5A7C). */
static void move_typed(struct psion_searcher *sr)
{
    unselect(sr);
    uint16_t t = GAME(sr)->time_default;
    uint16_t a = (uint16_t)((uint16_t)(t << 3) - t + STATE(sr)->search_time);
    a >>= 3;
    GAME(sr)->time_default = (uint16_t)(a ? a : 1);
}

/* 0C26: a move played: the game's board (5A00) from the search board,
 * or, while Psion ponders, from the board kept (7C38). */
static void record_move(struct psion_engine *eng, uint16_t move)
{
#ifdef PSION_TRACE
    psion_trace_move(move);
#endif
    (void)move;
    uint8_t m = STATE(eng)->own_search;
    if (m && !(m & 0x80)) {
        for (int k = 0; k < 0x40; k++)
            GAME_BOARD(eng, k) = ml8(PSION_SEARCH(eng), (uint16_t)(USER_BOARD + k));
    } else {
        copy_board(PSION_POS(eng), psion_o_game_board(eng));
    }
}

/* Psion's keys, as its keyboard routine gives them (5B2C: letters in
 * upper case). */
#define KEY_ENTER 0x1E
#define KEY_F3 0x14


/* Where the loop goes on: the labels of loop() (Lang's code jumps to
 * their addresses). */
enum label {
    E_START,            /* 23B5: the program starts */
    E_NEW_GAME,         /* 23D1 */
    E_POSITION_SET,     /* 23FA: a position set up */
    E_BOARD_COPIED,     /* 2405: the game's board from the search's */
    E_MOVE_PLAYED,      /* 240B */
    E_NEXT_TURN,        /* 241D: a draw? whose turn? */
    E_OTHER_SIDE,       /* 24A6: the user has the other side */
    E_PSION_MOVED,      /* 244D: the search has returned */
    E_STATUS_SHOWN,     /* 2591: the status line, then a key */
    E_KEY_UNKNOWN,      /* 2594: a key that does nothing */
    E_WAIT_FOR_KEY,     /* 2597 */
    E_WAIT_IN_SETUP,    /* 25ED */
    E_USER_MOVED,       /* 2606: a move typed */
    E_AFTER_COMMAND     /* 25D4: a key's handler has returned */
};

/* What 055C returns for a key: a byte (AL), and what it is (Lang's zero
 * and sign flags): nothing to do, a move typed (in set-up mode, a piece
 * put), or else a command, the byte its key. */
struct key {
    uint8_t value;
    int none, move;
};

static struct key key_of(uint8_t al)
{
    struct key r = { al, al == 0, (al & 0x80) != 0 };
    return r;
}

/* The entry of the move typed (05FD: DI), and of Psion's move with
 * whether the search found one (244D: SI, ZF clear). */

/* What Lang's code keeps on the stack at the promotion prompt: the first
 * of the move's entries, the time of the search, and the to-square's
 * place in the game's board with the piece that was shown there. */

static int loop(struct psion_engine *eng, enum label e);

/* 0CF3, the wait at the end of a game, from its call (at 259E) to its
 * first keyboard poll: the king that lost (both at a stalemate or a
 * draw) is taken off the board shown, which is put back when a key
 * comes. */
static int game_over_wait(struct psion_engine *eng)
{
    uint8_t king = (uint8_t)SQUARE_OF(eng, 0, 15);       /* the kings' squares */
    if (LOOPV(eng)->mode & 1) {
        game_board_clear(eng, king);
        king = (uint8_t)SQUARE_OF(eng, 1, 15);
    } else if (PSTATE(eng)->side & 0x80) {
        king = (uint8_t)SQUARE_OF(eng, 1, 15);
    }
    game_board_clear(eng, king);
    /* 0D55: a pause (713F = 0 all the while), then the poll (055C). */
    VARS(eng)->clock_on = 0;
    return PSION_GAME_OVER;
}

/* 08DC: a new game ('$'), before 23D1. */
static void new_game(struct psion_engine *eng)
{
    LOOPV(eng)->two_player = (uint8_t)(LOOPV(eng)->two_player & 0x80);
    uint8_t searching = STATE(eng)->own_search;
    if (searching) {
        uint16_t at = GAME(eng)->history_end;
        if (!(searching & 0x80))
            at = (uint16_t)(at - 1);
        HIST(eng, at) = 0;
    }
    if (GAME(eng)->start_ply != 0)
        HIST(eng, HISTORY_FIRST) = 0;
    VARS(eng)->replay = 0;
}

/* 0861: the keys that act at once. Of these only '$' (403C, a new game:
 * 08DC, which goes on at 23D1) is used; returns 1 for it. */
static int key_at_once(struct psion_engine *eng, uint8_t k)
{
    if (k == RB(eng, 0x403C)) {
        new_game(eng);
        return 1;
    }
    if (k == RB(eng, 0x4039)) {
        uint8_t mode = LOOPV(eng)->mode;
        if (mode == 0 || (mode & 0x80))
            psion_fault(0x08CD, "key not supported (quit)");
    }
    if (k == RB(eng, 0x403A) || k == RB(eng, 0x4054) || k == RB(eng, 0x4055))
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
    psion_host_message(0x0A);                /* ILLEGAL MOVE */
    return none(r);
}

/* 05FD: the move typed found (its entry) or not (0); al the to-square. */
static enum input move_found(struct psion_engine *eng, uint16_t entry, uint8_t al, struct key *r)
{
    if (!entry)
        return illegal(eng, r);
    eng->typed = entry;
    *r = key_of((uint8_t)(al | 0x80));
    return IN_RET;
}

/* 0703, the promotion prompt, from its call (05FA) to its keyboard poll
 * (075C): the pawn is shown as the piece on the square it moves to.
 * first is the first of its entries in the list of moves, move the move
 * (from-square high, to-square low). */
static enum input promotion_prompt(struct psion_engine *eng, uint16_t first, uint16_t move)
{
    eng->prompt.first = first;
    eng->prompt.search_time = STATE(eng)->search_time;
    unselect(PSION_SEARCH(eng));
    int to = square_index((uint8_t)move);
    int from = square_index((uint8_t)(move >> 8));
    eng->prompt.to = to;
    eng->prompt.piece = GAME_BOARD(eng, to);
    GAME_BOARD(eng, to) = (uint8_t)((GAME_BOARD(eng, from) & 0x80) | 0x08);
    psion_host_message(0x0B);                /* PROMOTE TO Q,R,B,N ? */
    return IN_PROMPT;
}

/* 0599: Enter, with the cursor on a square: the from-square of a move
 * (kept in 7144, plus 1), or its to-square. */
static enum input enter(struct psion_engine *eng, uint8_t key, struct key *r)
{
    if (key != RB(eng, 0x4038)) {
        *r = key_of(key);
        return IN_RET;
    }
    if (LOOPV(eng)->mode)
        return none(r);
    uint8_t cursor = DISPLAY(eng)->cursor;
    if (cursor & 0xC0)
        return none(r);
    uint8_t sq = index_square(cursor);
    uint8_t chosen = VARS(eng)->chosen;
    if (!chosen) {
        /* 0614: a from-square: a legal move from it? */
        for (uint16_t at = USER_LIST_TOP;;) {
            at = (uint16_t)(at - 4);
            uint16_t m = (uint16_t)(0xEEEE & entry_move(eng, at));
            if (!m)
                return illegal(eng, r);
            if (sq == (uint8_t)(m >> 8))
                break;
        }
        VARS(eng)->chosen = (uint8_t)(sq + 1);
        return none(r);
    }
    uint16_t move = (uint16_t)((chosen << 8 | sq) & 0xEEEE);
    uint8_t to = (uint8_t)move, from = (uint8_t)(move >> 8);
    uint16_t first = 0;
    for (uint16_t at = USER_LIST_TOP;;) {
        at = (uint16_t)(at - 4);
        uint16_t m = (uint16_t)(0xEEEE & entry_move(eng, at));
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
                VARS(eng)->chosen = (uint8_t)(to + 1);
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
    uint8_t mode = LOOPV(eng)->mode;
    if (mode & 0x80) {
        *r = key_of(key);
        return IN_RET;
    }
    if (mode == 0)
        return enter(eng, key, r);
    /* 0572: in set-up mode, a piece's letter (or 0: none) puts it on the
     * square of the cursor (5A80); the key comes back marked as a
     * move. */
    for (uint16_t at = 0x0358;; at++) {
        uint8_t letter = RB(eng, at);
        if (!letter) {
            *r = key_of(key);
            return IN_RET;
        }
        if (key == letter) {
            uint8_t cursor = DISPLAY(eng)->cursor;
            if (cursor & 0xC0)
                return none(r);
            STATE(eng)->entry.to = index_square(cursor);
            r->value = key;
            r->none = 0;
            r->move = 1;
            return IN_RET;
        }
    }
}

/* The key handlers (the key tables at 0682, 0694 and 06BF). Each is
 * called from 25D2 with the key, and returns where the loop goes on:
 * E_AFTER_COMMAND after its ret, or where it jumps. */

/* 2706, '2': two-player mode (Psion makes no move of its own). */
static enum label two_player(struct psion_engine *eng)
{
    LOOPV(eng)->two_player = 0x80;
    return E_AFTER_COMMAND;
}

/* 273B, 'C': Psion moves for the side to move. */
static enum label compute(struct psion_engine *eng)
{
    LOOPV(eng)->two_player = 0;
    LOOPV(eng)->shown = 0xFF;
    return E_OTHER_SIDE;
}

/* 038C, the end of 036F and 0378. */
static enum label level_shown(struct psion_engine *eng)
{
    if (GAME(eng)->ply)
        LOOPV(eng)->shown = 0x81;
    return E_AFTER_COMMAND;
}

/* 036F, 'E': easy mode (no pondering) on or off. */
static enum label easy(struct psion_engine *eng)
{
    GAME(eng)->easy = (uint8_t)(~GAME(eng)->easy);
    return level_shown(eng);
}

/* 0378, 'L': the next level. */
static enum label next_level(struct psion_engine *eng)
{
    uint8_t level = GAME(eng)->level;
    if (level & 0x80) {
        level = (uint8_t)(level + 4);
        if (level == 0xA0)
            level = 0;
    } else {
        level++;
        if (level > 0x0D)
            level = 0x80;
    }
    GAME(eng)->level = level;
    time_used(PSION_SEARCH(eng));
    return level_shown(eng);
}

/* 270E, F3: set-up mode. */
static enum label setup_mode(struct psion_engine *eng)
{
    clear_line(eng);
    unselect(PSION_SEARCH(eng));
    LOOPV(eng)->shown = 2;
    COUNTS(eng)->style = PSTATE(eng)->side;
    COUNTS(eng)->changed = 0;
    LOOPV(eng)->mode = 3;
    show_status(eng);
    return E_AFTER_COMMAND;
}

/* 265E: the board has been changed in set-up mode. */
static enum label setup_changed(struct psion_engine *eng)
{
    COUNTS(eng)->changed = 3;
    LOOPV(eng)->mode = 3;
    return E_AFTER_COMMAND;
}

/* 2654, 'E' in set-up mode: an empty board. */
static enum label setup_clear(struct psion_engine *eng)
{
    for (int k = 0; k < 0x40; k++)
        GAME_BOARD(eng, k) = 0;
    return setup_changed(eng);
}

/* 266F, 'C' in set-up mode: the other colour. */
static enum label setup_colour(struct psion_engine *eng)
{
    COUNTS(eng)->style = (uint8_t)(~COUNTS(eng)->style);
    LOOPV(eng)->user = (uint8_t)(~LOOPV(eng)->user);
    return E_AFTER_COMMAND;
}

/* 2621: a piece's letter in set-up mode (or none), on the square in
 * 5A80. */
static enum label setup_piece(struct psion_engine *eng, uint8_t key)
{
    uint8_t piece = 0;
    for (uint16_t at = 0x06DE;; at++) {
        uint8_t letter = RB(eng, at);
        if (!letter)
            break;
        if (key == letter) {
            uint8_t v = (uint8_t)((COUNTS(eng)->style & 0x80) + RB(eng, at + 7));
            if (psion_parity[v])
                v |= 0x40;
            piece = v;
            break;
        }
    }
    /* 263C: the square, from the search board's offset to 0..63. */
    GAME_BOARD(eng, square_index(STATE(eng)->entry.to)) = piece;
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
    COUNTS(eng)->changed = 1;
    LOOPV(eng)->mode = 1;
    stack_reset(eng);
    return E_STATUS_SHOWN;
}

/* The move made last (5A6E) cleared. */
static void no_last_move(struct psion_searcher *sr)
{
    set_emove(&STATE(sr)->last, 0);
    STATE(sr)->last.target = STATE(sr)->last.flags = 0;
}

/* 267A, F3 (or Esc) in set-up mode: back to the game, with the position
 * set up if it was changed. */
static enum label setup_done(struct psion_engine *eng)
{
    if (!COUNTS(eng)->changed && !((COUNTS(eng)->style ^ PSTATE(eng)->side) & 0x80)) {
        LOOPV(eng)->mode = 0;
        return E_BOARD_COPIED;
    }
    LOOPV(eng)->mode = 0;
    uint8_t colour = COUNTS(eng)->style;
    LOOPV(eng)->user = colour;
    PSTATE(eng)->side = colour;
    GAME(eng)->ply = (colour & 0x80) ? 0x15 : 0x14;
    if (!setup_board(eng))
        return illegal_position(eng);
    no_last_move(PSION_SEARCH(eng));
    gives_check(PSION_SEARCH(eng), 0x5A6E);
    if (STATE(eng)->last.flags & 0x80)
        return illegal_position(eng);      /* the side not to move in check */
    HIST(eng, HISTORY_FIRST) = 0;
    no_last_move(PSION_SEARCH(eng));
    PSTATE(eng)->side = (uint8_t)(~PSTATE(eng)->side);
    gives_check(PSION_SEARCH(eng), 0x5A6E);
    PSTATE(eng)->side = (uint8_t)(~PSTATE(eng)->side);
    time_used(PSION_SEARCH(eng));
    return E_POSITION_SET;
}

/* 28AF: a move played again (its entry at `entry`), recorded in the game
 * (0C26) when the replay says so (7054: 0 or 2). */
static void replayed(struct psion_engine *eng, uint16_t entry)
{
    uint8_t how = COUNTS(eng)->style;
    if (how == 0 || how == 2) {
        uint16_t move = entry_move(eng, entry);  /* Lang's code reads it
                                               through the history's
                                               address register: 5A80 */
        record_move(eng, move);
    }
}

/* 278D, 'T': take back a move: the game is played again from its start
 * (7216) up to the move before the last. */
static enum label take_back(struct psion_engine *eng)
{
    uint16_t last = (uint16_t)(GAME(eng)->history_end - 1);
    if ((uint16_t)(HIST(eng, last) + 1) == 0)
        return E_AFTER_COMMAND;                  /* 278A: no move to take back */
    LOOPV(eng)->shown = 2;
    LOOPV(eng)->takeback_end = last;
    COUNTS(eng)->style = 1;                  /* the replay's kind */
    LOOPV(eng)->mode = 0;
    GAME(eng)->history_end = HISTORY_FIRST;
    int moves = last != HISTORY_FIRST;  /* moves to play again */
    for (int k = 0; k < 0x40; k++)
        GAME_BOARD(eng, k) = psion_o_start_position(eng)[k];
    GAME(eng)->ply = (uint16_t)(GAME(eng)->start_ply);
    PSTATE(eng)->side = (uint8_t)(GAME(eng)->start_side);
    PSTATE(eng)->reversible = 0;
    no_last_move(PSION_SEARCH(eng));
    if (!setup_board(eng))
        return illegal_position(eng);
    PSTATE(eng)->side = (uint8_t)(~PSTATE(eng)->side);
    gives_check(PSION_SEARCH(eng), 0x5A6E);
    PSTATE(eng)->side = (uint8_t)(~PSTATE(eng)->side);
    unselect(PSION_SEARCH(eng));
    if (moves) {
        for (;;) {
            /* 280C: the next move of the game, in the game loop's entry
             * (5A80). */
            VARS(eng)->clock_on = 0;
            uint16_t move = (uint16_t)(HIST(eng, GAME(eng)->history_end) & 0xFFEF);
            stack_reset(eng);
            if (!COUNTS(eng)->style)
                psion_fault(0x281B, "replay with the keyboard not supported");
            set_emove(&STATE(eng)->entry, move);
            set_einfo(&STATE(eng)->entry, 0);
            uint16_t tried;
            make_move(PSION_SEARCH(eng), 0x5A80, move, &tried);
            gives_check(PSION_SEARCH(eng), 0x5A80);
            int last_one = GAME(eng)->history_end + 1 == LOOPV(eng)->takeback_end;
            next_ply(PSION_SEARCH(eng), 0x5A80);
            replayed(eng, 0x5A80);
            if (last_one)
                break;
        }
    }
    /* 2889 */
    VARS(eng)->replay = 0;
    if (COUNTS(eng)->style & 0x80) {
        LOOPV(eng)->user = (PSTATE(eng)->side & 0x80) ? 0 : 0xFF;
        copy_board(PSION_POS(eng), psion_o_game_board(eng));
        return E_NEXT_TURN;
    }
    LOOPV(eng)->user = (PSTATE(eng)->side & 0x80) ? 0xFF : 0;
    return E_BOARD_COPIED;
}

/* 25D2: call the handler of the key. */
static enum label handler(struct psion_engine *eng, uint16_t at, uint8_t key)
{
    switch (at) {
    case 0x2706: return two_player(eng);
    case 0x273B: return compute(eng);
    case 0x036F: return easy(eng);
    case 0x0378: return next_level(eng);
    case 0x278D: return take_back(eng);
    case 0x270E: return setup_mode(eng);
    case 0x2654: return setup_clear(eng);
    case 0x266F: return setup_colour(eng);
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
        uint8_t k = RB(eng, at);
        if (!k)
            return loop(eng, E_KEY_UNKNOWN);
        if (key == k)
            return loop(eng, handler(eng, psion_ui16(eng, (uint16_t)(at + 1)), key));
    }
}

/* 25AC: what the input loop does with what 055C returned. */
static int input_done(struct psion_engine *eng, struct key r)
{
    if (r.none)
        return loop(eng, E_WAIT_FOR_KEY);
    if (r.move)
        return loop(eng, E_USER_MOVED);
    uint16_t at = 0x067F;
    if (LOOPV(eng)->mode & 0x80) {
        LOOPV(eng)->two_player = (uint8_t)(LOOPV(eng)->two_player & 0x80);
        at = 0x0691;
    }
    return dispatch(eng, at, r.value);
}

/* The game loop, from the label e on, until Psion waits for a key or is
 * about to search. Returns the state (PSION_GAME_...). A turn:
 *
 *   next_turn     a draw by repetition or the 50 moves: game_over
 *     Psion's     return before the search (PSION_GAME_SEARCH), then
 *                 psion_moved: its move played, next_turn; without one
 *                 psion_has_no_move
 *     the user's  users_turn: the legal moves, the hint; without one
 *                 user_has_no_move; then wait_for_key (return), and the
 *                 keys (key()) come to user_moved: the move played,
 *                 move_played, next_turn
 *     (in two-player mode every turn is the user's: other_side)
 *
 *   game_over, illegal_position and a command end in the status line and
 *   wait_for_key. */
static int loop(struct psion_engine *eng, enum label e)
{
    uint8_t al;
    switch (e) {
    case E_START: goto start;
    case E_NEW_GAME: goto new_game;
    case E_POSITION_SET: goto position_set;
    case E_BOARD_COPIED: goto board_copied;
    case E_MOVE_PLAYED: goto move_played;
    case E_NEXT_TURN: goto next_turn;
    case E_OTHER_SIDE: goto other_side;
    case E_PSION_MOVED: goto psion_moved;
    case E_STATUS_SHOWN: goto status_shown;
    case E_KEY_UNKNOWN: goto key_unknown;
    case E_WAIT_FOR_KEY: goto wait_for_key;
    case E_WAIT_IN_SETUP: goto wait_in_setup;
    case E_USER_MOVED: goto user_moved;
    case E_AFTER_COMMAND: goto after_command;
    }
start:                          /* 23B5 */
    /* A game: the tables at 5ABA.., the evaluation's, level 3. */
    for (int sq = -GUARD; sq < 0x100 + GUARD; sq += 2)
        set_cell(PSION_POS(eng), sq, 0xFFFF);           /* the board, all off */
    piece_values_plain(PSION_SEARCH(eng));
    GAME(eng)->level = 3;
    square_tables(PSION_POS(eng));
    if (!new_board(eng))
        goto illegal_position;
new_game:                       /* 23D1 */
    /* A new game: the start position. */
    if (!new_board(eng))
        goto illegal_position;
    time_used(PSION_SEARCH(eng));
    LOOPV(eng)->shown = (uint8_t)(LOOPV(eng)->analysis | LOOPV(eng)->two_player);
    set_ply_word(PSION_SEARCH(eng), 2);
    LIST_BASE(eng, 2) = 0x9074;
    set_ml16(PSION_SEARCH(eng), 0x9074, 0);
    set_ml16(PSION_SEARCH(eng), 0x9076, 0);
    LOOPV(eng)->user = 0;
position_set:                   /* 23FA */
    search_start(eng);
    PSTATE(eng)->reversible = 0;
board_copied:                   /* 2405 */
    copy_board(PSION_POS(eng), psion_o_game_board(eng));
move_played:                    /* 240B */
    /* A move has been played. */
    clear_line(eng);
turn_begins:                    /* 240E */
    unselect(PSION_SEARCH(eng));
    LINE(eng, 2)[1] = 0;
    VARS(eng)->shown_line[0] = 0;
    psion_kept(eng)[KEPT_MARK] = 0xFFFF;
next_turn:                      /* 241D */
    stack_reset(eng);
    if (repeated_twice(PSION_SEARCH(eng))) {
        /* A draw by repetition (or the 50 moves). */
        al = 0xFF;
        goto game_over;
    }
    /* Whose turn: Psion's if the side to move (5A72) is not the user's
     * (725B), unless in two-player mode (7262 = 80). */
    if (!((LOOPV(eng)->user ^ PSTATE(eng)->side) & 0x80))
        goto users_turn;
    if (LOOPV(eng)->two_player & 0x80)
        goto other_side;
    /* Psion's turn. */
    STATE(eng)->unused_5a7e = 0x46;
    STATE(eng)->own_search = 0xFF;
    VARS(eng)->clock_on = 0xFF;
    show_status(eng);
    return PSION_GAME_SEARCH;
psion_moved:                    /* 244D */
    /* The search has returned: Psion plays its move. */
    if (!eng->found)
        goto psion_has_no_move;
    {
        uint16_t si = eng->entry;
        VARS(eng)->clock_on = 0;
        psion_kept(eng)[0] = psion_kept(eng)[1] = 0;
        /* The list's 1FCh bytes below the move to 7C7C (the move list
         * kept for the next search). */
        for (unsigned k = 0; k < 0x1FC; k += 2)
            psion_kept(eng)[2 + k / 2] = ml16(PSION_SEARCH(eng), (uint16_t)(si - 0x1FC + k));
        uint16_t tried;
        make_move(PSION_SEARCH(eng), si, entry_move(eng, si), &tried);
        HIST(eng, next_ply(PSION_SEARCH(eng), si)) = 0;
        record_move(eng, entry_move(eng, si));
    }
    goto next_turn;
psion_has_no_move:              /* 247A */
    /* No move. */
    if (!(STATE(eng)->step & 3)) {
        psion_host_message(0x0C);
        LOOPV(eng)->user = (uint8_t)(~LOOPV(eng)->user);
        goto turn_begins;
    }
    al = 0x82;
    goto mate_or_stalemate;
user_has_no_move:               /* 248E */
    /* The user has no legal move: mate (80) or stalemate (81). */
    al = 0x80;
mate_or_stalemate:              /* 2490 */
    if (!(STATE(eng)->last.flags & 0x80))
        al++;
game_over:                      /* 2498 */
    /* The game is over. */
    LOOPV(eng)->mode = al;
    STATE(eng)->own_search = 0;
    unselect(PSION_SEARCH(eng));
    goto status_shown;
other_side:                     /* 24A6 */
    LOOPV(eng)->user = (uint8_t)(~LOOPV(eng)->user);
    goto move_played;
users_turn:                     /* 24AD */
    if (LOOPV(eng)->two_player & 0x7F)
        goto other_side;
    {
        /* The user's turn: the legal moves (list at 7C32), then the move
         * expected (70A4) or the book's: the hint (7C34). */
        STATE(eng)->own_search = 0;
        show_status(eng);
        LIST_BASE(eng, 2) = USER_LIST_TOP;
        uint16_t list = gen_moves_except(PSION_SEARCH(eng), 0, 0);
        LIST_BASE(eng, 2) = 0x9074;
        uint16_t end = GAME(eng)->history_end;
        uint16_t kept = HIST(eng, end);
        /* 0D8C: the root moves scored (0D92, with 1633 for the root's
         * ply). */
        PLY_ROUTINE(eng, 2) = 0x1633;
        uint16_t best;
        if (!root_scores(PSION_SEARCH(eng), list, &best))
            psion_fault(0x24CF, "the root list returned elsewhere");
        set_search_time(PSION_SEARCH(eng), 0);
        VARS(eng)->clock_on = 1;
        HIST(eng, end) = kept;
        if (best == 0)
            goto user_has_no_move;
        uint16_t hint = LINE(eng, 2)[1];
        uint16_t at = list;
        for (;;) {
            at = (uint16_t)(at - 4);
            uint16_t m = entry_move(eng, at);
            if (!m)
                break;
            if (m == hint) {
                if (!GAME(eng)->level)
                    break;
                if ((GAME(eng)->level & 0x80) || GAME(eng)->easy)
                    goto hint_chosen;
                psion_fault(0x2502, "Psion's pondering (easy mode off) is not supported");
            }
        }
        /* 2547 */
        book_move(eng, list);
        hint = entry_move(eng, list - 4);
    hint_chosen:                    /* 254F */
        set_ml16(PSION_SEARCH(eng), USER_HINT, hint);
    }
    goto wait_for_key;
illegal_position:               /* 26E0 */
    illegal_position(eng);
status_shown:                   /* 2591 */
key_unknown:                    /* 2594 */
    show_status(eng);
wait_for_key:                   /* 2597 */
    /* The input loop: the next key. */
    if (LOOPV(eng)->mode & 0x80)
        return game_over_wait(eng);
    if (LOOPV(eng)->mode)
        goto wait_in_setup;
    VARS(eng)->random = (uint16_t)(VARS(eng)->random + 1);
    return PSION_GAME_INPUT;
wait_in_setup:                  /* 25ED */
    VARS(eng)->clock_on = 0;
    return PSION_GAME_SETUP;
user_moved:                     /* 2606 */
    /* A move typed (its entry). */
    {
        uint16_t si = eng->typed;
        uint16_t tried;
        make_move(PSION_SEARCH(eng), si, entry_move(eng, si), &tried);
        move_typed(PSION_SEARCH(eng));
        struct eval ev;
        evaluation(PSION_SEARCH(eng), si, &ev);
        HIST(eng, next_ply(PSION_SEARCH(eng), si)) = 0;
        record_move(eng, entry_move(eng, si));
    }
    goto move_played;
after_command:                  /* 25D4 */
    /* After a key's handler (AL said what to show: only the drawing
     * differs). */
    goto key_unknown;
}

/* The key at the poll where the loop waits. */
static int key(struct psion_engine *eng, uint8_t k)
{
    struct key r;
    enum input in;
    switch (eng->loop_state) {
    case PSION_GAME_INPUT:
        in = input(eng, k, &r);
        if (in == IN_NEW)
            return eng->loop_state = loop(eng, E_NEW_GAME);
        if (in == IN_PROMPT)
            return eng->loop_state = PSION_GAME_PROMOTION;
        return eng->loop_state = input_done(eng, r);
    case PSION_GAME_SETUP:
        in = input(eng, k, &r);
        if (in == IN_NEW)
            return eng->loop_state = loop(eng, E_NEW_GAME);
        /* 25F5 */
        if (r.none)
            return eng->loop_state = loop(eng, E_WAIT_IN_SETUP);
        LOOPV(eng)->mode = 3;
        if (!r.move)
            return eng->loop_state = dispatch(eng, 0x06BC, r.value);
        return eng->loop_state = loop(eng, handler(eng, 0x2621, r.value));
    case PSION_GAME_OVER:
        in = input(eng, k, &r);
        if (in == IN_NEW)
            return eng->loop_state = loop(eng, E_NEW_GAME);
        /* 0D66 .. 0D48: the board shown again, back to 25A1 with AH 0
         * (not a move). */
        copy_board(PSION_POS(eng), psion_o_game_board(eng));
        r.move = 0;
        return eng->loop_state = input_done(eng, r);
    case PSION_GAME_PROMOTION: {
        /* 075C: the piece. */
        if (k != RB(eng, 0x405A) && key_at_once(eng, k))
            return eng->loop_state = loop(eng, E_NEW_GAME);
        GAME_BOARD(eng, eng->prompt.to) = eng->prompt.piece;
        set_search_time(PSION_SEARCH(eng), eng->prompt.search_time);
        uint16_t at = 0x035F;
        uint8_t letter;
        do {
            at++;
            letter = RB(eng, at);
        } while (letter && k != letter);
        uint8_t bits = RB(eng, at + 4);
        /* 078B: the move with the piece's bits in its from-square, made
         * once from the first of the move's entries; then down the list
         * to the entry that is that move (079B jumps back to the
         * compare, not to the making). */
        uint16_t entry = eng->prompt.first;
        uint16_t move = entry_move(eng, entry);
        move = (uint16_t)((move & 0x00FF) | (((move >> 8) & 0xEE) | bits) << 8);
        while (move != entry_move(eng, entry))
            entry = (uint16_t)(entry - 4);
        move_found(eng, entry, bits, &r);
        return eng->loop_state = input_done(eng, r);
    }
    }
    return eng->loop_state;
}

int psion_game_start(struct psion_engine *eng)
{
    if (psion_engine_data_offset != 0x0360)
        psion_fault(0x23B5, "engine/data.c does not start at 0360");
    return eng->loop_state = loop(eng, E_START);
}

int psion_game_state(struct psion_engine *eng)
{
    return eng->loop_state;
}

/* A command key, where the loop waits for one (`when`: a mask of the
 * states, 1 << PSION_GAME_...). */
static int command(struct psion_engine *eng, uint8_t k, unsigned when)
{
    if (!(when & 1u << eng->loop_state))
        return eng->loop_state;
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
    if (eng->loop_state != PSION_GAME_INPUT)
        return eng->loop_state;
    DISPLAY(eng)->cursor = (uint8_t)square;
    return key(eng, KEY_ENTER);
}

int psion_game_setup_put(struct psion_engine *eng, int square, uint8_t piece)
{
    if (eng->loop_state != PSION_GAME_SETUP)
        return eng->loop_state;
    DISPLAY(eng)->cursor = (uint8_t)square;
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
        uint16_t m = (uint16_t)(0xEEEE & entry_move(eng, at));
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
        letter = RB(eng, at);
    } while (letter && piece != letter);
    uint8_t bits = RB(eng, at + 4);
    uint16_t entry = first;
    uint16_t m = entry_move(eng, entry);
    m = (uint16_t)((m & 0x00FF) | (((m >> 8) & 0xEE) | bits) << 8);
    while (m != entry_move(eng, entry)) {
        entry = (uint16_t)(entry - 4);
        if (!entry_move(eng, entry))
            return 0;
    }
    return entry;
}

/* The pieces of `setup` on the game's board as set-up mode puts them
 * (2621: the letter's code with the colour being set up, its parity
 * bit), and what set-up mode notes (265E: changed if a key was typed for
 * a square; the colour to move): 0 for a letter it does not know. */
static int setup_pieces(struct psion_engine *eng, const struct psion_setup *setup)
{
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
                uint8_t letter = RB(eng, at);
                if (!letter)
                    return 0;
                if (key == letter)
                    break;
            }
            piece = (uint8_t)(colour + RB(eng, at + 7));
            if (psion_parity[piece])
                piece |= 0x40;
        }
        GAME_BOARD(eng, k) = piece;
    }
    /* Changed (265E) if a key was typed for a square. */
    COUNTS(eng)->changed = 0;
    for (int k = 0; k < 0x40; k++)
        if (!setup->keep[k])
            COUNTS(eng)->changed = 3;
    COUNTS(eng)->style = setup->white ? 0 : 0xFF;
    return 1;
}

int psion_game_replay_position(struct psion_engine *eng, const struct psion_setup *setup,
                               const struct psion_move *moves, int n)
{
    if (eng->loop_state == PSION_GAME_SEARCH)
        psion_fault(0x23D1, "a new game during a search");
    /* '$' (0861, 08DC): a new game. */
    key_at_once(eng, RB(eng, 0x403C));
    eng->loop_state = loop(eng, E_NEW_GAME);
    /* '2' (2706): two-player mode. */
    LOOPV(eng)->two_player = 0x80;
    eng->loop_state = loop(eng, E_AFTER_COMMAND);
    if (setup) {
        /* F3 (270E), the pieces, F3 again (267A). */
        setup_mode(eng);
        if (!setup_pieces(eng, setup))
            return -1;
        eng->loop_state = loop(eng, setup_done(eng));
        if (eng->loop_state == PSION_GAME_SETUP)
            return -1;                  /* ILLEGAL POSITION (26E0) */
    }
    for (int i = 0; i < n; i++) {
        if (eng->loop_state != PSION_GAME_INPUT)
            return i;
        uint16_t entry = user_entry(eng, index_square(moves[i].from),
                                    index_square(moves[i].to),
                                    moves[i].promotion);
        if (!entry)
            return i;
        eng->typed = entry;
        eng->loop_state = loop(eng, E_USER_MOVED);
    }
    return n;
}

int psion_game_set_position(struct psion_engine *eng, const struct psion_setup *setup,
                            const struct psion_move *moves, int n)
{
    if (eng->loop_state == PSION_GAME_SEARCH)
        psion_fault(0x23D1, "a new game during a search");
    /* A new game (08DC, 23D1..23FA), in two-player mode (2706). */
    new_game(eng);
    if (!new_board(eng))
        psion_fault(0x23D1, "the start position not set up");
    time_used(PSION_SEARCH(eng));
    LOOPV(eng)->shown = (uint8_t)(LOOPV(eng)->analysis | LOOPV(eng)->two_player);
    LOOPV(eng)->two_player = 0x80;
    set_ply_word(PSION_SEARCH(eng), 2);
    LIST_BASE(eng, 2) = 0x9074;
    set_ml16(PSION_SEARCH(eng), 0x9074, 0);
    set_ml16(PSION_SEARCH(eng), 0x9076, 0);
    LOOPV(eng)->user = 0;
    search_start(eng);
    PSTATE(eng)->reversible = 0;
    if (setup) {
        /* The pieces as set-up mode puts them, then set-up's end (267A):
         * the piece lists, the side to move, the checks. */
        LOOPV(eng)->mode = 3;
        enum label done = setup_pieces(eng, setup) ? setup_done(eng) : illegal_position(eng);
        if (done != E_POSITION_SET && done != E_BOARD_COPIED) {
            eng->loop_state = loop(eng, done);  /* ILLEGAL POSITION (26E0) */
            return -1;
        }
        if (done == E_POSITION_SET) {
            search_start(eng);
            PSTATE(eng)->reversible = 0;
        }
    }
    copy_board(PSION_POS(eng), psion_o_game_board(eng));   /* 2405 */
    stack_reset(eng);
    for (int i = 0; i < n; i++) {
        /* The legal moves (24BD: the user's list), the move among them,
         * made and recorded as a typed one is (2606), and the other
         * side's turn (24A6). */
        LIST_BASE(eng, 2) = USER_LIST_TOP;
        gen_moves_except(PSION_SEARCH(eng), 0, 0);
        LIST_BASE(eng, 2) = 0x9074;
        uint16_t entry = user_entry(eng, index_square(moves[i].from),
                                    index_square(moves[i].to), moves[i].promotion);
        if (!entry) {
            eng->loop_state = PSION_GAME_INPUT;
            return i;
        }
        set_search_time(PSION_SEARCH(eng), 0);         /* 24D7 */
        uint16_t tried;
        make_move(PSION_SEARCH(eng), entry, entry_move(eng, entry), &tried);
        move_typed(PSION_SEARCH(eng));
        struct eval ev;
        evaluation(PSION_SEARCH(eng), entry, &ev);
        HIST(eng, next_ply(PSION_SEARCH(eng), entry)) = 0;
        record_move(eng, entry_move(eng, entry));
        stack_reset(eng);
        LOOPV(eng)->user = (uint8_t)~LOOPV(eng)->user;
        if (repeated_twice(PSION_SEARCH(eng))) {
            /* A draw by repetition or the 50 moves (241D, 2498): the game
             * is over, and takes no more moves. */
            LOOPV(eng)->mode = 0xFF;
            STATE(eng)->own_search = 0;
            unselect(PSION_SEARCH(eng));
            eng->loop_state = loop(eng, E_STATUS_SHOWN);
            return i + 1;
        }
    }
    eng->loop_state = PSION_GAME_INPUT;
    return n;
}

int psion_game_think(struct psion_engine *eng, uint16_t *move)
{
    if (eng->loop_state != PSION_GAME_INPUT && eng->loop_state != PSION_GAME_OVER)
        return -1;
    if (eng->loop_state == PSION_GAME_OVER) {
        /* 0D48: the board shown again, as for any key there. */
        copy_board(PSION_POS(eng), psion_o_game_board(eng));
    }
    /* 'C' (273B). */
    eng->loop_state = loop(eng, compute(eng));
    if (eng->loop_state != PSION_GAME_SEARCH)
        return -1;
    eng->found = search_driver(eng, &eng->entry);
    eng->loop_state = PSION_GAME_SEARCHED;
    if (!eng->found)
        return 0;
    *move = entry_move(eng, eng->entry);
    return 1;
}

int psion_game_search(struct psion_engine *eng)
{
    if (eng->loop_state != PSION_GAME_SEARCH)
        return eng->loop_state;
    /* 244A: the search: whether it found a move, and its entry. */
    eng->found = search_driver(eng, &eng->entry);
    return eng->loop_state = PSION_GAME_SEARCHED;
}

int psion_game_play(struct psion_engine *eng)
{
    if (eng->loop_state != PSION_GAME_SEARCHED)
        return eng->loop_state;
    return eng->loop_state = loop(eng, E_PSION_MOVED);
}

uint8_t psion_game_level(struct psion_engine *eng) { return GAME(eng)->level; }
void psion_game_set_level(struct psion_engine *eng, uint8_t level) { GAME(eng)->level = (uint8_t)(level); }
int psion_game_easy_on(struct psion_engine *eng) { return GAME(eng)->easy != 0; }
void psion_game_set_easy(struct psion_engine *eng, int on) { GAME(eng)->easy = on ? 0xFF : 0; }
int psion_game_two_player_on(struct psion_engine *eng) { return LOOPV(eng)->two_player == 0x80; }

/* The end of the game, from the game loop's mode (5A6A: FFh a draw,
 * 80h/82h checkmate, 81h/83h stalemate), as 04CD shows it. */
enum psion_game_end psion_game_end(struct psion_engine *eng)
{
    uint8_t mode = LOOPV(eng)->mode;
    if (!(mode & 0x80))
        return PSION_END_NONE;
    uint8_t next = (uint8_t)(mode + 1);
    return next == 0 ? PSION_END_DRAW : (next & 1) ? PSION_END_CHECKMATE : PSION_END_STALEMATE;
}
uint16_t psion_game_ply(struct psion_engine *eng) { return GAME(eng)->ply; }
uint8_t psion_game_iteration(struct psion_engine *eng) { return STATE(eng)->step; }

uint8_t psion_game_square(struct psion_engine *eng, int file, int rank)
{
    return CELL(eng, (7 - rank) * 0x20 + file * 2).piece;
}

void psion_game_add_random(struct psion_engine *eng, uint16_t n)
{
    VARS(eng)->random = (uint16_t)(VARS(eng)->random + n);
}

void psion_game_set_random(struct psion_engine *eng, uint16_t n)
{
    VARS(eng)->random = n;
}

void psion_game_clear_killers(struct psion_engine *eng)
{
    /* All 0 in the image (psion_engine_load()). */
    memset(SEARCH(eng)->killer, 0, sizeof SEARCH(eng)->killer);
}

void psion_game_move_now(struct psion_engine *eng)
{
    LOOPV(eng)->two_player = 0;
    STATE(eng)->time_up = 1;
}

void psion_game_set_times(struct psion_engine *eng, uint16_t target, uint16_t limit, uint16_t spent)
{
    STATE(eng)->time_normal = (uint16_t)(target);
    STATE(eng)->time_most = (uint16_t)(limit);
    VARS(eng)->pondered = (uint16_t)(spent);
    STATE(eng)->search_time = 0;
}

/* 0B7B, Psion's clock, once per Psion's second (in Psion, from the timer
 * interrupt; it saves all registers): while the clock runs (713F), the
 * time of the search (5A7C) counts up; at a timed level, in Psion's
 * own search, reaching the most time for the move (5A7A) is "time up"
 * (5A6D), unless the iteration's step says not yet (5A67 bit 7) or the
 * level is Infinite. (The rest draws the clock.) */
void psion_game_clock_tick(struct psion_engine *eng)
{
    if (!VARS(eng)->clock_on)
        return;
    set_search_time(PSION_SEARCH(eng), (uint16_t)(STATE(eng)->search_time + 1));
    if ((STATE(eng)->own_search & 0x80) && STATE(eng)->search_time == STATE(eng)->time_most &&
        !(STATE(eng)->step & 0x80) && GAME(eng)->level != 0x0D)
        STATE(eng)->time_up = 1;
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
