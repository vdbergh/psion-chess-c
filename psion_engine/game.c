/* The game (Psion Chess 2.13): what Psion does between its searches, as
 * operations the adapter calls: a position set, a move played, Psion's move
 * found. There is no loop: what comes next (whose turn it is, whether the
 * game is over) the adapter decides.
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * Psion's keys, its messages, two-player mode and its takeback are gone.
 */
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "psion_engine.h"
#include "board.h"
#include "moves.h"
#include "words.h"
#include "eval.h"
#include "search.h"
#include "schedule.h"
#include "book.h"
#include "vars_engine.h"

/* A move of the user's: the default time per move moved
 * towards the time the user took. */
static void user_time(struct psion_searcher *sr)
{
    uint16_t t = GAME(sr)->time_default;
    uint16_t a = (uint16_t)((uint16_t)(t << 3) - t + level_seconds(STATE(sr)->search_time));
    a >>= 3;
    GAME(sr)->time_default = (uint16_t)(a ? a : 1);
}

/* The board's pieces as FEN letters by square (0 = a8). */
static void board_letters(struct psion_engine *eng, char board[64]);

/* A move played: the game's board from the search board. */
static void record_move(struct psion_engine *eng)
{
    copy_board(PSION_POS(eng), psion_o_game_board(eng));
}

/* A turn begins: no move expected. */
static void turn_begins(struct psion_engine *eng)
{
    LINE(eng, 2)[1] = 0;
    LONG_LINE(eng, 2)[1] = 0;
    psion_stack_reset(eng);
}

/* A new game: the start position. */
static void new_game(struct psion_engine *eng)
{
    /* The game before it, ended. */
    uint8_t searching = STATE(eng)->own_search;
    if (searching)
        HIST(eng, GAME(eng)->history_end) = 0;
    if (GAME(eng)->start_ply != 0)
        HIST(eng, HISTORY_FIRST) = 0;
    eng->drawn = 0;
    eng->psion_drawn = 0;
    eng->halfmoves = 0;
    eng->repeat_floor = 0;
    eng->found = 0;
    eng->from_book = 0;
    eng->sr.ply_offset = 0;
    eng->sr.plies_base = 0;
    eng->sr.plies_known = 1;
    if (!new_board(eng))
        engine_fault(eng, "the start position not set up");
    time_used(PSION_SEARCH(eng));
    LIST_BASE(eng, 0) = 2;              /* the ply counter: the root */
    LIST_BASE(eng, 2) = SEARCH_LIST_TOP;
    set_ml16(PSION_SEARCH(eng), SEARCH_LIST_TOP, 0);
    set_ml16(PSION_SEARCH(eng), SEARCH_LIST_TOP + 2, 0);

    search_start(eng);
    PSTATE(eng)->reversible = 0;
    copy_board(PSION_POS(eng), psion_o_game_board(eng));
}

/* The move made last cleared. */
static void no_last_move(struct psion_searcher *sr)
{
    set_emove(&STATE(sr)->last, 0);
    STATE(sr)->last.target = STATE(sr)->last.flags = 0;
}

/* The code of a piece put in set-up mode, white; 0 for none. */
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

/* The start position by square numbers (0 = a8). */
static const char start_pieces[] =
    "rnbqkbnrpppppppp................................PPPPPPPPRNBQKBNR";

/* The squares that keep the start position's piece (and so a king's or a
 * rook's castling rights), as psion-uci typed a position into Psion's
 * set-up mode: with any castling right, every square as in the start
 * position, empty ones too; but not a rook without its right. A right
 * counts only with its king and rook on their squares. Returns whether
 * the position is the start position, White to move with all four rights. */
static int kept_squares(const struct psion_setup *setup, uint8_t keep[64])
{
    static const struct {
        unsigned right;
        int king, rook;
    } rights[4] = {
        {PSION_CASTLE_WK, 60, 63}, {PSION_CASTLE_WQ, 60, 56},
        {PSION_CASTLE_BK, 4, 7}, {PSION_CASTLE_BQ, 4, 0},
    };
    unsigned valid = 0;
    for (int i = 0; i < 4; i++)
        if ((setup->castling & rights[i].right) &&
            setup->piece[rights[i].king] == start_pieces[rights[i].king] &&
            setup->piece[rights[i].rook] == start_pieces[rights[i].rook])
            valid |= rights[i].right;
    int start = setup->white && valid == 0x0F;
    for (int k = 0; k < 0x40; k++) {
        char c = setup->piece[k] ? setup->piece[k] : '.';
        keep[k] = valid && c == start_pieces[k];
        start &= c == start_pieces[k];
    }
    for (int i = 0; i < 4; i++)
        if (!(valid & rights[i].right))
            keep[rights[i].rook] = 0;
    return start;
}

