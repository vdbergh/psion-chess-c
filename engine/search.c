/* Richard Lang's search (Psion Chess 2.13, 0259:0D92..0E83, 0FFD..1165,
 * 1244..15CD, 1731..17BB), rewritten by hand from the lifted code
 * (tools/lift.py). See docs/porting/stack.md, pattern 4.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 *   0FFD  the driver: the root moves (or a book move), then the
 *         iterations (the time, the step, the per-ply table, the
 *         window, 1267) until the step, the clock or the score says stop
 *   1267  an iteration's search, a depth-first search, a function call a
 *         ply (search_ply()): each move made and given to the ply's
 *         routine (engine/plies.c, and 175A/1778/1796 here), which
 *         decides: done, deeper, or a cutoff; back from a ply its score
 *         is compared with the bounds of the ply above
 *   0D92  the sub-search, at the plies of the step (5A66): each move of
 *         the ply made and given to the ply's routine; those sent deeper
 *         sorted by their score (03E0), the best ten put first in the
 *         move list, the others closed up below; a cutoff is the ply's
 *
 * Lang's code is one routine with jumps between the plies' cases, which
 * keeps the plies above on the machine stack; here they are functions,
 * with his addresses in the comments (docs/porting/plan.md, phase 13).
 * What is made, evaluated and compared, and in which order, is his.
 */
#include "psion_engine.h"
#include "board.h"
#include "moves.h"
#include "eval.h"
#include "search.h"
#include "schedule.h"
#include "game.h"
#include "vars_engine.h"

/* The sub-search's list (03E0..0407): the moves sent deeper, a score
 * and the move's entry each, the best first, ten at most; the word at
 * 03DC above it (place -1) stops the sort. */
#define SUB_MOVES    10
static uint16_t *sorted_word(struct psion_searcher *sr, int k)
{
    if (k < 0 || k >= 2 + 2 * SUB_MOVES)
        psion_fault((uint16_t)(0x03DC + 2 * k), "past the sub-search's list");
    return &psion_sorted(sr)[k];
}
#define SORTED_SCORE(eng, s) (*sorted_word(PSION_SEARCH(eng), 2 + 2 * (s)))
#define SORTED_ENTRY(eng, s) (*sorted_word(PSION_SEARCH(eng), 3 + 2 * (s)))

static enum ply_decision ply_step(struct psion_searcher *sr, uint16_t at, uint16_t entry,
                                  struct ply_eval *p);

/* 0D92: the moves of the ply, its list down from `list`, each made and
 * given to the ply's routine; those it sends deeper sorted by their score
 * (8 more for a special move or a check) into the list at 03E0, the best
 * ten put on top of the move list. The others are marked 1 (done).
 * Returns SUB_CUTOFF (*cut the move's entry: the caller's cutoff, 14CA),
 * else the best score sent deeper (0: none). */
enum { SUB_DONE, SUB_CUTOFF };

