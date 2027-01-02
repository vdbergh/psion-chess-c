/* Interface of the Psion Chess engine.
 *
 * The engine (the C files in psion_engine/) is Richard Lang's chess engine of
 * Psion Chess 2.13, translated to C: freely distributable by permission
 * of Richard Lang, and not under this project's MIT licence. This header is the only contact between it and
 * the code written for this project (adapter/): the adapter calls the
 * engine through the functions declared below, and the
 * engine calls out only through the host functions declared below, which
 * the adapter implements. docs/api.md is the reference for using it.
 */
#ifndef PSION_ENGINE_H
#define PSION_ENGINE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* An engine: all its data (psion_engine/vars_engine.h), passed to every call.
 * psion_engine_new() makes one, at the start of a new game (NULL if there
 * is no memory), with the host's context: passed to every callback. */
struct psion_engine;

/* The engine's time unit: usually wall-clock milliseconds, but only by
 * convention. 32 bits, so a clock may wrap. */
typedef uint32_t psion_ms;
struct psion_engine *psion_engine_new(void *ctx);
void psion_engine_free(struct psion_engine *eng);

/* The game (psion_engine/game.c): the operations between which the adapter
 * decides what comes next. None waits or loops. */

/* A game set from scratch: from the start position (`setup` NULL), or with
 * `setup` the position set up from a new game (as Psion's set-up mode sets
 * it up, the way psion-uci typed it in: docs/api.md); the game's moves are
 * then played with psion_game_play(). Squares
 * are numbered 0 = a8, 7 = h8, ..., 63 = h1. A castling right whose king
 * and rook are not on their squares is ignored, and so is an en passant
 * square where no pawn can take: Psion takes en passant from the last move
 * played, so the position is set up before the pawn's double step, which
 * is then played. When strict (psion_game_set_strict()), the legal moves
 * are scored and the book asked for a hint after the set-up, as Psion does
 * at the user's turn, so that the killers and the random number are those
 * of psion-uci (the adapter's --strict). Returns 0, or -1 if Psion does
 * not take the position (or the en passant square does not fit it), or
 * the input is wrong (plies below -1, halfmoves below 0, castling bits
 * beyond the four rights): then the engine holds a new game from the
 * start position. */
#define PSION_CASTLE_WK 1u              /* White's O-O */
#define PSION_CASTLE_WQ 2u              /* White's O-O-O */
#define PSION_CASTLE_BK 4u
#define PSION_CASTLE_BQ 8u
struct psion_setup {
    char piece[64];                 /* a FEN letter, 0 for none */
    int white;                      /* White to move */
    unsigned castling;              /* PSION_CASTLE_* */
    int ep;                         /* the en passant square, -1 for none */
    /* The game's plies before the position (from a FEN's move number), -1
     * if not known. In the default mode, the evaluation's opening term counts
     * from it; Psion's set-up mode takes every position as at move 11. */
    int plies;
    /* The halfmove clock: plies since a capture or a pawn move (a FEN's),
     * for psion_game_status()'s fifty moves; 0 if not known. */
    int halfmoves;
};
struct psion_move {
    uint8_t from, to;               /* 0 = a8, ..., 63 = h1 */
    uint8_t promotion;              /* 'Q', 'R', 'B', 'N', or 0 */
};
/* No move: from == to, which no real move has. */
static const struct psion_move PSION_MOVE_NONE = {0, 0, 0};
#define PSION_MOVE_IS_NONE(m) ((m).from == (m).to)
int psion_game_set_position(struct psion_engine *eng, const struct psion_setup *setup);
/* A new game, from the start position: a shorthand for
 * psion_game_set_position(eng, NULL), in both modes. */
void psion_game_new(struct psion_engine *eng);
/* A move played: 0, or -1 if it is not legal, or strict, if the game is
 * drawn as Psion counts it (psion_game_status()). The first move after
 * psion_game_think() is Psion's own (its time is not the user's), any
 * other the user's. Strict, after each move Psion's user's turn, as after
 * a set-up. */
int psion_game_play(struct psion_engine *eng, const struct psion_move *move);
/* Why a psion_game_think() ended. */
enum psion_search_end {
    PSION_END_GAME_OVER,    /* no search: the game is over as the engine sees
                               it (psion_game_status() says why: mate,
                               stalemate, or strict Psion's draw) */
    PSION_END_BOOK,         /* the book's move */
    PSION_END_STOPPED,      /* stopped by the host (psion_game_move_now()) */
    PSION_END_TIME,         /* Psion's time management ended it */
    PSION_END_COMPLETE      /* searched all it can: nothing below the root, or
                               the deepest step; in the default mode, at any
                               level */
};
/* What a psion_game_think() found. */
struct psion_think {
    struct psion_move move;         /* PSION_MOVE_NONE if none */
    struct psion_move ponder;       /* the reply expected, or PSION_MOVE_NONE */
    enum psion_search_end end;
};
/* Psion's move for the side to move, found but not played, in
 * result->move (PSION_MOVE_NONE if none: then result->end says why).
 * The ponder move is the second of the move's last line that had one;
 * strict, only of the search's last line (psion-uci's); in the default mode,
 * after a book move, the book's reply. */