/* A position set up from a new game, as set-up mode does it: the pieces
 * on the game's board (a piece's code with its colour and its
 * parity bit), but for those kept (kept_squares()), then, if anything was
 * changed, its end: the piece lists, the side to move, the checks.
 * Returns 0 for a position Psion does not take (ILLEGAL POSITION). */
static int set_up(struct psion_engine *eng, const struct psion_setup *setup, const uint8_t keep[64])
{
    int changed = !setup->white;
    for (int k = 0; k < 0x40; k++) {
        if (keep[k])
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
            if (psion_parity(piece))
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
    if (!eng->sr.strict && setup->plies >= 0 && setup->plies < 0x4000)
        eng->sr.ply_offset = setup->plies - GAME(eng)->ply;
    eng->sr.plies_known = setup->plies >= 0;
    eng->sr.plies_base = setup->plies - GAME(eng)->ply;
    eng->halfmoves = setup->halfmoves > 0 ? setup->halfmoves : 0;
    eng->repeat_floor = 0;
    if (!setup_board(eng))
        return 0;
    no_last_move(PSION_SEARCH(eng));
    gives_check(PSION_SEARCH(eng), LAST_MOVE);
    if (STATE(eng)->last.flags & ENTRY_CHECK)
        return 0;                       /* the side not to move in check */
    HIST(eng, HISTORY_FIRST) = 0;
    no_last_move(PSION_SEARCH(eng));
    PSTATE(eng)->side = (uint8_t)(~PSTATE(eng)->side);
    gives_check(PSION_SEARCH(eng), LAST_MOVE);
    PSTATE(eng)->side = (uint8_t)(~PSTATE(eng)->side);
    time_used(PSION_SEARCH(eng));
    search_start(eng);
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
    LIST_BASE(eng, 2) = SEARCH_LIST_TOP;
    return list;
}

/* The user's turn, when strict only: what Psion does while the
 * user's move is awaited changes what its next search starts from. The
 * legal moves are scored (the killers), and the hint looked for: the
 * move expected or else the book's (the random number); then the
 * input loop counts the random number up. */
static void users_turn(struct psion_engine *eng)
{
    turn_begins(eng);
    STATE(eng)->own_search = 0;
    uint16_t list = user_moves(eng);
    uint16_t end = GAME(eng)->history_end;
    uint16_t kept = HIST(eng, end);
    /* The root moves scored: at the root every move goes deeper. */
    PLY_ROUTINE(eng, 2) = ROUTINE_DEEPER;
    uint16_t best;
    if (!root_scores(PSION_SEARCH(eng), list, &best))
        engine_fault(eng, "the root list returned elsewhere");
    STATE(eng)->search_time = 0;
    HIST(eng, end) = kept;
    if (best == 0)
        return;                         /* no legal move */
    uint16_t expected = GAME(eng)->level ? LINE(eng, 2)[1] : 0;
    uint16_t at = list, m;
    do {
        at = (uint16_t)(at - 4);
        m = entry_move(eng, at);
    } while (m && m != expected);
    if (!m)
        book_move(eng, list);
    VARS(eng)->random = (uint16_t)(VARS(eng)->random + 1);
}

/* The entry of a move in the user's list, as Enter on its squares finds
 * it and the promotion prompt: 0 if there is none, and for a promotion
 * without its piece (Q, R, B or N) or a piece on another move. */
static uint16_t user_entry(struct psion_engine *eng, const struct psion_move *move)
{
    if (move->promotion && !strchr("QRBN", move->promotion))
        return 0;
    uint16_t squares = (uint16_t)((index_square(move->from) << 8 | index_square(move->to)) & 0xEEEE);
    /* A promotion has an entry for each piece, told apart by the bits 11h of
     * the from-square. */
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
        if (!move->promotion)
            return 0;
        uint16_t wanted = (uint16_t)((entry_move(eng, first) & 0xEEFF) | bits << 8);
        for (at = first; (m = entry_move(eng, at)) != 0; at = (uint16_t)(at - 4))
            if (m == wanted)
                return at;
        return 0;
    }
    return move->promotion ? 0 : first;
}

