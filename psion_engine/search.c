/* Richard Lang's search (Psion Chess 2.13).
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * - the driver (search_driver()): the root moves, or a book move, then the
 *   iterations (their time, step, per-ply table and window) until the step,
 *   the clock or the score says stop;
 * - an iteration's search (iteration_search()), depth first, a function
 *   call a ply (search_ply()): each move made and given to the ply's
 *   routine (psion_engine/plies.c, and judge_by_bound() here), which decides:
 *   done, deeper, or a cutoff; back from a ply its score is compared with
 *   the bounds of the ply above;
 * - the sub-search (subsearch()), at the plies of the step: each move of
 *   the ply made and given to the ply's routine; those sent deeper sorted
 *   by their score, the best ten put first in the move list, the others
 *   closed up below; a cutoff is the ply's.
 *
 * Lang's code is one routine with jumps between the plies' cases, which
 * keeps the plies above on the machine stack; here they are functions. What
 * is made, evaluated and compared, and in which order, is his.
 */
#include "psion_engine.h"
#include "board.h"
#include "moves.h"
#include "eval.h"
#include "search.h"
#include "schedule.h"
#include "book.h"
#include "vars_engine.h"

/* The sub-search's list: the moves sent deeper, a score and the move's entry
 * each, the best first, ten at most; the word above it (place -1) stops the
 * sort. */
#define SUB_MOVES    10
static uint16_t *sorted_word(struct psion_searcher *sr, int k)
{
    if (k < 0 || k >= 2 + 2 * SUB_MOVES)
        searcher_fault(sr, "past the sub-search's list");
    return &psion_sorted(sr)[k];
}
#define SORTED_SCORE(eng, s) (*sorted_word(PSION_SEARCH(eng), 2 + 2 * (s)))
#define SORTED_ENTRY(eng, s) (*sorted_word(PSION_SEARCH(eng), 3 + 2 * (s)))

static enum ply_decision ply_step(struct psion_searcher *sr, uint16_t at, uint16_t entry,
                                  struct ply_eval *p);

/* The moves of the ply, its list down from `list`, each made and given to the
 * ply's routine; those it sends deeper sorted by their score (8 more for a
 * special move or a check), the best ten put on top of the move list. The
 * others are marked 1 (done). Returns SUB_CUTOFF (*cut the move's entry),
 * else the best score sent deeper (0: none). */
enum { SUB_DONE, SUB_CUTOFF };

