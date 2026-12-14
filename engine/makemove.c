/* Richard Lang's make and unmake of a move (Psion Chess 2.13, 0259:
 * 1BEE..1EA1 and 1FB8..2069), rewritten by hand from the lifted code
 * (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * Make (1C5C) takes the move in DX (DH from, DL to: the low bytes of the
 * squares' addresses in the word board at 5B00, with the bits 11h for
 * the special moves) and its entry in the move list at SI. For each
 * square it changes it keeps the old contents in an undo stack (Lang
 * kept them on the machine stack, below the caller's SP: docs/stack.md,
 * pattern 3), and it keeps the piece lists (6740, the pieces' squares;
 * 6700/6720, their evaluation and move-generation handlers), the attack
 * tables (1F16, 1F4A), the balance (5A42, from the tables at 0744) and
 * the move history (7264+7076). BP at the end: 0 if the move is illegal
 * (then it is taken back, or was not made), else 2, or the result of
 * 1A51 for a move that repeats the one two plies before.
 *
 * Before making it, when the side to move is in check (5A71), the move
 * must answer the check (1C22..1C5B, 1BEE..1C21): if not, BP = 0 and an
 * ordinary return.
 *
 * Unmake (1FB8) takes the last make's records off the undo stack, back to
 * the saved balance, restoring the squares, the piece lists and the
 * attack tables. Make goes on into it (1FBC) to take back an illegal
 * move.
 *
 * The code is plain C over named values: make_move() and unmake_move()
 * for the search. What Lang's code leaves in the registers is kept
 * aside (struct left): the search reads BX, compared with the killer and
 * the recapture (13AC, 136C: the move tried before), and the adapters
 * for the game loop's lifted code (psion_make, psion_unmake) give it all
 * back. Checked over whole searches by tests/handdiff.sh, and each
 * replay's end state (not call by call: the undo records are no longer
 * where the lifted code puts them).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

#define RB(a) psion_rb((uint16_t)(a))
#define RW(a) psion_rw((uint16_t)(a))
#define WB(a, v) psion_wb((uint16_t)(a), (uint8_t)(v))
#define WW(a, v) psion_ww((uint16_t)(a), (uint16_t)(v))

#define EVEN(x) (psion_parity[(uint8_t)(x)])

/* What make and unmake leave in Lang's registers besides make's result
 * (BP): their lifted callers read them (psion_make and psion_unmake copy
 * them out), and the search reads BX (13AC, 136C: the move tried
 * before). A register Lang's code does not write keeps its value. */
struct left {
    uint16_t ax, bx, cx, dx, di;
    uint8_t cf, zf, sf, pf;
};

static void flags16(struct left *l, uint16_t res, int cf)
{
    l->cf = (uint8_t)cf;
    l->zf = res == 0;
    l->sf = (uint8_t)(res >> 15);
    l->pf = EVEN(res);
}

/* What the walk of 1B69 and 1B4B leaves (attacked.c, walk_out). */
static void walk_left(struct left *l, const struct walk *w)
{
    l->ax = w->next;
    l->cx = w->cx;
    l->di = w->di;
    if (w->has_slot)
        l->dx = (uint16_t)((l->dx & 0xFF00) | w->slot);
    l->cf = w->cf;
    l->zf = w->zf;
    l->sf = w->sf;
    l->pf = w->pf;
}

/* The undo stack (Lang kept it on the machine stack, below the
 * caller's SP: docs/stack.md, pattern 3). Each make adds a block: the
 * balance 5A42, then for each square it changes its old contents and
 * address, with a 0 word between records (the same words Lang pushed).
 * Unmake takes the block off. The game loop leaves the moves of the game
 * made, and starts again with an empty stack (mov sp,947C): then the
 * blocks are dropped too (psion_stack_reset). */
#define UNDO_WORDS 4096
#define UNDO_BLOCKS 512
static uint16_t undo[UNDO_WORDS];
static int nundo;
static int blocks[UNDO_BLOCKS];
static int nblocks;

static void upush(uint16_t v)
{
    if (nundo >= UNDO_WORDS)
        psion_fault(0x1C5C, "undo stack full");
    undo[nundo++] = v;
}

