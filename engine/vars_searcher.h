/* The engine's data, by name (2 of 3): the search's part (struct
 * psion_searcher), which holds the position (vars_position.h): the
 * search's variables, the move lists, the bounds, the state, the game's
 * variables and history, the undo stack, the analysis's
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
/* The move and the info word, as Lang's code reads and writes them (low
 * byte first, on any host). */
static inline uint16_t emove(const struct entry *e) { return (uint16_t)(e->to | e->from << 8); }
static inline uint16_t einfo(const struct entry *e) { return (uint16_t)(e->target | e->flags << 8); }
static inline void set_emove(struct entry *e, uint16_t v) { e->to = (uint8_t)v; e->from = (uint8_t)(v >> 8); }
static inline void set_einfo(struct entry *e, uint16_t v) { e->target = (uint8_t)v; e->flags = (uint8_t)(v >> 8); }

/* The game. */
struct __attribute__((may_alias)) game_vars {
    uint16_t start_ply;     /* the ply the search's history starts at
                               (the game's ply at the start of the
                               search); 0 for a game from the start */
    uint8_t start_side;     /* the side to move then */
    uint8_t unused_7259;    /* the analysis display (struct
                               loop_vars) */
    uint8_t level;          /* 0..0Dh (0Bh level 11, 0Dh Infinite);
                               80h and up: levels of their own */
    uint8_t unused_725b;    /* the user's side, what the
                               status line shows (struct loop_vars) */
    uint8_t unused_725c;
    uint8_t unused_725d;    /* the R key's flag (not used here) */
    uint8_t easy;           /* easy mode (no pondering) */
    uint8_t unused_725f;
    uint16_t ply;           /* plies played (from 14h or 15h after a
                               set-up) */
    uint8_t unused_7262;    /* Two-player mode (struct loop_vars) */
    uint8_t level_time;     /* the level's time per move */
    uint16_t history_end;   /* the end of the history: the index of the next
                               move's word */
    uint16_t time_default;  /* the time per move when the level's
                               is 0 */
    uint16_t time_used;     /* the time the level's schedule says has
                               been used */
};
VIEW_CHECK(struct game_vars, start_ply, 0x7256, 0x7256);
VIEW_CHECK(struct game_vars, start_side, 0x7258, 0x7256);
VIEW_CHECK(struct game_vars, level, 0x725A, 0x7256);
VIEW_CHECK(struct game_vars, easy, 0x725E, 0x7256);
VIEW_CHECK(struct game_vars, ply, 0x7260, 0x7256);
VIEW_CHECK(struct game_vars, level_time, 0x7263, 0x7256);
VIEW_CHECK(struct game_vars, history_end, 0x7264, 0x7256);
VIEW_CHECK(struct game_vars, time_used, 0x7268, 0x7256);
_Static_assert(sizeof(struct game_vars) == 0x14, "game_vars");
#define GAME(eng) (&psion_game(eng))

/* The state of the search. */
struct __attribute__((may_alias)) state {
    uint16_t unused_5a62;   /* the kings' values (the
                               position's: struct pos_state) */
    uint16_t unused_5a64;
    uint8_t sorted_plies;   /* the plies of the step that the
                               sub-search sorts */
    uint8_t step;           /* the iteration's step (the analysis
                               follows it: set_iteration()) */
    uint8_t move_back;      /* 2 when make finds a move back, 0 from the search */
    uint8_t unused_5a69;
    uint8_t unused_5a6a;
    uint8_t own_search;     /* bit 7 Psion's search */
    uint8_t step_go_on;     /* the step chosen to go on past half
                               the time */
    uint8_t time_up;        /* time up, or MOVE-NOW */
    struct entry last;      /* the move made last (its entry): the move, the
                               checking piece's square in target (bit 0 a
                               double check), the check and the threats in
                               flags */
    uint8_t unused_5a72;    /* the side to move, the plies
                               since the last irreversible move (the
                               position's: struct pos_state) */
    uint8_t unused_5a73;
    uint16_t unused_5a74;
    uint16_t last_score;    /* the score the iteration starts from */
    uint16_t time_normal;   /* the normal time for this move */
    uint16_t time_most;     /* the most time for this move */
    uint16_t search_time;   /* the time of the search so far */
    uint8_t unused_5a7e;
    uint8_t unused_5a7f;
    struct entry unused_5a80;
    uint16_t unused_5a84;
};
VIEW_CHECK(struct state, step, 0x5A67, 0x5A62);
VIEW_CHECK(struct state, own_search, 0x5A6B, 0x5A62);
VIEW_CHECK(struct state, last, 0x5A6E, 0x5A62);
VIEW_CHECK(struct state, last_score, 0x5A76, 0x5A62);
VIEW_CHECK(struct state, search_time, 0x5A7C, 0x5A62);
VIEW_CHECK(struct state, unused_5a84, 0x5A84, 0x5A62);
_Static_assert(sizeof(struct state) == 0x24, "state");
#define STATE(eng) (&psion_state(eng))