/* Whether a pawn of the side to move can take en passant on the square ep
 * legally (not pinned, its king not left in check): only then is the
 * position after the double step another for the repetition (FIDE, 9.2.3).
 * Lang's make tests it; the position is unchanged. */
static int en_passant_legal(struct psion_engine *eng, int ep)
{
    char board[64];
    board_letters(eng, board);
    for (uint16_t at = user_moves(eng);;) {
        at = (uint16_t)(at - 4);
        uint16_t m = entry_move(eng, at);
        if (!(m & 0xEEEE))
            return 0;
        struct psion_move pm;
        psion_word_move(board, m, &pm);
        if (pm.to == ep && (board[pm.from] == 'P' || board[pm.from] == 'p') &&
            legal_move(PSION_SEARCH(eng), at, m))
            return 1;
    }
}

/* The move at `entry` made and recorded in the game, the user's or Psion's;
 * then the draw test. */
/* Who plays a move, and from which list (play()). */
enum mover {
    PSIONS_FOUND,       /* Psion's move found, from the search's root list (244D) */
    PSIONS_SIDE,        /* another move for the side searched for: from the
                           user's list, evaluated, but no user's time */
    USERS               /* the user's: evaluated, the user's time */
};

static int play(struct psion_engine *eng, uint16_t entry, enum mover by)
{
    uint16_t move = entry_move(eng, entry), tried;
    char board[64];
    struct psion_move played;
    eng->search_n = 0;                  /* the search moves were the old position's */
    eng->waited = 0;                    /* the next move's time starts */
    board_letters(eng, board);
    psion_word_move(board, move, &played);
    /* Lang's make tests legality and takes an illegal move back (0). The
     * port's list of the user's moves is not cleaned of illegal ones, as
     * Psion's user's turn did, so such a move is refused here and the game
     * stays as it was (phase 58, docs/porting/plan.md). */
    struct psion_setup before, after;
    if (!eng->sr.strict)
        psion_game_get_position(eng, &before);
    if (!make_move(PSION_SEARCH(eng), entry, move, &tried))
        return 0;
    /* The game changes: the move found is no longer one to play. */
    eng->found = 0;
    eng->from_book = 0;
    /* A move from the user's list is evaluated, as Psion did for the
     * user's move; the search did it for the root list's. */
    eng->user_moved = by == USERS;      /* its time: at the next search's start */
    if (by != PSIONS_FOUND) {
        struct eval ev;
        evaluation(PSION_SEARCH(eng), entry, &ev);
    }
    HIST(eng, next_ply(PSION_SEARCH(eng), entry)) = 0;
    record_move(eng);
    psion_stack_reset(eng);
    /* Psion's draw: by repetition, or the 50 moves. It ends the game only
     * when strict (bug 1, docs/bugs.md: its test ignores the en passant and
     * castling rights). */
    /* The rules' halfmove clock, in both modes (psion_game_get_position());
     * strict, Psion's draw has its own count. Not Psion's; no search reads
     * it. */
    char mover = board[played.from];
    eng->halfmoves = mover == 'P' || mover == 'p' || board[played.to] ? 0
                     : eng->halfmoves < INT_MAX ? eng->halfmoves + 1 : INT_MAX;
    int psion_draw = repeated_twice(PSION_SEARCH(eng));
    if (psion_draw) {
        if (eng->sr.strict)
            eng->drawn = 1;
        STATE(eng)->own_search = 0;
    }
    if (eng->sr.strict) {
        eng->psion_drawn = !psion_draw ? 0
                           : PSTATE(eng)->reversible >= 0x64 ? PSION_GAME_FIFTY
                                                              : PSION_GAME_REPETITION;
        return 1;
    }
    /* In the default mode, the rules' draw for psion_game_status(), on Psion's
     * test: its walk back stops where the castling or en passant rights were
     * other (the position after a move that lost a right; the one after a
     * double step that can be taken en passant); the fifty moves from the
     * halfmove clock (psion_game_status()). Not Psion's; no search reads
     * either. */
    psion_game_get_position(eng, &after);
    uint16_t now = GAME(eng)->history_end;
    if (after.castling != before.castling)
        eng->repeat_floor = now;
    if (after.ep >= 0 && en_passant_legal(eng, after.ep))
        eng->repeat_floor = (uint16_t)(now + 1);
    eng->psion_drawn = repeated_since(PSION_SEARCH(eng), eng->repeat_floor) ? PSION_GAME_REPETITION : 0;
    return 1;
}