void psion_game_think(struct psion_engine *eng, struct psion_think *result);
/* The moves the next searches choose among (UCI's go searchmoves): n of
 * them, legal, at most PSION_SEARCH_MOVES_MAX; n = 0 for all (the default).
 * With moves given the book is not asked. Returns 0, or -1 (the search
 * moves unchanged) if n is below 0 or above PSION_SEARCH_MOVES_MAX or a
 * move is not legal. Cleared by a new position or a move. Not Psion's. */
#define PSION_SEARCH_MOVES_MAX 256
int psion_game_search_moves(struct psion_engine *eng, const struct psion_move *moves, int n);
/* Whether the search plays the book's moves (UCI's OwnBook; on for a new
 * engine). Not Psion's. */
void psion_game_set_book(struct psion_engine *eng, int on);
/* The opening book's moves after the line path[0..n) from the start
 * position (n = 0: the start position's), in the book's order, into moves
 * (room for PSION_BOOK_MOVES_MAX). Returns how many (0 if the line ends in
 * the book there), or -1 if the line is not in the book. Some of them Psion
 * never plays itself: they are there for the position after them. Not
 * Psion's: for walking the book (a FEN set up as the book's moves to it). */
#define PSION_BOOK_MOVES_MAX 32     /* the most after a line: 17, at the start */
int psion_book_moves(const struct psion_move *path, int n, struct psion_move moves[PSION_BOOK_MOVES_MAX]);
/* The game: on, the side to move mated or stalemated, or drawn and why.
 * In the default mode, by the rules: threefold repetition (the rights count),
 * the fifty moves (the halfmove clock from the set-up's), insufficient
 * material. Strict Psion's: its repetition and fifty-move tests only
 * (docs/bugs.md, bugs 1, 6, 7). Changes nothing. */
enum psion_game_status {     /* exactly one is returned; powers of two, for masks */
    PSION_GAME_ON = 0,
    PSION_GAME_CHECKMATE = 1,
    PSION_GAME_STALEMATE = 2,
    PSION_GAME_REPETITION = 4,  /* drawn: the position the third time */
    PSION_GAME_FIFTY = 8,       /* drawn: fifty moves without a capture or a pawn move */
    PSION_GAME_MATERIAL = 16    /* drawn: insufficient material (default) */
};
/* The draws, stalemate included: status & PSION_GAME_DRAW. */
#define PSION_GAME_DRAW (PSION_GAME_STALEMATE | PSION_GAME_REPETITION | \
                         PSION_GAME_FIFTY | PSION_GAME_MATERIAL)
enum psion_game_status psion_game_status(struct psion_engine *eng);

/* The game's state, for the adapter (psion_engine/game.c). */
uint8_t psion_game_iteration(struct psion_engine *eng);      /* the iteration's step (0 at
                                                               the poll before the search) */
/* Strict: Psion 2.13 as it was, for the comparisons with psion-uci (the
 * adapter's --strict): lines of 8 moves at most, and none of the fixes of
 * docs/bugs.md that change a search. Otherwise, the default mode (a new
 * engine's): lines to the deepest ply and the fixes. */
void psion_game_set_strict(struct psion_engine *eng, int strict);
/* The deepest ply this search has reached. */
unsigned psion_game_deepest(struct psion_engine *eng);
/* The current or last search's nodes: the moves it made, not those refused
 * (a king left in check); from 0 at each psion_game_think(), and none for
 * the game's moves. Not Psion's. */
unsigned long long psion_game_nodes(struct psion_engine *eng);
/* The game's position, between searches, as a setup that
 * psion_game_set_position() would set up again: the pieces (FEN letters),
 * the side to move, the castling rights (a king and a rook that have not
 * moved), the en passant square (after a double step, if a pawn can take
 * there), the plies (-1 if not known). During a search: the search's. */
void psion_game_get_position(struct psion_engine *eng, struct psion_setup *position);
/* Sets the random number: for searches that do not depend on
 * the ones before them (docs/engine.md, "What a search inherits"). */
void psion_game_set_random(struct psion_engine *eng, uint16_t n);
/* Clears the killers, as the start-up image has them. Only strict needs
 * it: otherwise psion_game_think() clears them itself. */
void psion_game_clear_killers(struct psion_engine *eng);
/* Stops the search (MOVE-NOW: time up), from a poll or between polls for a
 * search that does not poll. */
void psion_game_move_now(struct psion_engine *eng);
/* The time management of the searches to come (docs/api.md, "Time"); a new
 * engine's is infinite. Times in psion_ms, as the host's time callback. */
/* Infinite: the caller stops the search (psion_game_move_now()). */
void psion_game_time_infinite(struct psion_engine *eng);
/* The caller's times: Psion starts no iteration past half the target, and
 * stops at the limit. */
