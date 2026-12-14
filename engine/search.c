/* Richard Lang's search (Psion Chess 2.13, 0259:0D92..0E83, 0FFD..1165,
 * 1244..15CD, 1731..17BB), rewritten by hand from the lifted code
 * (engine/lifted.c). See docs/stack.md, pattern 4.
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
 * a C array (docs/stack.md). It calls make, unmake, the move generator
 * and the per-ply routines as C; the evaluation through its entry (with
 * Lang's registers: checked at each call). The board's set-up (3407), the
 * book (4249), the keyboard (0632) and the display (0AEF) are C too.
 * Lang's registers remain at the driver's entry and return (the game
 * loop's call at 244A), in the register versions it calls (3679, 30B0,
 * 0D92), and in the adapters of 0D92 and 1267 for the lifted code. The
 * search is not checked call by call (its calls reach the clock and the
 * keyboard): tests/handdiff.sh compares whole recorded searches, make by
 * make, with the lifted code.
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

#define RB(a) psion_rb((uint16_t)(a))
#define RW(a) psion_rw((uint16_t)(a))
#define WB(a, v) psion_wb((uint16_t)(a), (uint8_t)(v))
#define WW(a, v) psion_ww((uint16_t)(a), (uint16_t)(v))

/* A word in the move lists or, for a short list, at the sorted list's
 * end (03E0..: the end of the list is where the sorted moves ended). */
static void put16(uint16_t a, uint16_t v)
{
    if (a >= 0x7B00)
        set_ml16(a, v);
    else
        set_mem16(a, v);
}

#define EVEN(x) (psion_parity[(uint8_t)(x)])

static void flags16(struct psion_regs *r, uint16_t res, int cf)
{
    r->cf = (uint8_t)cf;
    r->zf = res == 0;
    r->sf = (uint8_t)(res >> 15);
    r->pf = EVEN(res);
}
/* The sub-search's list at 03E0: the moves sent deeper, 4 bytes each
 * (the score, the move's entry), the best first, ten at most; the word
 * at 03DC above it stops the sort. */
#define SUB_LIST     0x03E0
#define SUB_LIST_END 0x0408
#define SUB_MOVES    10

static enum ply_decision ply_step(uint16_t stack, uint16_t at, uint16_t entry,
                                  struct ply_eval *p);

/* 0D92: the moves of the ply, its list down from `list`, each made and
 * given to the ply's routine; those it sends deeper sorted by their score
 * (8 more for a special move or a check) into the list at 03E0, the best
 * ten put on top of the move list. The others are marked 1 (done).
 * Returns SUB_CUTOFF (*cut the move's entry: the caller's cutoff, 14CA),
 * else the best score sent deeper (0: none). Lang's SP at `stack`. */
enum { SUB_DONE, SUB_CUTOFF };