void game_start(struct psion_engine *eng)
{
    /* The board, all off; the evaluation's tables; level 3. */
    for (int sq = -GUARD; sq < 0x100 + GUARD; sq += 2)
        set_cell(PSION_POS(eng), sq, 0xFFFF);
    piece_values_plain(PSION_SEARCH(eng));
    GAME(eng)->level = 3;
    square_tables(PSION_POS(eng));
    if (!new_board(eng))
        engine_fault(eng, "the start position not set up");
    new_game(eng);
    /* As psion-uci has it (when strict): the user's turn, and the
     * random number counted on as by psion-uci's key '2' (two-player
     * mode), after which its input loop counts too. */
    users_turn(eng);
    VARS(eng)->random = (uint16_t)(VARS(eng)->random + 1);
}

/* A new game, bare: no user's turn, whatever the mode. */
static void bare_new_game(struct psion_engine *eng)
{
    new_game(eng);
    psion_stack_reset(eng);
}

/* An en passant square (setup->ep) as Psion can take it: from the last
 * move played. The position before the pawn's double step in *before, and
 * the step in *step: 1. 0 if no pawn can take (the square is ignored), -1
 * if the square does not fit the position. */
static int en_passant(const struct psion_setup *setup, struct psion_setup *before,
                      struct psion_move *step)
{
    int e = setup->ep, white = setup->white;
    int dir = white ? 8 : -8;           /* from the square to the pawn */
    char pawn = white ? 'p' : 'P', own = white ? 'P' : 'p';
    if (e < 0 || e > 63 || e / 8 != (white ? 2 : 5) || setup->piece[e + dir] != pawn ||
        setup->piece[e] || setup->piece[e - dir])
        return -1;
    int at = e + dir, file = e % 8;
    if ((file == 0 || setup->piece[at - 1] != own) && (file == 7 || setup->piece[at + 1] != own))
        return 0;
    *before = *setup;
    before->piece[at] = 0;
    before->piece[e - dir] = pawn;
    before->white = !white;
    before->ep = -1;
    if (before->plies > 0)
        before->plies--;
    step->from = (uint8_t)(e - dir);
    step->to = (uint8_t)at;
    step->promotion = 0;
    return 1;
}

static int set_position(struct psion_engine *eng, const struct psion_setup *setup)
{
    int strict = eng->sr.strict;
    struct psion_setup before;
    struct psion_move step;
    int stepped = 0;
    uint8_t keep[64];
    eng->sr.noticed = 0;
    eng->search_n = 0;                  /* the search moves were the old position's */
    eng->waited = 0;
    eng->user_moved = 0;
    if (setup && setup->ep >= 0) {
        stepped = en_passant(setup, &before, &step);
        if (stepped < 0)
            return -1;
        if (stepped)
            setup = &before;
    }
    if (setup && kept_squares(setup, keep) && !stepped)
        setup = NULL;                      /* the start position: a new game */
    new_game(eng);
    if (strict) {
        users_turn(eng);
        VARS(eng)->random = (uint16_t)(VARS(eng)->random + 1);  /* psion-uci's key '2' */
    }
    if (setup) {
        if (!set_up(eng, setup, keep))
            return -1;
        if (strict)
            users_turn(eng);
    }
    psion_stack_reset(eng);
    if (stepped) {
        /* The double step: part of the set-up. */
        int played = psion_game_play(eng, &step);
        if (played < 0)
            return -1;
    }
    return 0;
}

int psion_game_set_position(struct psion_engine *eng, const struct psion_setup *setup)
{
    /* Input that is manifestly wrong is refused, not corrected (but for
     * castling rights without their king and rook, and an en passant square
     * no pawn can take: kept_squares(), en_passant()). */
    int wrong = setup && (setup->plies < -1 || setup->halfmoves < 0 ||
                          (setup->castling & ~0x0Fu));
    int played = wrong ? -1 : set_position(eng, setup);
    /* A set-up refused may have been written in part: a new game instead,
     * so that the engine is never left with a position it cannot search.
     * Not Psion's. */
    if (played < 0)
        bare_new_game(eng);
    return played;
}

void psion_game_new(struct psion_engine *eng)
{
    set_position(eng, NULL);
}