void psion_game_time_given(struct psion_engine *eng, psion_ms target, psion_ms limit);
/* For pondering: as psion_game_time_given(), with the times for the move
 * pondered on, but the search's clock held at a quarter of the target, so
 * that Psion does not stop by itself, until psion_game_time_ponderhit(). */
void psion_game_time_ponder(struct psion_engine *eng, psion_ms target, psion_ms limit);
/* Psion's own schedule (as its levels 1 to 12), for an average time per
 * move of target: 20 moves in 20 times it, then 10 in 10 times it. Not
 * Psion's arithmetic (its seconds and 16 bits): ms and 32 bits. */
void psion_game_time_per_move(struct psion_engine *eng, psion_ms target);
/* Psion's level 0, its weakest: one iteration at step 3, then a move at
 * random among those within reach of the best (by the random number; see
 * psion_game_set_random()). The search's end is PSION_END_TIME. */
void psion_game_time_beginner(struct psion_engine *eng);
/* One iteration, at the step given (odd, 1..1Bh, as Psion's steps go;
 * Psion's level of its own), with no time; for tests and experiments.
 * Returns 0, or -1 and changes nothing for an even step or one out of
 * range. The functions that can fail return 0 on success and -1 on
 * failure. */
int psion_game_time_step(struct psion_engine *eng, uint8_t step);
/* At a ponderhit, usually from poll; nothing outside a ponder search
 * (psion_game_time_ponder()) that is running: the search goes on with
 * psion_game_time_ponder()'s times, its clock started again without the
 * hold; the time pondered (by the host's time callback, at most the target)
 * counts for starting iterations. */
void psion_game_time_ponderhit(struct psion_engine *eng);

/* The most moves of a line the search reports. */
#define PSION_LINE_MAX 20

/* What the search reports to the adapter (psion_engine/report.c), as it happens.
 * Scores are for the side to move, 24 a pawn, biased by 8000h. */
struct psion_reports {
    /* An iteration begins: its step, and the window of its scores. */
    void (*iteration)(void *ctx, uint8_t step, uint16_t low, uint16_t high);
    /* A root move is searched below the root (not those the search
     * scores at the root alone, as many are at the shallow steps): the
     * move. */
    void (*root_move)(void *ctx, const struct psion_move *move);
    /* A new best line at the root: its score, and its n moves
     * (PSION_LINE_MAX at most), legal from the root position. */
    void (*line)(void *ctx, uint16_t score, const struct psion_move *moves, int n);
    /* No root move got above the window's lower end, or this one reached its
     * upper end: the iteration is searched again without that end. */
    void (*fail_low)(void *ctx, uint16_t low);
    void (*fail_high)(void *ctx, uint16_t high, const struct psion_move *move);
};
/* The engine's handlers of the reports, all NULL in a new engine: the host
 * sets those it has (a member NULL is not called). */
struct psion_reports *psion_engine_reports(struct psion_engine *eng);
/* The writes of 0 to the search board since the start: two per node. */
unsigned long long psion_board_zero_writes(struct psion_engine *eng);

/* The engine's calls out to its host (the adapter), each with the ctx given
 * to psion_engine_new(); a member NULL is not called. Several engines in one
 * process are told apart by their ctx. */
struct psion_host {
    /* A poll of the search (where Psion read its keyboard): the host reads
     * its input there, and stops the search with psion_game_move_now(). */
    void (*poll)(void *ctx);
    /* Each move made in a search (make; not the game's moves), as Psion's word
     * (from-square high, to-square low, on its board): for counting and
     * tracing; the host may also stop the search here. */
    void (*make)(void *ctx, uint16_t move);
    /* The engine met a case where Lang's code would go wrong (crash, hang
     * or overwrite its data) and went on in a way of its own: a king
     * captured in the search (strict), the move lists past Lang's room, an
     * iteration that would not poll again (strict); docs/bugs.md, bugs 2 to
     * 5. Only in strict mode, as an audit trail of where the engine
     * departs from Psion's play; each kind once per search or set-up. For
     * the host to report. */
    void (*notice)(void *ctx, const char *what);
    /* A case the engine can't go on from: Lang's code would go astray here
     * (a list or an address outside its data, a case it does not handle).
     * Must not return: the host ends the program, or leaves with longjmp()
     * and then only frees the engine. Without it, or if it returns, the
     * engine calls abort(). */
    void (*fault)(void *ctx, const char *what);
    /* The host's time now (Psion's timer interrupt): a monotonic clock in
     * psion_ms, which may wrap. The engine reads it at each poll (before
     * poll is called) and at a ponderhit (a callback's first reading
     * counts no time); the time
     * passed since the last reading goes on Psion's clock (none if the time
     * went back). In a search it is the search's time; otherwise the wait
     * for the user's move (when strict Psion counts its random number up
     * while it waits), counted at the poll before a search. Without it
     * there is no clock: only infinite and fixed searches are meaningful. */
    psion_ms (*time)(void *ctx);
};
/* The engine's calls out, all NULL in a new engine: the host sets those it
 * has. */
struct psion_host *psion_engine_callbacks(struct psion_engine *eng);

#ifdef __cplusplus
}
#endif

#endif