/* The root window's lower end, the clock, the phase, the depth budget, the
 * random number, and the line shown for the analysis. */
struct __attribute__((may_alias)) vars7136 {
    uint16_t unused_7136;   /* cleared when Psion thinks */
    uint16_t unused_7138;
    uint16_t window_low;    /* the root window's lower end, 0 after a
                               fail low (set_window_low()) */
    uint16_t pondered;      /* the time of the search before a
                               ponderhit */
    uint8_t unused_713e;
    uint8_t clock_on;       /* the clock counts */
    uint8_t unused_7140[4];
    uint8_t unused_7144;
    uint8_t unused_7145;
    uint8_t unused_7146;
    uint8_t unused_7147[3];
    uint16_t phase;         /* the game's phase, 0..4 */
    uint8_t budget;         /* the depth budget (the root's) */
    uint8_t unused_714d;
    uint16_t random;        /* the random number (counted up
                               while Psion waits for a key) */
    uint16_t shown_score;   /* the line shown: its score */
    uint16_t shown_line[8]; /* its moves, ending in 0 */
};
VIEW_CHECK(struct vars7136, window_low, 0x713A, 0x7136);
VIEW_CHECK(struct vars7136, clock_on, 0x713F, 0x7136);
VIEW_CHECK(struct vars7136, phase, 0x714A, 0x7136);
VIEW_CHECK(struct vars7136, random, 0x714E, 0x7136);
VIEW_CHECK(struct vars7136, shown_line, 0x7152, 0x7136);

/* The set-up's counts before a search. */
struct __attribute__((may_alias)) counts {
    uint16_t minors;        /* the bishops of each side, from -1 (white's in
                               the low byte) */
    uint8_t balance;        /* the material balance */
    uint8_t unused_7053;
    uint8_t style;          /* who is ahead: 0, 1 white, FFh black;
                               in set-up mode the colour set up (bit 7) */
    uint8_t changed;        /* set-up mode: the board was changed */
    uint16_t last_minor;    /* the square after the last bishop's */
    uint8_t pawns;          /* the pawns */
    uint8_t kinds;          /* 20h pawns, 40h pieces, 80h a queen */
};
VIEW_CHECK(struct counts, style, 0x7054, 0x7050);
VIEW_CHECK(struct counts, kinds, 0x7059, 0x7050);

/* The search's variables: the per-ply arrays, indexed by the ply counter (the
 * ply times 2: p2 below; the root is ply 1, p2 = 2), a word per ply, the
 * set-up's counts, and the others. The ply counter reaches about 40, so the
 * list bases of the plies beyond 12 are words of the lines: one array for
 * both, as in Lang's data. */
struct __attribute__((may_alias)) search_vars {
    uint16_t killer[21];        /* KILLER */
    uint16_t unused_7028[17];
    uint16_t bounds_place[3];   /* the bounds' (BOUND: an
                                   object of their own) */
    struct counts counts;       /* COUNTS */
    uint16_t unused_705a[14];
    struct {
        uint16_t w[96];         /* the ply counter (PLY2: the low byte of the
                                   first word; a new game writes the word),
                                   the list bases (LIST_BASE), then the lines
                                   (LINE) */
    } plies;
    struct vars7136 vars;       /* VARS */
};
VIEW_CHECK(struct search_vars, counts, 0x7050, 0x6FFE);
VIEW_CHECK(struct search_vars, plies, 0x7076, 0x6FFE);
VIEW_CHECK(struct search_vars, vars, 0x7136, 0x6FFE);
_Static_assert(sizeof(struct search_vars) == 0x7162 - 0x6FFE, "search_vars");
#define SEARCH(eng) (&psion_search(eng))
#define COUNTS(eng) (&SEARCH(eng)->counts)
#define VARS(eng) (&SEARCH(eng)->vars)

#define HISTORY_WORDS 0x447
#define HISTORY_FIRST 2                 /* the first move's index */
/* The deepest ply (as the ply counter: twice the ply): its bounds are the
 * last of BOUND, its routine the last of PLY_ROUTINE. */