static int play_move(struct psion_engine *eng, const struct psion_move *move)
{
    /* The first move after psion_game_think() is Psion's own: its side is
     * the side searched for. The move found is played from the search's
     * root list (244D); another, from the user's. Any later move is the
     * user's. */
    if (eng->found) {
        struct psion_move found;
        psion_word_move(eng->sr.root, entry_move(eng, eng->found), &found);
        if (found.from == move->from && found.to == move->to &&
            found.promotion == move->promotion)
            return play(eng, eng->found, PSIONS_FOUND);
    }
    int psions = eng->found != 0;
    user_moves(eng);
    uint16_t entry = user_entry(eng, move);
    if (!entry)
        return 0;
    return play(eng, entry, psions ? PSIONS_SIDE : USERS);
}

int psion_game_play(struct psion_engine *eng, const struct psion_move *move)
{
    /* Strict, no move after Psion's draw (the game is over for Psion); and
     * after each move Psion's user's turn, as psion-uci's Psion waiting for
     * the next move typed: the legal moves scored and the book asked for a
     * hint (the killers and the random number change). */
    if (eng->drawn || !play_move(eng, move))
        return -1;
    if (eng->sr.strict && !eng->drawn)
        users_turn(eng);
    return 0;
}

static void book_reply(const struct psion_engine *eng, struct psion_move *move);

static void think(struct psion_engine *eng, struct psion_think *result);

void psion_game_think(struct psion_engine *eng, struct psion_think *result)
{
    /* In the default mode, the random number stays as it was: the book's draws
     * (psion_random_next()) do not carry over, so that the same search
     * gives the same result. Strict, they do, as in Psion. */
    uint16_t random = VARS(eng)->random;
    think(eng, result);
    if (!eng->sr.strict)
        VARS(eng)->random = random;
}

static void think(struct psion_engine *eng, struct psion_think *result)
{
    result->move = result->ponder = PSION_MOVE_NONE;
    result->end = PSION_END_GAME_OVER;
    if (eng->drawn)
        return;
    eng->search_end = PSION_END_GAME_OVER;
    eng->sr.noticed = 0;
    /* In the default mode, each search starts from no killers: Psion carried
     * them from search to search. */
    if (!eng->sr.strict)
        memset(SEARCH(eng)->killer, 0, sizeof SEARCH(eng)->killer);
    GAME(eng)->level = eng->sr.mode_level;
    turn_begins(eng);
    board_letters(eng, eng->sr.root);
    eng->from_book = 0;
    eng->moved_now = 0;
    eng->sr.n_lines = 0;
    eng->sr.last_line = -1;
    /* A poll before the search, its clock not yet running: the host feeds
     * Psion's clock there, and the time since its last call is the wait
     * for the user's move (the random number counted up when strict,
     * before the book asks it). The user's time then goes to the levels,
     * as when Psion began to think right after the user's move. */
    eng->sr.made = 0;                   /* the search's nodes */
    eng->before_search = 1;             /* no iteration yet */
    read_clock(eng);
    host_poll(PSION_SEARCH(eng));
    eng->before_search = 0;
    if (eng->user_moved) {
        STATE(eng)->search_time = eng->waited;
        user_time(PSION_SEARCH(eng));
        eng->user_moved = 0;
    }
    eng->waited = 0;
    STATE(eng)->own_search = 0xFF;
    VARS(eng)->clock_on = 0xFF;
    eng->searched = 0;
    int found = search_driver(eng, &eng->found);
    VARS(eng)->clock_on = 0;
    if (!found) {
        eng->found = 0;
        eng->search_end = PSION_END_GAME_OVER;
        return;
    }
    struct psion_move *m = &result->move;
    psion_word_move(eng->sr.root, entry_move(eng, eng->found), m);
    result->end = (enum psion_search_end)eng->search_end;
    for (int i = 0; i < eng->sr.n_lines; i++) {
        const struct psion_move *f = &eng->sr.lines[i].first;
        if (f->from != m->from || f->to != m->to || f->promotion != m->promotion)
            continue;
        if (!eng->sr.strict)
            result->ponder = eng->sr.lines[i].second;
        else if (i == eng->sr.last_line && eng->sr.last_has_second)
            result->ponder = eng->sr.lines[i].second;
        break;
    }
    if (!eng->sr.strict && result->end == PSION_END_BOOK)
        book_reply(eng, &result->ponder);
}

/* The move psion_game_think() found played, as Psion's own. */
static void play_found(struct psion_engine *eng)
{
    if (eng->found)
        play(eng, eng->found, PSIONS_FOUND);
    eng->found = 0;
}