static uint16_t upop(void)
{
    if (nundo <= 0)
        psion_fault(0x1FB8, "undo stack empty");
    return undo[--nundo];
}

void psion_stack_reset(void)
{
    nundo = 0;
    nblocks = 0;
    psion_search_reset();
}

static void begin_block(void)
{
    if (nblocks >= UNDO_BLOCKS)
        psion_fault(0x1C5C, "too many undo blocks");
    blocks[nblocks++] = nundo;
}

static void end_block(void)
{
    if (nblocks <= 0)
        psion_fault(0x1FB8, "no undo block");
    nundo = blocks[--nblocks];
}

/* A piece's list entry (6740 + its number: the low byte of its square's
 * address in the board, a word) and, 40h, 20h below and 20h above it,
 * its evaluation handler, its move-generation handler and its kind (the
 * high byte: how it attacks, see engine/attacks.c; 0 for none). The
 * handlers and the kind of each piece code (& B8h) are in the table at
 * 073E, 6 bytes each. */
#define PIECE_LIST(code) ((uint16_t)(0x6700 | (uint8_t)(0x40 + ((code) >> 8))))
#define PIECE_KIND(list) ((uint8_t)(LIST_WORD((list) + 0x20) >> 8))

static uint16_t piece_info(uint16_t code, int k)
{
    return data16((uint16_t)(0x073E + (code & 0xB8) + 2 * k));
}

/* The undo records, from 1FBC on: for each square the old contents and
 * the address, restored, the pieces' lists and attacks with them, to the
 * saved balance (a non-zero word). What Lang's registers are left with:
 * AX the balance, and BX, CX, DX, DI as the last record left them (DI
 * may be the caller's SI, `si`). */
static void unmake_records(uint16_t si, struct left *l)
{
    uint16_t bx, cx, dx, di;
    for (;;) {
        uint16_t addr = upop();         /* the square's address */
        uint16_t old = upop();          /* its old contents */
        set_cell_at(addr, old);
        uint16_t list = PIECE_LIST(old);
        uint16_t was = LIST_WORD(list);     /* where the piece was */
        LIST_WORD(list) = addr;
        bx = list;
        dx = addr;
        if ((was >> 8) != (addr >> 8)) {
            /* A captured piece comes back (it was off the board, at
             * 5ABA): its handlers and its attacks. */
            LIST_WORD(list - 0x40) = piece_info(old, 0);
            LIST_WORD(list - 0x20) = piece_info(old, 1);
            uint8_t kind = (uint8_t)(piece_info(old, 2) >> 8);
            if (kind)
                bx = psion_attacks_add((uint8_t)addr, kind);
            cx = old & 0xB8;
            di = si;
        } else {
            /* The piece that moved goes back, off the square it went to
             * (with what it became there). */
            uint8_t to = (uint8_t)was;
            uint16_t became = CELL_AT(was).word;
            set_cell_at(was, 0);
            dx = (uint16_t)(to << 8 | (uint8_t)addr);
            di = was;
            cx = old;
            if ((uint8_t)became != (uint8_t)old && (old & 0x04)) {
                /* 201D: a promotion taken back: the new piece's attacks
                 * off, the pawn's handlers and kind again, and the end of
                 * the side's piece list (5A48, 5A4A) moved on if it was
                 * the new piece's place. */
                uint8_t kind = PIECE_KIND(list);
                if (kind)
                    psion_attacks_remove(to, kind);
                uint16_t pawn = piece_info(old, 2);
                LIST_WORD(list - 0x40) = piece_info(old, 0);
                LIST_WORD(list - 0x20) = piece_info(old, 1);
                LIST_WORD(list + 0x20) = pawn;
                uint16_t at = (uint16_t)(list - 0x40);
                view_word *end = POSV->head[0] == at ? &POSV->head[0]
                               : POSV->head[1] == at ? &POSV->head[1] : 0;
                if (end) {
                    do
                        at = (uint16_t)(at + 2);
                    while (LIST_WORD(at + 0x60) == pawn);
                    *end = at;
                }
                bx = psion_attacks_add((uint8_t)addr, (uint8_t)(pawn >> 8));
                cx = old & 0xB8;
                di = si;
            } else {
                uint8_t kind = PIECE_KIND(list);
                if (kind) {
                    psion_attacks_remove(to, kind);
                    bx = psion_attacks_add((uint8_t)addr, kind);
                    cx = (uint16_t)((old & 0xFF00) | kind);
                }
            }
        }
        uint16_t w = upop();            /* 2011 */
        if (w != 0) {
            POSV->balance = w;           /* the balance */
            end_block();
            l->ax = w;
            l->bx = bx;
            l->cx = cx;
            l->dx = dx;
            l->di = di;
            flags16(l, w, 0);
            return;
        }
    }
}

