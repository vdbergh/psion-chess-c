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
 *   1267  an iteration's search: the moves of each ply made and given to
 *         the ply's routine (engine/plies.c, and 175A/1778/1796 here),
 *         which decides: done, deeper, or a cutoff; going down keeps a
 *         frame, backing up compares the ply's score with its bounds
 *   0D92  the sub-search, at the plies of the step (5A66): each move of
 *         the ply made and given to the ply's routine; those sent deeper
 *         sorted by their score (03E0), the best ten put first in the
 *         move list, the others closed up below; a cutoff leaves through
 *         the caller's cutoff path (14CA)
 *
 * The code keeps Lang's control flow (the labels are his addresses) but
 * not his registers: the values he kept in them and on the machine stack
 * are named C values (see iteration_search), and the search's frames are
 * a C array (docs/porting/stack.md). Everything it calls is C: make, unmake, the
 * move generator, the evaluation, the per-ply routines, the set-up
 * (3679), the board's set-up (3407), the book (4249), the keyboard (0632)
 * and the display (0AEF). The driver (0FFD) returns whether it found a
 * move and its entry to the game loop.
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

/* The sub-search's list (03E0..0407): the moves sent deeper, a score
 * and the move's entry each, the best first, ten at most; the word at
 * 03DC above it (place -1) stops the sort. */
#define SUB_MOVES    10
static uint16_t *sorted_word(struct psion_searcher *eng, int k)
{
    if (k < 0 || k >= 2 + 2 * SUB_MOVES)
        psion_fault((uint16_t)(0x03DC + 2 * k), "past the sub-search's list");
    return &psion_sorted(eng)[k];
}
#define SORTED_SCORE(eng, s) (*sorted_word(PSION_SEARCH(eng), 2 + 2 * (s)))
#define SORTED_ENTRY(eng, s) (*sorted_word(PSION_SEARCH(eng), 3 + 2 * (s)))

static enum ply_decision ply_step(struct psion_searcher *eng, uint16_t at, uint16_t entry,
                                  struct ply_eval *p);

/* 0D92: the moves of the ply, its list down from `list`, each made and
 * given to the ply's routine; those it sends deeper sorted by their score
 * (8 more for a special move or a check) into the list at 03E0, the best
 * ten put on top of the move list. The others are marked 1 (done).
 * Returns SUB_CUTOFF (*cut the move's entry: the caller's cutoff, 14CA),
 * else the best score sent deeper (0: none). */
enum { SUB_DONE, SUB_CUTOFF };

static int subsearch(struct psion_searcher *eng, uint16_t list, uint16_t *best, uint16_t *cut)
{
    int end = 0;                        /* the end of the sorted list */
    uint16_t at = list;
    for (;;) {
        /* 0DAA: the next move, made */
        at = (uint16_t)(at - 4);
        uint16_t move = entry_move(eng, at), tried;
        if (move == 0)
            break;
        if (make_move(PSION_SEARCH(eng), at, move, &tried) == 0) {
            set_entry_move(eng, at, 1);        /* 0DA7: illegal */
            continue;
        }
        struct ply_eval p;
        enum ply_decision d = ply_step(PSION_SEARCH(eng), PLY_ROUTINE(eng, PLY2(eng)), at, &p);
        if (d == PLY_MATE_ROOT || d == PLY_MATE)
            psion_fault(0x0DC0, "sub-search: a mate exit of the ply's routine");
        unmake_move(PSION_SEARCH(eng));
        if (d == PLY_DONE) {
            set_entry_move(eng, at, 1);        /* 0DA2: done with it */
            continue;
        }
        if (d == PLY_CUTOFF) {
            *cut = at;                  /* 0D99: the caller's cutoff */
            return SUB_CUTOFF;
        }
        /* Deeper: into the sorted list by its score; when the list is
         * full, only if better than its last. */
        uint16_t score = p.score;
        if ((ENTRY(eng, at)->to & 0x01) || (ENTRY(eng, at)->flags & 0x80))
            score = (uint16_t)(score + 8);
        int to;
        if (end == SUB_MOVES) {
            to = end - 1;
            if (score <= SORTED_SCORE(eng, to))
                continue;
        } else {
            to = end++;
        }
        /* 0DE7: the worse ones down */
        while (score > SORTED_SCORE(eng, to - 1)) {
            SORTED_SCORE(eng, to) = SORTED_SCORE(eng, to - 1);
            SORTED_ENTRY(eng, to) = SORTED_ENTRY(eng, to - 1);
            to--;
        }
        SORTED_SCORE(eng, to) = score;
        SORTED_ENTRY(eng, to) = at;
    }
    /* 0E07: the end of the move list */
    if (end == 0) {
        *best = 0;                      /* 0E80: none went deeper */
        return SUB_DONE;
    }
    *best = SORTED_SCORE(eng, 0);
    /* 0E17: the sorted list's moves in place of their scores and
     * entries, each marked 1 in the move list. */
    int n = 0;
    while (n < SUB_MOVES && n != end) {
        uint16_t e = SORTED_ENTRY(eng, n);
        SORTED_SCORE(eng, n) = entry_move(eng, e);
        SORTED_ENTRY(eng, n) = entry_info(eng, e);
        set_entry_move(eng, e, 1);
        n++;
    }
    /* The end of the list: in the sorted list after its moves, or (ten
     * of them) in the move list. */
    if (n < SUB_MOVES) {
        SORTED_SCORE(eng, n) = 0;
        SORTED_ENTRY(eng, n) = 0;
    } else {
        uint16_t to;
        /* 0E25: the move list's top ten places freed: the moves there
         * not marked go down into the marked places below them, then the
         * rest of the list closes up over the marked ones. */
        uint16_t from = list;
        to = (uint16_t)(list - 0x2C);
        for (int k = 0; k < SUB_MOVES; k++) {
            from = (uint16_t)(from - 4);
            uint16_t m = entry_move(eng, from);
            if (m == 1)
                continue;
            while (entry_move(eng, to) != 1)
                to = (uint16_t)(to - 4);
            set_entry_move(eng, to, m);
            set_entry_info(eng, to, entry_info(eng, from));
            to = (uint16_t)(to - 4);
        }
        /* 0E4B */
        from = (uint16_t)(to + 4);
        for (;;) {
            from = (uint16_t)(from - 4);
            uint16_t m = entry_move(eng, from);
            if (m == 1)
                continue;
            if (m == 0)
                break;
            set_entry_move(eng, to, m);
            set_entry_info(eng, to, entry_info(eng, from));
            to = (uint16_t)(to - 4);
        }
        /* 0E64: the end of the list */
        set_entry_move(eng, to, 0);
        set_entry_info(eng, to, 0);
    }
    /* Then the sorted moves on top of it. */
    for (int k = 0; k < SUB_MOVES; k++) {
        set_entry_move(eng, list - 4 - 4 * k, SORTED_SCORE(eng, k));
        set_entry_info(eng, list - 4 - 4 * k, SORTED_ENTRY(eng, k));
    }
    return SUB_DONE;
}

