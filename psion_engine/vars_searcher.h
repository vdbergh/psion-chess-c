/* The engine's data, by name (2 of 3): the search's part (struct
 * psion_searcher), which holds the position (vars_position.h): the
 * search's variables, the move lists, the bounds, the state, the game's
 * variables and history, the undo stack, the adapter's
 * handlers.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_VARS_SEARCHER_H
#define PSION_VARS_SEARCHER_H

#include "vars_position.h"

/* A move's entry (4 bytes), in a move list or elsewhere (the move made last):
 * the engine passes entries by their handles, and reads them through this
 * view. */
struct entry {
    uint8_t to, from;       /* the move: the to- and from-square (the low
                               bytes of their board addresses, with the
                               bits 11h of the special moves); as a word
                               (entry_move()) to-square low */
    uint8_t target;         /* what was on the to-square (the generator);
                               then the evaluation's results */
    uint8_t flags;          /* bit 7 check; 6 the moved (or the checking)
                               piece can be taken; 5 a capture or another move
                               that matters; 5, 4 threats and 3 a pawn about
                               to promote (the evaluation); 2 searched deeper;
                               1..0 the first moves' phase (search.c). With
                               target, the info word */
};
#define ENTRY_CHECK 0x80        /* flags: the move gives check */
#define ENTRY_TAKEABLE 0x40     /* the moved (or checking) piece can be taken */
#define ENTRY_MATTERS 0x20      /* a capture or another move that matters */
#define ENTRY_DEEPER 0x04       /* searched deeper */
#define ENTRY_PHASE 0x03        /* the first moves' phase */
/* The move and the info word, as Lang's code reads and writes them (low
 * byte first, on any host). */
static inline uint16_t emove(const struct entry *e) { return (uint16_t)(e->to | e->from << 8); }
static inline uint16_t einfo(const struct entry *e) { return (uint16_t)(e->target | e->flags << 8); }
static inline void set_emove(struct entry *e, uint16_t v) { e->to = (uint8_t)v; e->from = (uint8_t)(v >> 8); }
static inline void set_einfo(struct entry *e, uint16_t v) { e->target = (uint8_t)v; e->flags = (uint8_t)(v >> 8); }

/* The game. */
struct game_vars {
    uint16_t start_ply;     /* the ply the search's history starts at
                               (the game's ply at the start of the
                               search); 0 for a game from the start */
    uint8_t level;          /* 0..0Dh (0Bh level 11, 0Dh Infinite);
                               80h and up: levels of their own */
    uint8_t easy;           /* easy mode (no pondering) */
    uint16_t ply;           /* plies played (from 14h or 15h after a
                               set-up) */
    uint16_t history_end;   /* the end of the history: the index of the next
                               move's word */
    uint16_t time_default;  /* the time per move when the level's
                               is 0 */
    uint16_t time_used;     /* the time the level's schedule says has
                               been used */
};
#define GAME(eng) (&PSION_SEARCH(eng)->game)

/* The state of the search. */
struct state {
    uint8_t sorted_plies;   /* the plies of the step that the
                               sub-search sorts */
    uint8_t step;           /* the iteration's step */
    uint8_t move_back;      /* 2 when make finds a move back, 0 from the search */
    uint8_t own_search;     /* bit 7 Psion's search */
    uint8_t time_up;        /* time up, or MOVE-NOW */
    struct entry last;      /* the move made last (its entry): the move, the
                               checking piece's square in target (bit 0 a
                               double check), the check and the threats in
                               flags */
    uint16_t last_score;    /* the score the iteration starts from */
    /* In ms (Psion counted its seconds, 1.04 s each, in 16 bits). */
    uint32_t time_normal;   /* the normal time for this move */
    uint32_t time_most;     /* the most time for this move */
    uint32_t search_time;   /* the time of the search so far */
};
#define STATE(eng) (&PSION_SEARCH(eng)->state)

/* The root window's lower end, the clock, the phase, the depth budget and
 * the random number. */
struct search_misc {
    uint16_t window_low;    /* the root window's lower end, 0 after a
                               fail low */
    uint32_t pondered;      /* the time of the search before a
                               ponderhit (ms) */
    uint8_t clock_on;       /* the clock counts */
    uint16_t phase;         /* the game's phase, 0..4 */
    uint8_t budget;         /* the depth budget (the root's) */
    uint16_t random;        /* the random number (counted up
                               while Psion waits for a key) */
};