#define MAX_PLY2 38
/* The undo stack (engine/makemove.c). */
#define UNDO_WORDS 4096
#define UNDO_BLOCKS 512

/* The search (see PSION_SEARCH above). */
struct psion_searcher {
    struct psion_position pos;
    struct state state;
    uint16_t routines[20];
    struct search_vars search;
    struct game_vars game;
    uint8_t user_lists[0xF36];
    uint16_t history[HISTORY_WORDS];
    uint8_t o_lists[0x1578] __attribute__((aligned(16)));
    uint16_t bounds[22];
    uint16_t sorted[0x16];
    uint16_t roots[0xFE];
    /* engine/makemove.c: the undo stack. */
    uint16_t undo[UNDO_WORDS];
    int nundo;
    int blocks[UNDO_BLOCKS];
    int nblocks;
    /* engine/analysis.c: the analysis's handlers. */
    const struct psion_analysis *an;
};

PSION_ACCESS struct psion_position *psion_pos_of_search_(struct psion_searcher *sr) { return &sr->pos; }
#undef PSION_POS
#define PSION_POS(x) (_Generic((x), struct psion_searcher *: psion_pos_of_search_, \
                                     struct psion_position *: psion_pos_self_)(x))
PSION_ACCESS struct psion_searcher *psion_search_self_(struct psion_searcher *sr) { return sr; }
#define PSION_SEARCH(x) (_Generic((x), struct psion_searcher *: psion_search_self_)(x))
PSION_ACCESS struct state *psion_state_(struct psion_searcher *sr) { return &sr->state; }
PSION_ACCESS uint16_t *psion_routines_(struct psion_searcher *sr) { return sr->routines; }
PSION_ACCESS struct search_vars *psion_search_(struct psion_searcher *sr) { return &sr->search; }
PSION_ACCESS struct game_vars *psion_game_(struct psion_searcher *sr) { return &sr->game; }
PSION_ACCESS uint8_t *psion_user_lists_(struct psion_searcher *sr) { return sr->user_lists; }
PSION_ACCESS uint16_t *psion_history_(struct psion_searcher *sr) { return sr->history; }
PSION_ACCESS uint8_t *psion_o_lists_(struct psion_searcher *sr) { return sr->o_lists; }
PSION_ACCESS uint16_t *psion_bounds_(struct psion_searcher *sr) { return sr->bounds; }
PSION_ACCESS uint16_t *psion_sorted_(struct psion_searcher *sr) { return sr->sorted; }
PSION_ACCESS uint16_t *psion_roots_(struct psion_searcher *sr) { return sr->roots; }
#define psion_state(eng) (*psion_state_(PSION_SEARCH(eng)))
#define psion_routines(eng) (psion_routines_(PSION_SEARCH(eng)))
#define psion_search(eng) (*psion_search_(PSION_SEARCH(eng)))
#define psion_game(eng) (*psion_game_(PSION_SEARCH(eng)))
#define psion_user_lists(eng) (psion_user_lists_(PSION_SEARCH(eng)))
#define psion_history(eng) (psion_history_(PSION_SEARCH(eng)))
#define psion_o_lists(eng) (psion_o_lists_(PSION_SEARCH(eng)))
#define psion_bounds(eng) (psion_bounds_(PSION_SEARCH(eng)))
#define psion_sorted(eng) (psion_sorted_(PSION_SEARCH(eng)))
#define psion_roots(eng) (psion_roots_(PSION_SEARCH(eng)))

#define LISTS_PLACE(eng, a) PLACE(psion_o_lists(eng), 0x7B00, a)
#define PSION_REGIONS_SEARCHER(eng, X) \
    X(psion_o_lists(eng), 0x7B00, 0x7B00, 0x9077) \
    X(psion_user_lists(eng), 0x9100, 0x9100, 0xA035) \
    X((uint8_t *)&psion_state(eng), 0x5A62, 0x5A62, 0x5A85) \
    X((uint8_t *)&psion_game(eng), 0x7256, 0x7256, 0x7269)
static inline __attribute__((always_inline)) uint8_t *psion_place_searcher_(struct psion_searcher *sr, uint16_t a)
{
    PSION_REGIONS_SEARCHER(sr, PSION_PLACE_X)
    PSION_REGIONS_POSITION(sr, PSION_PLACE_X)
    if (__builtin_constant_p(a))
        psion_place_beyond();
    psion_place_fault(a);
}
#undef psion_place
#define psion_place(x, a) (_Generic((x), struct psion_searcher *: psion_place_searcher_, \
                                         struct psion_position *: psion_place_position_)((x), (a)))