/* The book's reply to its own move just found, for the move to ponder on:
 * on a copy of the engine, so that the game, the random number and the
 * host are untouched (the engine has no pointers into itself). Not
 * Psion's. */
static void book_reply(const struct psion_engine *eng, struct psion_move *move)
{
    *move = PSION_MOVE_NONE;
    struct psion_engine *copy = malloc(sizeof *copy);
    if (!copy)
        return;
    memcpy(copy, eng, sizeof *copy);
    memset(&copy->sr.host, 0, sizeof copy->sr.host);
    memset(&copy->sr.reports, 0, sizeof copy->sr.reports);
    play_found(copy);
    if (!copy->drawn) {
        uint16_t list = user_moves(copy);
        if (book_move(copy, list)) {
            char board[64];
            board_letters(copy, board);
            psion_word_move(board, entry_move(copy, (uint16_t)(list - 4)), move);
        }
    }
    free(copy);
}

int psion_game_search_moves(struct psion_engine *eng, const struct psion_move *moves, int n)
{
    if (n < 0 || n > PSION_SEARCH_MOVES_MAX)
        return -1;                      /* refused: the search moves unchanged */
    /* Every move must be legal: else refused, unchanged. */
    if (n > 0)
        user_moves(eng);
    for (int i = 0; i < n; i++) {
        uint16_t at = user_entry(eng, &moves[i]);
        if (!at || !legal_move(PSION_SEARCH(eng), at, entry_move(eng, at)))
            return -1;
    }
    for (int i = 0; i < n; i++) {
        uint8_t bits = moves[i].promotion == 'R' ? 0x01 : moves[i].promotion == 'B' ? 0x10
                     : moves[i].promotion == 'N' ? 0x11 : 0x00;
        eng->search_moves[i] = (uint16_t)(((index_square(moves[i].from) & 0xEE) | bits) << 8
                                          | (index_square(moves[i].to) & 0xEE));
        /* Marks a promotion: its piece is compared too. */
        if (moves[i].promotion)
            eng->search_moves[i] |= 0x0001;
    }
    eng->search_n = n;
    return 0;
}

void psion_game_set_book(struct psion_engine *eng, int on) { eng->no_book = !on; }


/* A dead position by the material, which Psion does not know: kings only,
 * or with one knight or bishop, or with bishops only, all on squares of one
 * colour (of either side). Not Psion's. */
static int insufficient_material(struct psion_engine *eng)
{
    char board[64];
    board_letters(eng, board);
    int minors = 0, knights = 0, squares = 0;
    for (int k = 0; k < 64; k++) {
        char c = (char)(board[k] & ~0x20);
        if (c == 'P' || c == 'R' || c == 'Q')
            return 0;
        if (c == 'N' || c == 'B')
            minors++;
        if (c == 'N')
            knights++;
        if (c == 'B')
            squares |= ((k >> 3) + (k & 7)) % 2 ? 1 : 2;
    }
    return minors <= 1 || (knights == 0 && squares != 3);
}

/* Psion's idea of the game (its game loop: 240B the draw, 247A/248E no
 * legal move, 2490 mate or stalemate by the last move's check). The moves
 * are tried with Lang's make and taken back: nothing changes. */
enum psion_game_status psion_game_status(struct psion_engine *eng)
{
    /* Strict, Psion's order: the draw first; else the rules': a mate stands. */
    if (eng->sr.strict && eng->psion_drawn)
        return (enum psion_game_status)eng->psion_drawn;
    for (uint16_t at = user_moves(eng);;) {
        at = (uint16_t)(at - 4);
        uint16_t m = entry_move(eng, at);
        if (!(m & 0xEEEE))
            break;
        if (legal_move(PSION_SEARCH(eng), at, m))
            return eng->psion_drawn ? (enum psion_game_status)eng->psion_drawn
                   : eng->sr.strict                  ? PSION_GAME_ON
                   : eng->halfmoves >= 100           ? PSION_GAME_FIFTY  /* also a FEN's */
                   : insufficient_material(eng)      ? PSION_GAME_MATERIAL
                                                     : PSION_GAME_ON;
    }
    return STATE(eng)->last.flags & ENTRY_CHECK ? PSION_GAME_CHECKMATE
                                                : PSION_GAME_STALEMATE;
}
uint8_t psion_game_iteration(struct psion_engine *eng)
{
    return eng->before_search ? 0 : STATE(eng)->step;
}
void psion_game_set_strict(struct psion_engine *eng, int strict) { eng->sr.strict = strict; }
unsigned psion_game_deepest(struct psion_engine *eng) { return eng->sr.deepest / 2u; }
unsigned long long psion_game_nodes(struct psion_engine *eng) { return eng->sr.made; }