static int subsearch(struct psion_searcher *sr, uint16_t list, uint16_t *best, uint16_t *cut)
{
    int end = 0;                        /* the end of the sorted list */
    uint16_t at = list;
    for (;;) {
        /* 0DAA: the next move, made */
        at = (uint16_t)(at - 4);
        uint16_t move = entry_move(sr, at), tried;
        if (move == 0)
            break;
        if (make_move(sr, at, move, &tried) == 0) {
            set_entry_move(sr, at, 1);        /* 0DA7: illegal */
            continue;
        }
        struct ply_eval p;
        enum ply_decision d = ply_step(sr, PLY_ROUTINE(sr, PLY2(sr)), at, &p);
        if (d == PLY_MATE_ROOT || d == PLY_MATE)
            psion_fault(0x0DC0, "sub-search: a mate exit of the ply's routine");
        unmake_move(sr);
        if (d == PLY_DONE) {
            set_entry_move(sr, at, 1);        /* 0DA2: done with it */
            continue;
        }
        if (d == PLY_CUTOFF) {
            *cut = at;                  /* 0D99: the caller's cutoff */
            return SUB_CUTOFF;
        }
        /* Deeper: into the sorted list by its score; when the list is
         * full, only if better than its last. */
        uint16_t score = p.score;
        if ((ENTRY(sr, at)->to & 0x01) || (ENTRY(sr, at)->flags & 0x80))
            score = (uint16_t)(score + 8);
        int to;
        if (end == SUB_MOVES) {
            to = end - 1;
            if (score <= SORTED_SCORE(sr, to))
                continue;
        } else {
            to = end++;
        }
        /* 0DE7: the worse ones down */
        while (score > SORTED_SCORE(sr, to - 1)) {
            SORTED_SCORE(sr, to) = SORTED_SCORE(sr, to - 1);
            SORTED_ENTRY(sr, to) = SORTED_ENTRY(sr, to - 1);
            to--;
        }
        SORTED_SCORE(sr, to) = score;
        SORTED_ENTRY(sr, to) = at;
    }
    /* 0E07: the end of the move list */
    if (end == 0) {
        *best = 0;                      /* 0E80: none went deeper */
        return SUB_DONE;
    }
    *best = SORTED_SCORE(sr, 0);
    /* 0E17: the sorted list's moves in place of their scores and
     * entries, each marked 1 in the move list. */
    int n = 0;
    while (n < SUB_MOVES && n != end) {
        uint16_t e = SORTED_ENTRY(sr, n);
        SORTED_SCORE(sr, n) = entry_move(sr, e);
        SORTED_ENTRY(sr, n) = entry_info(sr, e);
        set_entry_move(sr, e, 1);
        n++;
    }
    /* The end of the list: in the sorted list after its moves, or (ten
     * of them) in the move list. */
    if (n < SUB_MOVES) {
        SORTED_SCORE(sr, n) = 0;
        SORTED_ENTRY(sr, n) = 0;
    } else {
        uint16_t to;
        /* 0E25: the move list's top ten places freed: the moves there
         * not marked go down into the marked places below them, then the
         * rest of the list closes up over the marked ones. */
        uint16_t from = list;
        to = (uint16_t)(list - 0x2C);
        for (int k = 0; k < SUB_MOVES; k++) {
            from = (uint16_t)(from - 4);
            uint16_t m = entry_move(sr, from);
            if (m == 1)
                continue;
            while (entry_move(sr, to) != 1)
                to = (uint16_t)(to - 4);
            set_entry_move(sr, to, m);
            set_entry_info(sr, to, entry_info(sr, from));
            to = (uint16_t)(to - 4);
        }
        /* 0E4B */
        from = (uint16_t)(to + 4);
        for (;;) {
            from = (uint16_t)(from - 4);
            uint16_t m = entry_move(sr, from);
            if (m == 1)
                continue;
            if (m == 0)
                break;
            set_entry_move(sr, to, m);
            set_entry_info(sr, to, entry_info(sr, from));
            to = (uint16_t)(to - 4);
        }
        /* 0E64: the end of the list */
        set_entry_move(sr, to, 0);
        set_entry_info(sr, to, 0);
    }
    /* Then the sorted moves on top of it. */
    for (int k = 0; k < SUB_MOVES; k++) {
        set_entry_move(sr, list - 4 - 4 * k, SORTED_SCORE(sr, k));
        set_entry_info(sr, list - 4 - 4 * k, SORTED_ENTRY(sr, k));
    }
    return SUB_DONE;
}

/* 0D8C for the game loop: the root moves (the list down from `list`)
 * scored by the sub-search (with 1633 the root's routine); *best the
 * best score (0: no legal move). 0 for a cutoff (which Lang's code takes
 * as one of the search's). */
int root_scores(struct psion_searcher *sr, uint16_t list, uint16_t *best)
{
    uint16_t cut;
    return subsearch(sr, list, best, &cut) != SUB_CUTOFF;
}

/* The per-ply routines that can end the search of a ply (175A, 1778,
 * 1796; 1731..1757, 1799..17BB). 1799: a score beyond the bound below
 * is a cutoff (1754); else, for a check (bits C0h of the move's fourth
 * byte, 80h), whether the side in check has a reply (206B): if not, a
 * mate: the bound and the line (17BC); the search unmakes the move and
 * goes on at 14BA (at the root) or at 1470 (below). Else 17BC, the new
 * bound, and the move is done. */
static enum ply_decision ply_1799(struct psion_searcher *sr, struct ply_eval *p)
{
    p->score = (uint16_t)-p->score;
    if (p->score <= p->bound)
        return PLY_CUTOFF;              /* 1754 */
    if ((ENTRY(sr, p->entry)->flags & 0xC0) == 0x80) {
        /* A check (not a capture): has the other side a reply? */
        PSTATE(sr)->side = (uint8_t)((uint8_t)~PSTATE(sr)->side);
        uint16_t reply = check_reply(sr, p->entry);
        PSTATE(sr)->side = (uint8_t)((uint8_t)~PSTATE(sr)->side);
        if (!reply) {
            /* 173B: no reply: mate. The bound from the ply (17BC
             * negates it: the mate's score). */
            uint16_t ply = PLY2(sr);
            p->score = new_bound(sr, ply, p->bound_p2, p->entry);
            return (uint8_t)ply == 2 ? PLY_MATE_ROOT : PLY_MATE;
        }
    }
    p->score = new_bound(sr, p->score, p->bound_p2, p->entry);
    return PLY_DONE;
}

/* 175D, 177B: by the depth budget (714C): one less after the move, two
 * for a check or a special move (as going down, 12E3), and 4 more at
 * 175D: while it lasts 1799, else the quiescence (1824). */
static enum ply_decision ply_budget(struct psion_searcher *sr, struct ply_eval *p, int add4)
{
    uint8_t flags = ENTRY(sr, p->entry)->flags;
    uint8_t budget = VARS(sr)->budget;
    if (flags & 0xA0)
        budget = (uint8_t)(budget - (((flags & 0x80) || (ENTRY(sr, p->entry)->to & 0x01)) ? 2 : 1));
    if (add4)
        budget = (uint8_t)(budget + 4);
    if (!(budget & 0x80))
        return ply_1799(sr, p);
    enum ply_decision d;
    ply_decide(sr, 0x1824, p, &d);
    return d;
}