/* An entry by its address: in the search's lists, the
 * user's, or the state's (the move made last). */
static inline __attribute__((always_inline)) struct entry *entry_place(struct psion_searcher *sr, uint16_t a)
{
    if (__builtin_constant_p(a))
        return VIEW(sr, struct entry, a);
    if (__builtin_expect(IN(a, 0x7B00, 0x9077), 1))
        return (struct entry *)(void *)PLACE(psion_o_lists(sr), 0x7B00, a);
    if (IN(a, 0x9100, 0xA035))
        return (struct entry *)(void *)PLACE(psion_user_lists(sr), 0x9100, a);
    if (IN(a, 0x5A62, 0x5A85))
        return (struct entry *)(void *)PLACE((uint8_t *)&psion_state(sr), 0x5A62, a);
    psion_place_fault(a);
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
        psion_fault((uint16_t)(0x7272 + 2 * i), "past the history");
    return &psion_history(sr)[i];
}
#define HIST(eng, i) (*hist_word(PSION_SEARCH(eng), i))

/* The move lists, reached by handles (a move's entry by the handle of its
 * first byte):
 * - the search's lists, one ply's below the other's (the next ply's list
 *   starts where the ply's ends; each writes above its start), in a buffer as
 *   large as Lang's, so that they fault where his would run into the history
 *   (bug 3, docs/bugs.md);
 * - the user's list, in a buffer of its own. It has room for 972 entries,
 *   more than 16 pieces can have moves; Lang's has 76 before it runs into the
 *   history's far end (bug 4, docs/bugs.md). */
#define USER_LISTS 0x2400
#define USER_LISTS_START 0x9100         /* the buffer's first handle */
#define USER_LIST_TOP (0x7C32 + USER_LISTS)     /* the user's list's start */
static inline uint8_t *ml_at(struct psion_searcher *sr, uint16_t a)
{
    if ((uint16_t)(a - 0x7B00) <= 0x9077 - 0x7B00)
        return LISTS_PLACE(sr, a);
    if ((uint16_t)(a - USER_LISTS_START) < sizeof sr->user_lists)
        return psion_user_lists(sr) + (a - USER_LISTS_START);
    psion_fault(a, "not an address of the move lists");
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
        psion_fault((uint16_t)(0x6E00 + 2 * k), "past the root moves' table");
    return &psion_roots(sr)[k];
}
#define ROOTS(eng, k) (*root_word(PSION_SEARCH(eng), k))

/* The per-ply routines (enum below), set by ply_schedule(). */
#define PLY_ROUTINE(eng, p2) (psion_routines(eng)[(p2) / 2])
#define ROUTINES_AT 0x5A92              /* Lang's address of PLY_ROUTINE(0) */
#define KILLER(eng, p2)     (SEARCH(eng)->killer[(p2) / 2])  /* its killer */
/* The bounds: BOUND(p2 + 2) is the ply's own; BOUND(2) the root's: minus the
 * window's upper end, BOUND(4) its score. */
#define BOUND(eng, p2)      (psion_bounds(eng)[(p2) / 2])
#define SCORE(eng)          BOUND(eng, 4)         /* the root's score */
#define LIST_BASE(eng, p2)  (SEARCH(eng)->plies.w[(p2) / 2])  /* the base of its move
                                                                 list (the array's
                                                                 element 0 is the
                                                                 counter) */
#define LINE(eng, p2)       (&SEARCH(eng)->plies.w[13 + 9 * ((p2) / 2)])  /* its
                                       line: 9 words, ending in 0 */

/* Any of the engine's structures by Lang's address (psion_place()), for
 * the code that still computes his addresses outside a view: the game's
 * board and start position, the root moves' table, the search's scratch,
 * the display's state. */
static inline uint8_t mem8(struct psion_searcher *sr, uint16_t a) { return *psion_place(sr, a); }
static inline uint16_t mem16(struct psion_searcher *sr, uint16_t a)
{
    return (uint16_t)(*psion_place(sr, a) | *psion_place(sr, (uint16_t)(a + 1)) << 8);
}
static inline void set_mem8(struct psion_searcher *sr, uint16_t a, uint8_t v) { *psion_place(sr, a) = v; }
static inline void set_mem16(struct psion_searcher *sr, uint16_t a, uint16_t v)
{
    *psion_place(sr, a) = (uint8_t)v;
    *psion_place(sr, (uint16_t)(a + 1)) = (uint8_t)(v >> 8);
}

#endif