/* The piece by its code's bits (vars_position.h), which say what it does:
 * a promoted piece's code, until it moves, is not the usual one, but its
 * bits are. */
static char piece_letter(uint8_t code)
{
    if (!code)
        return 0;
    char piece = is_pawn(code) ? 'P'
               : is_king(code) ? 'K'
               : (code & 0x12) == 0x12 ? 'Q'       /* diagonals, ranks and files */
               : code & 0x10 ? 'B'
               : code & 0x02 ? 'R'
               : 'N';
    return code & PIECE_BLACK ? (char)(piece - 'A' + 'a') : piece;
}

static void board_letters(struct psion_engine *eng, char board[64])
{
    for (int k = 0; k < 64; k++)
        board[k] = piece_letter(CELL(eng, (k >> 3) * 0x20 + (k & 7) * 2).piece);
}

void psion_game_get_position(struct psion_engine *eng, struct psion_setup *position)
{
    struct psion_setup *p = position;
    uint8_t code[64];
    for (int k = 0; k < 64; k++) {
        code[k] = CELL(eng, (k >> 3) * 0x20 + (k & 7) * 2).piece;
        p->piece[k] = piece_letter(code[k]);
    }
    p->white = !(PSTATE(eng)->side & 0x80);
    /* A right: the king and the rook on their squares, neither moved. */
    static const struct {
        unsigned right;
        int king, rook;
        uint8_t black;
    } rights[4] = {
        {PSION_CASTLE_WK, 60, 63, 0}, {PSION_CASTLE_WQ, 60, 56, 0},
        {PSION_CASTLE_BK, 4, 7, PIECE_BLACK}, {PSION_CASTLE_BQ, 4, 0, PIECE_BLACK},
    };
    p->castling = 0;
    for (int i = 0; i < 4; i++) {
        uint8_t king = code[rights[i].king], rook = code[rights[i].rook];
        if (king && is_king(king) && !(king & PIECE_MOVED) && (king & PIECE_BLACK) == rights[i].black &&
            is_unmoved_rook(rook) && (rook & PIECE_BLACK) == rights[i].black)
            p->castling |= rights[i].right;
    }
    /* The square a double step passed, if a pawn can take there (as the
     * move generator finds en passant). */
    p->ep = -1;
    const struct entry *last = ENTRY(PSION_SEARCH(eng), LAST_MOVE);
    if (last->from & 1) {
        int to = ((last->to >> 5) & 7) * 8 + ((last->to >> 1) & 7);
        char pawn = p->piece[to], own = pawn == 'p' ? 'P' : 'p';
        int file = to & 7;
        if ((pawn == 'p' || pawn == 'P') &&
            ((file > 0 && p->piece[to - 1] == own) || (file < 7 && p->piece[to + 1] == own)))
            p->ep = pawn == 'p' ? to - 8 : to + 8;
    }
    long long plies = (long long)GAME(eng)->ply + eng->sr.plies_base;
    p->plies = !eng->sr.plies_known ? -1 : plies > INT_MAX ? INT_MAX : (int)plies;
    p->halfmoves = eng->halfmoves;
}

void psion_game_set_random(struct psion_engine *eng, uint16_t n)
{
    VARS(eng)->random = n;
}

void psion_game_clear_killers(struct psion_engine *eng)
{
    /* As at the start (psion_engine_new()). */
    memset(SEARCH(eng)->killer, 0, sizeof SEARCH(eng)->killer);
}

void psion_game_move_now(struct psion_engine *eng)
{
    eng->moved_now = 1;
    STATE(eng)->time_up = 1;
}

/* The modes as Lang's levels: Infinite (0Dh), level 11 (0Bh) with the
 * caller's times or the schedule's in ms, a level of its own (80h..). */
#define MODE_BEGINNER 0x00
#define MODE_INFINITE 0x0D
#define MODE_TIMED 0x0B

static void set_mode(struct psion_engine *eng, uint8_t level, uint32_t target, uint32_t limit,
                     uint32_t cap, uint32_t per_move)
{
    eng->sr.mode_level = level;
    eng->sr.given_normal = target;
    eng->sr.given_most = limit;
    eng->sr.time_cap = cap;
    eng->sr.per_move_ms = per_move;
}

