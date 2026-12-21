/* The game (Psion Chess 2.13), rewritten by hand from the lifted code
 * (tools/lift.py): what Psion does between its searches, as operations
 * the adapter calls: a position set, a move played, Psion's move found.
 * There is no loop: what comes next (whose turn it is, whether the game
 * is over) the adapter decides.
 *
 *   23B5..2660  Lang's game loop: the start (23B5), a new game (23D1), a
 *               move played (240B, 241D), the call of the search (244A)
 *               and Psion's move (244D), the user's turn (24AD), the
 *               user's move (2606)
 *   0599, 075C  a move typed, found in the list of the legal moves; the
 *               piece of a promotion
 *   08DC        a new game ('$'), before 23D1
 *   2621, 267A  set-up mode: a piece put, the end
 *   0B7B        during a search: the clock
 *
 * Psion's keys, its messages, two-player mode and its takeback are gone
 * (phase 12, docs/porting/plan.md).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#include <string.h>
#include "psion_engine.h"
#include "board.h"
#include "moves.h"
#include "eval.h"
#include "search.h"
#include "schedule.h"
#include "game.h"
#include "vars_engine.h"

/* 0987: a move of the user's: the default time per move (7266) moved
 * towards the time the user took (5A7C). */
static void user_time(struct psion_searcher *sr)
{
    uint16_t t = GAME(sr)->time_default;
    uint16_t a = (uint16_t)((uint16_t)(t << 3) - t + STATE(sr)->search_time);
    a >>= 3;
    GAME(sr)->time_default = (uint16_t)(a ? a : 1);
}

/* 0C26: a move played: the game's board (5A00) from the search board. */
static void record_move(struct psion_engine *eng, uint16_t move)
{
#ifdef PSION_TRACE
    psion_trace_move(move);
#endif
    (void)move;
    copy_board(PSION_POS(eng), psion_o_game_board(eng));
}

/* 240B, 240E: a turn begins: no move expected, no line shown. */
static void turn_begins(struct psion_engine *eng)
{
    LINE(eng, 2)[1] = 0;
    VARS(eng)->shown_line[0] = 0;
    psion_stack_reset(eng);             /* 241D */
}

/* 23D1: a new game: the start position. */
static void new_game(struct psion_engine *eng)
{
    /* 08DC: the game before it, ended. */
    uint8_t searching = STATE(eng)->own_search;
    if (searching)
        HIST(eng, GAME(eng)->history_end) = 0;
    if (GAME(eng)->start_ply != 0)
        HIST(eng, HISTORY_FIRST) = 0;
    eng->drawn = 0;
    if (!new_board(eng))
        psion_fault(0x23D1, "the start position not set up");
    time_used(PSION_SEARCH(eng));
    set_ply_word(PSION_SEARCH(eng), 2);
    LIST_BASE(eng, 2) = 0x9074;
    set_ml16(PSION_SEARCH(eng), 0x9074, 0);
    set_ml16(PSION_SEARCH(eng), 0x9076, 0);
    /* 23FA */
    search_start(eng);
    PSTATE(eng)->reversible = 0;
    copy_board(PSION_POS(eng), psion_o_game_board(eng));    /* 2405 */
}

/* The move made last (5A6E) cleared. */
static void no_last_move(struct psion_searcher *sr)
{
    set_emove(&STATE(sr)->last, 0);
    STATE(sr)->last.target = STATE(sr)->last.flags = 0;
}

/* The code of a piece put in set-up mode (2621: the tables at 06DE and
 * 06E5), white; 0 for none. */
static uint8_t piece_code(char letter)
{
    switch (letter & ~0x20) {           /* upper case */
    case 'P': return 0x2C;
    case 'N': return 0x24;
    case 'B': return 0x1C;
    case 'R': return 0x0E;
    case 'Q': return 0x17;
    case 'K': return 0x05;
    }
    return 0;
}

/* A position set up from a new game, as set-up mode does it: the pieces
 * on the game's board (2621: a piece's code with its colour and its
 * parity bit), then, if anything was changed, its end (267A): the piece
 * lists, the side to move, the checks. Returns 0 for a position Psion
 * does not take (26E0, ILLEGAL POSITION). */
