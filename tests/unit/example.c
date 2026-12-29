/* A minimal program using the Psion engine through its interface alone
 * (psion_engine.h; docs/api.md): it sets up a game after 1.e4 e5 2.Nf3 Nc6
 * 3.Bb5 a6, searches it for a fixed number of nodes without the book, and
 * prints the best lines as they come and the move found, in UCI notation.
 * Built and run by make check, so that docs/api.md's example stays right.
 * Written for this project. */
#include <stdio.h>
#include <stdlib.h>
#include "psion_engine.h"

/* The one function a program must define: the engine met a case it cannot
 * go on from. */
void psion_fault(const char *what)
{
    fprintf(stderr, "engine fault: %s\n", what);
    exit(2);
}

/* What the host keeps of a search: its engine and its node budget. */
struct search {
    struct psion_engine *eng;
    unsigned long long start, nodes;
    int stopped;
};

/* Each move made: stop the search once its nodes are spent. A host with a
 * clock would rather stop it from poll() (and feed psion_game_clock()). */
static void on_make(void *ctx, __attribute__((unused)) uint16_t move)
{
    struct search *s = ctx;
    if (!s->stopped && psion_game_nodes(s->eng) - s->start >= s->nodes) {
        s->stopped = 1;
        psion_game_move_now(s->eng);
    }
}

/* A square number (0 = a8, 63 = h1) as "e4". */
static void square_name(uint8_t square, char *out)
{
    out[0] = (char)('a' + (square & 7));
    out[1] = (char)('8' - (square >> 3));
}

/* A move in UCI notation ("e2e4", "e7e8q"). */
static void move_name(const struct psion_move *m, char *out)
{
    square_name(m->from, out);
    square_name(m->to, out + 2);
    out[4] = m->promotion ? (char)(m->promotion - 'A' + 'a') : 0;
    out[5] = 0;
}

/* A new best line at the root: its score in centipawns for the side to
 * move (24 a pawn, biased by 8000h) and its first move. */
static void on_line(__attribute__((unused)) void *ctx, uint16_t score,
                    const struct psion_move *moves, __attribute__((unused)) int n)
{
    char name[6];
    move_name(&moves[0], name);
    printf("line: %s, score %d\n", name, ((int)score - 0x8000) * 100 / 24);
}

/* A UCI square ("e2") as the interface's square number (0 = a8, 63 = h1). */
static uint8_t square(const char *s)
{
    return (uint8_t)((7 - (s[1] - '1')) * 8 + (s[0] - 'a'));
}

int main(void)
{
    struct psion_engine *eng = psion_engine_new();
    if (!eng)
        return 1;
    psion_game_start(eng);
    psion_game_set_strict(eng, 0);      /* the fixes (a new engine is strict) */
    psion_game_set_book(eng, 0);        /* search, even in the book */

    struct search s = {eng, 0, 200000, 0};
    static const struct psion_host host = {0, on_make, 0, 0};
    static const struct psion_reports reports = {0, 0, on_line, 0, 0};
    psion_set_host(eng, &host, &s);
    psion_set_reports(eng, &reports, &s);

    static const char *uci[] = {"e2e4", "e7e5", "g1f3", "b8c6", "f1b5", "a7a6"};
    struct psion_move moves[6];
    for (int i = 0; i < 6; i++) {
        moves[i].from = square(uci[i]);
        moves[i].to = square(uci[i] + 2);
        moves[i].promotion = 0;
    }
    if (psion_game_set_position(eng, 0, moves, 6) != 6)
        return 1;

    /* Level Infinite, with no times of its own: the search runs until the
     * host stops it. The same killers and random number before every
     * search make it depend on the position alone. */
    psion_game_set_level(eng, 0x0D);
    psion_game_give_times(eng, 0, 0, PSION_NO_CAP);
    psion_game_clear_killers(eng);
    psion_game_set_random(eng, 1);
    s.start = psion_game_nodes(eng);

    struct psion_move found;
    int result = psion_game_think(eng, &found);
    if (result > 0) {
        char name[6];
        move_name(&found, name);
        printf("bestmove %s (%llu nodes)\n", name,
               psion_game_nodes(eng) - s.start);
    } else {
        printf("no move (%s)\n", result < 0 ? "drawn" : "none found");
    }
    psion_engine_free(eng);
    return 0;
}
