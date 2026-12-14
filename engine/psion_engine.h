/* Interface of the Psion Chess engine.
 *
 * The engine (the C files in engine/) is Richard Lang's chess engine of
 * Psion Chess 2.13, translated to C: freely distributable by permission
 * of Richard Lang, and not under this project's MIT licence. This header is the only contact between it and
 * the code written for this project (adapter/): the adapter calls the
 * engine through psion_engine_call(), and the engine calls out only
 * through the host functions declared below, which the adapter
 * implements.
 */
#ifndef PSION_ENGINE_H
#define PSION_ENGINE_H

#include <stdint.h>
#include "../machine/machine.h"
#include "psion_stops.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Run the engine's routine at the given offset (in Psion's code
 * segment 0259) with the registers in *r, until it returns. A return
 * address is pushed on the engine's stack (at r->sp) first. On return,
 * *r holds the registers as the routine left them. */
void psion_engine_call(uint16_t entry, struct psion_regs *r);

/* Goes on from the instruction at entry, as if the engine had got
 * there itself (nothing is pushed: e.g. from a stop point), until it
 * reaches one of the stop points in the mask `stops` (PSION_STOP_xxxx
 * from psion_stops.h, made with tools/lift.py --stops). Returns the
 * address of that stop point, with the registers there in *r. An entry
 * that is itself a stop point goes on past it (so a run can go on from
 * the stop point where the last one ended, and stop there again when
 * the engine gets back to it). The engine
 * must not return from where it was entered (that would pop a return
 * address that is not there). */
uint16_t psion_engine_run(uint16_t entry, uint32_t stops, struct psion_regs *r);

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

/* A game from the start (23B5), with Psion's memory as start-up leaves
 * it (psion_mem filled by the adapter). */
int psion_game_start(void);
int psion_game_state(void);
int psion_game_new(void);          /* '$': a new game */
int psion_game_two_player(void);   /* '2': two-player mode */
int psion_game_compute(void);      /* 'C': Psion moves for the side to
                                      move (to PSION_GAME_SEARCH) */
int psion_game_easy(void);         /* 'E': easy mode on or off */
int psion_game_next_level(void);   /* 'L': the next level */
int psion_game_take_back(void);    /* 'T': take back a move */
/* Enter with the cursor on a square (0 = a8, 7 = h8, 8 = a7, ...,
 * 63 = h1): a move's from-square, then its to-square. */
int psion_game_enter(int square);
int psion_game_promote(uint8_t piece);  /* 'Q', 'R', 'B' or 'N' */
/* Set-up mode: F3 in and out (with the position set up, if it is
 * legal); an empty board ('E'); the other colour ('C'); a piece of the
 * colour being set up on a square (its letter, or '0' for none). */
int psion_game_setup_mode(void);
int psion_game_setup_clear(void);
int psion_game_setup_colour(void);
int psion_game_setup_put(int square, uint8_t piece);
/* From PSION_GAME_SEARCH: the search (0FFD), to PSION_GAME_SEARCHED;
 * then Psion plays its move. */
int psion_game_search(void);
int psion_game_play(void);
/* Psion's clock (0B7B), as the timer interrupt calls it once per Psion's
 * second: during a search. */
void psion_game_clock_tick(void);

/* The game's state, for the adapter (engine/game.c). */
uint8_t psion_game_level(void);          /* 725A: 0..0Dh (0Bh level 11,
                                            0Dh Infinite), 80h.. its own */
void psion_game_set_level(uint8_t level);
int psion_game_easy_on(void);            /* 725E */
int psion_game_two_player_on(void);      /* 7262 = 80h */
uint16_t psion_game_ply(void);           /* 7260: plies played (from 14h
                                            or 15h after a set-up) */
uint8_t psion_game_iteration(void);      /* 5A67: the iteration counter */
/* The piece code on a square of the search board (file 0..7 = a..h,
 * rank 0..7 = 1..8): 0 empty; see DecodeSearchSquare() in chess.cpp. */
uint8_t psion_game_square(int file, int rank);
/* Adds to the random number (714E) Psion counts up while it waits. */
void psion_game_add_random(uint16_t n);
/* MOVE-NOW as the keyboard poll does it (0662): for a search that does
 * not poll. */
void psion_game_move_now(void);
/* For a ponderhit with Psion's own time management: the time targets
 * (5A78, 5A7A, in Psion's seconds), the time already spent (713C) and
 * the search's clock started again (5A7C = 0). */
void psion_game_set_times(uint16_t target, uint16_t limit, uint16_t spent);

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
void psion_set_analysis(const struct psion_analysis *a);
/* The writes of 0 to the search board since the start: two per node. */
unsigned long long psion_board_zero_writes(void);

/* The engine's data: the part of its data segment from
 * psion_engine_data_offset on (engine/data.c), as Psion's files have it
 * before Psion starts. */
extern const uint16_t psion_engine_data_offset, psion_engine_data_size;

/* With -DPSION_ACCESS (the harness's build): when set, each routine
 * rewritten by hand runs its lifted version instead, so that the two can
 * be compared over whole searches (tests/handdiff.sh). */
extern int psion_lifted_only;
extern const uint8_t psion_engine_data[];

/* Implemented by the adapter. */

/* The engine calls or jumps to an address outside its own code: one of
 * the stubs that call Psion's compiled code (3510..361A). The registers
 * are in *r and may be changed. Returns 0 if the address is unknown.
 * After the call the engine continues as after a near return (for a
 * call) or returns itself (for a jump). */
int psion_host_call(uint16_t addr, struct psion_regs *r);

/* The engine's structures out of the segment (engine/views.c): filled
 * from it after the start-up image is loaded, and written back to their
 * old places in it (for a dump of the segment). In the builds compared
 * with Lang's code they stay in the segment, and these do nothing. */
void psion_views_load(void);
void psion_views_store(void);

/* The engine hit something the model does not handle (a division
 * fault, an unknown address). Does not return. */
void psion_fault(uint16_t ip, const char *what);

/* The engine met a case that Lang's code does not handle, and went on in
 * a way of its own (e.g. a king captured in the search: see
 * engine/evaluate.c). For the adapter to report. */
void psion_notice(const char *what);

/* Only when the engine is compiled with -DPSION_TRACE: called at the
 * instructions chosen with tools/lift.py --trace (by default make, at
 * 1C5C, and the recording of a move in the game, at 0C26), with the
 * registers at that point. */
void psion_trace(uint16_t addr, const struct psion_regs *r);

#ifdef __cplusplus
}
#endif

#endif