/* 1C1F: the move does not answer the check: 0, and BX as Lang's code
 * leaves it. */
static uint16_t not_legal(struct left *l, uint16_t bx)
{
    l->bx = bx;
    flags16(l, 0, 0);
    return 0;
}

static uint16_t play(uint16_t entry, uint16_t move, struct left *l);

/* 1C22: in check (5A71): the move must move the king, take the checker
 * (5A70: its square, bit 0 for a double check), take it en passant, or
 * block its line to the king. Not in a double check (bit 6 of 5A71:
 * the moves that matter), the entry is marked (bit 5). */
static uint16_t answer_check(uint16_t entry, uint16_t move, struct left *l)
{
    uint8_t to = (uint8_t)move, from = (uint8_t)(move >> 8);
    if (!(STATE->last_flags & 0x40))
        ENTRY(entry)->flags |= 0x20;
    uint16_t from_at = (uint16_t)(0x5B00 | (from & 0xEE));
    uint8_t piece = CELL_AT(from_at).piece;
    if ((piece & 0x3A) == 0)
        return play(entry, move, l);            /* the king moves */
    uint8_t checker = STATE->last_checker;
    if (checker & 0x01)
        return not_legal(l, from_at);   /* a double check */
    checker &= 0xEE;
    uint16_t to_at = (uint16_t)(0x5B00 | (to & 0xEE));
    if ((uint8_t)to_at != to) {
        /* a capture (or a special move) */
        if (checker == (uint8_t)to_at)
            return play(entry, move, l);        /* it takes the checker */
        if (CELL_AT(to_at).piece != 0)
            return not_legal(l, to_at);
        if (checker == var8(V_LAST_MOVE))
            return play(entry, move, l);        /* en passant of the checker */
        return not_legal(l, to_at);
    }
    /* 1BEE: does the move block the checker's line to the king? */
    uint16_t king = PIECES(1)->at[15];
    if (!(piece & 0x80))
        king = (uint16_t)((king & 0xFF00) | (uint8_t)PIECES(0)->at[15]);
    uint16_t d = (uint16_t)(to_at - king);
    int8_t step = (int8_t)data8((uint16_t)(0x055C + d));
    if (step == 0)
        return not_legal(l, d);
    if ((uint8_t)step != data8((uint16_t)(0x055C + (uint16_t)((0x5B00 | checker) - king))))
        return not_legal(l, d);
    for (uint16_t at = (uint16_t)(king + (uint16_t)(int16_t)step);;
         at = (uint16_t)(at + (uint16_t)(int16_t)step)) {
        if (at == to_at)
            return play(entry, move, l);
        if (CELL_AT(at).piece != 0)
            return not_legal(l, to_at);
    }
}

/* 1E1B: illegal: take it back (0). */
static uint16_t take_back(uint16_t entry, struct left *l)
{
    unmake_records(entry, l);
    return 0;
}

/* A piece code's entry in the table at 073E (8 bytes: the evaluation
 * and move-generation handlers, the kind word, and its value table: the
 * page and the start of the piece's values by square). */
#define PIECE_ENTRY(code) ((uint16_t)(0x073E + ((code) & 0xB8)))

static uint8_t entry_kind(uint16_t e) { return data8((uint16_t)(e + 5)); }

/* The piece's value at a square: in its table's page, from its start. */
static uint16_t value_at(uint16_t e, uint8_t sq)
{
    uint16_t table = data16((uint16_t)(e + 6));
    return eval16((uint16_t)((table & 0xFF00) | (uint8_t)(table + sq)));
}