/* 0D8C for the game loop: the root moves (the list down from `list`)
 * scored by the sub-search (with 1633 the root's routine); *best the
 * best score (0: no legal move). 0 for a cutoff (which Lang's code takes
 * as one of the search's). */
int root_scores(struct psion_searcher *eng, uint16_t list, uint16_t *best)
{
    uint16_t cut;
    return subsearch(PSION_SEARCH(eng), list, best, &cut) != SUB_CUTOFF;
}

static uint8_t lo(uint16_t x) { return (uint8_t)x; }
static uint16_t with_lo(uint16_t x, uint8_t v) { return (uint16_t)((x & 0xFF00) | v); }

static void xchg(uint16_t *a, uint16_t *b)
{
    uint16_t t = *a;
    *a = *b;
    *b = t;
}

/* The keyboard poll of the search (0632, engine/game.c: MOVE-NOW). */
#define KEYBOARD(at) search_keyboard()

/* The frames of the search (docs/porting/stack.md, pattern 4; Lang kept them on
 * the machine stack, four words above the undo block of each move): for
 * each ply below the root, what going down saved: the depth budget
 * (714C), the place in the parent's move list, and the parent's move
 * being searched (5A6E, 5A70). */

void psion_search_reset(struct psion_engine *eng)
{
    eng->sr.nframes = 0;
}

/* 1470, 14DA: back up a ply: the frame restored, the parent's move
 * unmade (and the side to move changed back by the caller). Returns the
 * place in the parent's move list. */
static uint16_t pop_frame(struct psion_searcher *eng, uint16_t at)
{
    if (eng->nframes <= 0)
        psion_fault(at, "search: no frame to back up to");
    const struct frame *f = &eng->frames[--eng->nframes];
    set_emove(&STATE(eng)->last, (uint16_t)(f->move[0]));
    STATE(eng)->last.target = (uint8_t)f->move[1];
    STATE(eng)->last.flags = (uint8_t)(f->move[1] >> 8);
    VARS(eng)->budget = (uint8_t)f->budget;
    VARS(eng)->unused_714d = (uint8_t)(f->budget >> 8);
    unmake_move(PSION_SEARCH(eng));
    return f->next;
}

/* The per-ply routines that can end the search of a ply (175A, 1778,
 * 1796; 1731..1757, 1799..17BB). 1799: a score beyond the bound below
 * is a cutoff (1754); else, for a check (bits C0h of the move's fourth
 * byte, 80h), whether the side in check has a reply (206B): if not, a
 * mate: the bound and the line (17BC); the search unmakes the move and
 * goes on at 14BA (at the root) or at 1470 (below). Else 17BC, the new
 * bound, and the move is done. */
static enum ply_decision ply_1799(struct psion_searcher *eng, struct ply_eval *p)
{
    p->score = (uint16_t)-p->score;
    if (p->score <= p->bound)
        return PLY_CUTOFF;              /* 1754 */
    if ((ENTRY(eng, p->entry)->flags & 0xC0) == 0x80) {
        /* A check (not a capture): has the other side a reply? */
        PSTATE(eng)->side = (uint8_t)((uint8_t)~PSTATE(eng)->side);
        uint16_t reply = check_reply(PSION_SEARCH(eng), p->entry);
        PSTATE(eng)->side = (uint8_t)((uint8_t)~PSTATE(eng)->side);
        if (!reply) {
            /* 173B: no reply: mate. The bound from the ply (17BC
             * negates it: the mate's score). */
            uint16_t ply = PLY2(eng);
            p->score = new_bound(PSION_SEARCH(eng), ply, p->bound_p2, p->entry);
            return (uint8_t)ply == 2 ? PLY_MATE_ROOT : PLY_MATE;
        }
    }
    p->score = new_bound(PSION_SEARCH(eng), p->score, p->bound_p2, p->entry);
    return PLY_DONE;
}

