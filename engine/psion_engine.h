/* Interface of the Psion Chess engine.
 *
 * The engine (the C files in engine/) is Richard Lang's chess engine of
 * Psion Chess 2.13, translated to C: freely distributable by permission
 * of Richard Lang, and not under this project's MIT licence. This header is the only contact between it and
 * the code written for this project (adapter/): the adapter calls the
 * engine's game loop through the functions declared below, and the
 * engine calls out only through the host functions declared below, which
 * the adapter implements.
 */
#ifndef PSION_ENGINE_H
#define PSION_ENGINE_H

#include <stdint.h>
#include "../support/support.h"

#ifdef __cplusplus
extern "C" {
#endif

/* An engine: all its data (engine/vars_engine.h), passed to every call.
 * psion_engine_new() makes one (0 if there is no memory), to be loaded
 * with psion_engine_load() before psion_game_start(). */
struct psion_engine;
struct psion_engine *psion_engine_new(void);
void psion_engine_free(struct psion_engine *eng);

/* Lang's game loop (engine/game.c): what Psion does between its
 * searches. Psion has no keyboard here: where it would wait for a key,
 * these functions return, and the next one gives the key (the keys of
 * Psion's own commands). Each returns the state the loop is then in: */
#define PSION_GAME_INPUT 0      /* waiting for a key or a move */
#define PSION_GAME_SETUP 1      /* the same, in set-up mode */
#define PSION_GAME_OVER 2       /* the same, the game being over */
#define PSION_GAME_PROMOTION 3  /* at the promotion prompt (Q, R, B, N) */
#define PSION_GAME_SEARCH 4     /* about to search for its move (244A) */
#define PSION_GAME_SEARCHED 5   /* the search has returned (244D) */
/* A command given where the loop does not take it changes nothing. */

/* A game from the start (23B5), after psion_engine_load(). */
int psion_game_start(struct psion_engine *eng);
int psion_game_state(struct psion_engine *eng);
int psion_game_new(struct psion_engine *eng);          /* '$': a new game */
int psion_game_two_player(struct psion_engine *eng);   /* '2': two-player mode */
int psion_game_compute(struct psion_engine *eng);      /* 'C': Psion moves for the side to
                                      move (to PSION_GAME_SEARCH) */
int psion_game_easy(struct psion_engine *eng);         /* 'E': easy mode on or off */
int psion_game_next_level(struct psion_engine *eng);   /* 'L': the next level */
int psion_game_take_back(struct psion_engine *eng);    /* 'T': take back a move */
/* Enter with the cursor on a square (0 = a8, 7 = h8, 8 = a7, ...,
 * 63 = h1): a move's from-square, then its to-square. */
int psion_game_enter(struct psion_engine *eng, int square);
int psion_game_promote(struct psion_engine *eng, uint8_t piece);  /* 'Q', 'R', 'B' or 'N' */
/* Set-up mode: F3 in and out (with the position set up, if it is
 * legal); an empty board ('E'); the other colour ('C'); a piece of the
 * colour being set up on a square (its letter, or '0' for none). */
int psion_game_setup_mode(struct psion_engine *eng);
int psion_game_setup_clear(struct psion_engine *eng);
int psion_game_setup_colour(struct psion_engine *eng);
int psion_game_setup_put(struct psion_engine *eng, int square, uint8_t piece);
/* A game set from scratch: from the start position, or with `setup` the
 * position set up from a new game (as set-up mode sets it up: the piece
 * lists' order is set-up's), then the moves made. psion_game_set_position()
 * does it directly; psion_game_replay_position() as the keys of psion-uci
 * would (a new game, two-player mode, set-up mode, the moves typed),
 * through the game loop, which scores the user's moves after each, as
 * Psion does (for Keep State: the same random number and killers as
 * psion-uci's). A square (0 = a8, 7 = h8, ..., 63 = h1) that keeps the start
 * position's piece keeps its castling rights; the others get the piece
 * of `piece` (a FEN letter, 0 for none) as set-up mode puts it. Then the
 * moves, as typed. Returns the moves played (fewer if one is not legal
 * or, through the game loop, the game is over), or -1 if Psion does not
 * take the position. In
 * two-player mode after it, at PSION_GAME_INPUT or PSION_GAME_OVER. */
struct psion_setup {
    char piece[64];
    uint8_t keep[64];
    int white;                      /* White to move */
};
struct psion_move {
    uint8_t from, to;               /* 0 = a8, ..., 63 = h1 */
    uint8_t promotion;              /* 'Q', 'R', 'B', 'N', or 0 */
};
int psion_game_set_position(struct psion_engine *eng, const struct psion_setup *setup,
                            const struct psion_move *moves, int n);
int psion_game_replay_position(struct psion_engine *eng, const struct psion_setup *setup,
                               const struct psion_move *moves, int n);
/* Psion's move for the side to move, as 'C' and the search (244A) find
 * it, not played (244D is not run): 1 with the move (as the game records
 * it, from-square high, to-square low, on the word board), 0 if the
 * search found none, -1 if Psion does not search (the game is over).
 * The game is then at PSION_GAME_SEARCHED, for psion_game_set_position()
 * (or psion_game_play()). */
int psion_game_think(struct psion_engine *eng, uint16_t *move);
/* From PSION_GAME_SEARCH: the search (0FFD), to PSION_GAME_SEARCHED;
 * then Psion plays its move. */
int psion_game_search(struct psion_engine *eng);
int psion_game_play(struct psion_engine *eng);
/* Psion's clock (0B7B), as the timer interrupt calls it once per Psion's
 * second: during a search. */
void psion_game_clock_tick(struct psion_engine *eng);

/* The game's state, for the adapter (engine/game.c). */
uint8_t psion_game_level(struct psion_engine *eng);          /* 725A: 0..0Dh (0Bh level 11,
                                            0Dh Infinite), 80h.. its own */
void psion_game_set_level(struct psion_engine *eng, uint8_t level);
/* Easy mode (725E, no pondering) on or off, as 'E' (036F) sets it. */
void psion_game_set_easy(struct psion_engine *eng, int on);
int psion_game_easy_on(struct psion_engine *eng);            /* 725E */
int psion_game_two_player_on(struct psion_engine *eng);      /* 7262 = 80h */
/* Whether the game is over, and how (5A6A): the numbers are those of
 * Psion's messages (psion_host_message()) for it. */
enum psion_game_end {
    PSION_END_NONE = 0,
    PSION_END_CHECKMATE = 2,
    PSION_END_STALEMATE = 3,
    PSION_END_DRAW = 4
};
enum psion_game_end psion_game_end(struct psion_engine *eng);
uint16_t psion_game_ply(struct psion_engine *eng);           /* 7260: plies played (from 14h
                                            or 15h after a set-up) */
uint8_t psion_game_iteration(struct psion_engine *eng);      /* 5A67: the iteration counter */
/* The piece code on a square of the search board (file 0..7 = a..h,
 * rank 0..7 = 1..8): 0 empty; see DecodeSearchSquare() in chess.cpp. */
uint8_t psion_game_square(struct psion_engine *eng, int file, int rank);
/* Adds to the random number (714E) Psion counts up while it waits. */
void psion_game_add_random(struct psion_engine *eng, uint16_t n);
/* Sets the random number (714E): for searches that do not depend on
 * the ones before them (docs/engine.md, "What a search inherits"). */
void psion_game_set_random(struct psion_engine *eng, uint16_t n);
/* Clears the killers (6FFE), as the start-up image has them. */
void psion_game_clear_killers(struct psion_engine *eng);
/* MOVE-NOW, the search's stop: what the key does at the keyboard poll
 * (0662): no longer two-player mode, and time up (5A6D). From the poll,
 * or between polls for a search that does not poll. */
void psion_game_move_now(struct psion_engine *eng);
/* For a ponderhit with Psion's own time management: the time targets
 * (5A78, 5A7A, in Psion's seconds), the time already spent (713C) and
 * the search's clock started again (5A7C = 0). */
void psion_game_set_times(struct psion_engine *eng, uint16_t target, uint16_t limit, uint16_t spent);

/* What the engine tells the adapter's analysis while it searches (engine/
 * analysis.c), each when Lang's code writes the variable: */
struct psion_analysis {
    void (*iteration)(uint8_t counter);          /* 5A67 */
    void (*window_low)(uint16_t alpha);          /* 713A: the root window's
                                                    lower end, 0 at a fail
                                                    low */
    void (*window_high)(uint16_t minus_beta);    /* 704C: minus its upper
                                                    end, 0 at a fail high */
    void (*ply)(uint8_t ply2, uint16_t last_move);  /* 7076 (ply times 2),
                                                    and the move made last
                                                    (5A6E) */
    void (*line)(uint16_t score, const uint16_t moves[8]);  /* the line
                                                    shown (7150..7161) */
    /* Psion's time targets as it computes them (5A78, 5A7A), and the
     * time of the search (5A7C): the value to keep instead. */
    uint16_t (*time_target)(uint16_t computed);
    uint16_t (*time_limit)(uint16_t computed);
    uint16_t (*search_time)(uint16_t value);
};
void psion_set_analysis(struct psion_engine *eng, const struct psion_analysis *a);
/* The writes of 0 to the search board since the start: two per node. */
unsigned long long psion_board_zero_writes(struct psion_engine *eng);

/* The engine's data: the part of its data segment from
 * psion_engine_data_offset on (engine/data.c), as Psion's files have it
 * before Psion starts. */
extern const uint16_t psion_engine_data_offset, psion_engine_data_size;

extern const uint8_t psion_engine_data[];

/* Implemented by the adapter. */

/* Psion's own code, which the engine called through its stubs
 * (3510..361A): of these only two matter here (the others draw). */

/* The keyboard poll of the search (35CD): where the adapter reads its
 * input, and stops the search with psion_game_move_now(). */
void psion_host_poll(void);

/* A message on Psion's screen (35C0): its number (YOUR MOVE, THINKING,
 * CHECKMATE ...: the texts of Chess7.ovl). */
void psion_host_message(uint8_t m);

/* The engine's memory from the image of Psion's data segment as its
 * start-up leaves it (64 KB, built by the adapter from Psion's files: see
 * adapter/psionmem.c): its structures, and the bytes of Psion's
 * interface it reads (the key letters and tables), which it reads from
 * the image: the image is constant, given once, and must stay while the
 * engine is used. Before psion_game_start(). */
void psion_engine_load(struct psion_engine *eng, const uint8_t *image);

/* The engine cannot go on: Lang's code would go astray here (a list or
 * an address outside its data, a case it does not handle). Does not
 * return. */
__attribute__((noreturn)) void psion_fault(uint16_t ip, const char *what);

/* The engine met a case that Lang's code does not handle, and went on in
 * a way of its own (e.g. a king captured in the search: see
 * engine/evaluate.c). For the adapter to report. */
void psion_notice(const char *what);

/* Only when the engine is compiled with -DPSION_TRACE: each move made,
 * in the search or the game (make, 1C5C), and each move recorded in the
 * game (0C26). */
void psion_trace_make(uint16_t move);
void psion_trace_move(uint16_t move);

#ifdef __cplusplus
}
#endif

#endif