/* The evaluation after the move at `entry` (2974), its results into p. */
static void evaluate_move(struct psion_searcher *sr, uint16_t entry, struct ply_eval *p)
{
    struct eval e;
    evaluation(sr, entry, &e);
    p->entry = entry;
    p->score = e.score;
    p->before = e.before;
    p->threats = e.threats;
    p->bound = e.bound;
    p->bound_p2 = e.bound_p2;
}

/* The ply's routine `at` (the word at 5A92 + ply, or 3 more: the
 * evaluation done, in p) after the move at `entry`: its decision, and
 * the score as it leaves it in p. */
static enum ply_decision ply_step(struct psion_searcher *sr, uint16_t at, uint16_t entry,
                                  struct ply_eval *p)
{
    switch (at) {
    case 0x1633: case 0x1821: case 0x186D: case 0x1895: case 0x18DA:
    case 0x18FC: case 0x1919: case 0x1934: case 0x175A: case 0x1778:
    case 0x1796:
        evaluate_move(sr, entry, p);
        at = (uint16_t)(at + 3);
        break;
    }
    switch (at) {
    case 0x175D:
        return ply_budget(sr, p, 1);
    case 0x177B:
        return ply_budget(sr, p, 0);
    case 0x1799:
        return ply_1799(sr, p);
    }
    enum ply_decision d;
    if (!ply_decide(sr, at, p, &d))
        /* The routines of the iterations of the even steps (1706..1757,
         * 163A), which the UCI program's levels never use: they have a
         * move loop of their own, with Lang's frames on the machine
         * stack. */
        psion_fault(at, "search: the even steps' per-ply routines are not supported");
    return d;
}

/* 127F..12C5: at the root, before each move: whether the search stops
 * for the time. Only in the adapter's search (5A6B bit 7), not at
 * Psion's level 0Dh nor at a step with bit 7 (5A67): when the search's
 * time has reached 11/8 of the normal time for the move, the root's score
 * is not at the window's lower bound (failing low) and is less than 12
 * below the score the iteration started from. */
static int root_time_up(struct psion_searcher *sr)
{
    if (STATE(sr)->step & 0x80)
        return 0;
    if (GAME(sr)->level == 0x0D)
        return 0;
    if (!(STATE(sr)->own_search & 0x80))
        return 0;
    uint16_t normal = STATE(sr)->time_normal;
    if ((uint16_t)(normal + 3 * (normal >> 3)) > STATE(sr)->search_time)
        return 0;
    uint16_t score = SCORE(sr);
    if (score == VARS(sr)->window_low)
        return 0;
    return (uint16_t)(score + 0x0C) > STATE(sr)->last_score;
}

/* 155F..15CA: under threat (5A71 bit 2), beyond the step's plies, only
 * the moves that may matter are searched: the special moves (bit 0 of the
 * to square), those with bit 5 of the entry's flags, and those that may
 * give check to the king at 67DE (675E when 5A72 bit 7 is set): the to
 * square on a line with it (the table at 055D, by the squares'
 * difference: the directions, and the step before it), the moving piece
 * (the board at 5B00, at the from square) able to move along it, and for
 * a slider the squares between empty. */
static int matters_under_threat(struct psion_searcher *sr, uint16_t move, uint16_t entry)
{
    uint8_t to = (uint8_t)move, from = (uint8_t)(move >> 8);
    if (to & 0x01)
        return 1;
    if (ENTRY(sr, entry)->flags & 0x20)
        return 1;
    uint8_t king = (uint8_t)SQUARE_OF(sr, !(PSTATE(sr)->side & 0x80), 15);
    uint16_t line = (uint16_t)(0x055D + king - to);
    uint8_t dirs = data8(line);
    if (dirs == 0)
        return 0;
    int8_t step = (int8_t)data8((uint16_t)(line - 1));
    uint8_t piece = CELL(sr, from & 0xEE).piece;
    if (piece & 0x12) {
        /* a slider */
        if ((piece & 0x12 & dirs) == 0)
            return 0;
        int sq = to;
        for (;;) {
            sq += step;
            if ((uint8_t)sq == king)
                return 1;
            if (CELL(sr, sq).piece)
                return 0;
        }
    }
    if ((piece & dirs) == 0)
        return 0;
    if ((piece & 0x28) == 0)
        return 0;
    if ((piece & 0x28) != 0x28)
        return step == 0;
    if (!((piece ^ (uint8_t)step) & 0x80))
        return 0;
    return (dirs & 0x30) == 0x30;
}

/* What the search of a ply comes to, for the ply above. */
enum ply_end {
    PLY_SEARCHED,       /* its moves are done (its score is its bound), or
                           the time is up (5A6D) */
    PLY_REFUTES,        /* a cutoff: the move that led to it is refuted */
    PLY_STOPPED         /* at the root: the time is up before a move */
};