static uint16_t swap_bytes(uint16_t w) { return (uint16_t)(w << 8 | w >> 8); }

static void add_balance(uint16_t v) { POSV->balance = (uint16_t)(POSV->balance + v); }

/* 1C63: make the move in DX (its entry at SI). For each square it
 * changes, the old contents and the address go on the undo stack, after
 * the balance (5A42). BP at the end: 2, or for a move back (it takes
 * back the side's move two plies before) FF02h if the other side's move
 * in between can be taken back too; 0 (the move taken back) if it leaves
 * the king attacked. */
static uint16_t play(uint16_t entry, uint16_t move, struct left *l)
{
    /* move: DH from, DL to, bits 11h special */
    uint16_t piece_move = move & 0xEEEE;
    uint16_t left = 0;                  /* what stays on the from square */
    begin_block();
    upush(POSV->balance);
    if (move & 0x11) {
        /* A capture (or a special move): the captured piece off its
         * square (en passant: beside the to square), off its list
         * (5ABA, no handlers), its value and its attacks. */
        ENTRY(entry)->flags |= 0x20;
        uint16_t at = (uint16_t)(0x5B00 | (move & 0xEE));
        uint16_t captured = CELL_AT(at).word;
        if (captured == 0) {
            at = (uint16_t)(0x5B00 | (uint8_t)(((move >> 8) & 0xE0) + (move & 0x0E)));
            captured = CELL_AT(at).word;
            set_cell_at(at, 0);
        }
        upush(captured);
        upush(at);
        uint16_t list = PIECE_LIST(captured);
        LIST_WORD(list) = 0x5ABA;
        LIST_WORD(list - 0x40) = 0x2989;
        LIST_WORD(list - 0x20) = 0x30DA;
        uint16_t e = PIECE_ENTRY(captured);
        add_balance((uint16_t)-value_at(e, (uint8_t)at));
        upush(0);
        if (entry_kind(e))
            psion_attacks_remove((uint8_t)at, entry_kind(e));
    }
    uint16_t e;
    uint8_t kind;
    uint16_t diff;
    uint16_t bp = 0;                    /* Lang's BP, for AX at the end */
move_piece: {
        /* 1CCD: the piece from its square to the new one, its code
         * marked as moved (bit 2; bit 6 by parity). */
        uint8_t f = (uint8_t)(piece_move >> 8), t = (uint8_t)piece_move;
        uint16_t from_at = (uint16_t)(0x5B00 | f), to_at = (uint16_t)(0x5B00 | t);
        uint16_t piece = CELL_AT(from_at).word;
        set_cell_at(from_at, left);
        upush(piece);
        upush(from_at);
        uint16_t list = PIECE_LIST(piece);
        LIST_WORD(list) = (uint16_t)((LIST_WORD(list) & 0xFF00) | t);
        bp = list;
        uint8_t c = (uint8_t)(piece | 0x04);
        if (psion_parity[c])
            c ^= 0x40;
        uint16_t code = (uint16_t)((piece & 0xFF00) | c);
        set_cell_at(to_at, code);
        e = PIECE_ENTRY(code);
        uint16_t v_to = value_at(e, t);
        if (v_to == 0) {
            /* 1D01: a promotion (no value for the pawn there): the
             * pawn's value and attacks off; the new piece's (by the
             * entry's bits 11h: a queen, a rook, a bishop, a knight)
             * code, handlers, value, and the end of the side's piece
             * list (5A48, 5A4A). */
            add_balance((uint16_t)-value_at(e, f));
            psion_attacks_remove(f, entry_kind(e));
            uint8_t promo = ENTRY(entry)->from & 0x11;
            uint16_t ne = (uint16_t)(e + 6 - 0x18);
            uint8_t newcode = 0x57;
            if (promo) {
                newcode = 0x1C;
                ne = (uint16_t)(ne + 8);
                if (promo & 0x01) {
                    newcode = 0x0E;
                    ne = (uint16_t)(ne - 0x10);
                    if (promo == 0x11) {
                        ne = (uint16_t)(ne + 0x18);
                        psion_attacks_add((uint8_t)LIST_WORD(list), data8((uint16_t)(ne - 1)));
                        newcode = 0x64;
                    }
                }
            }
            /* 1D3F */
            uint16_t sq_at = LIST_WORD(list);
            uint16_t head = (uint16_t)(list - 0x40);
            bp = head;
            view_word *end = &POSV->head[0];
            if (sq_at & 0x80) {
                newcode ^= 0x84;
                end = &POSV->head[1];
            }
            if (head < *end)
                *end = head;
            set_piece(sq_at - BOARD_AT, newcode);
            add_balance(eval16((uint16_t)(data16(ne) + (uint8_t)sq_at)));
            LIST_WORD(head + 0x60) = data16((uint16_t)(ne - 2));
            LIST_WORD(head + 0x20) = data16((uint16_t)(ne - 4));
            LIST_WORD(head) = data16((uint16_t)(ne - 6));
            goto special;
        }
        /* 1D7A: an ordinary move: the balance by the piece's values, its
         * attacks moved. */
        diff = (uint16_t)(v_to - value_at(e, f));
        add_balance(diff);
        kind = entry_kind(e);
        if (!kind)
            goto king_line;
        psion_attacks_remove(f, kind);
        psion_attacks_add(t, kind);
    }
    switch (kind & 0x03) {
    case 1: {
        /* A pawn: its double steps and its moves to the 7th/2nd rank
         * mark the entry (bit 5). */
        uint16_t ranks = move & 0xE0E0;
        if (ranks == 0x80A0 || ranks == 0x6040 || (uint8_t)ranks == 0x20 || (uint8_t)ranks == 0xC0)
            ENTRY(entry)->flags |= 0x20;
        goto special;
    }
    case 2:
        goto king;
    default:
        goto king_line;
    }
special:
    move |= 0x10;                       /* 1DBC */
king_line: {
        /* 1DBF: is the own king now attacked along the line through the
         * square the piece left (the table at 055C: the step, 055D the
         * kinds that attack along it)? The first piece from the king:
         * the other side's, a slider of the kind. */
        uint8_t side = STATE->side;
        uint8_t king = (uint8_t)PIECES((side & 0x80) != 0)->at[15];
        uint16_t diffsq = (uint16_t)(((move >> 8) & 0xEE) - king);
        uint16_t line = (uint16_t)(0x055C + diffsq);
        int8_t step = (int8_t)data8(line);
        l->bx = (uint16_t)(side << 8);
        l->cx = diffsq;
        if (step) {
            uint16_t at = (uint16_t)(0x5B00 + king);
            uint8_t c;
            do {
                at = (uint16_t)(at + (uint16_t)(int16_t)step);
                c = CELL_AT(at).piece;
            } while (c == 0);
            l->bx = at;
            l->cx = (uint16_t)(side << 8 | c);
            if (!psion_parity[c]) {
                l->cx = (uint16_t)((side ^ c) << 8 | c);
                if ((side ^ c) & 0x80) {
                    l->cx = (uint16_t)((side ^ c) << 8 | (c & 0x12 & data8((uint16_t)(line + 1))));
                    if ((uint8_t)l->cx)
                        return take_back(entry, l);
                }
            }
        }
    }
legal: {
        /* 1DE0: the move into the history (7264 + ply); a move back of
         * the side's move two plies before is looked at (1E68). */
        uint16_t hist = (uint16_t)(GAME->history_end + PLY2);
        set_hist16((uint16_t)(hist - 2), move);
        uint16_t back = swap_bytes(move);
        l->di = hist;
        l->dx = back;
        if (back == hist16((uint16_t)(hist - 6))) {
            /* 1E68: unless a special move came in between, whether the
             * other side's move in between can be taken back (1A51). */
            uint16_t between = hist16((uint16_t)(hist - 4));
            if (!(between & 0x1111)) {
                STATE->side = (uint8_t)((uint8_t)~STATE->side);
                int back_too = move_possible(swap_bytes(between));
                STATE->side = (uint8_t)((uint8_t)~STATE->side);
                STATE->move_back = 0x02;
                l->dx = back_too ? swap_bytes(between) : 0;
                l->zf = !back_too;
                l->ax = bp;
                return back_too ? 0xFF02 : 0x0002;
            }
            flags16(l, between & 0x1111, 0);
        } else {
            flags16(l, (uint16_t)(back - hist16((uint16_t)(hist - 6))), back < hist16((uint16_t)(hist - 6)));
        }
        STATE->move_back = 0x02;             /* 1DF2 */
        l->ax = bp;
        return 2;
    }
king: {
        /* 1E20: the king: not to an attacked square (1B69, the other
         * side's list), its value by its place (5A62, 5A64). Castling
         * (bit 0 of the from square): not out of or through check
         * (1B4B), and the rook's move as a second record. */
        uint16_t to_at = (uint16_t)(0x5B00 | (move & 0xEE));
        int black = kind & 0x80;
        l->bx = to_at;
        bp = move;
        l->cx = (uint16_t)((diff & 0xFF00) | kind);
        l->dx = move;
        l->di = (uint16_t)(e + 6);
        struct walk w = { 0 };
        w.cx = l->cx;
        w.di = l->di;
        int attacked = attacked_by_list((black ? POSV->head[0] : POSV->head[1]), to_at, &w);
        walk_left(l, &w);
        if (attacked)
            return take_back(entry, l);
        uint16_t v = var16(black ? 0x5A64 : 0x5A62);
        if (!(move & 0x0100)) {
            add_balance((uint16_t)-v);
            goto legal;
        }
        /* (Lang's square for 1B4B, the one the king passes, in BX; the
         * colour on its square in CL.) */
        uint8_t c = 0x80 & CELL_AT(to_at).piece;
        l->bx = (uint16_t)((move & 0x08) ? to_at - 2 : to_at + 2);
        l->cx = (uint16_t)((l->cx & 0xFF00) | c);
        w = (struct walk){ 0 };
        w.cx = l->cx;
        w.di = l->di;
        attacked = attacked_by_side(l->bx, c != 0, &w);
        walk_left(l, &w);
        if (attacked)
            return take_back(entry, l);
        piece_move = (uint16_t)(move + ((move & 0x08) ? 0x04FE : 0xF702));
        left = 0;
        upush(0);
        goto move_piece;
    }
}