static int set_up(struct psion_engine *eng, const struct psion_setup *setup)
{
    int changed = !setup->white;
    for (int k = 0; k < 0x40; k++) {
        if (setup->keep[k])
            continue;
        changed = 1;
        uint8_t piece = 0;
        char c = setup->piece[k];
        if (c) {
            piece = piece_code(c);
            if (!piece)
                return 0;
            if (c & 0x20)
                piece |= 0x80;
            if (psion_parity[piece])
                piece |= 0x40;
        }
        GAME_BOARD(eng, k) = piece;
    }
    uint8_t colour = setup->white ? 0 : 0xFF;
    COUNTS(eng)->style = colour;
    if (!changed)
        return 1;
    PSTATE(eng)->side = colour;
    GAME(eng)->ply = colour ? 0x15 : 0x14;
    if (!setup_board(eng))
        return 0;
    no_last_move(PSION_SEARCH(eng));
    gives_check(PSION_SEARCH(eng), 0x5A6E);
    if (STATE(eng)->last.flags & 0x80)
        return 0;                       /* the side not to move in check */
    HIST(eng, HISTORY_FIRST) = 0;
    no_last_move(PSION_SEARCH(eng));
    PSTATE(eng)->side = (uint8_t)(~PSTATE(eng)->side);
    gives_check(PSION_SEARCH(eng), 0x5A6E);
    PSTATE(eng)->side = (uint8_t)(~PSTATE(eng)->side);
    time_used(PSION_SEARCH(eng));
    search_start(eng);                  /* 23FA */
    PSTATE(eng)->reversible = 0;
    copy_board(PSION_POS(eng), psion_o_game_board(eng));
    return 1;
}

/* The legal moves of the user's side, in the user's list. Returns the
 * list's start. */
static uint16_t user_moves(struct psion_engine *eng)
{
    LIST_BASE(eng, 2) = USER_LIST_TOP;
    uint16_t list = gen_moves_except(PSION_SEARCH(eng), 0, 0);
    LIST_BASE(eng, 2) = 0x9074;
    return list;
}

/* 24AD: the user's turn, with Keep State only: what Psion does while the
 * user's move is awaited changes what its next search starts from. The
 * legal moves are scored (the killers), and the hint looked for: the
 * move expected (70A4) or else the book's (the random number); then the
 * input loop counts the random number up (2597). */
static void users_turn(struct psion_engine *eng)
{
    turn_begins(eng);
    STATE(eng)->own_search = 0;
    uint16_t list = user_moves(eng);
    uint16_t end = GAME(eng)->history_end;
    uint16_t kept = HIST(eng, end);
    /* 0D8C: the root moves scored (0D92, with 1633 for the root's
     * ply). */
    PLY_ROUTINE(eng, 2) = 0x1633;
    uint16_t best;
    if (!root_scores(PSION_SEARCH(eng), list, &best))
        psion_fault(0x24CF, "the root list returned elsewhere");
    set_search_time(PSION_SEARCH(eng), 0);
    HIST(eng, end) = kept;
    if (best == 0)
        return;                         /* 248E: no legal move */
    uint16_t expected = GAME(eng)->level ? LINE(eng, 2)[1] : 0;
    uint16_t at = list, m;
    do {
        at = (uint16_t)(at - 4);
        m = entry_move(eng, at);
    } while (m && m != expected);
    if (!m)
        book_move(eng, list);           /* 2547 */
    VARS(eng)->random = (uint16_t)(VARS(eng)->random + 1);
}

/* The entry of a move in the user's list, as Enter on its squares finds
 * it (0599) and the promotion prompt (075C): 0 if there is none. */
static uint16_t user_entry(struct psion_engine *eng, const struct psion_move *move)
{
    uint16_t squares = (uint16_t)((index_square(move->from) << 8 | index_square(move->to)) & 0xEEEE);
    /* A promotion has an entry for each piece, told apart by the bits 11h
     * of the from-square (the letters at 0360, the bits at 0364). */
    uint8_t bits = move->promotion == 'R' ? 0x01 : move->promotion == 'B' ? 0x10
                 : move->promotion == 'N' ? 0x11 : 0x00;
    uint16_t first = 0;
    for (uint16_t at = USER_LIST_TOP;;) {
        at = (uint16_t)(at - 4);
        uint16_t m = entry_move(eng, at);
        if (!(m & 0xEEEE))
            break;
        if ((m & 0xEEEE) != squares)
            continue;
        if (!first) {
            first = at;
            continue;
        }
        /* A second entry: a promotion. */
        uint16_t wanted = (uint16_t)((entry_move(eng, first) & 0xEEFF) | bits << 8);
        for (at = first; (m = entry_move(eng, at)) != 0; at = (uint16_t)(at - 4))
            if (m == wanted)
                return at;
        return 0;
    }
    return first;
}