/* What a move tried comes to, for its ply. */
enum move_end {
    MOVE_NEXT,          /* on with the ply's next move */
    MOVE_ENDS_PLY,      /* the ply is done */
    MOVE_CUTOFF,        /* a cutoff at the ply */
    MOVE_STOPS          /* at the root: the time is up */
};

/* The first moves of a ply, before the others are generated: the
 * recapture and the killer, in either order, or in check a reply. The
 * first is kept as the ply's phase in the flags of its entry (bits 1..0,
 * 0 for the generated moves: see killer(), engine/lines.c): */
enum first_move {
    MOVES = 0,              /* neither: the moves */
    TRY_RECAPTURE = 1,      /* the recapture (then the killer) */
    TRY_KILLER = 2,         /* the killer (then the recapture) */
    TRY_LAST = 3,           /* either, the second (then the moves) */
    REPLY = 4               /* the reply to a check (then the moves) */
};

static enum ply_end search_ply(struct psion_engine *eng, uint16_t *entry, enum first_move first,
                               uint8_t phase);

/* 14BA: a new best root move: shown (0AEF), first in the list (11A6;
 * at the even steps the iteration ends there). */
static enum move_end new_best_root(struct psion_engine *eng, uint16_t entry)
{
    show_search_line(eng);
    return best_first(PSION_SEARCH(eng), entry) ? MOVE_ENDS_PLY : MOVE_NEXT;
}

/* 14A4: the score of the ply below the move at `entry`, for its side,
 * against the ply's bounds: at or below the first a cutoff (14CD: the
 * move kept as the killer, 15FF); negated, above the second a new best
 * for the ply, with its line (15CE). */
static enum move_end move_scored(struct psion_engine *eng, uint16_t entry, uint16_t score)
{
    uint16_t ply = PLY2(eng);
    if (score <= BOUND(eng, ply)) {
        store_move(PSION_SEARCH(eng), ply, entry);
        return MOVE_CUTOFF;
    }
    score = (uint16_t)-score;
    if (score <= BOUND(eng, ply + 2))
        return MOVE_NEXT;
    BOUND(eng, ply + 2) = score;
    store_line(PSION_SEARCH(eng), ply, entry);
    return ply == 2 ? new_best_root(eng, entry) : MOVE_NEXT;
}

/* 1444: the same for a score without a line from the ply below (70A2 +
 * 9 * ply, at the plies below 10h). */
static enum move_end scored_without_line(struct psion_engine *eng, uint16_t entry, uint16_t score)
{
    uint16_t ply = PLY2(eng);
    if (ply < 0x10)
        LINE(eng, ply + 2)[0] = 0;
    return move_scored(eng, entry, score);
}

/* 143B: a draw: 8003h, or minus that, by the ply's parity. */
static enum move_end scored_as_draw(struct psion_engine *eng, uint16_t entry)
{
    return scored_without_line(eng, entry, (PLY2(eng) & 0x02) ? 0x8003 : (uint16_t)-0x8003);
}

/* 1247: the move made repeats a position (41B5): unmade, a draw. */
static enum move_end repetition(struct psion_engine *eng, uint16_t entry)
{
    unmake_move(PSION_SEARCH(eng));
    return scored_as_draw(eng, entry);
}

/* 142A, 14A2: the ply below the move at `entry` is searched (and the move
 * unmade): its score is its bound, or if it had no legal move, a mate if
 * the move gave check (the score the ply, the distance), a draw if not;
 * unless the move is marked. */
static enum move_end ply_below_searched(struct psion_engine *eng, uint16_t entry)
{
    uint16_t ply = PLY2(eng);
    if (STATE(eng)->move_back == 0) {
        STATE(eng)->move_back = (uint8_t)ply;
        uint8_t flags = ENTRY(eng, entry)->flags & 0x84;
        if (flags == 0x80)
            return scored_without_line(eng, entry, ply);
        if (flags == 0)
            return scored_as_draw(eng, entry);
    }
    return move_scored(eng, entry, BOUND(eng, ply + 4));
}

/* 12E3: down a ply, after the move at `entry`, made; `bound` is the
 * bound of the ply below. Then back up (1470, 14D2): the ply above as it
 * was, the move unmade. */