static int subsearch(struct psion_searcher *sr, uint16_t list, uint16_t *best, uint16_t *cut)
{
    int end = 0;                        /* the end of the sorted list */
    uint16_t at = list;
    for (;;) {
        /* The next move, made */
        at = (uint16_t)(at - 4);
        uint16_t move = entry_move(sr, at), tried;
        if (move == 0)
            break;
        if (make_move(sr, at, move, &tried) == 0) {
            set_entry_move(sr, at, 1);        /* illegal */
            continue;
        }
        struct ply_eval p;
        enum ply_decision d = ply_step(sr, PLY_ROUTINE(sr, PLY2(sr)), at, &p);
        if (d == PLY_MATE_ROOT || d == PLY_MATE)
            searcher_fault(sr, "sub-search: a mate exit of the ply's routine");
        unmake_move(sr);
        if (d == PLY_DONE) {
            set_entry_move(sr, at, 1);        /* done with it */
            continue;
        }
        if (d == PLY_CUTOFF) {
            *cut = at;                  /* the caller's cutoff */
            return SUB_CUTOFF;
        }
        /* Deeper: into the sorted list by its score; when the list is
         * full, only if better than its last. */
        uint16_t score = p.score;
        if ((ENTRY(sr, at)->to & 0x01) || (ENTRY(sr, at)->flags & ENTRY_CHECK))
            score = (uint16_t)(score + 8);
        int to;
        if (end == SUB_MOVES) {
            to = end - 1;
            if (score <= SORTED_SCORE(sr, to))
                continue;
        } else {
            to = end++;
        }
        /* The worse ones down */
        while (score > SORTED_SCORE(sr, to - 1)) {
            SORTED_SCORE(sr, to) = SORTED_SCORE(sr, to - 1);
            SORTED_ENTRY(sr, to) = SORTED_ENTRY(sr, to - 1);
            to--;
        }
        SORTED_SCORE(sr, to) = score;
        SORTED_ENTRY(sr, to) = at;
    }
    /* The end of the move list */
    if (end == 0) {
        *best = 0;                      /* none went deeper */
        return SUB_DONE;
    }
    *best = SORTED_SCORE(sr, 0);
    /* The sorted list's moves in place of their scores and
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
        /* The move list's top ten places freed: the moves there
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
        /* The end of the list */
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

/* For the driver and the game: the root moves (the list down from `list`)
 * scored by the sub-search; *best the best score (0: no legal move). 0 for a
 * cutoff (which cannot be: at the root every move goes deeper). */
int root_scores(struct psion_searcher *sr, uint16_t list, uint16_t *best)
{
    uint16_t cut;
    return subsearch(sr, list, best, &cut) != SUB_CUTOFF;
}

/* The routine that can end the search of a ply: a score beyond the bound
 * below is a cutoff; else, for a check by a piece that cannot be taken,
 * whether the side in check has a reply: if not, a mate: the bound and the
 * line. Else the new bound, and the move is done. */
static enum ply_decision judge_by_bound(struct psion_searcher *sr, struct ply_eval *p)
{
    p->score = (uint16_t)-p->score;
    if (p->score <= p->bound)
        return PLY_CUTOFF;
    if ((ENTRY(sr, p->entry)->flags & 0xC0) == 0x80) {
        /* A check by a piece that cannot be taken: has the other side a
         * reply? */
        PSTATE(sr)->side = (uint8_t)((uint8_t)~PSTATE(sr)->side);
        uint16_t reply = check_reply(sr, p->entry);
        PSTATE(sr)->side = (uint8_t)((uint8_t)~PSTATE(sr)->side);
        if (!reply) {
            /* No reply: mate. The bound from the ply (new_bound() negates it:
             * the mate's score). */
            uint16_t ply = PLY2(sr);
            p->score = new_bound(sr, ply, p->bound_p2, p->entry);
            return (uint8_t)ply == 2 ? PLY_MATE_ROOT : PLY_MATE;
        }
    }
    p->score = new_bound(sr, p->score, p->bound_p2, p->entry);
    return PLY_DONE;
}

/* By the depth budget: one less after the move, two for a check or a special
 * move (as going down), and with add4 4 more: while it lasts
 * judge_by_bound(), else the quiescence. */
static enum ply_decision ply_budget(struct psion_searcher *sr, struct ply_eval *p, int add4)
{
    uint8_t flags = ENTRY(sr, p->entry)->flags;
    uint8_t budget = VARS(sr)->budget;
    if (flags & 0xA0)
        budget = (uint8_t)(budget - (((flags & 0x80) || (ENTRY(sr, p->entry)->to & 0x01)) ? 2 : 1));
    if (add4)
        budget = (uint8_t)(budget + 4);
    if (!(budget & 0x80))
        return judge_by_bound(sr, p);
    enum ply_decision d;
    ply_decide(sr, ROUTINE_QUIESCENCE, p, &d);
    return d;
}

/* The evaluation after the move at `entry`, its results into p. */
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

/* The ply's routine on the move evaluated (p): its decision, and the score as
 * it leaves it in p. */
static enum ply_decision ply_judge(struct psion_searcher *sr, uint16_t routine, struct ply_eval *p)
{
    switch (routine) {
    case ROUTINE_BUDGET_4:
        return ply_budget(sr, p, 1);
    case ROUTINE_BUDGET:
        return ply_budget(sr, p, 0);
    case ROUTINE_BOUND:
        return judge_by_bound(sr, p);
    }
    enum ply_decision d;
    if (!ply_decide(sr, routine, p, &d))
        /* The routines of the iterations of the even steps, which the UCI
         * program's levels never use: they have a move loop of their own. */
        searcher_fault(sr, "search: the even steps' per-ply routines are not supported");
    return d;
}

/* The same after the move at `entry`, evaluated into p. */
static enum ply_decision ply_step(struct psion_searcher *sr, uint16_t routine, uint16_t entry,
                                  struct ply_eval *p)
{
    evaluate_move(sr, entry, p);
    return ply_judge(sr, routine, p);
}

/* At the root, before each move: whether the search stops for the time. Only
 * in Psion's own search, not at the level Infinite nor at a step with bit 7:
 * when the search's time has reached 11/8 of the normal time for the move,
 * the root's score is not at the window's lower bound (failing low) and is
 * less than 12 below the score the iteration started from. */
static int root_time_up(struct psion_searcher *sr)
{
    if (STATE(sr)->step & 0x80)
        return 0;
    if (GAME(sr)->level == 0x0D)
        return 0;
    if (!(STATE(sr)->own_search & 0x80))
        return 0;
    uint32_t normal = STATE(sr)->time_normal;
    if (normal + 3 * (normal >> 3) > STATE(sr)->search_time)
        return 0;
    uint16_t score = SCORE(sr);
    if (score == VARS(sr)->window_low)
        return 0;
    return (uint16_t)(score + 0x0C) > STATE(sr)->last_score;
}

/* Under threat (bit 2 of the last move's flags), beyond the step's plies,
 * only the moves that may matter are searched: the special moves (bit 0 of
 * the to-square), those with bit 5 of the entry's flags, and those that may
 * give check to the other king: the to-square on a line with it, the moving
 * piece able to move along it, and for a slider the squares between empty. */
static int matters_under_threat(struct psion_searcher *sr, uint16_t move, uint16_t entry)
{
    uint8_t to = (uint8_t)move, from = (uint8_t)(move >> 8);
    if (to & 0x01)
        return 1;
    if (ENTRY(sr, entry)->flags & ENTRY_MATTERS)
        return 1;
    uint8_t king = (uint8_t)SQUARE_OF(sr, !(PSTATE(sr)->side & 0x80), 15);
    uint16_t line = (uint16_t)(DATA_LINE_KINDS + king - to);
    uint8_t dirs = data_lines[line];
    if (dirs == 0)
        return 0;
    int8_t step = (int8_t)data_lines[line - 1];
    uint8_t piece = CELL(sr, from & 0xEE).piece;
    if (piece & PIECE_SLIDES) {
        /* a slider */
        if ((piece & PIECE_SLIDES & dirs) == 0)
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
    if (!is_pawn(piece))
        return step == 0;
    if (!((piece ^ (uint8_t)step) & 0x80))
        return 0;
    return (dirs & 0x30) == 0x30;
}

/* What the search of a ply comes to, for the ply above. */
enum ply_end {
    PLY_SEARCHED,       /* its moves are done (its score is its bound), or
                           the time is up */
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
 * 0 for the generated moves: see killer(), psion_engine/lines.c): */
enum first_move {
    MOVES = 0,              /* neither: the moves */
    TRY_RECAPTURE = 1,      /* the recapture (then the killer) */
    TRY_KILLER = 2,         /* the killer (then the recapture) */
    TRY_LAST = 3,           /* either, the second (then the moves) */
    REPLY = 4               /* the reply to a check (then the moves) */
};

static enum ply_end search_ply(struct psion_engine *eng, uint16_t *entry, enum first_move first,
                               uint8_t phase);

/* A new best root move: reported, first in the list (at the even steps the
 * iteration ends there). */
static enum move_end new_best_root(struct psion_engine *eng, uint16_t entry)
{
    line_found(PSION_SEARCH(eng));
    return best_first(PSION_SEARCH(eng), entry) ? MOVE_ENDS_PLY : MOVE_NEXT;
}

/* The score of the ply below the move at `entry`, for its side,
 * against the ply's bounds: at or below the first a cutoff (the
 * move kept as the killer); negated, above the second a new best
 * for the ply, with its line. */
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

/* The same for a score without a line from the ply below (in Lang's lines,
 * at the counters below 10h). */
static enum move_end scored_without_line(struct psion_engine *eng, uint16_t entry, uint16_t score)
{
    uint16_t ply = PLY2(eng);
    if (ply < 0x10)
        LINE(eng, ply + 2)[0] = 0;
    LONG_LINE(eng, ply + 2)[0] = 0;
    return move_scored(eng, entry, score);
}

/* A draw: 8003h, or minus that, by the ply's parity. */
static enum move_end scored_as_draw(struct psion_engine *eng, uint16_t entry)
{
    return scored_without_line(eng, entry, (PLY2(eng) & 0x02) ? 0x8003 : (uint16_t)-0x8003);
}

/* The move made repeats a position: unmade, a draw. */
static enum move_end repetition(struct psion_engine *eng, uint16_t entry)
{
    unmake_move(PSION_SEARCH(eng));
    return scored_as_draw(eng, entry);
}

/* The ply below the move at `entry` is searched (and the move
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

/* Down a ply, after the move at `entry`, made; `bound` is the
 * bound of the ply below. Then back up: the ply above as it
 * was, the move unmade. */
static enum move_end search_deeper(struct psion_engine *eng, uint16_t entry, uint16_t bound)
{
    struct psion_searcher *sr = PSION_SEARCH(eng);
    uint8_t ply = PLY2(sr);
    uint8_t next = (uint8_t)(ply + 2);
    if ((uint32_t)bound + next > 0xFFFF) {
        /* A mate in fewer plies found already. */
        unmake_move(sr);
        return MOVE_CUTOFF;
    }
    if (next > MAX_PLY2)
        engine_fault(eng, "search: too many plies");
    PSTATE(sr)->side = (uint8_t)(PSTATE(sr)->side ^ 0x80);
    STATE(sr)->move_back = 0;
    /* What the way back needs: the depth budget, the move
     * that led to this ply. The move goes there. */
    const uint8_t budget = VARS(sr)->budget;
    const struct entry last = STATE(sr)->last;
    const struct entry move = *ENTRY(sr, entry);
    STATE(sr)->last = move;
    /* The depth budget: one less, two for a check or a special move. */
    if (move.flags & 0xA0)
        VARS(sr)->budget = (uint8_t)(budget - (((move.flags & ENTRY_CHECK) || (move.to & 0x01)) ? 2 : 1));
    /* The new ply: its list below this one's (its start 14h below), empty. */
    set_ply2(sr, next);
    if (next > sr->deepest)
        sr->deepest = next;
    if (ply == 2)
        root_move_begins(sr, entry);
    uint16_t list = (uint16_t)(LIST_BASE(sr, next) - 4);
    LIST_BASE(sr, next + 2) = (uint16_t)(list - 0x14);
    set_entry_move(sr, list - 4, 0);
    set_entry_move(sr, list + 4, 0);
    enum ply_end end;
    if (move.target & 0x01)
        end = search_ply(eng, &list, TRY_KILLER, TRY_LAST);
    else if (move.flags & ENTRY_CHECK)
        end = search_ply(eng, &list, REPLY, TRY_LAST);
    else if (move.target & 0x10)
        end = search_ply(eng, &list, TRY_RECAPTURE, TRY_RECAPTURE);
    else
        end = search_ply(eng, &list, TRY_KILLER, TRY_KILLER);

    set_ply2(sr, ply);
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

/* A move made at a ply of the step: searched deeper, unless it
 * repeats a position. At the root the move is not marked, and the time
 * may be up. */
static enum move_end search_move(struct psion_engine *eng, uint16_t entry)
{
    if (psion_repeats(eng))
        return repetition(eng, entry);
    uint16_t ply = PLY2(eng);
    if (ply == 2) {
        ENTRY(eng, entry)->flags &= (uint8_t)~ENTRY_DEEPER;
        if (root_time_up(PSION_SEARCH(eng))) {
            unmake_move(PSION_SEARCH(eng));
            return MOVE_STOPS;
        }
        keep_lines(PSION_SEARCH(eng), entry);
    }
    /* The bound two plies up as the next ply's. */
    uint16_t bound = BOUND(eng, ply);
    BOUND(eng, ply + 4) = bound;
    return search_deeper(eng, entry, bound);
}

/* What the ply's routine decided on the move at `entry` (but
 * PLY_DEEPER): the move unmade. */
static enum move_end move_decided(struct psion_engine *eng, uint16_t entry, enum ply_decision decision)
{
    unmake_move(PSION_SEARCH(eng));
    switch (decision) {
    case PLY_CUTOFF:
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

/* A move back (it takes back the side's move two plies
 * before) is skipped when the ply's bound is negative. */
static int skips_move_back(struct psion_engine *eng)
{
    return (BOUND(eng, PLY2(eng) + 2) & 0x8000) != 0;
}

/* A move made beyond the step's plies (`made`: 0 illegal, negative a move
 * back): the ply's routine decides; deeper with the bound the routine gives. */
static enum move_end judge_move(struct psion_engine *eng, uint16_t entry, uint16_t made)
{
    if (made == 0)
        return MOVE_NEXT;
    uint16_t routine = PLY_ROUTINE(eng, PLY2(eng));
    struct ply_eval eval;
    if (made & 0x8000) {
        /* A move back: a draw if it repeats a position; else evaluated (a
         * score at or above even taken as even, 8000h). */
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
        /* (A quirk of Lang's code: "the score with the threats" is the
         * address of the ply's routine here.) */
        eval.threats = (uint16_t)(0x5A92 + PLY2(eng));
    } else {
        evaluate_move(PSION_SEARCH(eng), entry, &eval);
    }
    enum ply_decision decision = ply_judge(PSION_SEARCH(eng), routine, &eval);
    if (decision != PLY_DEEPER)
        return move_decided(eng, entry, decision);
    BOUND(eng, eval.bound_p2 + 2) = eval.bound;
    return search_deeper(eng, entry, eval.bound);
}

/* The moves of the ply's list, from the one below *entry down to its end (a
 * 0), each made. At the plies of the step they are all searched deeper (the
 * sub-search has chosen them), and so is the first at the root (`all`);
 * beyond, judge_move(), and under threat (bit 2 of the last move's flags)
 * only those that may matter. MOVE_NEXT at the list's end, with *entry there;
 * else what the last move came to. */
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
            if ((STATE(sr)->last.flags & ENTRY_DEEPER) && !matters_under_threat(sr, move, *entry))
                continue;
            end = judge_move(eng, *entry, make_move(sr, *entry, move, &tried));
        }
        if (end != MOVE_NEXT)
            return end;
    }
}

/* The first move to try after those of `phase`. */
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

/* One of the first moves of the ply, at `entry`, unless
 * it was the move tried before (*tried): 0 if there is none (*next what
 * to try instead), else 1 with *made make's result. */
static int make_first(struct psion_searcher *sr, uint16_t entry, enum first_move first,
                      uint16_t *tried, uint16_t *made, enum first_move *next)
{
    uint16_t move;
    *next = MOVES;
    if (first == REPLY) {
        /* The parent's move gives check: a reply. */
        move = check_reply(sr, LAST_MOVE);
        if (!move)
            return 0;
    } else if (first == TRY_RECAPTURE) {
        /* Of the piece the parent's move moved, if it is attacked (by the
         * piece on `slot`). */
        uint16_t sq = STATE(sr)->last.target & 0xEE;
        struct walk w = { 0 };
        if (!attacked_square(PSION_POS(sr), sq, &w))
            return 0;
        move = (uint16_t)(w.square << 8 | (uint8_t)(sq + 1));
        if (move == *tried)
            return 0;
    } else {
        /* The ply's killer, if it can be played. */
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
    uint16_t tried = 0;                 /* the move tried before, or what make
                                           and unmake leave (struct left,
                                           psion_engine/makemove.c) */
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
            searched = 0;               /* illegal */
        } else if (PLY2(sr) > STATE(sr)->sorted_plies) {
            end = judge_move(eng, *entry, made);
        } else {
            struct ply_eval p;
            enum ply_decision decision = ply_step(sr, PLY_ROUTINE(sr, PLY2(sr)), *entry, &p);
            if (decision == PLY_DEEPER) {
                end = search_move(eng, *entry);
            } else if (decision == PLY_DONE) {
                tried = unmake_move(sr);
                searched = 0;
            } else {
                end = move_decided(eng, *entry, decision);
            }
        }
        if (searched) {
            /* On in the list, which ends here. */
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

/* The ply's moves generated at `*entry`, but for the first
 * moves tried (above it in the list: the killer last), and at the plies
 * of the step chosen and sorted by the sub-search, which may find a
 * cutoff, or no move to search. */
static enum move_end generate_moves(struct psion_engine *eng, uint16_t *entry)
{
    struct psion_searcher *sr = PSION_SEARCH(eng);
    poll_adapter(eng);                     /* the search can be stopped */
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
        store_move(sr, PLY2(sr), cut);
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

/* The iteration's search, from the root's moves (the first at
 * `root`), by the per-ply routines. Returns 0 if a root move failed high
 * (*failed its entry), else 1 (the iteration done, or the time
 * up). */
static int iteration_search(struct psion_engine *eng, uint16_t root, uint16_t *failed)
{
    uint16_t entry = (uint16_t)(root + 4);
    switch (search_ply(eng, &entry, MOVES, 0)) {
    case PLY_REFUTES:
        *failed = entry;
        return 0;
    case PLY_SEARCHED:
        keep_line(PSION_SEARCH(eng), entry);
        set_ply2(PSION_SEARCH(eng), 2);
        break;
    case PLY_STOPPED:
        break;
    }
    return 1;
}

/* The iteration, searched again with a wider window as long as the
 * score is outside it. Returns whether another may follow: not after a
 * mate score (its high byte FFh or 0), an iteration of the even steps, MOVE-NOW, or with one move only. */
static int iterate(struct psion_engine *eng, uint16_t root)
{
    struct psion_searcher *sr = PSION_SEARCH(eng);
    for (;;) {
        uint16_t failed;
        while (!iteration_search(eng, root, &failed)) {
            /* A root move failed high: it goes first, and the
             * window from the new score. */
            if (BOUND(sr, 2) != 0)
                failed_high(sr, failed);
            best_first(sr, failed);
            BOUND(sr, 2) = 0;
            SCORE(sr) = VARS(sr)->window_low;
        }
        uint16_t score = SCORE(sr);
        STATE(sr)->last_score = score;
        uint8_t high = (uint8_t)(score >> 8);
        if (high == 0xFF || high == 0 || (STATE(sr)->step & 0x03) == 0 || STATE(sr)->time_up)
            return 0;
        if (VARS(sr)->window_low != score)
            return entry_move(sr, root - 4) != 0;
        /* At the lower bound (failing low): the window from 0. */
        failed_low(sr);
        VARS(sr)->window_low = 0;
        SCORE(sr) = 0;
    }
}

/* Level 0: a random choice among the moves within reach of the best (6, or 14
 * in easy mode, the margin): the first move whose score with the margin is
 * below even and the random bits clear, else the last; the best if its score
 * is not below. Returns its entry. */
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
            poll_adapter(eng);
            return root;
        }
        if (((uint8_t)VARS(sr)->random & bits) == 0)
            break;
    }
    /* The move chosen goes first. */
    best_first(sr, at);
    LINE(sr, 2)[1] = 0;
    LONG_LINE(sr, 2)[1] = 0;
    poll_adapter(eng);
    return at;
}

/* The book's move, or the iterations' (the time, the step, the per-ply table,
 * the window), from the list of the root moves, scored. Returns the entry of
 * the move chosen, or 0 after an iteration of the even steps. */
static uint16_t choose_move(struct psion_engine *eng, uint16_t list)
{
    int book = !eng->search_n && !eng->no_book && book_move(eng, list);
    uint16_t root = (uint16_t)(list - 4);
    if (book) {
        eng->from_book = 1;
        eng->search_end = PSION_END_BOOK;
        poll_adapter(eng);
        return root;
    }
    /* The root moves' table (for each move: its word, a 0, then 8 bytes),
     * from the list down. */
    for (int k = 0; k < ROOT_ROWS; k++) {
        ROOTS(eng, 6 * k) = entry_move(eng, root - 4 * k);
        ROOTS(eng, 6 * k + 1) = 0;
    }
    psion_time_for_move(eng, root);
    /* Unless the iterations end otherwise, Psion's time management. */
    eng->search_end = PSION_END_TIME;
    while (psion_next_iteration(eng)) {
        ply_schedule(PSION_SEARCH(eng));
        psion_iteration_window(eng);
        iteration_begins(PSION_SEARCH(eng));
        eng->polled = 0;
        if (!iterate(eng, root)) {
            eng->search_end = eng->moved_now ? PSION_END_STOPPED : PSION_END_TIME;
            int even = (STATE(eng)->step & 0x03) == 0 && (SCORE(eng) >> 8) != 0xFF;
            return even ? 0 : root;
        }
        /* An iteration that searched nothing below the root (every root
         * move repeats a position) has not polled, and the next would
         * only repeat it. In the default mode, the search ends: complete.
         * Strict (Psion's: at the level Infinite it iterates on), a poll at its
         * end, so that the host can stop the search (docs/bugs.md,
         * bug 5). Neither is Psion's, and neither changes a search. */
        if (!eng->polled) {
            if (!eng->sr.strict) {
                eng->search_end = PSION_END_COMPLETE;
                break;
            }
            host_notice_once(PSION_SEARCH(eng), NOTICE_NO_POLL,
                             "an iteration searched nothing below the root (Psion 2.13 "
                             "would not poll again: at level Infinite it hangs)");
            poll_adapter(eng);
        }
        /* On, but at level 0 (a random move), and at step 1Bh unless at
         * level 0Dh. */
        uint8_t level = GAME(eng)->level;
        if (level == 0)
            return random_move(eng, root);
        /* The deepest step done: Psion stops there, but at the level
         * Infinite, where it repeats it; in the default mode, there too. */
        if (STATE(eng)->step == 0x1B && (level != 0x0D || !eng->sr.strict)) {
            eng->search_end = PSION_END_COMPLETE;
            break;
        }
    }
    return root;
}

/* Psion's search: the set-up (in Psion's own search also the board's), the
 * root moves generated and scored, then the move chosen. Returns 1 with
 * *entry the move's entry, or 0: no legal move, or after an iteration of the
 * even steps. */
/* Whether the root move m is one of the moves given (psion_game_search_moves();
 * the bit 0001h of a word given marks a promotion, whose piece counts). */
static int move_given(struct psion_engine *eng, uint16_t m)
{
    for (int i = 0; i < eng->search_n; i++) {
        uint16_t g = eng->search_moves[i];
        uint16_t mask = (g & 0x0001) ? 0xFFEE : 0xEEEE;
        if ((m & mask) == (g & 0xFFEE & mask))
            return 1;
    }
    return 0;
}

/* The root list (down from `list` to a 0) without the moves not given. Not
 * Psion's: for UCI's go searchmoves. */
static void keep_given_moves(struct psion_engine *eng, uint16_t list)
{
    struct psion_searcher *sr = PSION_SEARCH(eng);
    uint16_t to = list, m;
    for (uint16_t from = (uint16_t)(list - 4); (m = entry_move(sr, from)) != 0; from = (uint16_t)(from - 4)) {
        if (!move_given(eng, m))
            continue;
        to = (uint16_t)(to - 4);
        uint16_t info = entry_info(sr, from);
        set_entry_move(sr, to, m);
        set_entry_info(sr, to, info);
    }
    to = (uint16_t)(to - 4);
    set_entry_move(sr, to, 0);
    set_entry_info(sr, to, 0);
}

int search_driver(struct psion_engine *eng, uint16_t *entry)
{
    struct psion_searcher *sr = PSION_SEARCH(eng);
    setup_evaluation(sr);
    if ((STATE(sr)->own_search & 0x80) && !setup_board(eng))
        engine_fault(eng, "the position cannot be set up");
    uint16_t list = gen_moves_except(sr, 0, 0);
    if (eng->search_n)
        keep_given_moves(eng, list);
    PLY_ROUTINE(sr, 2) = ROUTINE_DEEPER;        /* every move goes deeper */
    uint16_t best;
    if (!root_scores(sr, list, &best))
        engine_fault(eng, "a cutoff at the root");
    if (best == 0)
        return 0;                       /* no legal move */
    /* The root's score as the iteration's start; the clock and
     * MOVE-NOW cleared, no line. */
    SCORE(sr) = best;
    STATE(sr)->last_score = best;
    STATE(sr)->time_up = 0;
    if (eng->moved_now)                 /* stopped at the poll before the search */
        STATE(sr)->time_up = 1;
    sr->deepest = 2;
    STATE(sr)->search_time = 0;
    VARS(sr)->pondered = 0;
    LINE(sr, 2)[0] = LONG_LINE(sr, 2)[0] = 0;
    LINE(sr, 2)[1] = LONG_LINE(sr, 2)[1] = 0;
    *entry = choose_move(eng, list);
    /* The search's time into the clock account; the
     * history's next word 0. */
    if (*entry && (STATE(sr)->own_search & 0x80)) {
        GAME(sr)->time_used = (uint16_t)(GAME(sr)->time_used + level_seconds(STATE(sr)->search_time));
        sr->used_ms += STATE(sr)->search_time;     /* the schedule in ms */
    }
    HIST(sr, GAME(sr)->history_end) = 0;
    return *entry != 0;
}
