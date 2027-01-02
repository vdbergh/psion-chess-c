/* Unit tests of the engine itself, in cases a search hardly ever meets, set
 * up by hand (docs/bugs.md). Written for this project.
 *
 * Bug 2: a king move next to the other king, onto a square another piece
 * of the moving side defends, reaches make only as a killer from another
 * branch. The test takes the list's entry of a legal king move and makes
 * it to that square instead, as such a killer would be made: strict (Psion
 * 2.13 as it was) make takes it; with the fix it is taken back.
 *
 * Then, strict, the king next to the other is taken: the evaluation scores
 * the capture as won (and tells the adapter), and the move generator of the
 * side without a king ends its list before the king's moves (and tells it
 * too).
 *
 * And Psion's time rules, with a clock driven by the makes. */
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include "psion_engine.h"
#include "moves.h"
#include "words.h"
#include "eval.h"
#include "vars_engine.h"

static int failures, checks;

#define CHECK(c)                                                            \
    do {                                                                    \
        checks++;                                                           \
        if (!(c)) {                                                         \
            failures++;                                                     \
            printf("%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #c);   \
        }                                                                   \
    } while (0)

/* What the engine asks of its host. The clock: a millisecond every 100
 * makes, as if the engine made 100,000 a second (timed_search()). */
static struct psion_engine *clocked;
static unsigned long makes;
/* A failure of the test itself, or the engine's fault callback. */
static void test_fault(const char *what)
{
    printf("engine fault: %s\n", what);
    exit(1);
}
static void on_fault(void *ctx, const char *what) { (void)ctx; test_fault(what); }
static int notices;
static void on_notice(void *ctx, const char *what) { (void)ctx; (void)what; notices++; }
static void on_make(void *ctx, uint16_t move)
{
    (void)ctx;
    (void)move;
    if (clocked)
        makes++;
}
/* The clock: 1 ms every 100 moves made while clocked. */
static psion_ms on_time(void *ctx) { (void)ctx; return (psion_ms)(makes / 100); }
static const struct psion_callbacks host = { 0, on_make, on_notice, on_fault, on_time };

/* The engine's host callbacks or its reports set from a struct (or all
 * cleared, NULL), each half on its own, as the tests switch between them. */
static void set_host(struct psion_engine *e, const struct psion_callbacks *h)
{
    static const struct psion_callbacks none;
    struct psion_callbacks *cb = psion_engine_callbacks(e);
    if (!h)
        h = &none;
    cb->poll = h->poll;
    cb->make = h->make;
    cb->notice = h->notice;
    cb->fault = h->fault;
    cb->time = h->time;
}
static void set_reports(struct psion_engine *e, const struct psion_callbacks *r)
{
    static const struct psion_callbacks none;
    struct psion_callbacks *cb = psion_engine_callbacks(e);
    if (!r)
        r = &none;
    cb->iteration = r->iteration;
    cb->root_move = r->root_move;
    cb->line = r->line;
    cb->fail_low = r->fail_low;
    cb->fail_high = r->fail_high;
}

/* The index of a square (0 = a8, ..., 63 = h1), and its code on the board
 * (the file in bits 1..3, the rank from the 8th in bits 5..7). */
/* psion_game_think(), its move in *move, the whole result in last_think:
 * 1 with a move, 0 without (no legal move), -1 for Psion's draw (strict). */
static struct psion_think last_think;
static int think(struct psion_engine *eng, struct psion_move *move)
{
    psion_game_think(eng, &last_think);
    *move = last_think.move;
    if (last_think.end == PSION_END_GAME_OVER) {
        if (!PSION_MOVE_IS_NONE(last_think.move))
            return -2;
        return psion_game_status(eng) & (PSION_GAME_REPETITION | PSION_GAME_FIFTY) ? -1 : 0;
    }
    return PSION_MOVE_IS_NONE(last_think.move) ? -2 : 1;   /* -2: inconsistent */
}

static int index_of(const char *sq) { return (7 - (sq[1] - '1')) * 8 + (sq[0] - 'a'); }
static uint16_t code_of(const char *sq) { return (uint16_t)((7 - (sq[1] - '1')) * 0x20 + (sq[0] - 'a') * 2); }

/* The piece on a square (file 0..7 = a..h, rank 0..7 = 1..8) of the game's
 * position, '.' if none. */
static char piece_at(struct psion_engine *eng, int file, int rank)
{
    struct psion_setup p;
    psion_game_get_position(eng, &p);
    char c = p.piece[(7 - rank) * 8 + file];
    return c ? c : '.';
}

/* A set-up (or the start position, setup NULL), then the moves played:
 * the moves played (fewer if one is refused), or -1 if the set-up is
 * refused. */
static int set_game(struct psion_engine *eng, const struct psion_setup *setup,
                    const struct psion_move *moves, int n)
{
    if (psion_game_set_position(eng, setup) < 0)
        return -1;
    int i = 0;
    while (i < n && psion_game_play(eng, &moves[i]) == 0)
        i++;
    return i;
}

/* Sets up the pieces ("Kd4" white, "ke6" black), White to move. */
static void set_up(struct psion_engine *eng, const char *const *pieces, int n)
{
    struct psion_setup s;
    memset(&s, 0, sizeof s);
    for (int i = 0; i < n; i++)
        s.piece[index_of(pieces[i] + 1)] = pieces[i][0];
    s.white = 1;
    s.ep = -1;
    if (psion_game_set_position(eng, &s) != 0)
        test_fault("the position is not taken");
}

/* Makes the king move from `from` to `to` with the entry of the legal king
 * move from `from` to `legal`: whether make takes it. */
static int makes_king_move(struct psion_engine *eng, const char *from, const char *legal, const char *to)
{
    struct psion_searcher *sr = PSION_SEARCH(eng);
    LIST_BASE(eng, 2) = USER_LIST_TOP;
    gen_moves_except(sr, 0, 0);
    LIST_BASE(eng, 2) = SEARCH_LIST_TOP;
    uint16_t want = (uint16_t)(code_of(from) << 8 | code_of(legal));
    uint16_t entry = 0;
    for (uint16_t at = USER_LIST_TOP;;) {
        at = (uint16_t)(at - 4);
        uint16_t m = entry_move(eng, at);
        if (!(m & 0xEEEE))
            break;
        if ((m & 0xEEEE) == want)
            entry = at;
    }
    if (!entry)
        test_fault("no entry of the legal king move");
    uint16_t move = (uint16_t)(code_of(from) << 8 | code_of(to)), tried_left;
    set_entry_move(eng, entry, move);
    if (!make_move(sr, entry, move, &tried_left))
        return 0;
    unmake_move(sr);
    return 1;
}

static void test_king_next_to_king(struct psion_engine *eng)
{
    /* d5 is next to the black king on e6, and the pawn on c4 defends it. */
    static const char *const pieces[] = { "Kd4", "Pc4", "ke6" };
    set_up(eng, pieces, 3);
    psion_game_set_strict(eng, 1);
    CHECK(makes_king_move(eng, "d4", "c5", "d5"));      /* the bug */
    set_up(eng, pieces, 3);
    psion_game_set_strict(eng, 0);
    CHECK(!makes_king_move(eng, "d4", "c5", "d5"));     /* the fix */
    /* A square not next to it, and an undefended one next to it. */
    set_up(eng, pieces, 3);
    CHECK(makes_king_move(eng, "d4", "c5", "c3"));
    set_up(eng, pieces, 3);
    psion_game_set_strict(eng, 1);
    CHECK(!makes_king_move(eng, "d4", "c5", "e5"));
}

/* The entry of the move from `from` to `to` in a list of the side to move,
 * generated from `top`; 0 if there is none. */
static uint16_t entry_of(struct psion_engine *eng, uint16_t top, const char *from, const char *to)
{
    LIST_BASE(eng, 2) = top;
    gen_moves_except(PSION_SEARCH(eng), 0, 0);
    LIST_BASE(eng, 2) = SEARCH_LIST_TOP;
    uint16_t want = (uint16_t)(code_of(from) << 8 | code_of(to));
    for (uint16_t at = top;;) {
        at = (uint16_t)(at - 4);
        uint16_t m = entry_move(eng, at);
        if (!(m & 0xEEEE))
            return 0;
        if ((m & 0xEEEE) == want)
            return at;
    }
}

static void test_king_captured(struct psion_engine *eng)
{
    /* As above, strict, with a black rook on d8 behind its pawn on d7: the
     * king goes to d5, and the rook takes it as a killer would (made from
     * the entry of its move to c8; make does not test a slider's way). */
    static const char *const pieces[] = { "Kd4", "Pc4", "ke6", "rd8", "pd7" };
    struct psion_searcher *sr = PSION_SEARCH(eng);
    uint16_t tried_left;
    set_up(eng, pieces, 5);
    psion_game_set_strict(eng, 1);
    uint16_t entry = entry_of(eng, USER_LIST_TOP, "d4", "c5");
    CHECK(entry != 0);
    if (!entry)
        return;
    uint16_t move = (uint16_t)(code_of("d4") << 8 | code_of("d5"));
    set_entry_move(eng, entry, move);
    CHECK(make_move(sr, entry, move, &tried_left));
    next_ply(sr, entry);
    entry = entry_of(eng, SEARCH_LIST_TOP, "d8", "c8");
    CHECK(entry != 0);
    if (!entry)
        return;
    move = (uint16_t)((code_of("d8") << 8 | code_of("d5")) + 1);   /* a capture */
    set_entry_move(eng, entry, move);
    CHECK(make_move(sr, entry, move, &tried_left));
    struct eval e;
    notices = 0;
    evaluation(sr, entry, &e);
    CHECK(notices == 1);
    CHECK(e.score == 0xE000);           /* won, for Black that moved */
    next_ply(sr, entry);
    /* White, without a king: its other moves, the list ended where the
     * king's would be. (The notice is once per search: cleared to see
     * this one too.) */
    notices = 0;
    sr->noticed = 0;
    CHECK(entry_of(eng, USER_LIST_TOP, "c4", "c5") != 0);
    CHECK(notices == 1);
}

/* A search from the start position, without the book, with the target and
 * the limit given (ms): the time it took by the clock above, and the
 * iteration it reached. */
static unsigned timed_search(struct psion_engine *eng, uint32_t target, uint32_t limit, unsigned *iteration)
{
    struct psion_move move;
    psion_game_set_strict(eng, 0);
    psion_game_new(eng);
    psion_game_set_book(eng, 0);
    psion_game_clear_killers(eng);
    psion_game_set_random(eng, 1);
    if (limit)
        psion_game_time_given(eng, target, limit);
    else
        psion_game_time_per_move(eng, target);
    makes = 0;                          /* the clock back to 0: no time */
    clocked = eng;
    CHECK(think(eng, &move) == 1);
    clocked = 0;
    *iteration = psion_game_iteration(eng);
    CHECK(last_think.end == PSION_END_TIME);
    return (unsigned)(makes / 100);
}

/* Psion's time rules, which the equivalence check (run without a clock)
 * does not reach: no new iteration once half the target is used, and a
 * stop at the limit within an iteration. */
static void test_time_rules(struct psion_engine *eng)
{
    unsigned it_short, it_long, it_limited;
    unsigned t_short = timed_search(eng, 100, 1000, &it_short);
    unsigned t_long = timed_search(eng, 2000, 20000, &it_long);
    unsigned t_limited = timed_search(eng, 2000, 150, &it_limited);
    /* An iteration ends past half the target, and none starts after. */
    CHECK(t_short >= 50 && t_short < 1000);
    CHECK(t_long >= 1000 && t_long < 20000);
    CHECK(it_long > it_short);
    /* The limit stops the search within its iteration (the clock read at
     * the polls, a few ms apart). */
    CHECK(t_limited >= 150 && t_limited <= 155);
    (void)it_limited;
    /* Psion's schedule, 100 ms a move: at the start, 20 moves to the
     * control, so a normal time of 100 less a quarter (75) and a most of
     * 3 times that (226); no iteration past half the normal time. */
    unsigned it_100, it_1000;
    unsigned t_100 = timed_search(eng, 100, 0, &it_100);
    unsigned t_1000 = timed_search(eng, 1000, 0, &it_1000);
    CHECK(t_100 >= 37 && t_100 <= 226);
    CHECK(t_1000 >= 375 && t_1000 <= 2251);
    CHECK(it_1000 > it_100);
    /* The step of a search of one iteration: odd, at most 1Bh. */
    CHECK(psion_game_time_step(eng, 2) == -1);
    CHECK(psion_game_time_step(eng, 0x1D) == -1);
    CHECK(psion_game_time_step(eng, 0x81) == -1);
    CHECK(psion_game_time_step(eng, 0x1B) == 0);
    psion_game_time_infinite(eng);
}

/* Two engines in one process: each one's calls out come with its own
 * context. */
static void on_ctx_make(void *ctx, uint16_t move) { (void)move; ++*(int *)ctx; }
static void test_two_engines(struct psion_engine *eng)
{
    (void)eng;
    int moves_a = 0, moves_b = 0;
    struct psion_engine *a = psion_engine_new(&moves_a), *b = psion_engine_new(&moves_b);
    CHECK(a && b);
    if (!a || !b)
        return;
    static const struct psion_callbacks counting = { 0, on_ctx_make, 0, on_fault };
    set_host(a, &counting);
    set_host(b, &counting);
    psion_game_new(a);
    psion_game_new(b);
    psion_game_set_book(a, 0);
    psion_game_set_book(b, 0);
    /* A search by a: its makes to a's context, none to b's. */
    struct psion_move found;
    psion_game_time_step(a, 3);
    CHECK(think(a, &found) == 1);
    CHECK(moves_a > 0 && moves_b == 0);
    int by_a = moves_a;
    psion_game_time_step(b, 3);
    CHECK(think(b, &found) == 1);
    CHECK(moves_a == by_a && moves_b > 0);
    psion_engine_free(a);
    psion_engine_free(b);
}

/* A square number (0 = a8, 63 = h1) of a square's name. */
static uint8_t sq(const char *s) { return (uint8_t)((7 - (s[1] - '1')) * 8 + (s[0] - 'a')); }

/* psion_game_get_position()'s pieces: the start position, and each promotion of both
 * sides, whose piece has a code of its own until it moves: read before
 * and after it moves. */
static void test_pieces(struct psion_engine *eng)
{
    static const char *start = "rnbqkbnrpppppppp................................PPPPPPPPRNBQKBNR";
    CHECK(psion_game_set_position(eng, 0) == 0);
    int same = 1;
    for (int i = 0; i < 64; i++)
        same &= piece_at(eng, i % 8, 7 - i / 8) == start[i];
    CHECK(same);

    static const char pieces[] = "QRBN";
    /* White: a7-a8, the black king's move, the new piece's move. Black:
     * h2-h1, the white king's, the new piece's. */
    static const char *after[2][4] = {{"a4", "a4", "b7", "b6"}, {"h4", "h4", "g2", "g3"}};
    for (int black = 0; black < 2; black++) {
        for (int k = 0; k < 4; k++) {
            struct psion_setup s = {{0}, !black, 0, -1, -1};
            s.piece[sq(black ? "h2" : "a7")] = black ? 'p' : 'P';
            s.piece[sq(black ? "a3" : "h1")] = black ? 'k' : 'K';
            s.piece[sq(black ? "a6" : "h6")] = black ? 'K' : 'k';
            const char *to = black ? "h1" : "a8";
            struct psion_move m[3] = {
                {sq(black ? "h2" : "a7"), sq(to), (uint8_t)pieces[k]},
                {sq(black ? "a6" : "h6"), sq(black ? "a5" : "h5"), 0},
                {sq(to), sq(after[black][k]), 0},
            };
            char want = black ? (char)(pieces[k] - 'A' + 'a') : pieces[k];
            CHECK(set_game(eng, &s, m, 1) == 1);
            CHECK(piece_at(eng, to[0] - 'a', to[1] - '1') == want);
            CHECK(set_game(eng, &s, m, 3) == 3);
            const char *t = after[black][k];
            CHECK(piece_at(eng, t[0] - 'a', t[1] - '1') == want);
            CHECK(piece_at(eng, to[0] - 'a', to[1] - '1') == '.');
        }
    }
}

/* A setup from pieces ("Ke1" white, "ke8" black), with castling rights
 * and an en passant square ("" for none). */
static struct psion_setup setup_of(const char *const *pieces, int n, int white,
                                   unsigned castling, const char *ep)
{
    struct psion_setup s;
    memset(&s, 0, sizeof s);
    for (int i = 0; i < n; i++)
        s.piece[index_of(pieces[i] + 1)] = pieces[i][0];
    s.white = white;
    s.castling = castling;
    s.ep = *ep ? index_of(ep) : -1;
    s.plies = -1;
    return s;
}

static struct psion_move move_of(const char *m)
{
    struct psion_move pm = {(uint8_t)index_of(m), (uint8_t)index_of(m + 2), 0};
    return pm;
}

/* psion_game_set_position(): castling rights, an en passant square, the
 * start position. */
static void test_setup(struct psion_engine *eng)
{
    static const char *castle[] = {"Ke1", "Ra1", "Rh1", "ke8", "ra8", "rh8"};
    struct psion_move oo = move_of("e1g1"), ooo = move_of("e1c1");
    struct psion_move bo = move_of("e8g8"), bq = move_of("e8c8");
    /* Each right alone: that castling and no other. */
    static const unsigned rights[4] = {PSION_CASTLE_WK, PSION_CASTLE_WQ, PSION_CASTLE_BK, PSION_CASTLE_BQ};
    for (int i = 0; i < 4; i++) {
        int white = i < 2;
        struct psion_setup s = setup_of(castle, 6, white, rights[i], "");
        struct psion_move *mine[2] = {white ? &oo : &bo, white ? &ooo : &bq};
        for (int j = 0; j < 2; j++) {
            CHECK(psion_game_set_position(eng, &s) == 0);
            CHECK(psion_game_play(eng, mine[j]) == (i % 2 == j ? 0 : -1));
        }
    }
    /* A right whose rook is not on its square is ignored. */
    static const char *no_rook[] = {"Ke1", "Rh2", "ke8"};
    struct psion_setup s = setup_of(no_rook, 3, 1, PSION_CASTLE_WK, "");
    CHECK(psion_game_set_position(eng, &s) == 0);
    CHECK(piece_at(eng, 7, 0) == '.');
    CHECK(psion_game_play(eng, &oo) == -1);

    /* En passant: Black's d7-d5 is played (part of the set-up), and
     * e5xd6 is legal; without the square it is not. */
    static const char *ep[] = {"Ke1", "Pe5", "ke8", "pd5"};
    struct psion_move exd6 = move_of("e5d6");
    s = setup_of(ep, 4, 1, 0, "d6");
    CHECK(psion_game_set_position(eng, &s) == 0);
    CHECK(piece_at(eng, 3, 4) == 'p' && piece_at(eng, 3, 6) == '.');
    CHECK(psion_game_play(eng, &exd6) == 0);
    CHECK(piece_at(eng, 3, 4) == '.' && piece_at(eng, 3, 5) == 'P');
    s = setup_of(ep, 4, 1, 0, "");
    CHECK(psion_game_set_position(eng, &s) == 0);
    CHECK(psion_game_play(eng, &exd6) == -1);
    /* Black to move: White's c2-c4, and b4xc3. */
    static const char *ep_black[] = {"Ke1", "Pc4", "ke8", "pb4"};
    struct psion_move bxc3 = move_of("b4c3");
    s = setup_of(ep_black, 4, 0, 0, "c3");
    CHECK(set_game(eng, &s, &bxc3, 1) == 1);
    CHECK(piece_at(eng, 2, 2) == 'p' && piece_at(eng, 2, 3) == '.');
    /* No pawn can take: the square is ignored. */
    static const char *ep_none[] = {"Ke1", "Pa5", "ke8", "pd5"};
    s = setup_of(ep_none, 4, 1, 0, "d6");
    CHECK(psion_game_set_position(eng, &s) == 0);
    CHECK(piece_at(eng, 3, 4) == 'p');
    /* A square that does not fit: -1. */
    s = setup_of(ep, 4, 1, 0, "d3");
    CHECK(psion_game_set_position(eng, &s) == -1);
    s = setup_of(ep, 4, 1, 0, "e6");
    CHECK(psion_game_set_position(eng, &s) == -1);

    /* The start position with all rights: as a new game. */
    static const char *start[] = {
        "ra8", "nb8", "bc8", "qd8", "ke8", "bf8", "ng8", "rh8",
        "pa7", "pb7", "pc7", "pd7", "pe7", "pf7", "pg7", "ph7",
        "Pa2", "Pb2", "Pc2", "Pd2", "Pe2", "Pf2", "Pg2", "Ph2",
        "Ra1", "Nb1", "Bc1", "Qd1", "Ke1", "Bf1", "Ng1", "Rh1"};
    s = setup_of(start, 32, 1, 0x0F, "");
    struct psion_move e4 = move_of("e2e4");
    CHECK(set_game(eng, &s, &e4, 1) == 1);
    CHECK(piece_at(eng, 4, 3) == 'P');
}

/* psion_game_get_position(): the side to move, the castling rights, the
 * en passant square, the plies; and what it gives set up again. */
static void test_get_position(struct psion_engine *eng)
{
    struct psion_setup p;
    CHECK(psion_game_set_position(eng, 0) == 0);
    psion_game_get_position(eng, &p);
    CHECK(p.white && p.castling == 0x0F && p.ep == -1 && p.plies == 0);

    /* 1.e4: no pawn can take on e3. 1...d5 2.e5 f5: on f6. */
    static const char *game[] = {"e2e4", "d7d5", "e4e5", "f7f5", "e1e2"};
    struct psion_move m[5];
    for (int i = 0; i < 5; i++)
        m[i] = move_of(game[i]);
    CHECK(set_game(eng, 0, m, 1) == 1);
    psion_game_get_position(eng, &p);
    CHECK(!p.white && p.ep == -1 && p.plies == 1 && p.castling == 0x0F);
    CHECK(set_game(eng, 0, m, 4) == 4);
    psion_game_get_position(eng, &p);
    CHECK(p.white && p.ep == index_of("f6") && p.plies == 4);
    /* The king moved: White's rights gone, Black's kept. */
    CHECK(set_game(eng, 0, m, 5) == 5);
    psion_game_get_position(eng, &p);
    CHECK(!p.white && p.ep == -1 && p.castling == (PSION_CASTLE_BK | PSION_CASTLE_BQ));

    /* Set up again: the same position, with its rights and plies. */
    static const char *pieces[] = {"Ke1", "Ra1", "Rh1", "Pe5", "ke8", "ra8", "pd5"};
    unsigned rights[3] = {PSION_CASTLE_WK, PSION_CASTLE_WQ | PSION_CASTLE_BQ, 0};
    for (int i = 0; i < 3; i++) {
        struct psion_setup s = setup_of(pieces, 7, 1, rights[i], i == 2 ? "d6" : "");
        s.plies = i == 1 ? -1 : 40;
        CHECK(psion_game_set_position(eng, &s) == 0);
        psion_game_get_position(eng, &p);
        CHECK(memcmp(p.piece, s.piece, sizeof p.piece) == 0);
        CHECK(p.white == s.white && p.castling == s.castling && p.ep == s.ep && p.plies == s.plies);
        /* And the position given back sets up the same position. */
        struct psion_setup again = p, q;
        CHECK(psion_game_set_position(eng, &again) == 0);
        psion_game_get_position(eng, &q);
        CHECK(memcmp(&p, &q, sizeof p) == 0);
    }
}

/* Bug 5 (docs/bugs.md): every move of Black's king repeats a position,
 * so the search goes no deeper than the root. In the default mode, the search
 * ends by itself after the first iteration: complete. Strict, at the level
 * Infinite it iterates on, and a host that stops searches only from
 * poll() still gets a move: the engine polls at the end of an iteration
 * that has not. */
static struct psion_engine *poll_stops;
static int stop_polls;
static void on_stop_poll(void *ctx)
{
    (void)ctx;
    if (++stop_polls == 50)
        psion_game_stop_think(poll_stops);
}
static void on_stop_make(void *ctx, uint16_t move)
{
    (void)ctx;
    (void)move;
    if (++makes > 50000000ul)
        test_fault("bug 5: the search never polled");
}
/* Where Lang's lists would run into the history (bugs 3 and 4), a notice,
 * once: the search's past 7B00h (lists made just above it), the user's past
 * 76 entries (seven queens). */
static void test_list_notices(void)
{
    struct psion_engine *e = psion_engine_new(NULL);
    CHECK(e != 0);
    if (!e)
        return;
    set_host(e, &host);
    /* In the default mode: no notice. */
    psion_game_set_strict(e, 0);
    psion_game_set_position(e, NULL);
    notices = 0;
    entry_of(e, LANG_LISTS_END + 0x10, "e2", "e4");
    CHECK(notices == 0);
    psion_game_set_strict(e, 1);
    psion_game_set_position(e, NULL);
    notices = 0;
    entry_of(e, SEARCH_LIST_TOP, "e2", "e4");
    CHECK(notices == 0);
    entry_of(e, LANG_LISTS_END + 0x10, "e2", "e4");
    CHECK(notices == 1);
    entry_of(e, LANG_LISTS_END + 0x10, "e2", "e4");
    CHECK(notices == 1);                /* once */
    psion_game_set_position(e, NULL);
    entry_of(e, USER_LIST_TOP, "e2", "e4");
    CHECK(notices == 1);                /* 20 moves: within Lang's 76 */
    static const char *const queens[] = {"Kh1", "Qb3", "Qc2", "Qd3", "Qe2", "Qf4",
                                         "Qg5", "Qh3", "ka8"};
    struct psion_setup s = setup_of(queens, 9, 1, 0, "");
    for (int strict = 0; strict <= 1; strict++) {
        psion_game_set_strict(e, strict);
        notices = 0;
        /* Strict, the set-up makes the user's list (the user's turn). */
        CHECK(psion_game_set_position(e, &s) == 0);
        CHECK(psion_game_status(e) == PSION_GAME_ON);
        CHECK(notices == strict);
    }
    psion_engine_free(e);
}

static void test_no_poll(struct psion_engine *eng)
{
    static const char *game =
        "e2e4 c7c6 d2d4 g7g6 b1c3 d7d5 h2h3 h7h5 g1f3 f8g7 c1f4 d5e4 c3e4 "
        "c8f5 e4g3 e7e6 g3f5 e6f5 d1e2 g8e7 e1c1 d8d5 d1e1 g7f6 e2c4 b8d7 "
        "c4d5 c6d5 f1b5 a7a6 b5d3 a8c8 c2c3 e8g8 e1e2 e7c6 d3c2 f8e8 h1e1 "
        "e8e2 e1e2 b7b5 a2a3 d7b6 f3e5 f6e5 f4e5 c8e8 c2d3 c6e5 e2e5 e8e5 "
        "d4e5 b6c4 d3c4 d5c4 c1c2 g6g5 b2b4 f5f4 c2d2 g8g7 g2g4 h5h4 d2e2 "
        "f7f6 e5f6 g7f6 f2f3 f6e5 e2d2 e5d5 d2e2 a6a5 e2d2 a5a4 d2e2 d5d6 "
        "e2d2 d6e6 d2e2 e6d7 e2d2 d7d6 d2e2 d6e6 e2d2 e6e7 d2e2 e7f7 e2d2 "
        "f7g6 d2e2 g6h6 e2d2 h6h7 d2e2 h7g6 e2d1 g6g7 d1e2 g7f8 e2d1 f8e8 "
        "d1d2 e8d7 d2d1 d7c7 d1d2 c7b6 d2e2 b6b7 e2f2 b7c7 f2e1 c7c8 e1d2 "
        "c8b7 d2d1 b7b8 d1e2 b8a8 e2d2 a8a7 d2e1 a7a6 e1d2 ";
    struct psion_move m[127];
    int n = 0;
    for (const char *p = game; *p; p += 5)
        m[n++] = move_of(p);
    static const struct psion_callbacks stop = {on_stop_poll, on_stop_make, on_notice, on_fault};
    set_host(eng, &stop);
    poll_stops = eng;
    for (int strict = 0; strict < 2; strict++) {
        psion_game_set_strict(eng, strict);
        CHECK(set_game(eng, 0, m, n) == n);
        psion_game_time_infinite(eng);
        stop_polls = 0;
        makes = 0;
        notices = 0;
        struct psion_move found;
        CHECK(think(eng, &found) == 1);
        /* Strict, Psion would hang here: a notice, once. */
        CHECK(notices == strict);
        if (strict) {
            CHECK(stop_polls >= 50);
            CHECK(last_think.end == PSION_END_STOPPED);
        } else {
            CHECK(stop_polls < 50 && makes < 1000);
            CHECK(last_think.end == PSION_END_COMPLETE);
        }
    }
    psion_game_set_strict(eng, 1);
    set_host(eng, &host);
}

/* The search's end (psion_think.end): the book's move; king against king at the
 * level Infinite, complete at the deepest step (default mode) or stopped
 * from poll() (strict, where Psion iterates on); no legal move. */
static void test_search_end(struct psion_engine *eng)
{
    struct psion_move found;
    psion_game_set_strict(eng, 0);
    psion_game_set_book(eng, 1);
    psion_game_time_infinite(eng);
    CHECK(psion_game_set_position(eng, 0) == 0);
    CHECK(think(eng, &found) == 1);
    CHECK(last_think.end == PSION_END_BOOK);

    static const char *kings[] = {"Ka1", "kh8"};
    /* In the default mode, a host that never stops it; strict, one that stops
     * it from poll(). */
    static const struct psion_callbacks never = {0, on_stop_make, 0, on_fault};
    static const struct psion_callbacks stop = {on_stop_poll, on_stop_make, 0, on_fault};
    poll_stops = eng;
    for (int strict = 0; strict < 2; strict++) {
        set_host(eng, strict ? &stop : &never);
        psion_game_set_strict(eng, strict);
        struct psion_setup s = setup_of(kings, 2, 1, 0, "");
        CHECK(psion_game_set_position(eng, &s) == 0);
        psion_game_time_infinite(eng);
        stop_polls = 0;
        makes = 0;
        CHECK(think(eng, &found) == 1);
        CHECK(last_think.end == (strict ? PSION_END_STOPPED : PSION_END_COMPLETE));
        CHECK(strict || psion_game_iteration(eng) == 0x1B);
    }
    set_host(eng, &host);

    /* Stalemate: no move, no search. */
    static const char *stalemate[] = {"Kf7", "Qg6", "kh8"};
    psion_game_set_strict(eng, 0);
    struct psion_setup s = setup_of(stalemate, 3, 0, 0, "");
    CHECK(psion_game_set_position(eng, &s) == 0);
    CHECK(think(eng, &found) == 0);
    CHECK(last_think.end == PSION_END_GAME_OVER);
    CHECK(psion_game_status(eng) == PSION_GAME_STALEMATE);
    psion_game_set_strict(eng, 1);
}

/* The moves the engine gives out (psion_engine/words.c): a word's
 * promotion piece from the bits 11h of its from-square, castling and en
 * passant on the letters' board; and the game's special moves, the search's
 * move and its lines. */
static struct psion_move line_first;
static int lines;
static void on_first(void *ctx, uint16_t score, const struct psion_move *moves, int n)
{
    (void)ctx;
    (void)score;
    if (n > 0) {
        line_first = moves[0];
        lines++;
    }
}
static int same_move(struct psion_move a, struct psion_move b)
{
    return a.from == b.from && a.to == b.to && a.promotion == b.promotion;
}
static void test_moves_out(struct psion_engine *eng)
{
    /* The words: c7c8 with the bits 00h, 01h, 10h, 11h. */
    char board[64] = {0};
    board[index_of("c7")] = 'P';
    static const uint16_t c7c8[4] = {0x2404, 0x2504, 0x3404, 0x3504};
    for (int i = 0; i < 4; i++) {
        struct psion_move m;
        psion_word_move(board, c7c8[i], &m);
        CHECK(m.from == index_of("c7") && m.to == index_of("c8") && m.promotion == "QRBN"[i]);
    }
    /* Not a pawn: no promotion. */
    board[index_of("c7")] = 'R';
    struct psion_move m;
    psion_word_move(board, 0x2504, &m);
    CHECK(m.promotion == 0);
    /* Castling and en passant on the board. */
    memset(board, 0, sizeof board);
    board[index_of("e1")] = 'K';
    board[index_of("a1")] = 'R';
    board[index_of("e5")] = 'P';
    board[index_of("d5")] = 'p';
    struct psion_move castle = move_of("e1c1"), ep = move_of("e5d6");
    psion_apply_move(board, &castle);
    psion_apply_move(board, &ep);
    CHECK(board[index_of("c1")] == 'K' && board[index_of("d1")] == 'R' && !board[index_of("a1")]);
    CHECK(board[index_of("d6")] == 'P' && !board[index_of("d5")] && !board[index_of("e5")]);

    /* The game's special moves: a double step, en passant, castling and an
     * underpromotion, and the position they give. */
    set_host(eng, 0);
    psion_game_set_strict(eng, 0);
    static const char *pieces[] = {"Ke1", "Rh1", "Pb7", "Pe2", "ka5", "pd4"};
    struct psion_setup s = setup_of(pieces, 6, 1, PSION_CASTLE_WK, "");
    struct psion_move game[5] = {move_of("e2e4"), move_of("d4e3"), move_of("e1g1"),
                                 move_of("a5a4"), move_of("b7b8")};
    game[4].promotion = 'N';
    CHECK(set_game(eng, &s, game, 5) == 5);
    struct psion_setup after;
    psion_game_get_position(eng, &after);
    CHECK(after.piece[index_of("g1")] == 'K' && after.piece[index_of("f1")] == 'R');
    CHECK(!after.piece[index_of("e1")] && !after.piece[index_of("h1")]);
    CHECK(after.piece[index_of("e3")] == 'p' && !after.piece[index_of("e4")]);
    CHECK(!after.piece[index_of("d4")] && !after.piece[index_of("e2")]);
    CHECK(after.piece[index_of("b8")] == 'N' && !after.piece[index_of("b7")]);
    CHECK(after.piece[index_of("a4")] == 'k' && !after.white);

    /* The search's move and its lines: b7b8 promotes. */
    static const char *promote[] = {"Ka1", "Pb7", "kh1"};
    s = setup_of(promote, 3, 1, 0, "");
    CHECK(psion_game_set_position(eng, &s) == 0);
    static const struct psion_callbacks first = {.line = on_first};
    set_reports(eng, &first);
    CHECK(psion_game_time_step(eng, 3) == 0);    /* one iteration, step 3 */
    lines = 0;
    struct psion_move found;
    CHECK(think(eng, &found) == 1);
    struct psion_move b8q = move_of("b7b8");
    b8q.promotion = 'Q';
    CHECK(same_move(found, b8q));
    CHECK(lines > 0 && same_move(line_first, b8q));
    set_reports(eng, 0);
    set_host(eng, &host);
    psion_game_set_strict(eng, 1);
}

/* The fault callback: called with the engine's ctx, from what Lang's code
 * has at hand (the engine, its searcher, its position); a host can leave
 * with longjmp() and free the engine. */
static jmp_buf fault_jump;
static const char *fault_what;
static void *fault_ctx;
static void on_fault_jump(void *ctx, const char *what)
{
    fault_ctx = ctx;
    fault_what = what;
    longjmp(fault_jump, 1);
}
static void test_fault_callback(void)
{
    static const struct psion_callbacks jumping = {0, 0, 0, on_fault_jump};
    int ctx;
    for (int k = 0; k < 3; k++) {
        struct psion_engine *e = psion_engine_new(&ctx);
        CHECK(e != 0);
        if (!e)
            return;
        set_host(e, &jumping);
        fault_what = 0;
        fault_ctx = 0;
        if (!setjmp(fault_jump)) {
            if (k == 0)
                engine_fault(e, "engine");
            else if (k == 1)
                searcher_fault(PSION_SEARCH(e), "searcher");
            else
                position_fault(PSION_POS(e), "position");
        }
        CHECK(fault_ctx == &ctx);
        CHECK(fault_what && !strcmp(fault_what, k == 0 ? "engine" : k == 1 ? "searcher" : "position"));
        psion_engine_free(e);
    }
}

/* A move that leaves the mover's king in check is refused, and the game
 * stays as it was (phase 58, a bug of the port): into a rook's file, a pinned bishop, a move
 * after mate; in both modes. A legal one is played. */
static void test_illegal_moves(void)
{
    static const char *rook[] = {"Ke1", "rd8", "kh8"};
    static const char *pin[] = {"Ke1", "Be2", "re8", "kh8"};
    for (int strict = 0; strict < 2; strict++) {
        struct psion_engine *e = psion_engine_new(NULL);
        CHECK(e != 0);
        if (!e)
            return;
        set_host(e, &host);
        psion_game_set_strict(e, strict);
        struct psion_setup s = setup_of(rook, 3, 1, 0, ""), back;
        struct psion_move m = move_of("e1d1");
        CHECK(set_game(e, &s, &m, 1) == 0);
        CHECK(psion_game_play(e, &m) == -1);
        psion_game_get_position(e, &back);
        CHECK(back.white && back.piece[index_of("e1")] == 'K' && !back.piece[index_of("d1")]);
        m = move_of("e1f1");
        CHECK(psion_game_play(e, &m) == 0);
        psion_game_get_position(e, &back);
        CHECK(!back.white && back.piece[index_of("f1")] == 'K');

        s = setup_of(pin, 4, 1, 0, "");
        m = move_of("e2d3");
        CHECK(set_game(e, &s, &m, 1) == 0);
        psion_game_get_position(e, &back);
        CHECK(back.white && back.piece[index_of("e2")] == 'B');

        /* Fool's mate, then a king's move. */
        static const char *fools[] = {"f2f3", "e7e5", "g2g4", "d8h4", "e1f2"};
        struct psion_move game[5];
        for (int i = 0; i < 5; i++)
            game[i] = move_of(fools[i]);
        CHECK(set_game(e, 0, game, 5) == 4);
        struct psion_move found;
        CHECK(think(e, &found) == 0);
        psion_engine_free(e);
    }
}

/* Psion's idea of the game: mate (played, and set up), stalemate, a check
 * with an answer, Psion's draw by repetition, in both modes; and asking
 * changes nothing: the same search after it. */
static void test_game_status(void)
{
    static const char *stale[] = {"Kf7", "Qg6", "kh8"};
    static const char *mate[] = {"Kg1", "Re8", "kh8", "pg7", "ph7"};
    static const char *check[] = {"Kg1", "Re1", "kh8", "pg7"};
    static const char *fools[] = {"f2f3", "e7e5", "g2g4", "d8h4"};
    static const char *knights[] = {"g1f3", "g8f6", "f3g1", "f6g8", "g1f3", "g8f6", "f3g1", "f6g8"};
    for (int strict = 0; strict < 2; strict++) {
        struct psion_engine *e = psion_engine_new(NULL);
        CHECK(e != 0);
        if (!e)
            return;
        set_host(e, &host);
        psion_game_set_strict(e, strict);
        CHECK(psion_game_status(e) == PSION_GAME_ON);
        struct psion_move game[8];
        for (int i = 0; i < 4; i++)
            game[i] = move_of(fools[i]);
        CHECK(set_game(e, 0, game, 4) == 4);
        CHECK(psion_game_status(e) == PSION_GAME_CHECKMATE);
        struct psion_setup s = setup_of(stale, 3, 0, 0, "");
        CHECK(psion_game_set_position(e, &s) == 0);
        CHECK(psion_game_status(e) == PSION_GAME_STALEMATE);
        CHECK((psion_game_status(e) & PSION_GAME_DRAW) != 0);
        CHECK((PSION_GAME_CHECKMATE & PSION_GAME_DRAW) == 0);
        s = setup_of(mate, 5, 0, 0, "");
        CHECK(psion_game_set_position(e, &s) == 0);
        CHECK(psion_game_status(e) == PSION_GAME_CHECKMATE);
        s = setup_of(check, 4, 1, 0, "");
        struct psion_move m = move_of("e1e8");
        CHECK(set_game(e, &s, &m, 1) == 1);
        CHECK(psion_game_status(e) == PSION_GAME_ON);
        for (int i = 0; i < 8; i++)
            game[i] = move_of(knights[i]);
        CHECK(set_game(e, 0, game, 8) == 8);
        CHECK(psion_game_status(e) == PSION_GAME_REPETITION);

        psion_engine_free(e);

        /* The same searches with and without asking, on two engines alike,
         * killers and all: two searches each, asking before both. */
        unsigned long long nodes[2][2];
        struct psion_move found[2][2];
        for (int ask = 0; ask < 2; ask++) {
            struct psion_engine *a = psion_engine_new(NULL);
            set_host(a, &host);
            psion_game_set_strict(a, strict);
            psion_game_set_book(a, 0);
            psion_game_time_step(a, 7);
            for (int k = 0; k < 2; k++) {
                set_game(a, 0, game, 3 + k);
                unsigned long long zeros = psion_board_zero_writes(a);
                if (ask)
                    for (int j = 0; j < 3; j++)
                        CHECK(psion_game_status(a) == PSION_GAME_ON);
                CHECK(psion_board_zero_writes(a) == zeros);
                CHECK(think(a, &found[ask][k]) == 1);
                nodes[ask][k] = psion_game_nodes(a);
            }
            psion_engine_free(a);
        }
        for (int k = 0; k < 2; k++) {
            CHECK(nodes[0][k] == nodes[1][k]);
            CHECK(found[0][k].from == found[1][k].from && found[0][k].to == found[1][k].to);
        }
    }
}

/* The game's moves from strings, played after a set-up (or the start). */
static int play_line(struct psion_engine *e, const struct psion_setup *s, const char *const *line, int n)
{
    struct psion_move m[40];
    for (int i = 0; i < n; i++)
        m[i] = move_of(line[i]);
    return set_game(e, s, m, n);
}

/* The rules' draw (default mode) against Psion's (strict): a position whose
 * castling or en passant rights were other the first time is not the same;
 * the fifty moves count from a FEN's halfmove clock, not reset by
 * castling; a mate on the hundredth ply stands. */
static void test_rules_draw(void)
{
    /* Rooks out and back: the position after 1...Nf6 had castling rights. */
    static const char *rooks[] = {"g1f3", "g8f6", "h1g1", "h8g8", "g1h1", "g8h8",
                                  "h1g1", "h8g8", "g1h1", "g8h8", "h1g1", "h8g8"};
    /* 2...d5 can be taken en passant; the knights' returns cannot. */
    static const char *passant[] = {"e2e4", "g8f6", "e4e5", "d7d5", "g1f3", "b8c6",
                                    "f3g1", "c6b8", "g1f3", "b8c6", "f3g1", "c6b8",
                                    "g1f3", "b8c6"};
    static const char *rook_ending[] = {"Ka1", "Rb2", "kh8", "rg7"};
    static const char *castle[] = {"Ke1", "Rh1", "ka8"};
    static const char *mate[] = {"Kg1", "Ra1", "kh8", "pg7", "ph7"};
    for (int strict = 0; strict < 2; strict++) {
        struct psion_engine *e = psion_engine_new(NULL);
        CHECK(e != 0);
        if (!e)
            return;
        set_host(e, &host);
        psion_game_set_strict(e, strict);
        CHECK(play_line(e, 0, rooks, 10) == 10);
        CHECK(psion_game_status(e) == (strict ? PSION_GAME_REPETITION : PSION_GAME_ON));
        if (!strict) {
            CHECK(play_line(e, 0, rooks, 12) == 12);
            CHECK(psion_game_status(e) == PSION_GAME_REPETITION);
        }
        CHECK(play_line(e, 0, passant, 12) == 12);
        CHECK(psion_game_status(e) == (strict ? PSION_GAME_REPETITION : PSION_GAME_ON));
        if (!strict) {
            CHECK(play_line(e, 0, passant, 14) == 14);
            CHECK(psion_game_status(e) == PSION_GAME_REPETITION);
        }

        /* The fifty moves from the clock: Psion's count starts at 0. */
        static const char *two[] = {"a1a2", "h8h7"};
        struct psion_setup s = setup_of(rook_ending, 4, 1, 0, ""), back;
        s.halfmoves = 98;
        CHECK(play_line(e, &s, two, 2) == 2);
        CHECK(psion_game_status(e) == (strict ? PSION_GAME_ON : PSION_GAME_FIFTY));
        /* The clock, in both modes: the rules' (strict, Psion's own count
         * decides its draw). */
        psion_game_get_position(e, &back);
        CHECK(back.halfmoves == 100);
        s.halfmoves = 97;
        CHECK(play_line(e, &s, two, 2) == 2);
        CHECK(psion_game_status(e) == PSION_GAME_ON);
        /* A capture starts it again. */
        static const char *take[] = {"b2g2", "h8h7"};
        s.halfmoves = 98;
        CHECK(play_line(e, &s, take, 1) == 1);
        CHECK(psion_game_status(e) == PSION_GAME_ON);
        /* Castling does not (Psion's count starts again). */
        static const char *oo[] = {"e1g1"};
        s = setup_of(castle, 3, 1, PSION_CASTLE_WK, "");
        s.halfmoves = 99;
        CHECK(play_line(e, &s, oo, 1) == 1);
        CHECK(psion_game_status(e) == (strict ? PSION_GAME_ON : PSION_GAME_FIFTY));
        /* A mate on the hundredth ply. */
        static const char *ra8[] = {"a1a8"};
        s = setup_of(mate, 5, 1, 0, "");
        s.halfmoves = 99;
        CHECK(play_line(e, &s, ra8, 1) == 1);
        CHECK(psion_game_status(e) == PSION_GAME_CHECKMATE);
        psion_engine_free(e);
    }
}

/* The cases the adapter's own rules were tested with (test_chess.cpp,
 * before phase 62), now the engine's, in the default mode. */
static void test_rules_draw_cases(void)
{
    static const char *knights[] = {"g1f3", "g8f6", "f3g1", "f6g8", "g1f3", "g8f6", "f3g1", "f6g8"};
    /* After e7e5 the en passant square does not count, since no pawn can
     * take (the adapter's rules counted it, and missed this repetition):
     * the third time after 1...e5 is a draw. */
    static const char *e4e5[] = {"e2e4", "e7e5", "g1f3", "b8c6", "f3g1", "c6b8", "g1f3", "b8c6",
                                 "f3g1", "c6b8", "g1f3", "b8c6", "f3g1", "c6b8"};
    /* The castling rights go after the kings move. */
    static const char *kings[] = {"e2e4", "e7e5", "e1e2", "e8e7", "e2e1", "e7e8", "e1e2", "e8e7",
                                  "e2e1", "e7e8"};
    static const char *wk[50] = {
        "a1a2", "a2a3", "a3a4", "a4a5", "a5a6", "a6b6", "b6b5", "b5b4", "b4b3", "b3b2",
        "b2c1", "c1c2", "c2c3", "c3c4", "c4c5", "c5c6", "c6d6", "d6d5", "d5d4", "d4d3",
        "d3d2", "d2d1", "d1e1", "e1e2", "e2e3", "e3e4", "e4e5", "e5e6", "e6f6", "f6f5",
        "f5f4", "f4f3", "f3f2", "f2f1", "f1g1", "g1g2", "g2g3", "g3g4", "g4g5", "g5g6",
        "g6h6", "h6h5", "h5h4", "h4h3", "h3g4", "g4f5", "f5e6", "e6d5", "d5c4", "c4b3"};
    static const char *ending[] = {"kh8", "Ph2", "Ka1", "Rb1"};
    struct psion_engine *e = psion_engine_new(NULL);
    CHECK(e != 0);
    if (!e)
        return;
    set_host(e, &host);
    psion_game_set_strict(e, 0);
    CHECK(play_line(e, 0, knights, 8) == 8 && psion_game_status(e) == PSION_GAME_REPETITION);
    CHECK(play_line(e, 0, knights, 7) == 7 && psion_game_status(e) == PSION_GAME_ON);
    CHECK(play_line(e, 0, e4e5, 9) == 9 && psion_game_status(e) == PSION_GAME_ON);
    CHECK(play_line(e, 0, e4e5, 10) == 10 && psion_game_status(e) == PSION_GAME_REPETITION);
    CHECK(play_line(e, 0, kings, 10) == 10 && psion_game_status(e) == PSION_GAME_ON);

    /* After d7d5 the pawn e5 could take en passant, but is pinned (the
     * rook h5 against the king a5): the right does not count, and the
     * position after d7d5 is the first of three. With the pawn free (the
     * king on a4), the right counts: only two. */
    static const char *pinned_ep[] = {"Ka5", "Pe5", "Nb1", "ke8", "pd7", "rh5", "ng1"};
    static const char *free_ep[] = {"Ka4", "Pe5", "Nb1", "ke8", "pd7", "rh5", "ng1"};
    static const char *shuffle[] = {"d7d5", "b1c3", "g1f3", "c3b1", "f3g1", "b1c3", "g1f3",
                                    "c3b1", "f3g1"};
    struct psion_setup p = setup_of(pinned_ep, 7, 0, 0, "");
    CHECK(play_line(e, &p, shuffle, 8) == 8 && psion_game_status(e) == PSION_GAME_ON);
    CHECK(play_line(e, &p, shuffle, 9) == 9 && psion_game_status(e) == PSION_GAME_REPETITION);
    p = setup_of(free_ep, 7, 0, 0, "");
    CHECK(play_line(e, &p, shuffle, 9) == 9 && psion_game_status(e) == PSION_GAME_ON);
    /* The same set up from a FEN with the square (d6), which a FEN gives
     * after any double step. */
    p = setup_of(pinned_ep, 7, 1, 0, "d6");
    p.piece[index_of("d7")] = 0;
    p.piece[index_of("d5")] = 'p';
    CHECK(play_line(e, &p, shuffle + 1, 8) == 8 && psion_game_status(e) == PSION_GAME_REPETITION);
    p = setup_of(free_ep, 7, 1, 0, "d6");
    p.piece[index_of("d7")] = 0;
    p.piece[index_of("d5")] = 'p';
    CHECK(play_line(e, &p, shuffle + 1, 8) == 8 && psion_game_status(e) == PSION_GAME_ON);

    /* The fifty moves: White's king walks, Black's goes to and fro; a
     * pawn move starts the count again. */
    const char *walk[100];
    for (int i = 0; i < 50; i++) {
        walk[2 * i] = wk[i];
        walk[2 * i + 1] = i % 2 ? "g8h8" : "h8g8";
    }
    struct psion_setup s = setup_of(ending, 4, 1, 0, "");
    struct psion_move m[100];
    for (int i = 0; i < 100; i++)
        m[i] = move_of(walk[i]);
    CHECK(set_game(e, &s, m, 99) == 99 && psion_game_status(e) == PSION_GAME_ON);
    CHECK(set_game(e, &s, m, 100) == 100 && psion_game_status(e) == PSION_GAME_FIFTY);
    m[98] = move_of("h2h3");
    m[99] = move_of(walk[99]);
    CHECK(set_game(e, &s, m, 100) == 100 && psion_game_status(e) == PSION_GAME_ON);
    /* From the FEN's clock, also with no move. */
    static const char *a1a2[] = {"a1a2"}, *h2h3[] = {"h2h3"};
    s.halfmoves = 98;
    CHECK(play_line(e, &s, a1a2, 1) == 1 && psion_game_status(e) == PSION_GAME_ON);
    s.halfmoves = 99;
    CHECK(play_line(e, &s, a1a2, 1) == 1 && psion_game_status(e) == PSION_GAME_FIFTY);
    CHECK(play_line(e, &s, h2h3, 1) == 1 && psion_game_status(e) == PSION_GAME_ON);
    s.halfmoves = 100;
    CHECK(play_line(e, &s, 0, 0) == 0 && psion_game_status(e) == PSION_GAME_FIFTY);
    psion_engine_free(e);
}

/* Insufficient material (default mode): a dead position by the material, the
 * bishops' squares counting, not their side; with --strict Psion's, which
 * knows none. */
/* Every line the engine reports is legal from the root: played out after
 * the game's moves on a second engine, which refuses illegal moves (phase
 * 58). Self-play from the start position, the book's random choices for
 * variety, in both modes. */
static struct psion_move line_game[64];
static int line_game_n, line_count, line_bad;

static void on_line_check(void *ctx, uint16_t score, const struct psion_move *moves, int n)
{
    (void)ctx;
    (void)score;
    struct psion_move all[64 + PSION_LINE_MAX];
    for (int k = 0; k < line_game_n; k++)
        all[k] = line_game[k];
    for (int k = 0; k < n; k++)
        all[line_game_n + k] = moves[k];
    struct psion_engine *e = psion_engine_new(NULL);
    set_host(e, &host);
    line_count++;
    if (n < 1 || set_game(e, 0, all, line_game_n + n) != line_game_n + n)
        line_bad++;
    psion_engine_free(e);
}

static void test_legal_lines(void)
{
    static const struct psion_callbacks reports = {.line = on_line_check};
    for (int strict = 0; strict < 2; strict++) {
        line_count = line_bad = 0;
        for (int game = 0; game < 3; game++) {
            struct psion_engine *e = psion_engine_new(NULL);
            set_host(e, &host);
            set_reports(e, &reports);
            psion_game_set_strict(e, strict);
            line_game_n = 0;
            while (line_game_n < 40 && psion_game_status(e) == PSION_GAME_ON) {
                psion_game_clear_killers(e);
                psion_game_set_random(e, (uint16_t)(game * 7919 + line_game_n * 104729));
                psion_game_time_step(e, 7);
                struct psion_move m;
                if (think(e, &m) != 1 || psion_game_play(e, &m) < 0)
                    break;
                line_game[line_game_n++] = m;
            }
            psion_engine_free(e);
        }
        CHECK(line_count > 50);
        CHECK(line_bad == 0);
    }
}

/* psion_game_think()'s result against the lines reported: the score of the
 * move's last line; the ponder move the second of its last line that had
 * one, strict only of the search's last line. A book move has neither. */
static struct { struct psion_move first, second; int has_second; } tr_lines[256];
static int tr_n, tr_last, tr_last_second;

static void on_line_result(void *ctx, uint16_t score, const struct psion_move *moves, int n)
{
    (void)ctx;
    if (n < 1)
        return;
    int i = 0;
    while (i < tr_n && !same_move(tr_lines[i].first, moves[0]))
        i++;
    if (i == tr_n) {
        tr_n++;
        tr_lines[i].first = moves[0];
        tr_lines[i].has_second = 0;
    }
    if (n > 1) {
        tr_lines[i].second = moves[1];
        tr_lines[i].has_second = 1;
    }
    tr_last = i;
    tr_last_second = n > 1;
}

static void test_think_result(void)
{
    static const struct psion_callbacks reports = {.line = on_line_result};
    for (int strict = 0; strict < 2; strict++) {
        int books = 0, ponders = 0, thinks = 0, book_replies = 0;
        for (int game = 0; game < 3; game++) {
            struct psion_engine *e = psion_engine_new(NULL);
            set_host(e, &host);
            set_reports(e, &reports);
            psion_game_set_strict(e, strict);
            for (int ply = 0; ply < 30 && psion_game_status(e) == PSION_GAME_ON; ply++) {
                psion_game_clear_killers(e);
                psion_game_set_random(e, (uint16_t)(game * 7919 + ply * 104729));
                psion_game_time_step(e, 7);
                struct psion_think r;
                tr_n = 0;
                tr_last = -1;
                psion_game_think(e, &r);
                if (PSION_MOVE_IS_NONE(r.move))
                    break;
                thinks++;
                struct psion_move ponder = PSION_MOVE_NONE;
                for (int i = 0; i < tr_n; i++)
                    if (same_move(tr_lines[i].first, r.move)) {
                        if (tr_lines[i].has_second &&
                            (!strict || (i == tr_last && tr_last_second)))
                            ponder = tr_lines[i].second;
                    }
                struct psion_setup before, after;
                psion_game_get_position(e, &after);
                if (r.end == PSION_END_BOOK) {
                    books++;
                    CHECK(tr_n == 0);
                    if (!strict && !PSION_MOVE_IS_NONE(r.ponder)) {
                        /* The book's reply: legal after the move, and the
                         * game untouched by finding it. */
                        before = after;
                        struct psion_engine *c = psion_engine_new(NULL);
                        psion_game_set_strict(c, 0);
                        CHECK(set_game(c, &before, &r.move, 1) == 1);
                        CHECK(psion_game_play(c, &r.ponder) == 0);
                        psion_engine_free(c);
                        book_replies++;
                        ponder = r.ponder;
                    }
                }
                CHECK(same_move(r.ponder, ponder));
                ponders += !PSION_MOVE_IS_NONE(r.ponder);
                if (psion_game_play(e, &r.move) < 0)
                    break;
                psion_game_get_position(e, &before);
                CHECK(before.plies == after.plies + 1);
            }
            psion_engine_free(e);
        }
        CHECK(books > 0 && ponders > 20 && thinks > 50);
        CHECK(strict ? book_replies == 0 : book_replies > 0);
    }
}

/* A game played on after stopped searches: the move found, played from the
 * search's root list, and other moves for the side searched for, from the
 * user's (evaluated). Playing a move of the user's list as Psion's without
 * its evaluation left the game's records incomplete, and a later search
 * read past the engine's memory (found under the address sanitizer: the
 * default mode's game below, at its twelfth search). */
static struct psion_engine *stop_engine;
static long stop_makes, stop_at;
static void on_make_stop(void *ctx, uint16_t move)
{
    (void)ctx;
    (void)move;
    if (++stop_makes == stop_at)
        psion_game_stop_think(stop_engine);
}

static void test_play_on(void)
{
    static const struct psion_callbacks stop_host = {NULL, on_make_stop, NULL, on_fault};
    static const long stops[] = {10887, 36916, 38336, 493, 1422, 10028, 60, 33927,
                                 23427, 15737, 35369, 36430, 2000, 25000, 700, 9000};
    for (int strict = 0; strict < 2; strict++)
        for (int other = 0; other < 2; other++) {
            struct psion_engine *e = psion_engine_new(NULL);
            stop_engine = e;
            set_host(e, &stop_host);
            psion_game_set_strict(e, strict);
            psion_game_set_book(e, 0);
            int played = 0;
            for (int ply = 0; ply < (int)(sizeof stops / sizeof stops[0]); ply++) {
                if (psion_game_status(e) != PSION_GAME_ON)
                    break;
                psion_game_clear_killers(e);
                psion_game_set_random(e, (uint16_t)(ply * 7919));
                psion_game_time_infinite(e);
                stop_makes = 0;
                stop_at = stops[ply];
                struct psion_think r;
                psion_game_think(e, &r);
                if (PSION_MOVE_IS_NONE(r.move))
                    break;
                struct psion_move m = r.move;
                /* Every other search, another legal move for that side. */
                if (other && ply % 2) {
                    struct psion_setup p;
                    psion_game_get_position(e, &p);
                    struct psion_engine *t = psion_engine_new(NULL);
                    psion_game_set_strict(t, 0);
                    for (int k = 0; k < 64 * 64; k++) {
                        struct psion_move c = {(uint8_t)(k / 64), (uint8_t)(k % 64), 0};
                        if (!same_move(c, r.move) && set_game(t, &p, &c, 1) == 1) {
                            m = c;
                            break;
                        }
                    }
                    psion_engine_free(t);
                }
                CHECK(psion_game_play(e, &m) == 0);
                played++;
            }
            CHECK(played >= 12);
            psion_engine_free(e);
        }
}

/* Manifestly wrong input is refused, not corrected (castling rights
 * without their king and rook, and an en passant square no pawn can take,
 * aside); huge counts saturate instead of overflowing. */
static void test_wrong_input(void)
{
    static const char *pieces[] = {"Ke1", "Ra1", "ke8"};
    struct psion_engine *e = psion_engine_new(NULL);
    CHECK(e != 0);
    if (!e)
        return;
    set_host(e, &host);
    psion_game_set_strict(e, 0);
    struct psion_setup s = setup_of(pieces, 3, 1, PSION_CASTLE_WQ, "");
    struct psion_setup p;
    CHECK(psion_game_set_position(e, &s) == 0);
    s.plies = -2;
    CHECK(psion_game_set_position(e, &s) == -1);
    psion_game_get_position(e, &p);
    CHECK(p.piece[index_of("d1")] == 'Q');      /* a new game */
    s.plies = -1;
    s.halfmoves = -1;
    CHECK(psion_game_set_position(e, &s) == -1);
    s.halfmoves = 0;
    s.castling = 0x10;
    CHECK(psion_game_set_position(e, &s) == -1);
    s.castling = PSION_CASTLE_WQ | PSION_CASTLE_WK; /* no rook on h1: dropped */
    CHECK(psion_game_set_position(e, &s) == 0);
    psion_game_get_position(e, &p);
    CHECK(p.castling == PSION_CASTLE_WQ);
    /* Huge counts: accepted, and they saturate. */
    struct psion_move m = move_of("e1e2");
    s.plies = INT_MAX;
    s.halfmoves = INT_MAX;
    CHECK(set_game(e, &s, &m, 1) == 1);
    psion_game_get_position(e, &p);
    CHECK(p.plies == INT_MAX);
    CHECK(p.halfmoves == INT_MAX);
    /* Too many search moves, or a negative number: refused, unchanged. */
    struct psion_move moves[PSION_SEARCH_MOVES_MAX + 1];
    for (int i = 0; i <= PSION_SEARCH_MOVES_MAX; i++)
        moves[i] = move_of("e8d8");
    CHECK(psion_game_search_moves(e, moves, 1) == 0);
    CHECK(psion_game_search_moves(e, moves, PSION_SEARCH_MOVES_MAX + 1) == -1);
    CHECK(psion_game_search_moves(e, moves, -1) == -1);
    struct psion_move found;
    psion_game_time_step(e, 5);
    CHECK(think(e, &found) == 1);
    CHECK(found.from == index_of("e8") && found.to == index_of("d8"));
    CHECK(psion_game_search_moves(e, moves, 0) == 0);
    psion_engine_free(e);
    /* A list with an illegal move is refused, the list unchanged. The
     * search moves are cleared by a new position and by a move: White's
     * moves, kept for Black, would leave no move. */
    for (int strict = 0; strict <= 1; strict++) {
        e = psion_engine_new(NULL);
        CHECK(e != 0);
        if (!e)
            return;
        psion_game_set_strict(e, strict);
        struct psion_move d2d4 = move_of("d2d4"), e2e4 = move_of("e2e4");
        struct psion_move bad[2] = {move_of("e2e4"), move_of("a1a2")};
        psion_game_time_step(e, 5);
        CHECK(psion_game_set_position(e, NULL) == 0);
        CHECK(psion_game_search_moves(e, &d2d4, 1) == 0);
        CHECK(psion_game_search_moves(e, bad, 2) == -1);
        CHECK(psion_game_search_moves(e, &bad[1], 1) == -1);
        CHECK(think(e, &found) == 1);
        CHECK(found.from == index_of("d2") && found.to == index_of("d4"));
        CHECK(psion_game_set_position(e, NULL) == 0);
        CHECK(psion_game_search_moves(e, &d2d4, 1) == 0);
        CHECK(set_game(e, NULL, &e2e4, 1) == 1);
        CHECK(think(e, &found) == 1);
        CHECK(psion_game_set_position(e, NULL) == 0);
        CHECK(psion_game_search_moves(e, &d2d4, 1) == 0);
        CHECK(psion_game_play(e, &e2e4) == 0);
        CHECK(think(e, &found) == 1);
        psion_engine_free(e);
    }
}

/* Psion's level 0 (psion_game_time_beginner()): one iteration at step 3,
 * a legal move chosen by the random number: the same for the same number,
 * and from the start position not always the same over 16 numbers. */
static void test_beginner(void)
{
    for (int strict = 0; strict <= 1; strict++) {
        struct psion_move seen[16];
        int distinct = 0;
        for (unsigned seed = 1; seed <= 16; seed++) {
            struct psion_move m[2];
            for (int again = 0; again < 2; again++) {
                struct psion_engine *e = psion_engine_new(NULL);
                CHECK(e != 0);
                if (!e)
                    return;
                psion_game_set_strict(e, strict);
                psion_game_set_book(e, 0);
                psion_game_set_position(e, NULL);
                psion_game_set_random(e, (uint16_t)(seed * 40503u));
                psion_game_time_beginner(e);
                CHECK(think(e, &m[again]) == 1);
                CHECK(last_think.end == PSION_END_TIME);
                CHECK(psion_game_iteration(e) == 3);
                CHECK(psion_game_play(e, &m[again]) == 0);      /* legal */
                psion_engine_free(e);
            }
            CHECK(m[0].from == m[1].from && m[0].to == m[1].to);
            int dup = 0;
            for (int k = 0; k < distinct; k++)
                dup |= seen[k].from == m[0].from && seen[k].to == m[0].to;
            if (!dup)
                seen[distinct++] = m[0];
        }
        CHECK(distinct > 1);
    }
}

/* In the default mode, the book's draws do not carry over: the same search
 * twice gives the same book move. Strict they do, so at times another. */
static void test_same_book_move(void)
{
    for (int strict = 0; strict <= 1; strict++) {
        int differ = 0;
        for (uint16_t seed = 1; seed <= 40; seed++) {
            struct psion_engine *e = psion_engine_new(NULL);
            CHECK(e != 0);
            if (!e)
                return;
            psion_game_set_strict(e, strict);
            psion_game_set_random(e, (uint16_t)(seed * 7919));
            struct psion_move first, second;
            psion_game_set_position(e, NULL);
            psion_game_time_step(e, 3);
            CHECK(think(e, &first) == 1);
            CHECK(last_think.end == PSION_END_BOOK);
            psion_game_time_step(e, 3);
            CHECK(think(e, &second) == 1);
            differ += first.from != second.from || first.to != second.to;
            psion_engine_free(e);
        }
        CHECK(strict ? differ > 0 : differ == 0);
    }
}

/* The poll before the search: a wait reported there is the user's, not the
 * search's; a stop there still gives a move. The clock: 1 ms a poll, and a
 * jump of `jump` ms at the first. */
static struct psion_engine *poll_engine;
static uint32_t poll_now;
static int polls, stop_at_first, stale_iteration;
static void on_poll(void *ctx)
{
    (void)ctx;
    if (polls == 0 && psion_game_iteration(poll_engine) != 0)
        stale_iteration++;          /* the last search's, at the poll before */
    poll_now++;
    if (++polls == 1 && stop_at_first)
        psion_game_stop_think(poll_engine);
}
static void on_quiet(void *ctx, const char *what) { (void)ctx; (void)what; }
static psion_ms on_poll_time(void *ctx) { (void)ctx; return poll_now; }
static const struct psion_callbacks polling = { on_poll, 0, on_quiet, on_fault, on_poll_time };

static void test_poll_before_search(void)
{
    for (int strict = 0; strict <= 1; strict++) {
        unsigned iteration[2];
        for (int jump = 0; jump <= 1; jump++) {
            struct psion_engine *e = psion_engine_new(NULL);
            CHECK(e != 0);
            if (!e)
                return;
            poll_now = 0;
            set_host(e, &polling);     /* the clock's first reading */
            psion_game_set_strict(e, strict);
            psion_game_set_book(e, 0);
            poll_engine = e;
            poll_now = jump ? 1000000 : 0;      /* waited before the search */
            polls = stop_at_first = 0;
            psion_game_time_given(e, 200, 400);
            struct psion_move found;
            CHECK(think(e, &found) == 1);
            CHECK(last_think.end == PSION_END_TIME);
            iteration[jump] = psion_game_iteration(e);
            /* Stopped at the poll before the search: still a move. */
            polls = 0;
            stop_at_first = 1;
            psion_game_time_infinite(e);
            CHECK(think(e, &found) == 1);
            CHECK(last_think.end == PSION_END_STOPPED);
            psion_engine_free(e);
        }
        CHECK(iteration[0] == iteration[1] && iteration[0] > 3);
        CHECK(stale_iteration == 0);
    }
}

/* psion_book_moves(): the start position's 17 book moves; a line not in the
 * book; a line where the book ends; and a move the book has twice in a
 * list (after 1.e4 c5 2.Nf3 d6, 3.d4), given once with both entries'
 * continuations. */
/* The whole book, depth first: each list fits in PSION_BOOK_MOVES_MAX;
 * counts its lines (the distinct ones) and the largest list. */
static void book_walk(struct psion_move *line, int n, int *lines, int *largest)
{
    struct psion_move m[PSION_BOOK_MOVES_MAX];
    int k = psion_book_moves(line, n, m);
    CHECK(k >= 0 && k <= PSION_BOOK_MOVES_MAX);
    if (k > *largest)
        *largest = k;
    for (int i = 0; i < k && n < 63; i++) {
        line[n] = m[i];
        (*lines)++;
        book_walk(line, n + 1, lines, largest);
    }
}

static void test_book_moves(void)
{
    struct psion_move m[PSION_BOOK_MOVES_MAX], line[64];
    CHECK(psion_book_moves(NULL, 0, m) == 17);
    CHECK(same_move(m[0], move_of("e2e4")) && same_move(m[1], move_of("d2d4")));
    line[0] = move_of("e2e3");
    line[1] = move_of("a7a5");
    CHECK(psion_book_moves(line, 2, m) == -1);
    /* Down the first moves to where the book ends: 0, and -1 past it. */
    int n = 0, k;
    while ((k = psion_book_moves(line, n, m)) > 0)
        line[n++] = m[0];
    CHECK(k == 0 && n > 4);
    line[n] = move_of("a2a3");
    CHECK(psion_book_moves(line, n + 1, m) == -1);
    const char *najdorf[] = {"e2e4", "c7c5", "g1f3", "d7d6"};
    for (int i = 0; i < 4; i++)
        line[i] = move_of(najdorf[i]);
    k = psion_book_moves(line, 4, m);
    int d4 = 0;
    for (int i = 0; i < k; i++)
        d4 += same_move(m[i], move_of("d2d4"));
    CHECK(k > 0 && d4 == 1);
    line[4] = move_of("d2d4");
    CHECK(psion_book_moves(line, 5, m) > 0);
    int lines = 0, largest = 0;
    book_walk(line, 0, &lines, &largest);
    CHECK(lines == 3681 && largest == 17);
}

/* root_move gives each root move searched below the root: legal in the
 * root position; from the start position at step 5, all 20 of them. */
static struct psion_move roots[64];
static int n_roots;
static void on_root(void *ctx, const struct psion_move *move)
{
    (void)ctx;
    if (n_roots < 64)
        roots[n_roots++] = *move;
}

static void test_root_moves(void)
{
    for (int strict = 0; strict <= 1; strict++) {
        struct psion_engine *e = psion_engine_new(NULL), *check = psion_engine_new(NULL);
        CHECK(e && check);
        if (!e || !check)
            return;
        static const struct psion_callbacks reporting = {.root_move = on_root};
        set_reports(e, &reporting);
        psion_game_set_strict(e, strict);
        psion_game_set_book(e, 0);
        psion_game_time_step(e, 5);
        n_roots = 0;
        struct psion_move found;
        CHECK(think(e, &found) == 1);
        CHECK(n_roots >= 20);
        int distinct = 0;
        for (int i = 0; i < n_roots; i++) {
            psion_game_new(check);
            CHECK(psion_game_search_moves(check, &roots[i], 1) == 0);    /* legal */
            int dup = 0;
            for (int k = 0; k < i; k++)
                dup |= same_move(roots[k], roots[i]);
            distinct += !dup;
        }
        CHECK(distinct == 20);
        set_reports(e, 0);
        psion_engine_free(check);
        psion_engine_free(e);
    }
}

/* make is called in a search only: not for the game's moves (a set-up's,
 * psion_game_play()'s), nor for Psion's scoring of them while it waits; and
 * psion_game_nodes() counts the search's moves only. */
static unsigned long game_makes;
static void on_count_make(void *ctx, uint16_t move) { (void)ctx; (void)move; game_makes++; }
static const struct psion_callbacks make_counting = { 0, on_count_make, on_quiet, on_fault };

static void test_make_in_search_only(void)
{
    for (int strict = 0; strict <= 1; strict++) {
        struct psion_engine *e = psion_engine_new(NULL);
        CHECK(e != 0);
        if (!e)
            return;
        set_host(e, &make_counting);
        psion_game_set_strict(e, strict);
        psion_game_set_book(e, 0);
        struct psion_move mv[2] = { move_of("e2e4"), move_of("e7e5") }, m3 = move_of("g1f3");
        game_makes = 0;
        CHECK(set_game(e, NULL, mv, 2) == 2);
        CHECK(psion_game_play(e, &m3) == 0);
        CHECK(game_makes == 0);
        psion_game_time_step(e, 3);
        struct psion_move found;
        CHECK(think(e, &found) == 1);
        CHECK(game_makes > 0);
        unsigned long in_search = game_makes;
        unsigned long long nodes = psion_game_nodes(e);
        CHECK(nodes > 0 && nodes <= in_search);
        CHECK(psion_game_play(e, &found) == 0);
        CHECK(game_makes == in_search);
        /* The nodes: the last search's, not the game's moves; from 0 at the
         * next search. */
        CHECK(psion_game_nodes(e) == nodes);
        psion_game_time_step(e, 1);
        CHECK(think(e, &found) == 1);
        CHECK(psion_game_nodes(e) < nodes);
        psion_engine_free(e);
    }
}

/* Pondering: the clock held, Psion does not stop by itself, even well past
 * the limit; after the ponderhit it stops at the limit, and with the time
 * pondered past the target it starts no new iteration. 1 ms a poll. */
static struct psion_engine *ponder_engine;
static uint32_t ponder_now, hit_at;
static unsigned hit_iteration;
static int hit_always;               /* a ponderhit at every poll */
static void on_ponder_poll(void *ctx)
{
    (void)ctx;
    ++ponder_now;
    if (hit_always)
        psion_game_time_ponderhit(ponder_engine);
    else if (ponder_now == hit_at) {
        psion_game_time_ponderhit(ponder_engine);
        hit_iteration = psion_game_iteration(ponder_engine);
    }
}
static psion_ms on_ponder_time(void *ctx) { (void)ctx; return ponder_now; }
static const struct psion_callbacks pondering = { on_ponder_poll, 0, on_quiet, on_fault, on_ponder_time };

static void test_ponder(void)
{
    for (int strict = 0; strict <= 1; strict++) {
        struct psion_engine *e = psion_engine_new(NULL);
        CHECK(e != 0);
        if (!e)
            return;
        ponder_now = 0;
        set_host(e, &pondering);
        psion_game_set_strict(e, strict);
        psion_game_set_book(e, 0);
        ponder_engine = e;
        hit_at = 3000;                  /* far past the limit */
        psion_game_time_ponder(e, 200, 400);
        struct psion_move found;
        CHECK(think(e, &found) == 1);
        CHECK(last_think.end == PSION_END_TIME);
        CHECK(ponder_now > hit_at && ponder_now <= hit_at + 401);
        CHECK(psion_game_iteration(e) == hit_iteration);
        /* Ponderhits outside a ponder search change nothing: a timed search
         * with them at every poll makes the same moves; one before a ponder
         * search leaves its hold. */
        unsigned long long n[2];
        for (int hits = 0; hits <= 1; hits++) {
            psion_game_new(e);
            ponder_now = 0;
            hit_at = 0;
            hit_always = hits;          /* the clock back to 0: no time */
            psion_game_time_given(e, 200, 400);
            psion_game_clear_killers(e);    /* strict: else the last search's */
            CHECK(think(e, &found) == 1);
            CHECK(last_think.end == PSION_END_TIME);
            n[hits] = psion_game_nodes(e);
        }
        hit_always = 0;
        CHECK(n[0] == n[1] && ponder_now <= 401);
        psion_game_new(e);
        ponder_now = 0;
        hit_at = 3000;
        psion_game_time_ponder(e, 200, 400);
        psion_game_time_ponderhit(e);   /* before the search: nothing */
        CHECK(think(e, &found) == 1);
        CHECK(ponder_now > hit_at);
        psion_engine_free(e);
    }
}

/* In the default mode, a search does not depend on the one before it: the
 * engine clears the killers itself. Strict, it does (Psion's killers). */
static void test_fresh_killers(void)
{
    struct psion_move e2e4 = move_of("e2e4"), d2d4 = move_of("d2d4");
    for (int strict = 0; strict <= 1; strict++) {
        uint64_t nodes[2];
        for (int before = 0; before <= 1; before++) {
            struct psion_engine *e = psion_engine_new(NULL);
            CHECK(e != 0);
            if (!e)
                return;
            psion_game_set_strict(e, strict);
            psion_game_set_book(e, 0);
            struct psion_move found;
            if (before) {
                set_game(e, NULL, &d2d4, 1);
                psion_game_time_step(e, 7);
                CHECK(think(e, &found) == 1);
            }
            set_game(e, NULL, &e2e4, 1);
            psion_game_set_random(e, 1);
            psion_game_time_step(e, 7);
            CHECK(think(e, &found) == 1);
            nodes[before] = psion_game_nodes(e);
            psion_engine_free(e);
        }
        CHECK(strict ? nodes[0] != nodes[1] : nodes[0] == nodes[1]);
    }
}

/* The first move after a think is Psion's own, whichever move it is;
 * legality is checked as for the user's. */
static void test_psions_move(void)
{
    for (int strict = 0; strict <= 1; strict++) {
        struct psion_engine *e = psion_engine_new(NULL);
        CHECK(e != 0);
        if (!e)
            return;
        set_host(e, &host);
        psion_game_set_strict(e, strict);
        psion_game_set_book(e, 0);
        psion_game_time_step(e, 5);
        struct psion_move found, m = move_of("e2e5");
        CHECK(think(e, &found) == 1);
        CHECK(psion_game_play(e, &m) == -1);     /* still refused */
        CHECK(psion_game_play(e, &found) == 0);
        m = move_of("e7e5");
        CHECK(psion_game_play(e, &m) == 0);     /* the user's */
        psion_game_time_step(e, 5);
        CHECK(think(e, &found) == 1);
        m = move_of("a2a3");                    /* not the move found */
        CHECK(psion_game_play(e, &m) == 0);
        struct psion_setup p;
        psion_game_get_position(e, &p);
        CHECK(p.plies == 3 && p.white == 0);
        /* No move: PSION_MOVE_NONE written, whatever *move held. */
        struct psion_move fools[4] = {move_of("f2f3"), move_of("e7e5"),
                                      move_of("g2g4"), move_of("d8h4")};
        CHECK(set_game(e, NULL, fools, 4) == 4);
        found = move_of("a2a4");
        CHECK(think(e, &found) == 0);
        CHECK(PSION_MOVE_IS_NONE(found) && found.promotion == 0);
        CHECK(PSION_MOVE_IS_NONE(last_think.ponder));
        if (strict) {                           /* Psion's draw: -1 */
            struct psion_move knights[8] = {move_of("g1f3"), move_of("g8f6"),
                                            move_of("f3g1"), move_of("f6g8"),
                                            move_of("g1f3"), move_of("g8f6"),
                                            move_of("f3g1"), move_of("f6g8")};
            CHECK(set_game(e, NULL, knights, 8) == 8);
            found = move_of("a2a4");
            CHECK(think(e, &found) == -1);
            CHECK(last_think.end == PSION_END_GAME_OVER);
            CHECK(psion_game_status(e) == PSION_GAME_REPETITION);
            CHECK(PSION_MOVE_IS_NONE(found) && found.promotion == 0);
        }
        psion_engine_free(e);
    }
}

static void test_material_draw(void)
{
    static const struct {
        const char *pieces[6];
        int n, drawn;
    } cases[] = {
        {{"Ke1", "ke8"}, 2, 1},
        {{"Ke1", "Nb1", "ke8"}, 3, 1},
        {{"Ke1", "Bc1", "ke8"}, 3, 1},
        {{"Ke1", "Bf1", "kh8", "bc8"}, 4, 1},          /* both light squares */
        {{"Ke1", "Bc1", "Be3", "kh8", "bh6"}, 5, 1},    /* all dark */
        {{"Ke1", "Bc1", "kh8", "bc8"}, 4, 0},          /* dark and light */
        {{"Ke1", "Nb1", "kh8", "nb8"}, 4, 0},
        {{"Ke1", "Nb1", "kh8", "bc8"}, 4, 0},
        {{"Ke1", "Pa2", "ke8"}, 3, 0},
        {{"Ke1", "Ra1", "ke8"}, 3, 0},
        {{"Ke1", "ke8", "qd8"}, 3, 0},
    };
    for (int strict = 0; strict < 2; strict++) {
        struct psion_engine *e = psion_engine_new(NULL);
        CHECK(e != 0);
        if (!e)
            return;
        set_host(e, &host);
        psion_game_set_strict(e, strict);
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            struct psion_setup s = setup_of(cases[i].pieces, cases[i].n, 1, 0, "");
            CHECK(psion_game_set_position(e, &s) == 0);
            enum psion_game_status st = psion_game_status(e);
            CHECK(st == (cases[i].drawn && !strict ? PSION_GAME_MATERIAL : PSION_GAME_ON));
            if (st != (cases[i].drawn && !strict ? PSION_GAME_MATERIAL : PSION_GAME_ON))
                printf("material case %d, strict %d: %d\n", (int)i, strict, st);
        }
        psion_engine_free(e);
    }
}

/* Bad arguments: no fault, whatever the calls are given (a fault is an
 * engine bug). A set-up refused leaves a new game from the start
 * position, which a search can search: without a king, with three, a
 * pawn on the last rank (a crash before), and random ones. */
static unsigned long long bad_rng = 88172645463325252ull;
static unsigned bad_r(unsigned n)
{
    bad_rng ^= bad_rng << 13;
    bad_rng ^= bad_rng >> 7;
    bad_rng ^= bad_rng << 17;
    return (unsigned)(bad_rng % n);
}
static struct psion_engine *bad_engine;
static unsigned long bad_makes;
static void on_bad_make(void *ctx, uint16_t move)
{
    (void)ctx;
    (void)move;
    if (++bad_makes == 3000)
        psion_game_stop_think(bad_engine);
}
/* A clock that jumps about. */
static psion_ms on_bad_time(void *ctx) { (void)ctx; return (psion_ms)bad_r(1000000); }
static void test_bad_arguments(void)
{
    static const struct psion_callbacks counting = {0, on_bad_make, 0, on_fault_jump, on_bad_time};
    static const char letters[] = "PNBRQKpnbrqkxZ0 \x80\xff";
    static const char *fixed[3][4] = {{"Ke1"}, {"Ke1", "Ke2", "kh8"}, {"Ke1", "kh8", "Pa8"}};
    static const int fixed_n[3] = {1, 3, 3};
    int faults = 0;
    for (int i = 0; i < 400; i++) {
        struct psion_engine *e = psion_engine_new(NULL);
        CHECK(e != 0);
        if (!e)
            return;
        bad_engine = e;
        set_host(e, &counting);
        psion_game_set_strict(e, bad_r(4) == 0);
        if (setjmp(fault_jump)) {
            faults++;
            printf("fault after bad arguments (round %d): %s\n", i, fault_what);
            psion_engine_free(e);
            continue;
        }
        struct psion_setup s;
        if (i < 3) {
            s = setup_of(fixed[i], fixed_n[i], 1, 0, "");
        } else {
            memset(&s, 0, sizeof s);
            int density = 1 + (int)bad_r(40);
            for (int k = 0; k < 64; k++)
                if ((int)bad_r(64) < density)
                    s.piece[k] = letters[bad_r(sizeof letters - 1)];
            if (bad_r(2)) {
                s.piece[bad_r(64)] = 'K';
                s.piece[bad_r(64)] = 'k';
            }
            s.white = (int)bad_r(3) - 1;
            s.castling = bad_r(4) ? bad_r(16) : bad_r(0xFFFFFFFFu);
            s.ep = bad_r(3) ? -1 : (int)bad_r(80) - 8;
            s.plies = bad_r(3) ? -1 : (int)bad_r(200000) - 100;
        }
        struct psion_move m[24];
        int n = i < 3 ? 0 : (int)bad_r(24);
        for (int j = 0; j < 24; j++) {
            m[j].from = (uint8_t)bad_r(256);
            m[j].to = (uint8_t)bad_r(256);
            m[j].promotion = (uint8_t)(bad_r(3) ? 0 : bad_r(256));
        }
        int played = set_game(e, bad_r(5) || i < 3 ? &s : 0, m, n);
        CHECK(i >= 3 || played == -1);
        if (played < 0) {
            /* A new game from the start position. */
            struct psion_setup back;
            psion_game_get_position(e, &back);
            CHECK(back.piece[index_of("e1")] == 'K' && back.piece[index_of("d8")] == 'q' && back.white);
        }
        psion_game_status(e);
        psion_game_search_moves(e, m, bad_r(8) == 0 ? -(int)bad_r(20) : (int)bad_r(25));
        switch (bad_r(5)) {
        case 0: if (bad_r(2)) psion_game_time_given(e, bad_r(100000), bad_r(100000)); else psion_game_time_ponder(e, bad_r(100000), bad_r(100000)); break;
        case 1: psion_game_time_per_move(e, bad_r(100000)); break;
        case 2: psion_game_time_step(e, (uint8_t)bad_r(256)); break;
        case 3: psion_game_time_beginner(e); break;
        default: psion_game_time_infinite(e);
        }
        psion_game_set_book(e, (int)bad_r(3) - 1);
        psion_game_stop_think(e);
        bad_makes = 0;
        struct psion_move found;
        think(e, &found);
        psion_game_play(e, &m[0]);
        psion_engine_free(e);
    }
    CHECK(faults == 0);
}

/* psion_engine_callbacks_reset(): every callback NULL again, the ctx kept:
 * a search after it calls none, and one with a callback set again gets
 * the ctx given at the start. */
static int reset_makes, reset_other_ctx;
static void on_reset_make(void *ctx, uint16_t move)
{
    (void)move;
    reset_other_ctx |= ctx != &reset_makes;
    reset_makes++;
}
static void test_callbacks_reset(void)
{
    struct psion_engine *e = psion_engine_new(&reset_makes);
    CHECK(e != NULL);
    if (!e)
        return;
    struct psion_callbacks *cb = psion_engine_callbacks(e);
    cb->make = on_reset_make;
    psion_game_set_book(e, 0);
    psion_game_time_step(e, 3);
    struct psion_move found;
    reset_makes = 0;
    CHECK(think(e, &found) == 1 && reset_makes > 0);
    psion_engine_callbacks_reset(e);
    static const struct psion_callbacks none;
    CHECK(memcmp(cb, &none, sizeof none) == 0);
    reset_makes = 0;
    CHECK(think(e, &found) == 1 && reset_makes == 0);
    cb->make = on_reset_make;
    CHECK(think(e, &found) == 1 && reset_makes > 0);
    CHECK(!reset_other_ctx);
    psion_engine_free(e);
}

int main(void)
{
    struct psion_engine *eng = psion_engine_new(NULL);
    if (!eng)
        return 1;
    set_host(eng, &host);
    test_two_engines(eng);
    test_callbacks_reset();
    test_king_next_to_king(eng);
    test_king_captured(eng);
    test_time_rules(eng);
    test_pieces(eng);
    test_setup(eng);
    test_get_position(eng);
    test_no_poll(eng);
    test_list_notices();
    test_search_end(eng);
    test_moves_out(eng);
    test_fault_callback();
    test_bad_arguments();
    test_illegal_moves();
    test_game_status();
    test_rules_draw();
    test_material_draw();
    test_rules_draw_cases();
    test_legal_lines();
    test_wrong_input();
    test_psions_move();
    test_think_result();
    test_play_on();
    test_fresh_killers();
    test_poll_before_search();
    test_ponder();
    test_make_in_search_only();
    test_root_moves();
    test_book_moves();
    test_same_book_move();
    test_beginner();
    printf("%d engine checks, %d failures\n", checks, failures);
    psion_engine_free(eng);
    return failures != 0;
}