static enum move_end search_deeper(struct psion_engine *eng, uint16_t entry, uint16_t bound)
{
    struct psion_searcher *sr = PSION_SEARCH(eng);
    uint8_t ply = PLY2(sr);
    uint8_t next = (uint8_t)(ply + 2);
    if ((uint32_t)bound + next > 0xFFFF) {
        /* 12CC: a mate in fewer plies found already. */
        unmake_move(sr);
        return MOVE_CUTOFF;
    }
    if (next > MAX_PLY2)
        psion_fault(0x12F4, "search: too many plies");
    PSTATE(sr)->side = (uint8_t)(PSTATE(sr)->side ^ 0x80);
    STATE(sr)->move_back = 0;
    /* 12F4: what the way back needs: the depth budget (714C), the move
     * that led to this ply (5A6E). The move goes there. */
    const uint8_t budget = VARS(sr)->budget;
    const struct entry last = STATE(sr)->last;
    const struct entry move = *ENTRY(sr, entry);
    STATE(sr)->last = move;
    /* The depth budget: one less, two for a check or a special move. */
    if (move.flags & 0xA0)
        VARS(sr)->budget = (uint8_t)(budget - (((move.flags & 0x80) || (move.to & 0x01)) ? 2 : 1));
    /* 131C: the new ply: its list below this one's (7078 + ply: its
     * start, 14h below), empty. */
    set_ply(sr, next);
    uint16_t list = (uint16_t)(LIST_BASE(sr, next) - 4);
    LIST_BASE(sr, next + 2) = (uint16_t)(list - 0x14);
    set_entry_move(sr, list - 4, 0);
    set_entry_move(sr, list + 4, 0);
    enum ply_end end;
    if (move.target & 0x01)
        end = search_ply(eng, &list, TRY_KILLER, TRY_LAST);
    else if (move.flags & 0x80)
        end = search_ply(eng, &list, REPLY, TRY_LAST);
    else if (move.target & 0x10)
        end = search_ply(eng, &list, TRY_RECAPTURE, TRY_RECAPTURE);
    else
        end = search_ply(eng, &list, TRY_KILLER, TRY_KILLER);

    set_ply(sr, ply);
    STATE(sr)->last = last;
    VARS(sr)->budget = budget;
    unmake_move(sr);
    PSTATE(sr)->side = (uint8_t)(PSTATE(sr)->side ^ 0x80);
    if (end == PLY_REFUTES)
        return MOVE_NEXT;
    if (STATE(sr)->time_up)
        return MOVE_ENDS_PLY;           /* MOVE-NOW: all the way up */
    return ply_below_searched(eng, entry);
}

/* 1276: a move made at a ply of the step: searched deeper, unless it
 * repeats a position. At the root the move is not marked, and the time
 * may be up. */
static enum move_end search_move(struct psion_engine *eng, uint16_t entry)
{
    if (psion_repeats(eng))
        return repetition(eng, entry);
    uint16_t ply = PLY2(eng);
    if (ply == 2) {
        ENTRY(eng, entry)->flags &= 0xFB;
        if (root_time_up(PSION_SEARCH(eng))) {
            unmake_move(PSION_SEARCH(eng));
            return MOVE_STOPS;
        }
        keep_lines(PSION_SEARCH(eng), entry);
    }
    /* 12D9: the bound two plies up (704A + ply) as the next ply's. */
    uint16_t bound = BOUND(eng, ply);
    BOUND(eng, ply + 4) = bound;
    return search_deeper(eng, entry, bound);
}

/* 1520: what the ply's routine decided on the move at `entry` (but
 * PLY_DEEPER): the move unmade. */
static enum move_end move_decided(struct psion_engine *eng, uint16_t entry, enum ply_decision decision)
{
    unmake_move(PSION_SEARCH(eng));
    switch (decision) {
    case PLY_CUTOFF:                    /* 14CA */
        store_move(PSION_SEARCH(eng), PLY2(eng), entry);
        return MOVE_CUTOFF;
    case PLY_MATE_ROOT:
        return new_best_root(eng, entry);
    case PLY_MATE:
        return MOVE_ENDS_PLY;
    default:
        return MOVE_NEXT;
    }
}

/* 1255, 1530: a move back (it takes back the side's move two plies
 * before) is skipped when the ply's bound is negative. */
static int skips_move_back(struct psion_engine *eng)
{
    return (BOUND(eng, PLY2(eng) + 2) & 0x8000) != 0;
}

/* 1511: a move made beyond the step's plies (`made`: 0 illegal, negative
 * a move back): the ply's routine (5A92 + ply) decides; deeper with the
 * bound the routine gives. */
static enum move_end judge_move(struct psion_engine *eng, uint16_t entry, uint16_t made)
{
    if (made == 0)
        return MOVE_NEXT;
    uint16_t routine = PLY_ROUTINE(eng, PLY2(eng));
    struct ply_eval eval;
    if (made & 0x8000) {
        /* 1530: a move back: a draw if it repeats a position; else
         * evaluated (a score at or above even taken as even, 8000h) and
         * the ply's routine at its entry + 3. */
        if (skips_move_back(eng)) {
            unmake_move(PSION_SEARCH(eng));
            return MOVE_NEXT;
        }
        if (psion_repeats(eng))
            return repetition(eng, entry);
        evaluate_move(PSION_SEARCH(eng), entry, &eval);
        if (eval.score & 0x8000) {
            eval.score = 0x8000;
            eval.before = 0x8000;
        }
        /* (Lang's DI, the routine's "score with the threats", is the
         * table's address here.) */
        eval.threats = (uint16_t)(ROUTINES_AT + PLY2(eng));
        routine = (uint16_t)(routine + 3);
    }
    enum ply_decision decision = ply_step(PSION_SEARCH(eng), routine, entry, &eval);
    if (decision != PLY_DEEPER)
        return move_decided(eng, entry, decision);
    BOUND(eng, eval.bound_p2 + 2) = eval.bound;
    return search_deeper(eng, entry, eval.bound);
}