/* The set-up's counts before a search. */
struct counts {
    uint16_t minors;        /* the bishops of each side, from -1 (white's in
                               the low byte) */
    uint8_t balance;        /* the material balance */
    uint8_t style;          /* who is ahead: 0, 1 white, FFh black;
                               in set-up mode the colour set up (bit 7) */
    uint16_t last_minor;    /* the square after the last bishop's */
    uint8_t pawns;          /* the pawns */
    uint8_t kinds;          /* 20h pawns, 40h pieces, 80h a queen */
};

/* The search's variables: the per-ply arrays, indexed by the ply counter (the
 * ply times 2: p2 below; the root is ply 1, p2 = 2), a word per ply, the
 * set-up's counts, and the others. The ply counter reaches about 40, so the
 * list bases of the plies beyond 12 are words of the lines: one array for
 * both, as in Lang's data. */
struct search_vars {
    uint16_t killer[21];        /* KILLER */
    struct counts counts;       /* COUNTS */
    struct {
        uint16_t w[96];         /* the ply counter (PLY2: the low byte of the
                                   first word; a new game writes the word),
                                   the list bases (LIST_BASE), then the lines
                                   (LINE) */
    } plies;
    struct search_misc vars;       /* VARS */
};
#define SEARCH(eng) (&PSION_SEARCH(eng)->search)
#define COUNTS(eng) (&SEARCH(eng)->counts)
#define VARS(eng) (&SEARCH(eng)->vars)

#define HISTORY_WORDS 0x447
#define HISTORY_FIRST 2                 /* the first move's index */
/* The deepest ply (as the ply counter: twice the ply): its bounds are the
 * last of BOUND, its routine the last of PLY_ROUTINE. */
#define MAX_PLY2 38
/* The undo stack (psion_engine/makemove.c): a block for each move made and
 * not taken back, at most about 20 (MAX_PLY2), each of at most about 6 words
 * (the balance, a capture's 3, the piece's 2, a castling rook's 3 more).
 * The tests used at most 78 words and 15 blocks; a search that needed more
 * would be an engine fault. */
#define UNDO_WORDS 512
#define UNDO_BLOCKS 64

/* The search (see PSION_SEARCH above). */
/* The search's clock without a hold (psion_game_time_ponder()). */
#define PSION_NO_CAP 0xFFFFFFFFu

/* The search's move lists' handles (below). */
#define LISTS_START 0x5B00              /* the search's lists' first handle */
#define SEARCH_LIST_TOP 0x9074          /* the first ply's list's start */

struct psion_searcher {
    struct psion_position pos;
    struct state state;
    uint16_t routines[20];
    struct search_vars search;
    struct game_vars game;
    uint8_t user_lists[0xF36];
    uint16_t history[HISTORY_WORDS];
    uint8_t o_lists[SEARCH_LIST_TOP + 4 - LISTS_START] __attribute__((aligned(16)));
    uint16_t bounds[22];
    uint16_t sorted[0x16];
    uint16_t roots[0xFE];
    /* psion_engine/makemove.c: the undo stack. */
    uint16_t undo[UNDO_WORDS];
    int nundo;
    int blocks[UNDO_BLOCKS];
    int nblocks;
    /* The time mode (psion_game_time_*()): the level it sets at each
     * search's start; the caller's times for the move (0: none) and the
     * most the time of the search counts to, in ms; the time per move of
     * Psion's schedule, the time it has used, and whether that is to be
     * counted again from the moves played (after a new game or a set-up),
     * in ms. Not Psion's. */
    uint8_t mode_level;
    uint32_t given_normal, given_most, time_cap;   /* time_cap: PSION_NO_CAP,
                                       or a quarter of the target (pondering) */
    uint32_t per_move_ms, used_ms;
    int used_unknown;
    /* psion_engine/lines.c: the long lines (LONG_LINE()). */
    uint16_t long_lines[MAX_PLY2 / 2 + 2][PSION_LINE_MAX + 1];
    /* psion_game_set_strict(): Psion 2.13 as it was (the reports, the
     * fixes). */
    int strict;
    uint8_t deepest;    /* the deepest ply searched, as the ply counter */
    unsigned long long made;    /* the moves made (not refused): the nodes */
    /* Not strict: the game's plies at a set-up position less Psion's ply
     * there (20 or 21), for the evaluation's opening term. 0 otherwise. */
    int ply_offset;
    /* For psion_game_get_position(): the game's plies less Psion's ply, if
     * known (plies_known; in a new game, and after a set-up position with
     * its plies). */
    int plies_base, plies_known;
    /* psion_engine/report.c: the adapter's handlers of the reports, and
     * its calls out (struct psion_host), each with its context. */
    const struct psion_reports *reports;
    void *reports_ctx;
    /* The position the search began from, as FEN letters by square (for
     * the moves reported: psion_engine/words.h). */
    char root[64];
    /* The search's lines, for psion_game_think()'s ponder move
     * (report.c): per first move, its last second move. */
    struct {
        struct psion_move first, second;
    } lines[256];
    int n_lines, last_line, last_has_second;   /* the last line's, or -1 */
    const struct psion_host *host;
    void *host_ctx;
    unsigned noticed;               /* the notices given (NOTICE_*), once each
                                       per search or set-up */
};