static int subsearch(uint16_t list, uint16_t stack, uint16_t *best, uint16_t *cut)
{
    uint16_t end = SUB_LIST;            /* the end of the sorted list */
    uint16_t at = list;
    for (;;) {
        /* 0DAA: the next move, made */
        at = (uint16_t)(at - 4);
        uint16_t move = ENTRY(at)->move, tried;
        if (move == 0)
            break;
        if (make_move(at, move, &tried) == 0) {
            ENTRY(at)->move = 1;        /* 0DA7: illegal */
            continue;
        }
        struct ply_eval p;
        enum ply_decision d = ply_step(stack, PLY_ROUTINE(PLY2), at, &p);
        if (d == PLY_MATE_ROOT || d == PLY_MATE)
            psion_fault(0x0DC0, "sub-search: a mate exit of the ply's routine");
        unmake_move();
        if (d == PLY_DONE) {
            ENTRY(at)->move = 1;        /* 0DA2: done with it */
            continue;
        }
        if (d == PLY_CUTOFF) {
            *cut = at;                  /* 0D99: the caller's cutoff */
            return SUB_CUTOFF;
        }
        /* Deeper: into the sorted list by its score; when the list is
         * full, only if better than its last. */
        uint16_t score = p.score;
        if ((ENTRY(at)->to & 0x01) || (ENTRY(at)->flags & 0x80))
            score = (uint16_t)(score + 8);
        uint16_t to;
        if (end == SUB_LIST_END) {
            to = (uint16_t)(end - 4);
            if (score <= mem16(to))
                continue;
        } else {
            to = end;
            end = (uint16_t)(end + 4);
        }
        /* 0DE7: the worse ones down */
        while (score > mem16(to - 4)) {
            set_mem16(to, mem16(to - 4));
            set_mem16(to + 2, mem16(to - 2));
            to = (uint16_t)(to - 4);
        }
        set_mem16(to, score);
        set_mem16(to + 2, at);
    }
    /* 0E07: the end of the move list */
    if (end == SUB_LIST) {
        *best = 0;                      /* 0E80: none went deeper */
        return SUB_DONE;
    }
    *best = mem16(SUB_LIST);
    /* 0E17: the sorted list's moves in place of their scores and
     * entries, each marked 1 in the move list. */
    uint16_t sorted = SUB_LIST;
    int n = 0;
    while (n < SUB_MOVES && sorted != end) {
        uint16_t e = mem16(sorted + 2);
        set_mem16(sorted, ml16(e));
        set_mem16(sorted + 2, ml16(e + 2));
        set_ml16(e, 1);
        sorted = (uint16_t)(sorted + 4);
        n++;
    }
    uint16_t to = sorted;
    if (n == SUB_MOVES) {
        /* 0E25: the move list's top ten places freed: the moves there
         * not marked go down into the marked places below them, then the
         * rest of the list closes up over the marked ones. */
        uint16_t from = list;
        to = (uint16_t)(list - 0x2C);
        for (int k = 0; k < SUB_MOVES; k++) {
            from = (uint16_t)(from - 4);
            uint16_t m = ml16(from);
            if (m == 1)
                continue;
            while (ml16(to) != 1)
                to = (uint16_t)(to - 4);
            set_ml16(to, m);
            set_ml16(to + 2, ml16(from + 2));
            to = (uint16_t)(to - 4);
        }
        /* 0E4B */
        from = (uint16_t)(to + 4);
        for (;;) {
            from = (uint16_t)(from - 4);
            uint16_t m = ml16(from);
            if (m == 1)
                continue;
            if (m == 0)
                break;
            set_ml16(to, m);
            set_ml16(to + 2, ml16(from + 2));
            to = (uint16_t)(to - 4);
        }
    }
    /* 0E64: the end of the list, then the sorted moves on top of it. */
    put16(to, 0);
    put16((uint16_t)(to + 2), 0);
    for (int k = 0; k < SUB_MOVES; k++) {
        set_ml16(list - 4 - 4 * k, mem16(SUB_LIST + 4 * k));
        set_ml16(list - 2 - 4 * k, mem16(SUB_LIST + 2 + 4 * k));
    }
    return SUB_DONE;
}

/* 0D92 with Lang's registers (only the lifted 1267 calls it) */
uint32_t psion_subsearch(struct psion_regs *r)
{
    uint16_t best, cut;
    if (subsearch(r->si, r->sp, &best, &cut) == SUB_CUTOFF) {
        r->si = cut;
        return HAND_JUMP | 0x14CA;
    }
    r->bp = best;
    flags16(r, best, 0);
    return HAND_RET;
}

static uint8_t lo(uint16_t x) { return (uint8_t)x; }
static uint16_t with_lo(uint16_t x, uint8_t v) { return (uint16_t)((x & 0xFF00) | v); }

static void xchg(uint16_t *a, uint16_t *b)
{
    uint16_t t = *a;
    *a = *b;
    *b = t;
}

/* A near call that may end elsewhere (a per-ply routine's non-local
 * exit, after which the lifted code has gone on): then pass it up. */
#define CALL(entry, ret) do { \
        uint32_t res_ = psion_lifted_call_res((uint16_t)(entry), (ret), r); \
        if (res_ != (ret)) \
            return res_; \
    } while (0)

/* The keyboard poll of the search (0632, engine/game.c), with Lang's
 * registers in r as they were there (SI the move's entry, SP), for the
 * adapter's poll. */
#define KEYBOARD(at) do { \
        r->si = (at); \
        r->sp = stack; \
        r->df = 0; \
        search_keyboard(r); \
    } while (0)

/* The frames of the search (docs/stack.md, pattern 4; Lang kept them on
 * the machine stack, four words above the undo block of each move): for
 * each ply below the root, what going down saved: the depth budget
 * (714C), the place in the parent's move list, and the parent's move
 * being searched (5A6E, 5A70). */
#define MAX_FRAMES 128
static struct frame {
    uint16_t budget, next, move[2];
} frames[MAX_FRAMES];
static int nframes;

void psion_search_reset(void)
{
    nframes = 0;
}

/* 1470, 14DA: back up a ply: the frame restored, the parent's move
 * unmade (and the side to move changed back by the caller). Returns the
 * place in the parent's move list. */
static uint16_t pop_frame(uint16_t at)
{
    if (nframes <= 0)
        psion_fault(at, "search: no frame to back up to");
    const struct frame *f = &frames[--nframes];
    STATE->last_move = (uint16_t)(f->move[0]);
    set_var16(V_LAST_MOVE + 2, f->move[1]);
    set_var16(V_BUDGET, f->budget);
    unmake_move();
    return f->next;
}