/* 1267, 14FE: the moves of the ply's list, from the one below *entry
 * down to its end (a 0), each made (1C5C). At the plies of the step
 * they are all searched deeper (the sub-search has chosen them), and so
 * is the first at the root (`all`); beyond, judge_move(), and under
 * threat (5A71 bit 2) only those that may matter. MOVE_NEXT at the list's
 * end, with *entry there; else what the last move came to. */
static enum move_end search_list(struct psion_engine *eng, uint16_t *entry, int all)
{
    struct psion_searcher *sr = PSION_SEARCH(eng);
    for (;;) {
        *entry = (uint16_t)(*entry - 4);
        uint16_t move = entry_move(sr, *entry), tried;
        if (move == 0)
            return MOVE_NEXT;
        enum move_end end;
        if (all) {
            uint16_t made = make_move(sr, *entry, move, &tried);
            if (made == 0)
                continue;               /* illegal */
            if ((made & 0x8000) && skips_move_back(eng)) {
                unmake_move(sr);
                continue;
            }
            end = search_move(eng, *entry);
            all = PLY2(sr) <= STATE(sr)->sorted_plies;
        } else {
            if ((STATE(sr)->last.flags & 0x04) && !matters_under_threat(sr, move, *entry))
                continue;
            end = judge_move(eng, *entry, make_move(sr, *entry, move, &tried));
        }
        if (end != MOVE_NEXT)
            return end;
    }
}

/* 139C, 1416: the first move to try after those of `phase`. */
static enum first_move next_first(uint8_t phase)
{
    switch (phase & 0x03) {
    case TRY_RECAPTURE:
        return TRY_KILLER;
    case TRY_KILLER:
        return TRY_RECAPTURE;
    default:
        return MOVES;
    }
}

/* 1350, 136C, 13AC: one of the first moves of the ply, at `entry`, unless
 * it was the move tried before (*tried): 0 if there is none (*next what
 * to try instead), else 1 with *made make's result. */
static int make_first(struct psion_searcher *sr, uint16_t entry, enum first_move first,
                      uint16_t *tried, uint16_t *made, enum first_move *next)
{
    uint16_t move;
    *next = MOVES;
    if (first == REPLY) {
        /* The parent's move gives check: a reply (206B, from 5A6E). */
        move = check_reply(sr, V_LAST_MOVE);
        if (!move)
            return 0;
    } else if (first == TRY_RECAPTURE) {
        /* Of the piece the parent's move moved (its to-square, 5A70), if
         * 1B46 finds it attacked (by the piece on `slot`). */
        uint16_t sq = STATE(sr)->last.target & 0xEE;
        struct walk w = { 0 };
        if (!attacked_square(PSION_POS(sr), sq, &w))
            return 0;
        move = (uint16_t)(w.slot << 8 | (uint8_t)(sq + 1));
        if (move == *tried)
            return 0;
    } else {
        /* The ply's killer (6FFE + ply), if it can be played (1A51). */
        move = KILLER(sr, PLY2(sr));
        if (move == *tried)
            return 0;
        if (!move_possible(sr, move)) {
            *next = next_first(ENTRY(sr, entry)->flags);
            return 0;
        }
    }
    set_entry_move(sr, entry, move);
    *made = make_move(sr, entry, move, tried);
    return 1;
}

/* The first moves of the ply, from `first` on (`phase`: its mark in the
 * list), each searched before the others are generated. MOVE_NEXT when
 * they are done, with *entry the place below them in the list. */
static enum move_end search_first(struct psion_engine *eng, uint16_t *entry, enum first_move first,
                                  uint8_t phase)
{
    struct psion_searcher *sr = PSION_SEARCH(eng);
    uint16_t tried = 0;                 /* the move tried before, as make
                                           and unmake leave it (Lang's BX) */
    for (; first != MOVES; phase = TRY_LAST) {
        uint16_t made;
        enum first_move next;
        ENTRY(sr, *entry)->flags = phase;
        if (!make_first(sr, *entry, first, &tried, &made, &next)) {
            if (first == REPLY)
                return MOVE_ENDS_PLY;   /* none: a mate */
            first = next;
            continue;
        }
        enum move_end end = MOVE_NEXT;
        int searched = 1;               /* not just refused */
        if (made == 0 && first != REPLY) {
            searched = 0;               /* 138C: illegal */
        } else if (PLY2(sr) > STATE(sr)->sorted_plies) {
            end = judge_move(eng, *entry, made);
        } else {
            struct ply_eval p;
            enum ply_decision decision = ply_step(sr, PLY_ROUTINE(sr, PLY2(sr)), *entry, &p);
            if (decision == PLY_DEEPER) {
                end = search_move(eng, *entry);
            } else if (decision == PLY_DONE) {
                tried = unmake_move(sr);        /* 13E6 */
                searched = 0;
            } else {
                end = move_decided(eng, *entry, decision);
            }
        }
        if (searched) {
            /* On in the list (1264, 14FE), which ends here (1469). */
            if (end == MOVE_NEXT)
                end = search_list(eng, entry, PLY2(sr) <= STATE(sr)->sorted_plies);
            if (end != MOVE_NEXT)
                return end;
            first = next_first(ENTRY(sr, *entry + 4)->flags);
            if (first == MOVES)
                break;
            tried = entry_move(sr, *entry + 4);
        } else {
            first = next_first(ENTRY(sr, *entry)->flags);
            *entry = (uint16_t)(*entry - 4);
        }
        set_entry_move(sr, *entry - 4, 0);
    }
    return MOVE_NEXT;
}