/* The host's calls (struct psion_host), if set. */
static inline void host_poll(struct psion_searcher *sr)
{
    if (sr->host && sr->host->poll)
        sr->host->poll(sr->host_ctx);
}
/* Each move made (out of line: inlined into make, the call slows it). */
void host_make(struct psion_searcher *sr, uint16_t move);
static inline void host_move(struct psion_searcher *sr, const struct psion_move *move)
{
    if (sr->host && sr->host->move)
        sr->host->move(sr->host_ctx, move);
}
static inline void host_notice(struct psion_searcher *sr, const char *what)
{
    if (sr->host && sr->host->notice)
        sr->host->notice(sr->host_ctx, what);
}
/* The notices of the cases where Lang's code would go wrong and the port's
 * does not: strict only, an audit trail of where the engine departs from
 * Psion; given once per search or set-up (docs/bugs.md, bugs 2 to 5). */
enum {
    NOTICE_SEARCH_LISTS = 1,        /* the search's lists past Lang's buffer */
    NOTICE_USER_LIST = 2,           /* the user's list past Lang's 76 entries */
    NOTICE_NO_POLL = 4,             /* strict: an iteration that did not poll */
    NOTICE_KING = 8,                /* strict: a king captured (bug 2) */
};
static inline void host_notice_once(struct psion_searcher *sr, unsigned which, const char *what)
{
    if (sr->strict && !(sr->noticed & which)) {
        sr->noticed |= which;
        host_notice(sr, what);
    }
}

PSION_ACCESS struct psion_position *psion_pos_of_search_(struct psion_searcher *sr) { return &sr->pos; }
#undef PSION_POS
#define PSION_POS(x) (_Generic((x), struct psion_searcher *: psion_pos_of_search_, \
                                     struct psion_position *: psion_pos_self_)(x))
PSION_ACCESS struct psion_searcher *psion_search_self_(struct psion_searcher *sr) { return sr; }
#define PSION_SEARCH(x) (_Generic((x), struct psion_searcher *: psion_search_self_)(x))
#define psion_routines(eng) (PSION_SEARCH(eng)->routines)
#define psion_user_lists(eng) (PSION_SEARCH(eng)->user_lists)
#define psion_history(eng) (PSION_SEARCH(eng)->history)
#define psion_o_lists(eng) (PSION_SEARCH(eng)->o_lists)
#define psion_bounds(eng) (PSION_SEARCH(eng)->bounds)
#define psion_sorted(eng) (PSION_SEARCH(eng)->sorted)
#define psion_roots(eng) (PSION_SEARCH(eng)->roots)

/* An entry by its handle: in the search's lists, the user's, or the state's
 * (the move made last). */
#define USER_LISTS_START 0x9100         /* the user's list's */
static inline __attribute__((always_inline)) struct entry *entry_place(struct psion_searcher *sr, uint16_t a)
{
    if (__builtin_constant_p(a) && a == LAST_MOVE)
        return &sr->state.last;
    if (__builtin_expect((uint16_t)(a - LISTS_START) < sizeof sr->o_lists, 1))
        return (struct entry *)(void *)(sr->o_lists + (a - LISTS_START));
    if ((uint16_t)(a - USER_LISTS_START) < sizeof sr->user_lists)
        return (struct entry *)(void *)(sr->user_lists + (a - USER_LISTS_START));
    if (a == LAST_MOVE)
        return &sr->state.last;
    searcher_fault(sr, "not a move's entry");
}
#define ENTRY(eng, a) entry_place(PSION_SEARCH(eng), (uint16_t)(a))
#define entry_move(eng, a) emove(ENTRY(eng, a))
#define entry_info(eng, a) einfo(ENTRY(eng, a))
#define set_entry_move(eng, a, v) set_emove(ENTRY(eng, a), (v))
#define set_entry_info(eng, a, v) set_einfo(ENTRY(eng, a), (v))

/* The history: the moves of the game and then of the search, a word a ply, by
 * index: the start mark FFFFh at 1, the first move at 2; GAME->history_end is
 * the next ply's index. The book compares it with its path (book.c). */