void psion_game_time_infinite(struct psion_engine *eng)
{
    set_mode(eng, MODE_INFINITE, 0, 0, PSION_NO_CAP, 0);
}

void psion_game_time_beginner(struct psion_engine *eng)
{
    set_mode(eng, MODE_BEGINNER, 0, 0, PSION_NO_CAP, 0);
}

void psion_game_time_given(struct psion_engine *eng, psion_ms target, psion_ms limit)
{
    set_mode(eng, MODE_TIMED, target, limit, PSION_NO_CAP, 0);
}

void psion_game_time_ponder(struct psion_engine *eng, psion_ms target, psion_ms limit)
{
    set_mode(eng, MODE_TIMED, target, limit, target / 4, 0);
}

void psion_game_time_per_move(struct psion_engine *eng, psion_ms target)
{
    set_mode(eng, MODE_TIMED, 0, 0, PSION_NO_CAP, target ? target : 1);
}

int psion_game_time_step(struct psion_engine *eng, uint8_t step)
{
    if (!(step & 1) || step > 0x1B)
        return -1;                      /* Psion's steps: odd, 1..1Bh */
    set_mode(eng, (uint8_t)(0x80 | step), 0, 0, PSION_NO_CAP, 0);
    return 0;
}

void psion_game_time_ponderhit(struct psion_engine *eng)
{
    /* Only in a ponder search (running, its clock held): else nothing. */
    if (!VARS(eng)->clock_on || eng->sr.time_cap == PSION_NO_CAP)
        return;
    read_clock(eng);                    /* the time pondered, up to now */
    /* The times stay psion_game_time_ponder()'s. */
    uint32_t target = STATE(eng)->time_normal;
    VARS(eng)->pondered = eng->searched < target ? eng->searched : target;
    STATE(eng)->search_time = 0;
    eng->sr.time_cap = PSION_NO_CAP;
}

/* Psion's clock: while the clock runs, the time of the search counts up (to
 * the cap); at a timed level, in Psion's own search, reaching the most time
 * for the move is "time up", unless the iteration's step says not yet (bit
 * 7) or the level is Infinite. Psion counted its seconds, once each, and
 * tested for the most time at each: here the time reached in this call. */
static void clock_at(struct psion_engine *eng, psion_ms now)
{
    /* The time passed since the last call: none at the first, and none if
     * the time went back (a difference of more than 2^31 ms); across the
     * wrap of the 32 bits it is right. */
    uint32_t ms = now - eng->clock_last;
    if (!eng->clock_known || ms > 0x80000000u)
        ms = 0;
    eng->clock_last = now;
    eng->clock_known = 1;
    if (!VARS(eng)->clock_on) {
        /* Out of a search Psion waits for the user's move: the clock counts
         * the user's time, and when strict the input loop counts the random
         * number up (about 97 passes a ms on the 8086). */
        eng->waited = eng->waited + ms < eng->waited ? UINT32_MAX : eng->waited + ms;
        if (eng->sr.strict)
            VARS(eng)->random = (uint16_t)(VARS(eng)->random + ms * 97u);
        return;
    }
    eng->searched = eng->searched + ms < eng->searched ? UINT32_MAX : eng->searched + ms;
    uint32_t before = STATE(eng)->search_time, cap = eng->sr.time_cap;
    uint32_t t = before + ms < before ? cap : before + ms;
    if (t > cap)
        t = before > cap ? before : cap;
    STATE(eng)->search_time = t;
    uint32_t most = STATE(eng)->time_most;
    if ((STATE(eng)->own_search & 0x80) && before < most && t >= most &&
        !(STATE(eng)->step & 0x80) && GAME(eng)->level != 0x0D)
        STATE(eng)->time_up = 1;
}

void read_clock(struct psion_engine *eng)
{
    /* A time callback other than the last read: a new clock, whose first
     * reading counts no time. */
    if (eng->sr.host.time != eng->clock_of) {
        eng->clock_of = eng->sr.host.time;
        eng->clock_known = 0;
    }
    if (eng->sr.host.time)
        clock_at(eng, eng->sr.host.time(eng->sr.ctx));
}

/* A poll of the search, where Psion read its keyboard. The adapter reads its
 * input there, and calls psion_game_move_now() to stop the search. */
void poll_adapter(struct psion_engine *eng)
{
    eng->polled = 1;
    read_clock(eng);
    host_poll(PSION_SEARCH(eng));
}