/* 13EB: the ply's moves generated (30B4) at `*entry`, but for the first
 * moves tried (above it in the list: the killer last), and at the plies
 * of the step chosen and sorted by the sub-search, which may find a
 * cutoff, or no move to search. */
static enum move_end generate_moves(struct psion_engine *eng, uint16_t *entry)
{
    struct psion_searcher *sr = PSION_SEARCH(eng);
    search_keyboard();                  /* 0632: MOVE-NOW */
    uint16_t skip1 = 0, skip2 = entry_move(sr, *entry + 4);
    if (skip2 != 0) {
        skip1 = entry_move(sr, *entry + 8);
        if (!(skip2 & 0x01)) {
            uint16_t t = skip1;
            skip1 = skip2;
            skip2 = t;
        }
    }
    *entry = gen_moves_except(sr, skip1, skip2);
    if (PLY2(sr) > STATE(sr)->sorted_plies)
        return MOVE_NEXT;
    uint16_t best, cut;
    if (subsearch(sr, *entry, &best, &cut) == SUB_CUTOFF) {
        *entry = cut;
        store_move(sr, PLY2(sr), cut);  /* 14CA */
        return MOVE_CUTOFF;
    }
    return best == 0 ? MOVE_ENDS_PLY : MOVE_NEXT;
}

/* The search of a ply: its first moves from `first` on (search_first()),
 * then the others, generated. At the root the list is there already
 * (`first` MOVES, `phase` 0). *entry is the place in the list: from where
 * to go on, and where the search ended. */
static enum ply_end search_ply(struct psion_engine *eng, uint16_t *entry, enum first_move first,
                               uint8_t phase)
{
    struct psion_searcher *sr = PSION_SEARCH(eng);
    int root = PLY2(sr) == 2;
    enum move_end end = MOVE_NEXT;
    if (!root) {
        end = search_first(eng, entry, first, phase);
        if (end == MOVE_NEXT)
            end = generate_moves(eng, entry);
    }
    if (end == MOVE_NEXT)
        end = search_list(eng, entry, root || PLY2(sr) <= STATE(sr)->sorted_plies);
    return end == MOVE_CUTOFF ? PLY_REFUTES : end == MOVE_STOPS ? PLY_STOPPED : PLY_SEARCHED;
}

/* 1267: the iteration's search, from the root's moves (the first at
 * `root`), by the per-ply routines. Returns 0 if a root move failed high
 * (1147: *failed its entry), else 1 (the iteration done, or the time
 * up). */
static int iteration_search(struct psion_engine *eng, uint16_t root, uint16_t *failed)
{
    uint16_t entry = (uint16_t)(root + 4);
    switch (search_ply(eng, &entry, MOVES, 0)) {
    case PLY_REFUTES:
        *failed = entry;
        return 0;
    case PLY_SEARCHED:
        keep_line(PSION_SEARCH(eng), entry);    /* 145C */
        set_ply(PSION_SEARCH(eng), 2);
        break;
    case PLY_STOPPED:
        break;
    }
    return 1;
}

/* 1089: the iteration, searched again with a wider window as long as the
 * score is outside it. Returns whether another may follow: not after a
 * mate score (its high byte FFh or 0), an iteration of the even steps
 * (10E7), MOVE-NOW, or with one move only. */
static int iterate(struct psion_engine *eng, uint16_t root)
{
    struct psion_searcher *sr = PSION_SEARCH(eng);
    for (;;) {
        uint16_t failed;
        while (!iteration_search(eng, root, &failed)) {
            /* 1147: a root move failed high: it goes first, and the
             * window from the new score. */
            best_first(sr, failed);
            set_window_high(sr, 0);
            SCORE(sr) = VARS(sr)->window_low;
        }
        uint16_t score = SCORE(sr);
        STATE(sr)->last_score = score;
        uint8_t high = (uint8_t)(score >> 8);
        if (high == 0xFF || high == 0 || (STATE(sr)->step & 0x03) == 0 || STATE(sr)->time_up)
            return 0;
        if (VARS(sr)->window_low != score)
            return entry_move(sr, root - 4) != 0;
        /* 1125: at the lower bound (failing low): the window from 0. */
        set_window_low(sr, 0);
        SCORE(sr) = 0;
    }
}

