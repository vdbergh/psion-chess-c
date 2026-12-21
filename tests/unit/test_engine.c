/* Unit tests of the engine itself, in cases a search hardly ever meets, set
 * up by hand (docs/bugs.md). Written for this project.
 *
 * Bug 2: a king move next to the other king, onto a square another piece
 * of the moving side defends, reaches make only as a killer from another
 * branch. The test takes the list's entry of a legal king move and makes
 * it to that square instead, as such a killer would be made: strict (Psion
 * 2.13 as it was) make takes it; with the fix it is taken back. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "psion_engine.h"
#include "moves.h"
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

/* What the engine asks of its host. */
void psion_host_poll(void) {}
void psion_fault(const char *what)
{
    printf("engine fault: %s\n", what);
    exit(1);
}
void psion_notice(const char *what) { (void)what; }
void psion_trace_make(uint16_t move) { (void)move; }
void psion_trace_move(uint16_t move) { (void)move; }

/* The index of a square (0 = a8, ..., 63 = h1), and its code on the board
 * (the file in bits 1..3, the rank from the 8th in bits 5..7). */
static int index_of(const char *sq) { return (7 - (sq[1] - '1')) * 8 + (sq[0] - 'a'); }
static uint16_t code_of(const char *sq) { return (uint16_t)((7 - (sq[1] - '1')) * 0x20 + (sq[0] - 'a') * 2); }

/* Sets up the pieces ("Kd4" white, "ke6" black), White to move. */
static void set_up(struct psion_engine *eng, const char *const *pieces, int n)
{
    struct psion_setup s;
    memset(&s, 0, sizeof s);
    for (int i = 0; i < n; i++)
        s.piece[index_of(pieces[i] + 1)] = pieces[i][0];
    s.white = 1;
    if (psion_game_set_position(eng, &s, 0, 0, 0) != 0)
        psion_fault("the position is not taken");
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
        psion_fault("no entry of the legal king move");
    uint16_t move = (uint16_t)(code_of(from) << 8 | code_of(to)), bx;
    set_entry_move(eng, entry, move);
    if (!make_move(sr, entry, move, &bx))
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

int main(void)
{
    struct psion_engine *eng = psion_engine_new();
    if (!eng)
        return 1;
    psion_game_start(eng);
    test_king_next_to_king(eng);
    printf("%d engine checks, %d failures\n", checks, failures);
    return failures != 0;
}