/* The per-ply routines that can end the search of a ply (175A, 1778,
 * 1796; 1731..1757, 1799..17BB). 1799: a score beyond the bound below
 * is a cutoff (1754); else, for a check (bits C0h of the move's fourth
 * byte, 80h), whether the side in check has a reply (206B): if not, a
 * mate: the bound and the line (17BC); the search unmakes the move and
 * goes on at 14BA (at the root) or at 1470 (below). Else 17BC, the new
 * bound, and the move is done. */
static enum ply_decision ply_1799(struct ply_eval *p)
{
    p->score = (uint16_t)-p->score;
    if (p->score <= p->bound)
        return PLY_CUTOFF;              /* 1754 */
    if ((ENTRY(p->entry)->flags & 0xC0) == 0x80) {
        /* A check (not a capture): has the other side a reply? */
        STATE->side = (uint8_t)((uint8_t)~STATE->side);
        uint16_t reply = check_reply(p->entry);
        STATE->side = (uint8_t)((uint8_t)~STATE->side);
        if (!reply) {
            /* 173B: no reply: mate. The bound from the ply (17BC
             * negates it: the mate's score). */
            uint16_t ply = PLY2;
            p->score = new_bound(ply, p->bound_at, p->entry);
            return (uint8_t)ply == 2 ? PLY_MATE_ROOT : PLY_MATE;
        }
    }
    p->score = new_bound(p->score, p->bound_at, p->entry);
    return PLY_DONE;
}

/* 175D, 177B: by the depth budget (714C): one less after the move, two
 * for a check or a special move (as going down, 12E3), and 4 more at
 * 175D: while it lasts 1799, else the quiescence (1824). */
static enum ply_decision ply_budget(struct ply_eval *p, int add4)
{
    uint8_t flags = ENTRY(p->entry)->flags;
    uint8_t budget = VARS->budget;
    if (flags & 0xA0)
        budget = (uint8_t)(budget - (((flags & 0x80) || (ENTRY(p->entry)->to & 0x01)) ? 2 : 1));
    if (add4)
        budget = (uint8_t)(budget + 4);
    if (!(budget & 0x80))
        return ply_1799(p);
    enum ply_decision d;
    ply_decide(0x1824, p, &d);
    return d;
}


/* The evaluation after the move at `entry` (2974), its results into p.
 * Through its entry with Lang's registers (SI the entry, SP the
 * search's): checked at each call against the lifted code. */
static void evaluate_move(uint16_t stack, uint16_t entry, struct ply_eval *p)
{
    struct psion_regs r = { 0 };
    r.si = entry;
    r.sp = stack;
    psion_lifted_call(0x2974, 0x1636, &r);
    p->entry = entry;
    p->score = r.bp;
    p->before = r.cx;
    p->threats = r.di;
    p->bound = r.dx;
    p->bound_at = r.bx;
}

/* The ply's routine `at` (the word at 5A92 + ply, or 3 more: the
 * evaluation done, in p) after the move at `entry`: its decision, and
 * the score as it leaves it in p. */