/* 10EF: level 0: a random choice (4186) among the moves within reach of
 * the best (6, or 14 with 725E, the margin): the first move whose score
 * with the margin is below even and the random bits (714E) clear, else
 * the last; the best if its score is not below. Returns its entry. */
static uint16_t random_move(struct psion_engine *eng, uint16_t root)
{
    struct psion_searcher *sr = PSION_SEARCH(eng);
    if (ENTRY(sr, root)->to & 0x01)
        return root;
    const uint16_t margin = GAME(sr)->easy ? 14 : 6;
    const uint8_t bits = GAME(sr)->easy ? 3 : 1;
    uint16_t at = root;
    for (;; at = (uint16_t)(at - 4)) {
        psion_random_next(eng);
        uint16_t move = entry_move(sr, at), tried;
        if (move == 0) {
            at = (uint16_t)(at + 4);
            break;
        }
        struct ply_eval e;
        make_move(sr, at, move, &tried);
        evaluate_move(sr, at, &e);
        unmake_move(sr);
        if (!((uint16_t)(e.score + margin) & 0x8000)) {
            search_keyboard();          /* 1141 */
            return root;
        }
        if (((uint8_t)VARS(sr)->random & bits) == 0)
            break;
    }
    /* 1134: the move chosen goes first. */
    best_first(sr, at);
    LINE(sr, 2)[1] = 0;
    VARS(sr)->shown_line[0] = 0;
    search_keyboard();
    return at;
}

/* 1041..10C7: the book's move, or the iterations' (0EB1 the time, 0F46
 * the step, 195B the per-ply table, 0FD8 the window), from the list of
 * the root moves, scored. Returns the entry of the move chosen, or 0
 * after an iteration of the even steps (10E7). */
static uint16_t choose_move(struct psion_engine *eng, uint16_t list)
{
    int book = book_move(eng, list);    /* 4249 */
    uint16_t root = (uint16_t)(list - 4);
    if (book) {
        search_keyboard();              /* 1141 */
        return root;
    }
    /* The root moves' table at 6E00 (for each move: its word, a 0, then
     * 8 bytes; 2Ah moves), from the list down. */
    for (int k = 0; k < ROOT_ROWS; k++) {
        ROOTS(eng, 6 * k) = entry_move(eng, root - 4 * k);
        ROOTS(eng, 6 * k + 1) = 0;
    }
    psion_time_for_move(eng, root);
    while (psion_next_iteration(eng)) {
        ply_schedule(PSION_SEARCH(eng));
        psion_iteration_window(eng);
        if (!iterate(eng, root)) {
            int even = (STATE(eng)->step & 0x03) == 0 && (SCORE(eng) >> 8) != 0xFF;
            return even ? 0 : root;
        }
        /* On, but at level 0 (a random move), and at step 1Bh unless at
         * level 0Dh. */
        uint8_t level = GAME(eng)->level;
        if (level == 0)
            return random_move(eng, root);
        if (STATE(eng)->step == 0x1B && level != 0x0D)
            break;
    }
    return root;
}

/* 0FFD: Psion's search (called at 244A): the set-up (3679; with 5A6B bit
 * 7 set, also 3407), the root moves generated and scored (0D8C), then the
 * move chosen. Returns 1 with *entry the move's entry, or 0: no legal
 * move, or after an iteration of the even steps. */
int search_driver(struct psion_engine *eng, uint16_t *entry)
{
    struct psion_searcher *sr = PSION_SEARCH(eng);
    setup_evaluation(sr);
    if (STATE(sr)->own_search & 0x80) {
        /* (Lang's code takes the list of the search before from 7C78
         * here, if it is still there: never without pondering.) */
        VARS(sr)->shown_line[0] = 0;
        if (!setup_board(eng))
            psion_fault(0x100C, "the position cannot be set up");
    }
    uint16_t list = gen_moves_except(sr, 0, 0);
    PLY_ROUTINE(sr, 2) = 0x1633;        /* 0D8C: 0D92 for the root */
    uint16_t best;
    if (!root_scores(sr, list, &best))
        psion_fault(0x103E, "a cutoff at the root");
    if (best == 0)
        return 0;                       /* no legal move */
    /* 1041: the root's score as the iteration's start; the clock and
     * MOVE-NOW cleared, no line (70A2). */
    SCORE(sr) = best;
    STATE(sr)->last_score = best;
    STATE(sr)->time_up = 0;
    set_search_time(sr, 0);
    VARS(sr)->pondered = 0;
    LINE(sr, 2)[0] = 0;
    LINE(sr, 2)[1] = 0;
    *entry = choose_move(eng, list);
    /* 10C7: the search's time into the clock account (7268); the
     * history's next word 0. */
    if (*entry && (STATE(sr)->own_search & 0x80))
        GAME(sr)->time_used = (uint16_t)(GAME(sr)->time_used + STATE(sr)->search_time);
    HIST(sr, GAME(sr)->history_end) = 0;
    return *entry != 0;
}
