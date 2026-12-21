/* Interface of the Psion Chess engine.
 *
 * The engine (the C files in engine/) is Richard Lang's chess engine of
 * Psion Chess 2.13, translated to C: freely distributable by permission
 * of Richard Lang, and not under this project's MIT licence. This header is the only contact between it and
 * the code written for this project (adapter/): the adapter calls the
 * engine through the functions declared below, and the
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

/* The game (engine/game.c): the operations between which the adapter
 * decides what comes next. None waits or loops. */

/* The start (23B5), after psion_engine_load(): a new game. */
void psion_game_start(struct psion_engine *eng);
/* A game set from scratch: from the start position, or with `setup` the
 * position set up from a new game (as Psion's set-up mode sets it up: the
 * piece lists' order is set-up's), then the moves played. A square (0 =
 * a8, 7 = h8, ..., 63 = h1) that keeps the start position's piece keeps
 * its castling rights; the others get the piece of `piece` (a FEN letter,
 * 0 for none) as set-up mode puts it. With keep_state, the legal moves are
 * scored and the book asked for a hint after each step, as Psion does at
 * the user's turn, so that the killers and the random number are those of
 * psion-uci (the option Keep State). Returns the moves played (fewer if
 * one is not legal or the game is drawn), or -1 if Psion does not take
 * the position. */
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
                            const struct psion_move *moves, int n, int keep_state);
/* The user's move played (2606): 0 if it is not legal. */
int psion_game_play(struct psion_engine *eng, const struct psion_move *move);
/* Psion's move for the side to move (244A), found but not played: 1 with
 * the move (as the game records it, from-square high, to-square low, on
 * the word board), 0 if the search found none, -1 if the game is drawn. */
int psion_game_think(struct psion_engine *eng, uint16_t *move);
/* The move psion_game_think() found played (244D). */
void psion_game_play_found(struct psion_engine *eng);
/* Whether the last move played made a draw, by repetition or the 50
 * moves, as Psion counts them (41A1). */
int psion_game_drawn(struct psion_engine *eng);
/* Psion's clock (0B7B), as the timer interrupt calls it once per Psion's
 * second: during a search. */
void psion_game_clock_tick(struct psion_engine *eng);

/* The game's state, for the adapter (engine/game.c). */
/* The level (725A): 0..0Dh (0Bh level 11, 0Dh Infinite), 80h.. its
 * own. */
void psion_game_set_level(struct psion_engine *eng, uint8_t level);
/* Easy mode (725E, no pondering) on or off, as 'E' (036F) sets it. */
void psion_game_set_easy(struct psion_engine *eng, int on);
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
 * (0662): time up (5A6D). From the poll,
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

/* The engine's memory from the image of Psion's data segment as its
 * start-up leaves it (64 KB, built by the adapter from Psion's files: see
 * adapter/psionmem.c). Before psion_game_start(). */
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