/* The move at `entry` made and recorded in the game: 2606 the user's,
 * 244D Psion's; then the draw test (241D). */
static void play(struct psion_engine *eng, uint16_t entry, int users)
{
    uint16_t move = entry_move(eng, entry), tried;
    make_move(PSION_SEARCH(eng), entry, move, &tried);
    if (users) {
        user_time(PSION_SEARCH(eng));
        struct eval ev;
        evaluation(PSION_SEARCH(eng), entry, &ev);
    }
    HIST(eng, next_ply(PSION_SEARCH(eng), entry)) = 0;
    record_move(eng, move);
    psion_stack_reset(eng);
    /* By repetition, or the 50 moves. */
    if (repeated_twice(PSION_SEARCH(eng))) {
        eng->drawn = 1;
        STATE(eng)->own_search = 0;
    }
}

void psion_game_start(struct psion_engine *eng)
{
    if (psion_engine_data_offset != 0x0360)
        psion_fault(0x23B5, "engine/data.c does not start at 0360");
    /* 23B5: the board, all off; the evaluation's tables; level 3. */
    for (int sq = -GUARD; sq < 0x100 + GUARD; sq += 2)
        set_cell(PSION_POS(eng), sq, 0xFFFF);
    piece_values_plain(PSION_SEARCH(eng));
    GAME(eng)->level = 3;
    square_tables(PSION_POS(eng));
    if (!new_board(eng))
        psion_fault(0x23B5, "the start position not set up");
    new_game(eng);
    /* As psion-uci has it (for Keep State): the user's turn, and the
     * key for two-player mode, after which the input loop counts too. */
    users_turn(eng);
    VARS(eng)->random = (uint16_t)(VARS(eng)->random + 1);
}

int psion_game_set_position(struct psion_engine *eng, const struct psion_setup *setup,
                            const struct psion_move *moves, int n, int keep_state)
{
    new_game(eng);
    if (keep_state) {
        users_turn(eng);
        VARS(eng)->random = (uint16_t)(VARS(eng)->random + 1);  /* the key '2' */
    }
    if (setup) {
        if (!set_up(eng, setup))
            return -1;
        if (keep_state)
            users_turn(eng);
    }
    psion_stack_reset(eng);
    for (int i = 0; i < n; i++) {
        if (eng->drawn || !psion_game_play(eng, &moves[i]))
            return i;
        if (keep_state && !eng->drawn)
            users_turn(eng);
    }
    return n;
}

int psion_game_play(struct psion_engine *eng, const struct psion_move *move)
{
    user_moves(eng);
    uint16_t entry = user_entry(eng, move);
    if (!entry)
        return 0;
    set_search_time(PSION_SEARCH(eng), 0);          /* 24D7 */
    play(eng, entry, 1);
    return 1;
}

int psion_game_think(struct psion_engine *eng, uint16_t *move)
{
    if (eng->drawn)
        return -1;
    turn_begins(eng);
    STATE(eng)->own_search = 0xFF;
    VARS(eng)->clock_on = 0xFF;
    int found = search_driver(eng, &eng->found);     /* 244A */
    VARS(eng)->clock_on = 0;
    if (!found) {
        eng->found = 0;
        return 0;
    }
    *move = entry_move(eng, eng->found);
    return 1;
}

void psion_game_play_found(struct psion_engine *eng)
{
    if (eng->found)
        play(eng, eng->found, 0);
    eng->found = 0;
}

int psion_game_drawn(struct psion_engine *eng) { return eng->drawn; }
void psion_game_set_level(struct psion_engine *eng, uint8_t level) { GAME(eng)->level = level; }
void psion_game_set_easy(struct psion_engine *eng, int on) { GAME(eng)->easy = on ? 0xFF : 0; }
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