static enum ply_decision ply_step(uint16_t stack, uint16_t at, uint16_t entry,
                                  struct ply_eval *p)
{
    switch (at) {
    case 0x1633: case 0x1821: case 0x186D: case 0x1895: case 0x18DA:
    case 0x18FC: case 0x1919: case 0x1934: case 0x175A: case 0x1778:
    case 0x1796:
        evaluate_move(stack, entry, p);
        at = (uint16_t)(at + 3);
        break;
    }
    switch (at) {
    case 0x175D:
        return ply_budget(p, 1);
    case 0x177B:
        return ply_budget(p, 0);
    case 0x1799:
        return ply_1799(p);
    }
    enum ply_decision d;
    if (!ply_decide(at, p, &d))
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
static int root_time_up(void)
{
    if (STATE->step & 0x80)
        return 0;
    if (GAME->level == 0x0D)
        return 0;
    if (!(STATE->own_search & 0x80))
        return 0;
    uint16_t normal = STATE->time_normal;
    if ((uint16_t)(normal + 3 * (normal >> 3)) > STATE->search_time)
        return 0;
    uint16_t score = bound16(V_SCORE);
    if (score == VARS->window_low)
        return 0;
    return (uint16_t)(score + 0x0C) > STATE->last_score;
}

/* 155F..15CA: under threat (5A71 bit 2), beyond the step's plies, only
 * the moves that may matter are searched: the special moves (bit 0 of the
 * to square), those with bit 5 of the entry's flags, and those that may
 * give check to the king at 67DE (675E when 5A72 bit 7 is set): the to
 * square on a line with it (the table at 055D, by the squares'
 * difference: the directions, and the step before it), the moving piece
 * (the board at 5B00, at the from square) able to move along it, and for
 * a slider the squares between empty. */
static int matters_under_threat(uint16_t move, uint16_t entry)
{
    uint8_t to = (uint8_t)move, from = (uint8_t)(move >> 8);
    if (to & 0x01)
        return 1;
    if (ENTRY(entry)->flags & 0x20)
        return 1;
    uint8_t king = pos8((STATE->side & 0x80) ? 0x675E : 0x67DE);
    uint16_t line = (uint16_t)(0x055D + king - to);
    uint8_t dirs = data8(line);
    if (dirs == 0)
        return 0;
    int8_t step = (int8_t)data8((uint16_t)(line - 1));
    uint8_t piece = pos8((uint16_t)(0x5B00 | (from & 0xEE)));
    if (piece & 0x12) {
        /* a slider */
        if ((piece & 0x12 & dirs) == 0)
            return 0;
        uint16_t sq = (uint16_t)(0x5B00 | to);
        for (;;) {
            sq = (uint16_t)(sq + (uint16_t)(int16_t)step);
            if ((uint8_t)sq == king)
                return 1;
            if (pos8(sq))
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
 * from `at`), by the per-ply routines (docs/stack.md, pattern 4). The
 * values the code keeps, by name (Lang's registers):
 *   at     the move's entry in the ply's list (SI)
 *   ply    the ply (7076; AX)
 *   phase  the ply's phase, from its list's head (AL)
 *   made   make's result (BP): 0 illegal, negative a move back
 *   tried  what make and unmake leave in BX, compared with the killer
 *          and the recapture as the move tried before (13AC, 136C)
 *   score  the score of the ply below (BP)
 *   bound  the bound of the ply below (DX at 12E3)
 * r is only for the keyboard poll (the adapter's), Lang's SP at
 * `stack`. Returns HAND_RET (the iteration done, or the time up),
 * HAND_JUMP | 1147 (a root move failed high: *failed its entry), or
 * where the lifted code went on. */
static uint32_t iteration_search(struct psion_regs *r, uint16_t at, uint16_t *failed)
{
    const uint16_t stack = r->sp;
    enum ply_decision decision = PLY_DONE;
    struct ply_eval eval = { 0, 0, 0, 0, 0, 0 };
    uint16_t ply = 0, made = 0, tried = 0, score = 0, bound = 0;
    uint8_t phase = 0;
    goto L_1267;
L_1247:
    /* A repetition (41B5): the move unmade, scored as a draw (143B). */
    tried = unmake_move();
    ply = PLY2;
    goto L_143B;
L_1255:
    /* A move back (make's result negative: it takes back the side's
     * move two plies before): skipped (unmade) when the ply's bound
     * (704C + ply) is negative. */
    if (!(BOUND(PLY2 + 2) & 0x8000))
        goto L_1276;
    tried = unmake_move();
L_1264:
    at = (uint16_t)(at - 4);
L_1267: {
    /* The next move of the ply (its list down from at, to a 0), made
     * (1C5C; 0: illegal). */
    uint16_t move = ENTRY(at)->move;
    if (move == 0)
        goto L_1469;
    made = make_move(at, move, &tried);
    if (made == 0)
        goto L_1264;
    if (made & 0x8000)
        goto L_1255;
}
L_1276:
    if (psion_repeats())
        goto L_1247;
    ply = PLY2;
    if (lo(ply) != 2)
        goto L_12D9;
    /* At the root: the move not marked; whether the time is up (the
     * calls of 0AFD there are a bare ret). */
    set_ml8(at + 3, ml8(at + 3) & 0xFB);
    if (!root_time_up())
        goto L_12D6;
    tried = unmake_move();
    return HAND_RET;                    /* the time is up */
L_12CC:
    /* A mate in fewer plies found already (12E3; ply the one below):
     * the move unmade, back up a ply. */
    tried = unmake_move();
    ply = with_lo(ply, (uint8_t)(lo(ply) - 4));
    goto L_14D2;
L_12D6:
    keep_lines(at);
    ply = 2;
L_12D9:
    /* The ply's bounds: the one two plies up (704A + ply) as the next
     * ply's. */
    bound = BOUND(ply);
    BOUND(ply + 4) = bound;
L_12E3: {
    /* Go down a ply, after the move at `at`: a mate in fewer plies
     * already (the bound and the new ply beyond FFFFh): unmade, back up
     * (12CC). */
    uint16_t next = (uint16_t)(ply + 2);
    if ((uint32_t)bound + next > 0xFFFF) {
        ply = next;
        goto L_12CC;
    }
    STATE->side = (uint8_t)(STATE->side ^ 0x80);
    STATE->move_back = 0;
    /* 12F4: the frame: the budget, the place in the list, the parent's
     * move; the move (its word and its flags) into 5A6E, 5A70. */
    uint16_t move = ENTRY(at)->move, flags = ENTRY(at)->info;
    if (nframes >= MAX_FRAMES)
        psion_fault(0x12F4, "search: too many plies");
    frames[nframes].budget = var16(V_BUDGET);
    frames[nframes].next = at;
    frames[nframes].move[0] = STATE->last_move;
    frames[nframes].move[1] = var16(V_LAST_MOVE + 2);
    nframes++;
    STATE->last_move = (uint16_t)(move);
    set_var16(V_LAST_MOVE + 2, flags);
    /* The depth budget: one less, two for some moves (A0h: for a check,
     * or a special move). */
    if (flags & 0xA000)
        VARS->budget = (uint8_t)((uint8_t)(VARS->budget - (((flags & 0x8000) || (move & 1)) ? 2 : 1)));
    /* 131C: the new ply: its list below the parent's (7078 + ply: its
     * start, 14h below), empty. */
    set_ply((uint8_t)next);
    uint16_t list = (uint16_t)(LIST_BASE(next) - 4);
    LIST_BASE(next + 2) = (uint16_t)(list - 0x14);
    set_ml16((uint16_t)(list - 4), 0);
    set_ml16((uint16_t)(list + 4), 0);
    at = list;
    tried = 0;
    /* The first moves to try: */
    if (flags & 0x01)
        goto L_13A8;                    /* the killer */
    if (flags & 0x8000)
        goto L_1350;                    /* in check: the replies */
    if (flags & 0x10) {
        set_ml8(at + 3, TRY_RECAPTURE);
        goto L_136C;                    /* the recapture */
    }
    set_ml8(at + 3, TRY_KILLER);
    goto L_13AC;
}
L_1350: {
    /* The parent's move gives check: a reply (206B, from 5A6E) first;
     * none: the ply is done (mate). */
    set_ml8(at + 3, TRY_MOVES);
    uint16_t reply = check_reply(V_LAST_MOVE);
    if (!reply)
        goto L_1470;
    ENTRY(at)->move = reply;
    made = make_move(at, reply, &tried);
    goto L_13C5;
}
L_1368:
    set_ml8(at + 3, TRY_MOVES);
L_136C: {
    /* The recapture: of the piece the parent's move moved (its to
     * square, 5A70), if 1B46 finds it attacked (by the piece on `slot`),
     * unless it was the move tried before. */
    uint16_t sq = (uint16_t)(0x5B00 | (var8(V_LAST_MOVE + 2) & 0xEE));
    struct walk w = { 0 };
    if (!attacked_square(sq, &w))
        goto L_13EB;
    uint16_t move = (uint16_t)(w.slot << 8 | (uint8_t)(sq + 1));
    if (move == tried)
        goto L_13EB;
    ENTRY(at)->move = move;
    made = make_move(at, move, &tried);
    if (made != 0)
        goto L_13C5;
}
L_138C:
    /* The move tried (illegal, or searched): the next one. */
    phase = ml8(at + 3);
    at = (uint16_t)(at - 4);
    set_ml16(at - 4, 0);
    goto L_139C;
L_1399:
    phase = ml8(at + 3);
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
    set_ml8(at + 3, TRY_MOVES);
L_13AC: {
    /* The ply's killer (6FFE + ply), unless it was the move tried
     * before, if it can be played (1A51). */
    uint16_t killer = KILLER(PLY2);
    if (killer == tried)
        goto L_13EB;
    if (!move_possible(killer))
        goto L_1399;
    ENTRY(at)->move = killer;
    made = make_move(at, killer, &tried);
    if (made == 0)
        goto L_138C;
}
L_13C5:
    /* A move made: beyond the step's plies (5A66) on at 1511; else the
     * ply's routine (5A92 + ply). */
    if (PLY2 > STATE->sorted_plies)
        goto L_1511;
    {
        struct ply_eval p;
        decision = ply_step(stack, PLY_ROUTINE(PLY2), at, &p);
    }
    if (decision == PLY_MATE_ROOT || decision == PLY_MATE)
        goto L_mate;
    if (decision == PLY_DONE)
        goto L_13E6;
    if (decision == PLY_CUTOFF)
        goto L_14C7;
    goto L_1276;
L_13E6:
    tried = unmake_move();
    goto L_138C;
L_13EB: {
    /* The ply's moves: generated (30B4) but for the two tried before
     * (the list's [at+4] and [at+8]: the killer last), then searched one
     * ply deeper by the sub-search at the plies of the step (5A66), or
     * one by one. */
    KEYBOARD(at);
    uint16_t skip1 = 0, skip2 = ml16(at + 4);
    if (skip2 != 0) {
        skip1 = ml16(at + 8);
        if (!(skip2 & 0x01))
            xchg(&skip1, &skip2);
    }
    at = gen_moves_except(skip1, skip2, stack);
    if (PLY2 > STATE->sorted_plies)
        goto L_14FE;
    uint16_t best, cut;
    if (subsearch(at, stack, &best, &cut) == SUB_CUTOFF) {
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
    tried = ml16(at + 4);
    set_ml16(at - 4, 0);
    if (phase == TRY_RECAPTURE)
        goto L_13A8;
    goto L_1368;
L_142A: {
    /* No legal move at the ply below: a mate if the move there gave
     * check (the score the ply, the distance), unless marked (its score
     * kept, 14A2); a draw if not, unless marked. */
    STATE->move_back = (uint8_t)(lo(ply));
    uint8_t f = ENTRY(at)->flags & 0x84;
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
        set_var16(0x70A2 + 9 * ply, 0);
    goto L_14A4;
L_145C:
    /* Back at the root: the iteration is done. */
    keep_line(at);
    set_ply(2);
    return HAND_RET;
L_1466:
    *failed = at;
    return HAND_JUMP | 0x1147;          /* a root move failed high */
L_1469:
    /* The ply's list is used up: the next phase, if its first moves were
     * being tried (1416). */
    phase = ml8((uint16_t)(at + 7)) & 0x03;
    if (phase != 0)
        goto L_1416;
L_1470:
    /* The ply's moves are done: back up (from the root: the iteration
     * is done). */
    set_ply((uint8_t)(PLY2 - 2));
    if (PLY2 == 0)
        goto L_145C;
    at = pop_frame(0x1487);
    STATE->side = (uint8_t)(STATE->side ^ 0x80);
    if (STATE->time_up)
        goto L_1470;                    /* MOVE-NOW: all the way up */
    ply = PLY2;
    if (STATE->move_back == 0)
        goto L_142A;
L_14A2:
    score = BOUND(ply + 4);
L_14A4: {
    /* The score of the ply below (for its side; the ply's bounds at
     * 704A + ply and 704C + ply): at or below the first a cutoff;
     * negated, above the second a new best for the ply, and its line
     * (15CE): at the root, a new best root move. */
    uint16_t bounds = (uint16_t)(0x704E + ply);
    if (score <= bound16(bounds - 4))
        goto L_14CD;
    score = (uint16_t)-score;
    if (score <= bound16(bounds - 2))
        goto L_14EF;
    set_bound16(bounds - 2, score);
    store_line(ply, at);
    if (lo(ply) != 2)
        goto L_14EF;
}
L_14BA:
    /* A new best root move: shown (0AEF), first in the list (11A6). */
    show_search_line();
    if (best_first(at))
        goto L_145C;
    ply = 2;
    goto L_14EF;
L_14C7:
    tried = unmake_move();
L_14CA:
    /* A cutoff: the move kept (15FF, the killer), back up a ply (from
     * the root: a fail high, 1466). */
    ply = PLY2;
L_14CD:
    store_move(ply, at);
    ply = with_lo(ply, (uint8_t)(lo(ply) - 2));
L_14D2:
    if (lo(ply) == 0)
        goto L_1466;
    set_ply(lo(ply));
    at = pop_frame(0x14E7);
    STATE->side = (uint8_t)(STATE->side ^ 0x80);
    ply = PLY2;
L_14EF:
    /* The ply's next move: by the sub-search's list (1264) at the step's
     * plies, else one by one (14FE). */
    if (lo(ply) > STATE->sorted_plies)
        goto L_14FE;
    goto L_1264;
L_14FB:
    tried = unmake_move();
L_14FE: {
    /* Beyond the step's plies: the moves one by one, from the list down
     * (to a 0), made (1C5C), under threat only those that may matter. */
    at = (uint16_t)(at - 4);
    uint16_t move = ENTRY(at)->move;
    if (move == 0)
        goto L_1469;
    if ((STATE->last_flags & 0x04) && !matters_under_threat(move, at))
        goto L_14FE;
    made = make_move(at, move, &tried);
}
L_1511:
    /* The move made (0 illegal, negative a move back): the ply's routine
     * (5A92 + ply) decides; deeper: down a ply (12E3), with the bound
     * the routine gives. */
    if (made == 0)
        goto L_14FE;
    if (made & 0x8000)
        goto L_1530;
    decision = ply_step(stack, PLY_ROUTINE(PLY2), at, &eval);
L_1520:
    if (decision == PLY_MATE_ROOT || decision == PLY_MATE)
        goto L_mate;
    if (decision == PLY_DONE)
        goto L_14FB;
    if (decision == PLY_CUTOFF)
        goto L_14C7;
    /* Deeper: the bound below the next ply (the routine's ply's bound,
     * at bound_at + 2), and down. */
    ply = PLY2;
    bound = eval.bound;
    set_bound16(eval.bound_at + 2, bound);
    goto L_12E3;
L_mate:
    /* A mate (1799, 173B): the move unmade; at the root a new best
     * move, else the ply is done (the list from the move before). */
    tried = unmake_move();
    if (decision == PLY_MATE_ROOT)
        goto L_14BA;
    at = (uint16_t)(at - 4);
    goto L_1470;
L_1530:
    /* A move back: skipped when the ply's bound is negative (as 1255),
     * a draw if it repeats (1247); else evaluated (a score at or above
     * even taken as even, 8000h) and the ply's routine at its entry + 3. */
    if (BOUND(PLY2 + 2) & 0x8000)
        goto L_14FB;
    if (psion_repeats())
        goto L_1247;
    evaluate_move(stack, at, &eval);
    if (eval.score & 0x8000) {
        eval.score = 0x8000;
        eval.before = 0x8000;
    }
    /* (Lang's DI, the routine's "score with the threats", is the table's
     * address here.) */
    eval.threats = (uint16_t)(0x5A92 + PLY2);
    decision = ply_step(stack, (uint16_t)(var16(eval.threats) + 3), at, &eval);
    goto L_1520;
}

/* 1267 with Lang's registers (SI the end of the root's list) */
uint32_t psion_iteration_search(struct psion_regs *r)
{
    uint16_t failed;
    uint32_t res = iteration_search(r, r->si, &failed);
    if (res == (HAND_JUMP | 0x1147))
        r->si = failed;
    return res;
}

/* 0FFD: the search of the game loop's move (called at 244A): the set-up
 * (3679), the root moves generated and scored (0D8C; with 5A6B bit 7
 * set, also 3407 and the move list at 7C78 when there is one), the
 * book (4249), then the iterations (0EB1 the time, 0F46 the step, 195B
 * the per-ply table, 0FD8 the window, 1267 the search) until the step,
 * the clock or the result says stop. Returns AX = 1 (10DE), or AX = 0
 * (10E7, after an iteration of the even steps), or ZF set at once when
 * 0D8C finds no move. */
uint32_t psion_search_driver(struct psion_regs *r)
{
    /* The game loop's registers (r) are for the routines it calls with
     * them (3679, 30B0, 0D92, the keyboard poll) and for its own return
     * (AX, SI and ZF; Lang's SP at `stack`). */
    const uint16_t stack = r->sp;
    uint16_t root;                      /* the root's first move */
    uint16_t score;                     /* the root's score */
    nframes = 0;
    CALL(0x3679, 0x1000);
    if (!(STATE->own_search & 0x80)) {
        CALL(0x30B0, 0x103B);
        goto L_103B;
    }
    /* With the adapter's search (5A6B bit 7): the moves generated; when
     * the table at 7C78 holds a move list (7E74 not FFFF), it is taken
     * (over the 200h bytes below the list's end) and its first move
     * evaluated. */
    r->ax = 0;
    VARS->shown_line[0] = 0;
    if (!setup_board())
        psion_fault(0x100C, "the position cannot be set up");
    CALL(0x30B0, 0x1012);
    r->ax = (uint16_t)(ml16(0x7E74) + 1);
    if (r->ax == 0)
        goto L_103B;
    {
        const uint16_t list = r->si;
        for (unsigned k = 0; k < 0x200; k += 2)
            set_ml16((uint16_t)(list - 0x200 + k), ml16((uint16_t)(0x7C78 + k)));
        uint16_t first = (uint16_t)(list - 4), tried;
        struct ply_eval e;
        make_move(first, ENTRY(first)->move, &tried);
        evaluate_move(stack, first, &e);
        unmake_move();
        score = e.score;
        goto L_1041;
    }
L_103B:
    r->ax = 0x1633;                     /* 0D8C: 0D92 for the root */
    PLY_ROUTINE(2) = r->ax;
    CALL(0x0D92, 0x103E);
    if (r->zf)
        return HAND_RET;                /* no legal move */
    score = r->bp;
L_1041:
    /* The root's score as the iteration's start; the clock and MOVE-NOW
     * cleared, no line (70A2); the book (4249, SI the list's end). */
    set_bound16(V_SCORE, score);
    STATE->last_score = (uint16_t)(score);
    STATE->time_up = 0;
    set_search_time(0);
    VARS->pondered = 0;
    set_var16(0x70A2, 0);
    set_var16(0x70A4, 0);
    r->ax = 0;
    r->di = 0x70A6;
    r->zf = !book_move(r->si);
    root = (uint16_t)(r->si - 4);
    r->si = root;
    if (!r->zf)
        goto L_1141;                    /* a book move */
    /* The root moves' table at 6E00 (for each move: its word, a 0, then
     * 8 bytes; 2Ah moves), from the list down. */
    for (unsigned k = 0; k < 0x2A; k++) {
        set_mem16((uint16_t)(0x6E00 + 12 * k), ml16((uint16_t)(root - 4 * k)));
        set_mem16((uint16_t)(0x6E02 + 12 * k), 0);
    }
    psion_time_for_move(root);
L_107E:
    /* The next iteration: its step (0F46; none: the end), the per-ply
     * table (195B), the window (0FD8). */
    if (!psion_next_iteration())
        goto L_10C7;
    ply_schedule();
    psion_iteration_window();
L_1089:
    {
        uint16_t failed;
        uint32_t res = iteration_search(r, root, &failed);
        if (res != HAND_RET && res != (HAND_JUMP | 0x1147))
            return res;                 /* the lifted code went on */
        r->si = root;
        if (res == (HAND_JUMP | 0x1147)) {
            /* A root move failed high (from 1466): it goes first, and
             * the iteration is searched again with the window from the
             * new score. (The call of 0AFD at 1163 is a bare ret.) */
            best_first(failed);
            set_window_high(0);
            set_bound16(V_SCORE, VARS->window_low);
            goto L_1089;
        }
    }
    {
        /* 108E: what the iteration found: the score; stop at a mate (the
         * score's high byte FFh or 0), after an iteration of the even
         * steps (10E7), at MOVE-NOW, or with one move only; a score at
         * the window's lower bound (failing low): searched again with
         * the window from 0 (1125). */
        score = bound16(V_SCORE);
        STATE->last_score = (uint16_t)(score);
        if ((score >> 8) == 0xFF)
            goto L_10C7;
        if ((STATE->step & 0x03) == 0)
            goto L_10E7;
        if ((score >> 8) == 0)
            goto L_10C7;
        if (STATE->time_up)
            goto L_10C7;
        if (VARS->window_low == score) {
            set_window_low(0);
            set_bound16(V_SCORE, 0);
            goto L_1089;
        }
        if (ml16(root - 4) == 0)
            goto L_10C7;
        /* Level 0: a random move (10EF); else on but at step 1Bh, unless
         * at level 0Dh. */
        uint8_t level = GAME->level;
        if (level == 0)
            goto L_10EF;
        if (STATE->step != 0x1B)
            goto L_107E;
        if (level == 0x0D)
            goto L_107E;
    }
L_10C7:
    /* The end: the search's time into the clock account (7268, half of
     * it after MOVE-NOW), AX = 1. */
    if (STATE->own_search & 0x80) {
        uint16_t t = STATE->search_time;
        if (GAME->two_player)
            t >>= 1;
        GAME->time_used = (uint16_t)((uint16_t)(GAME->time_used + t));
    }
    r->di = GAME->history_end;
    set_hist16(r->di, 0);
    r->di = (uint16_t)(r->di + 2);
    r->ax = 1;
    flags16(r, 1, 0);
    return HAND_RET;
L_10E7:
    r->di = GAME->history_end;
    set_hist16(r->di, 0);
    r->di = (uint16_t)(r->di + 2);
    r->ax = 0;
    flags16(r, 0, 0);
    return HAND_RET;
L_10EF:
    /* Level 0: a random choice (4186) among the moves within reach of
     * the best (6, or 14 with 725E, the margin): the first move whose
     * score with the margin is below even and the random bits (714E)
     * clear, else the last; the best if its score is not below. */
    if (ENTRY(root)->to & 0x01)
        goto L_10C7;
    {
        uint16_t at = root;
        for (;;) {
            psion_random_next();
            uint16_t move = ENTRY(at)->move, tried;
            if (move == 0) {
                at = (uint16_t)(at + 4);
                break;
            }
            struct ply_eval e;
            make_move(at, move, &tried);
            evaluate_move(stack, at, &e);
            unmake_move();
            uint8_t bits = GAME->easy ? 3 : 1;
            if (!((uint16_t)(e.score + (GAME->easy ? 14 : 6)) & 0x8000))
                goto L_1141;            /* the best (SI the root) */
            if ((var8(0x714E) & bits) == 0)
                break;
            at = (uint16_t)(at - 4);
        }
        /* 1134: the move chosen goes first. */
        best_first(at);
        set_var16(0x70A4, 0);
        VARS->shown_line[0] = 0;
        r->si = at;
    }
L_1141:
    r->sp = stack;
    r->df = 0;
    search_keyboard(r);
    goto L_10C7;
}