/* 175D, 177B: by the depth budget (714C): one less after the move, two
 * for a check or a special move (as going down, 12E3), and 4 more at
 * 175D: while it lasts 1799, else the quiescence (1824). */
static enum ply_decision ply_budget(struct psion_searcher *eng, struct ply_eval *p, int add4)
{
    uint8_t flags = ENTRY(eng, p->entry)->flags;
    uint8_t budget = VARS(eng)->budget;
    if (flags & 0xA0)
        budget = (uint8_t)(budget - (((flags & 0x80) || (ENTRY(eng, p->entry)->to & 0x01)) ? 2 : 1));
    if (add4)
        budget = (uint8_t)(budget + 4);
    if (!(budget & 0x80))
        return ply_1799(PSION_SEARCH(eng), p);
    enum ply_decision d;
    ply_decide(PSION_SEARCH(eng), 0x1824, p, &d);
    return d;
}

/* The evaluation after the move at `entry` (2974), its results into p. */
static void evaluate_move(struct psion_searcher *eng, uint16_t entry, struct ply_eval *p)
{
    struct eval e;
    evaluation(PSION_SEARCH(eng), entry, &e);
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
static enum ply_decision ply_step(struct psion_searcher *eng, uint16_t at, uint16_t entry,
                                  struct ply_eval *p)
{
    switch (at) {
    case 0x1633: case 0x1821: case 0x186D: case 0x1895: case 0x18DA:
    case 0x18FC: case 0x1919: case 0x1934: case 0x175A: case 0x1778:
    case 0x1796:
        evaluate_move(PSION_SEARCH(eng), entry, p);
        at = (uint16_t)(at + 3);
        break;
    }
    switch (at) {
    case 0x175D:
        return ply_budget(PSION_SEARCH(eng), p, 1);
    case 0x177B:
        return ply_budget(PSION_SEARCH(eng), p, 0);
    case 0x1799:
        return ply_1799(PSION_SEARCH(eng), p);
    }
    enum ply_decision d;
    if (!ply_decide(PSION_SEARCH(eng), at, p, &d))
        /* The routines of the iterations of the even steps (1706..1757,
         * 163A), which the UCI program's levels never use: they have a
         * move loop of their own, with Lang's frames on the machine
         * stack. */
        psion_fault(at, "search: the even steps' per-ply routines are not supported");
    return d;
}

/* The phase of a ply's moves, in the fourth byte of its list's head:
 * the recapture being tried (then the killer), the killer (then the
 * recapture), or the moves (generated, after these two). */
enum { TRY_RECAPTURE = 1, TRY_KILLER = 2, TRY_MOVES = 3 };

/* 127F..12C5: at the root, before each move: whether the search stops
 * for the time. Only in the adapter's search (5A6B bit 7), not at
 * Psion's level 0Dh nor at a step with bit 7 (5A67): when the search's
 * time has reached 11/8 of the normal time for the move, the root's score
 * is not at the window's lower bound (failing low) and is less than 12
 * below the score the iteration started from. */
static int root_time_up(struct psion_searcher *eng)
{
    if (STATE(eng)->step & 0x80)
        return 0;
    if (GAME(eng)->level == 0x0D)
        return 0;
    if (!(STATE(eng)->own_search & 0x80))
        return 0;
    uint16_t normal = STATE(eng)->time_normal;
    if ((uint16_t)(normal + 3 * (normal >> 3)) > STATE(eng)->search_time)
        return 0;
    uint16_t score = SCORE(eng);
    if (score == VARS(eng)->window_low)
        return 0;
    return (uint16_t)(score + 0x0C) > STATE(eng)->last_score;
}

/* 155F..15CA: under threat (5A71 bit 2), beyond the step's plies, only
 * the moves that may matter are searched: the special moves (bit 0 of the
 * to square), those with bit 5 of the entry's flags, and those that may
 * give check to the king at 67DE (675E when 5A72 bit 7 is set): the to
 * square on a line with it (the table at 055D, by the squares'
 * difference: the directions, and the step before it), the moving piece
 * (the board at 5B00, at the from square) able to move along it, and for
 * a slider the squares between empty. */
static int matters_under_threat(struct psion_searcher *eng, uint16_t move, uint16_t entry)
{
    uint8_t to = (uint8_t)move, from = (uint8_t)(move >> 8);
    if (to & 0x01)
        return 1;
    if (ENTRY(eng, entry)->flags & 0x20)
        return 1;
    uint8_t king = (uint8_t)SQUARE_OF(eng, !(PSTATE(eng)->side & 0x80), 15);
    uint16_t line = (uint16_t)(0x055D + king - to);
    uint8_t dirs = data8(line);
    if (dirs == 0)
        return 0;
    int8_t step = (int8_t)data8((uint16_t)(line - 1));
    uint8_t piece = CELL(eng, from & 0xEE).piece;
    if (piece & 0x12) {
        /* a slider */
        if ((piece & 0x12 & dirs) == 0)
            return 0;
        int sq = to;
        for (;;) {
            sq += step;
            if ((uint8_t)sq == king)
                return 1;
            if (CELL(eng, sq).piece)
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

/* 1267: the iteration's search, from the root's moves (the list down
 * from `at`), by the per-ply routines (docs/porting/stack.md, pattern 4). The
 * values the code keeps, by name (Lang's registers):
 *   at     the move's entry in the ply's list (SI)
 *   ply    the ply (7076; AX)
 *   phase  the ply's phase, from its list's head (AL)
 *   made   make's result (BP): 0 illegal, negative a move back
 *   tried  what make and unmake leave in BX, compared with the killer
 *          and the recapture as the move tried before (13AC, 136C)
 *   score  the score of the ply below (BP)
 *   bound  the bound of the ply below (DX at 12E3)
 * Returns ITERATION_DONE (the iteration done, or
 * the time up) or ITERATION_FAILED_HIGH (1147: a root move failed high,
 * *failed its entry). */
enum iteration { ITERATION_DONE, ITERATION_FAILED_HIGH };

static enum iteration iteration_search(struct psion_engine *eng, uint16_t at, uint16_t *failed)
{
    enum ply_decision decision = PLY_DONE;
    struct ply_eval eval = { 0, 0, 0, 0, 0, 0 };
    uint16_t ply = 0, made = 0, tried = 0, score = 0, bound = 0;
    uint8_t phase = 0;
    goto L_1267;
L_1247:
    /* A repetition (41B5): the move unmade, scored as a draw (143B). */
    tried = unmake_move(PSION_SEARCH(eng));
    ply = PLY2(eng);
    goto L_143B;
L_1255:
    /* A move back (make's result negative: it takes back the side's
     * move two plies before): skipped (unmade) when the ply's bound
     * (704C + ply) is negative. */
    if (!(BOUND(eng, PLY2(eng) + 2) & 0x8000))
        goto L_1276;
    tried = unmake_move(PSION_SEARCH(eng));
L_1264:
    at = (uint16_t)(at - 4);
L_1267: {
    /* The next move of the ply (its list down from at, to a 0), made
     * (1C5C; 0: illegal). */
    uint16_t move = entry_move(eng, at);
    if (move == 0)
        goto L_1469;
    made = make_move(PSION_SEARCH(eng), at, move, &tried);
    if (made == 0)
        goto L_1264;
    if (made & 0x8000)
        goto L_1255;
}
L_1276:
    if (psion_repeats(eng))
        goto L_1247;
    ply = PLY2(eng);
    if (lo(ply) != 2)
        goto L_12D9;
    /* At the root: the move not marked; whether the time is up (the
     * calls of 0AFD there are a bare ret). */
    ENTRY(eng, at)->flags = ENTRY(eng, at)->flags & 0xFB;
    if (!root_time_up(PSION_SEARCH(eng)))
        goto L_12D6;
    tried = unmake_move(PSION_SEARCH(eng));
    return ITERATION_DONE;              /* the time is up */
L_12CC:
    /* A mate in fewer plies found already (12E3; ply the one below):
     * the move unmade, back up a ply. */
    tried = unmake_move(PSION_SEARCH(eng));
    ply = with_lo(ply, (uint8_t)(lo(ply) - 4));
    goto L_14D2;
L_12D6:
    keep_lines(PSION_SEARCH(eng), at);
    ply = 2;
L_12D9:
    /* The ply's bounds: the one two plies up (704A + ply) as the next
     * ply's. */
    bound = BOUND(eng, ply);
    BOUND(eng, ply + 4) = bound;
L_12E3: {
    /* Go down a ply, after the move at `at`: a mate in fewer plies
     * already (the bound and the new ply beyond FFFFh): unmade, back up
     * (12CC). */
    uint16_t next = (uint16_t)(ply + 2);
    if ((uint32_t)bound + next > 0xFFFF) {
        ply = next;
        goto L_12CC;
    }
    PSTATE(eng)->side = (uint8_t)(PSTATE(eng)->side ^ 0x80);
    STATE(eng)->move_back = 0;
    /* 12F4: the frame: the budget, the place in the list, the parent's
     * move; the move (its word and its flags) into 5A6E, 5A70. */
    uint16_t move = entry_move(eng, at), flags = entry_info(eng, at);
    if (eng->sr.nframes >= MAX_FRAMES)
        psion_fault(0x12F4, "search: too many plies");
    eng->sr.frames[eng->sr.nframes].budget = (uint16_t)(VARS(eng)->budget | VARS(eng)->unused_714d << 8);
    eng->sr.frames[eng->sr.nframes].next = at;
    eng->sr.frames[eng->sr.nframes].move[0] = emove(&STATE(eng)->last);
    eng->sr.frames[eng->sr.nframes].move[1] = (uint16_t)(STATE(eng)->last.target | STATE(eng)->last.flags << 8);
    eng->sr.nframes++;
    set_emove(&STATE(eng)->last, (uint16_t)(move));
    STATE(eng)->last.target = (uint8_t)flags;
    STATE(eng)->last.flags = (uint8_t)(flags >> 8);
    /* The depth budget: one less, two for some moves (A0h: for a check,
     * or a special move). */
    if (flags & 0xA000)
        VARS(eng)->budget = (uint8_t)((uint8_t)(VARS(eng)->budget - (((flags & 0x8000) || (move & 1)) ? 2 : 1)));
    /* 131C: the new ply: its list below the parent's (7078 + ply: its
     * start, 14h below), empty. */
    set_ply(PSION_SEARCH(eng), (uint8_t)next);
    uint16_t list = (uint16_t)(LIST_BASE(eng, next) - 4);
    LIST_BASE(eng, next + 2) = (uint16_t)(list - 0x14);
    set_entry_move(eng, list - 4, 0);
    set_entry_move(eng, list + 4, 0);
    at = list;
    tried = 0;
    /* The first moves to try: */
    if (flags & 0x01)
        goto L_13A8;                    /* the killer */
    if (flags & 0x8000)
        goto L_1350;                    /* in check: the replies */
    if (flags & 0x10) {
        ENTRY(eng, at)->flags = TRY_RECAPTURE;
        goto L_136C;                    /* the recapture */
    }
    ENTRY(eng, at)->flags = TRY_KILLER;
    goto L_13AC;
}
L_1350: {
    /* The parent's move gives check: a reply (206B, from 5A6E) first;
     * none: the ply is done (mate). */
    ENTRY(eng, at)->flags = TRY_MOVES;
    uint16_t reply = check_reply(PSION_SEARCH(eng), V_LAST_MOVE);
    if (!reply)
        goto L_1470;
    set_entry_move(eng, at, reply);
    made = make_move(PSION_SEARCH(eng), at, reply, &tried);
    goto L_13C5;
}
L_1368:
    ENTRY(eng, at)->flags = TRY_MOVES;
L_136C: {
    /* The recapture: of the piece the parent's move moved (its to
     * square, 5A70), if 1B46 finds it attacked (by the piece on `slot`),
     * unless it was the move tried before. */
    uint16_t sq = STATE(eng)->last.target & 0xEE;
    struct walk w = { 0 };
    if (!attacked_square(PSION_POS(eng), sq, &w))
        goto L_13EB;
    uint16_t move = (uint16_t)(w.slot << 8 | (uint8_t)(sq + 1));
    if (move == tried)
        goto L_13EB;
    set_entry_move(eng, at, move);
    made = make_move(PSION_SEARCH(eng), at, move, &tried);
    if (made != 0)
        goto L_13C5;
}
L_138C:
    /* The move tried (illegal, or searched): the next one. */
    phase = ENTRY(eng, at)->flags;
    at = (uint16_t)(at - 4);
    set_entry_move(eng, at - 4, 0);
    goto L_139C;
L_1399:
    phase = ENTRY(eng, at)->flags;
L_139C:
    /* By the ply's phase (the list's fourth byte): */
    switch (phase & 0x03) {
    case TRY_RECAPTURE:
        goto L_13A8;                    /* then the killer */
    case TRY_KILLER:
        goto L_1368;                    /* then the recapture */
    default:
        goto L_13EB;                    /* then the moves */
    }
L_13A8:
    ENTRY(eng, at)->flags = TRY_MOVES;
L_13AC: {
    /* The ply's killer (6FFE + ply), unless it was the move tried
     * before, if it can be played (1A51). */
    uint16_t killer = KILLER(eng, PLY2(eng));
    if (killer == tried)
        goto L_13EB;
    if (!move_possible(PSION_SEARCH(eng), killer))
        goto L_1399;
    set_entry_move(eng, at, killer);
    made = make_move(PSION_SEARCH(eng), at, killer, &tried);
    if (made == 0)
        goto L_138C;
}
L_13C5:
    /* A move made: beyond the step's plies (5A66) on at 1511; else the
     * ply's routine (5A92 + ply). */
    if (PLY2(eng) > STATE(eng)->sorted_plies)
        goto L_1511;
    {
        struct ply_eval p;
        decision = ply_step(PSION_SEARCH(eng), PLY_ROUTINE(eng, PLY2(eng)), at, &p);
    }
    if (decision == PLY_MATE_ROOT || decision == PLY_MATE)
        goto L_mate;
    if (decision == PLY_DONE)
        goto L_13E6;
    if (decision == PLY_CUTOFF)
        goto L_14C7;
    goto L_1276;
L_13E6:
    tried = unmake_move(PSION_SEARCH(eng));
    goto L_138C;
L_13EB: {
    /* The ply's moves: generated (30B4) but for the two tried before
     * (the list's [at+4] and [at+8]: the killer last), then searched one
     * ply deeper by the sub-search at the plies of the step (5A66), or
     * one by one. */
    KEYBOARD(at);
    uint16_t skip1 = 0, skip2 = entry_move(eng, at + 4);
    if (skip2 != 0) {
        skip1 = entry_move(eng, at + 8);
        if (!(skip2 & 0x01))
            xchg(&skip1, &skip2);
    }
    at = gen_moves_except(PSION_SEARCH(eng), skip1, skip2);
    if (PLY2(eng) > STATE(eng)->sorted_plies)
        goto L_14FE;
    uint16_t best, cut;
    if (subsearch(PSION_SEARCH(eng), at, &best, &cut) == SUB_CUTOFF) {
        at = cut;
        goto L_14CA;
    }
    if (best == 0)
        goto L_1470;
    goto L_1264;
}
L_1416:
    /* Back at a ply whose first moves were being tried (its phase, from
     * 1469): on with the next. */
    if (phase == TRY_MOVES)
        goto L_13EB;
    tried = entry_move(eng, at + 4);
    set_entry_move(eng, at - 4, 0);
    if (phase == TRY_RECAPTURE)
        goto L_13A8;
    goto L_1368;
L_142A: {
    /* No legal move at the ply below: a mate if the move there gave
     * check (the score the ply, the distance), unless marked (its score
     * kept, 14A2); a draw if not, unless marked. */
    STATE(eng)->move_back = (uint8_t)(lo(ply));
    uint8_t f = ENTRY(eng, at)->flags & 0x84;
    if (f == 0x80) {
        score = ply;
        goto L_1444;
    }
    if (f != 0)
        goto L_14A2;
}
L_143B:
    /* A draw (a repetition too, 1247): 8003h, or minus that, by the
     * ply's parity. */
    score = (ply & 0x02) ? 0x8003 : (uint16_t)-0x8003;
L_1444:
    /* No line from the ply (70A2 + 9 * ply), at the plies below 10h. */
    if (lo(ply) < 0x10)
        LINE(eng, ply + 2)[0] = 0;
    goto L_14A4;
L_145C:
    /* Back at the root: the iteration is done. */
    keep_line(PSION_SEARCH(eng), at);
    set_ply(PSION_SEARCH(eng), 2);
    return ITERATION_DONE;
L_1466:
    *failed = at;
    return ITERATION_FAILED_HIGH;       /* a root move failed high */
L_1469:
    /* The ply's list is used up: the next phase, if its first moves were
     * being tried (1416). */
    phase = ENTRY(eng, at + 4)->flags & 0x03;
    if (phase != 0)
        goto L_1416;
L_1470:
    /* The ply's moves are done: back up (from the root: the iteration
     * is done). */
    set_ply(PSION_SEARCH(eng), (uint8_t)(PLY2(eng) - 2));
    if (PLY2(eng) == 0)
        goto L_145C;
    at = pop_frame(PSION_SEARCH(eng), 0x1487);
    PSTATE(eng)->side = (uint8_t)(PSTATE(eng)->side ^ 0x80);
    if (STATE(eng)->time_up)
        goto L_1470;                    /* MOVE-NOW: all the way up */
    ply = PLY2(eng);
    if (STATE(eng)->move_back == 0)
        goto L_142A;
L_14A2:
    score = BOUND(eng, ply + 4);
L_14A4: {
    /* The score of the ply below (for its side; the ply's bounds at
     * 704A + ply and 704C + ply): at or below the first a cutoff;
     * negated, above the second a new best for the ply, and its line
     * (15CE): at the root, a new best root move. */
    if (score <= BOUND(eng, ply))
        goto L_14CD;
    score = (uint16_t)-score;
    if (score <= BOUND(eng, ply + 2))
        goto L_14EF;
    BOUND(eng, ply + 2) = score;
    store_line(PSION_SEARCH(eng), ply, at);
    if (lo(ply) != 2)
        goto L_14EF;
}
L_14BA:
    /* A new best root move: shown (0AEF), first in the list (11A6). */
    show_search_line(eng);
    if (best_first(PSION_SEARCH(eng), at))
        goto L_145C;
    ply = 2;
    goto L_14EF;
L_14C7:
    tried = unmake_move(PSION_SEARCH(eng));
L_14CA:
    /* A cutoff: the move kept (15FF, the killer), back up a ply (from
     * the root: a fail high, 1466). */
    ply = PLY2(eng);
L_14CD:
    store_move(PSION_SEARCH(eng), ply, at);
    ply = with_lo(ply, (uint8_t)(lo(ply) - 2));
L_14D2:
    if (lo(ply) == 0)
        goto L_1466;
    set_ply(PSION_SEARCH(eng), lo(ply));
    at = pop_frame(PSION_SEARCH(eng), 0x14E7);
    PSTATE(eng)->side = (uint8_t)(PSTATE(eng)->side ^ 0x80);
    ply = PLY2(eng);
L_14EF:
    /* The ply's next move: by the sub-search's list (1264) at the step's
     * plies, else one by one (14FE). */
    if (lo(ply) > STATE(eng)->sorted_plies)
        goto L_14FE;
    goto L_1264;
L_14FB:
    tried = unmake_move(PSION_SEARCH(eng));
L_14FE: {
    /* Beyond the step's plies: the moves one by one, from the list down
     * (to a 0), made (1C5C), under threat only those that may matter. */
    at = (uint16_t)(at - 4);
    uint16_t move = entry_move(eng, at);
    if (move == 0)
        goto L_1469;
    if ((STATE(eng)->last.flags & 0x04) && !matters_under_threat(PSION_SEARCH(eng), move, at))
        goto L_14FE;
    made = make_move(PSION_SEARCH(eng), at, move, &tried);
}
L_1511:
    /* The move made (0 illegal, negative a move back): the ply's routine
     * (5A92 + ply) decides; deeper: down a ply (12E3), with the bound
     * the routine gives. */
    if (made == 0)
        goto L_14FE;
    if (made & 0x8000)
        goto L_1530;
    decision = ply_step(PSION_SEARCH(eng), PLY_ROUTINE(eng, PLY2(eng)), at, &eval);
L_1520:
    if (decision == PLY_MATE_ROOT || decision == PLY_MATE)
        goto L_mate;
    if (decision == PLY_DONE)
        goto L_14FB;
    if (decision == PLY_CUTOFF)
        goto L_14C7;
    /* Deeper: the bound below the next ply (the routine's ply's bound,
     * at bound_at + 2), and down. */
    ply = PLY2(eng);
    bound = eval.bound;
    BOUND(eng, eval.bound_p2 + 2) = bound;
    goto L_12E3;
L_mate:
    /* A mate (1799, 173B): the move unmade; at the root a new best
     * move, else the ply is done (the list from the move before). */
    tried = unmake_move(PSION_SEARCH(eng));
    if (decision == PLY_MATE_ROOT)
        goto L_14BA;
    at = (uint16_t)(at - 4);
    goto L_1470;
L_1530:
    /* A move back: skipped when the ply's bound is negative (as 1255),
     * a draw if it repeats (1247); else evaluated (a score at or above
     * even taken as even, 8000h) and the ply's routine at its entry + 3. */
    if (BOUND(eng, PLY2(eng) + 2) & 0x8000)
        goto L_14FB;
    if (psion_repeats(eng))
        goto L_1247;
    evaluate_move(PSION_SEARCH(eng), at, &eval);
    if (eval.score & 0x8000) {
        eval.score = 0x8000;
        eval.before = 0x8000;
    }
    /* (Lang's DI, the routine's "score with the threats", is the table's
     * address here.) */
    eval.threats = (uint16_t)(ROUTINES_AT + PLY2(eng));      /* Lang's DI */
    decision = ply_step(PSION_SEARCH(eng), (uint16_t)(PLY_ROUTINE(eng, PLY2(eng)) + 3), at, &eval);
    goto L_1520;
}

/* 0FFD: the search of the game loop's move (called at 244A): the set-up
 * (3679), the root moves generated and scored (0D8C; with 5A6B bit 7
 * set, also 3407 and the move list at 7C78 when there is one), the
 * book (4249), then the iterations (0EB1 the time, 0F46 the step, 195B
 * the per-ply table, 0FD8 the window, 1267 the search) until the step,
 * the clock or the result says stop. Returns 1 (10DE: AX = 1, ZF clear)
 * with *entry the move's entry (SI), or 0 (ZF set): no legal move (0D8C),
 * or after an iteration of the even steps (10E7). */
int search_driver(struct psion_engine *eng, uint16_t *entry)
{
    uint16_t si;                        /* Lang's SI: the list's top, then
                                           the move chosen */
    uint16_t root;                      /* the root's first move */
    uint16_t score;                     /* the root's score */
    eng->sr.nframes = 0;
    setup_evaluation(PSION_SEARCH(eng));
    if (!(STATE(eng)->own_search & 0x80)) {
        si = gen_moves_except(PSION_SEARCH(eng), 0, 0);
        goto L_103B;
    }
    /* With the adapter's search (5A6B bit 7): the moves generated; when
     * the table at 7C78 holds a move list (7E74 not FFFF), it is taken
     * (over the 200h bytes below the list's end) and its first move
     * evaluated. */
    VARS(eng)->shown_line[0] = 0;
    if (!setup_board(eng))
        psion_fault(0x100C, "the position cannot be set up");
    si = gen_moves_except(PSION_SEARCH(eng), 0, 0);
    if (psion_kept(eng)[KEPT_MARK] == 0xFFFF)
        goto L_103B;
    {
        const uint16_t list = si;
        for (unsigned k = 0; k < 0x200; k += 2)
            set_ml16(PSION_SEARCH(eng), (uint16_t)(list - 0x200 + k), psion_kept(eng)[k / 2]);
        uint16_t first = (uint16_t)(list - 4), tried;
        struct ply_eval e;
        make_move(PSION_SEARCH(eng), first, entry_move(eng, first), &tried);
        evaluate_move(PSION_SEARCH(eng), first, &e);
        unmake_move(PSION_SEARCH(eng));
        score = e.score;
        goto L_1041;
    }
L_103B: {
        /* 0D8C: 0D92 for the root */
        PLY_ROUTINE(eng, 2) = 0x1633;
        uint16_t best, cut;
        if (subsearch(PSION_SEARCH(eng), si, &best, &cut) == SUB_CUTOFF)
            psion_fault(0x103E, "a cutoff at the root");
        if (best == 0)
            return 0;                   /* no legal move */
        score = best;
    }
L_1041:
    /* The root's score as the iteration's start; the clock and MOVE-NOW
     * cleared, no line (70A2); the book (4249, SI the list's end). */
    SCORE(eng) = score;
    STATE(eng)->last_score = (uint16_t)(score);
    STATE(eng)->time_up = 0;
    set_search_time(PSION_SEARCH(eng), 0);
    VARS(eng)->pondered = 0;
    LINE(eng, 2)[0] = 0;
    LINE(eng, 2)[1] = 0;
    {
        int book = book_move(eng, si);
        root = (uint16_t)(si - 4);
        si = root;
        if (book)
            goto L_1141;                /* a book move */
    }
    /* The root moves' table at 6E00 (for each move: its word, a 0, then
     * 8 bytes; 2Ah moves), from the list down. */
    for (int k = 0; k < ROOT_ROWS; k++) {
        ROOTS(eng, 6 * k) = entry_move(eng, root - 4 * k);
        ROOTS(eng, 6 * k + 1) = 0;
    }
    psion_time_for_move(eng, root);
L_107E:
    /* The next iteration: its step (0F46; none: the end), the per-ply
     * table (195B), the window (0FD8). */
    if (!psion_next_iteration(eng))
        goto L_10C7;
    ply_schedule(PSION_SEARCH(eng));
    psion_iteration_window(eng);
L_1089:
    {
        uint16_t failed;
        enum iteration res = iteration_search(eng, root, &failed);
        si = root;
        if (res == ITERATION_FAILED_HIGH) {
            /* A root move failed high (from 1466): it goes first, and
             * the iteration is searched again with the window from the
             * new score. (The call of 0AFD at 1163 is a bare ret.) */
            best_first(PSION_SEARCH(eng), failed);
            set_window_high(PSION_SEARCH(eng), 0);
            SCORE(eng) = VARS(eng)->window_low;
            goto L_1089;
        }
    }
    {
        /* 108E: what the iteration found: the score; stop at a mate (the
         * score's high byte FFh or 0), after an iteration of the even
         * steps (10E7), at MOVE-NOW, or with one move only; a score at
         * the window's lower bound (failing low): searched again with
         * the window from 0 (1125). */
        score = SCORE(eng);
        STATE(eng)->last_score = (uint16_t)(score);
        if ((score >> 8) == 0xFF)
            goto L_10C7;
        if ((STATE(eng)->step & 0x03) == 0)
            goto L_10E7;
        if ((score >> 8) == 0)
            goto L_10C7;
        if (STATE(eng)->time_up)
            goto L_10C7;
        if (VARS(eng)->window_low == score) {
            set_window_low(PSION_SEARCH(eng), 0);
            SCORE(eng) = 0;
            goto L_1089;
        }
        if (entry_move(eng, root - 4) == 0)
            goto L_10C7;
        /* Level 0: a random move (10EF); else on but at step 1Bh, unless
         * at level 0Dh. */
        uint8_t level = GAME(eng)->level;
        if (level == 0)
            goto L_10EF;
        if (STATE(eng)->step != 0x1B)
            goto L_107E;
        if (level == 0x0D)
            goto L_107E;
    }
L_10C7:
    /* The end: the search's time into the clock account (7268, half of
     * it after MOVE-NOW); the history's next word 0. */
    if (STATE(eng)->own_search & 0x80) {
        uint16_t t = STATE(eng)->search_time;
        if (LOOPV(eng)->two_player)
            t >>= 1;
        GAME(eng)->time_used = (uint16_t)((uint16_t)(GAME(eng)->time_used + t));
    }
    HIST(eng, GAME(eng)->history_end) = 0;
    *entry = si;
    return 1;
L_10E7:
    HIST(eng, GAME(eng)->history_end) = 0;
    return 0;
L_10EF:
    /* Level 0: a random choice (4186) among the moves within reach of
     * the best (6, or 14 with 725E, the margin): the first move whose
     * score with the margin is below even and the random bits (714E)
     * clear, else the last; the best if its score is not below. */
    if (ENTRY(eng, root)->to & 0x01)
        goto L_10C7;
    {
        uint16_t at = root;
        for (;;) {
            psion_random_next(eng);
            uint16_t move = entry_move(eng, at), tried;
            if (move == 0) {
                at = (uint16_t)(at + 4);
                break;
            }
            struct ply_eval e;
            make_move(PSION_SEARCH(eng), at, move, &tried);
            evaluate_move(PSION_SEARCH(eng), at, &e);
            unmake_move(PSION_SEARCH(eng));
            uint8_t bits = GAME(eng)->easy ? 3 : 1;
            if (!((uint16_t)(e.score + (GAME(eng)->easy ? 14 : 6)) & 0x8000))
                goto L_1141;            /* the best (SI the root) */
            if (((uint8_t)VARS(eng)->random & bits) == 0)
                break;
            at = (uint16_t)(at - 4);
        }
        /* 1134: the move chosen goes first. */
        best_first(PSION_SEARCH(eng), at);
        LINE(eng, 2)[1] = 0;
        VARS(eng)->shown_line[0] = 0;
        si = at;
    }
L_1141:
    search_keyboard();
    goto L_10C7;
}