/* 1C5C */
static uint16_t make_any(uint16_t entry, uint16_t move, struct left *l)
{
    if (STATE->last_flags & 0x80)
        return answer_check(entry, move, l);  /* in check */
    return play(entry, move, l);
}

uint16_t make_move(uint16_t entry, uint16_t move, uint16_t *bx)
{
#ifdef PSION_TRACE
    /* The host's hook at each make (the adapter's stop, the harness's
     * log), as at Lang's 1C5C. */
    struct psion_regs t = { 0 };
    t.dx = move;
    t.si = entry;
    psion_trace(0x1C5C, &t);
#endif
    struct left l = { 0 };
    uint16_t bp = make_any(entry, move, &l);
    *bx = l.bx;
    return bp;
}

/* 1FB8 */
uint16_t unmake_move(void)
{
    struct left l = { 0 };
    unmake_records(0, &l);
    return l.bx;
}

/* --- Lang's registers, for the lifted callers ---------------------- */

static struct left left_in(const struct psion_regs *r)
{
    struct left l = { r->ax, r->bx, r->cx, r->dx, r->di, r->cf, r->zf, r->sf, r->pf };
    return l;
}

static void left_out(struct psion_regs *r, const struct left *l)
{
    r->ax = l->ax;
    r->bx = l->bx;
    r->cx = l->cx;
    r->dx = l->dx;
    r->di = l->di;
    r->cf = l->cf;
    r->zf = l->zf;
    r->sf = l->sf;
    r->pf = l->pf;
}

/* 1C5C (the host's hook called by the caller, engine/lifted.c) */
uint32_t psion_make(struct psion_regs *r)
{
    struct left l = left_in(r);
    r->bp = make_any(r->si, r->dx, &l);
    left_out(r, &l);
    return HAND_RET;
}

/* 1FB8 */
uint32_t psion_unmake(struct psion_regs *r)
{
    struct left l = left_in(r);
    unmake_records(r->si, &l);
    left_out(r, &l);
    return HAND_RET;
}