static inline uint16_t *hist_word(struct psion_searcher *sr, unsigned i)
{
    if (i >= HISTORY_WORDS)
        searcher_fault(sr, "past the history");
    return &psion_history(sr)[i];
}
#define HIST(eng, i) (*hist_word(PSION_SEARCH(eng), i))

/* The move lists, reached by handles (a move's entry by the handle of its
 * first byte):
 * - the search's lists, one ply's below the other's (the next ply's list
 *   starts where the ply's ends; each writes above its start), in a buffer
 *   with room for 3,422 entries, where Lang's has 1,373 before it runs into
 *   the history (bug 3, docs/bugs.md); beyond it they fault;
 * - the user's list, in a buffer of its own. It has room for 972 entries,
 *   more than 16 pieces can have moves; Lang's has 76 before it runs into the
 *   history's far end (bug 4, docs/bugs.md). */
#define USER_LIST_TOP 0xA032            /* the user's list's start */
/* Where Lang's lists end: the search's at 7B00h (the same handles), the
 * user's 76 entries below its start (7C32h in Lang's memory). */
#define LANG_LISTS_END 0x7B00
#define LANG_USER_LIST_END (USER_LIST_TOP - (0x7C32 - 0x7B00))
static inline uint8_t *ml_at(struct psion_searcher *sr, uint16_t a)
{
    if ((uint16_t)(a - LISTS_START) < sizeof sr->o_lists)
        return psion_o_lists(sr) + (a - LISTS_START);
    if ((uint16_t)(a - USER_LISTS_START) < sizeof sr->user_lists)
        return psion_user_lists(sr) + (a - USER_LISTS_START);
    searcher_fault(sr, "not an address of the move lists");
}
static inline uint8_t ml8(struct psion_searcher *sr, uint16_t a) { return *ml_at(sr, a); }
static inline uint16_t ml16(struct psion_searcher *sr, uint16_t a)
{
    return (uint16_t)(ml8(sr, a) | ml8(sr, (uint16_t)(a + 1)) << 8);
}
static inline void set_ml8(struct psion_searcher *sr, uint16_t a, uint8_t v) { *ml_at(sr, a) = v; }
static inline void set_ml16(struct psion_searcher *sr, uint16_t a, uint16_t v)
{
    *ml_at(sr, a) = (uint8_t)v;
    *ml_at(sr, (uint16_t)(a + 1)) = (uint8_t)(v >> 8);
}

#define PLY2(eng)           ((uint8_t)SEARCH(eng)->plies.w[0])   /* the ply counter */
static inline void set_ply2(struct psion_searcher *sr, uint8_t p2)
{
    SEARCH(sr)->plies.w[0] = (uint16_t)((SEARCH(sr)->plies.w[0] & 0xFF00) | p2);
}

/* The root moves' table: a row of 6 words for each root
 * move (2Ah rows), its move and the line found for it (5 words). */
#define ROOT_ROWS 0x2A
static inline uint16_t *root_word(struct psion_searcher *sr, int k)
{
    if (k < 0 || k >= 0xFE)
        searcher_fault(sr, "past the root moves' table");
    return &psion_roots(sr)[k];
}
#define ROOTS(eng, k) (*root_word(PSION_SEARCH(eng), k))

/* The per-ply routines (enum below), set by ply_schedule(). */
#define PLY_ROUTINE(eng, p2) (psion_routines(eng)[(p2) / 2])
#define KILLER(eng, p2)     (SEARCH(eng)->killer[(p2) / 2])  /* its killer */
/* The bounds: BOUND(p2 + 2) is the ply's own; BOUND(2) the root's: minus the
 * window's upper end, BOUND(4) its score. */
#define BOUND(eng, p2)      (psion_bounds(eng)[(p2) / 2])
/* The long lines (psion_engine/lines.c): a ply's line as LINE(), but to the deepest
 * ply, for the adapter only. */
#define LONG_LINE(eng, p2)  (PSION_SEARCH(eng)->long_lines[(p2) / 2])
#define SCORE(eng)          BOUND(eng, 4)         /* the root's score */
#define LIST_BASE(eng, p2)  (SEARCH(eng)->plies.w[(p2) / 2])  /* the base of its move
                                                                 list (the array's
                                                                 element 0 is the
                                                                 counter) */
#define LINE(eng, p2)       (&SEARCH(eng)->plies.w[13 + 9 * ((p2) / 2)])  /* its
                                       line: 9 words, ending in 0 */

#endif
