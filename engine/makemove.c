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
 * The code is plain C over named values; the registers at the end are
 * Lang's (the search and the game loop read them: make and unmake end
 * with what his code left, BX as the move tried before at 13AC, and the
 * others). Checked over whole searches by tests/handdiff.sh, and each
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

static uint8_t lo(uint16_t x) { return (uint8_t)x; }
static uint8_t hi(uint16_t x) { return (uint8_t)(x >> 8); }
static void set_lo(uint16_t *x, uint8_t v) { *x = (uint16_t)((*x & 0xFF00) | v); }
static void set_hi(uint16_t *x, uint8_t v) { *x = (uint16_t)((*x & 0x00FF) | v << 8); }

static void flags8(struct psion_regs *r, uint8_t res, int cf)
{
    r->cf = (uint8_t)cf;
    r->zf = res == 0;
    r->sf = res >> 7;
    r->pf = EVEN(res);
}

static void flags16(struct psion_regs *r, uint16_t res, int cf)
{
    r->cf = (uint8_t)cf;
    r->zf = res == 0;
    r->sf = (uint8_t)(res >> 15);
    r->pf = EVEN(res);
}

static uint8_t sub8(struct psion_regs *r, uint8_t a, uint8_t b)
{
    flags8(r, (uint8_t)(a - b), a < b);
    return (uint8_t)(a - b);
}

static uint16_t add16(struct psion_regs *r, uint16_t a, uint16_t b)
{
    uint32_t s = (uint32_t)a + b;
    flags16(r, (uint16_t)s, s > 0xFFFF);
    return (uint16_t)s;
}

static uint16_t sub16(struct psion_regs *r, uint16_t a, uint16_t b)
{
    flags16(r, (uint16_t)(a - b), a < b);
    return (uint16_t)(a - b);
}

static uint8_t log8(struct psion_regs *r, uint8_t res) { flags8(r, res, 0); return res; }

static void xchg(uint16_t *a, uint16_t *b)
{
    uint16_t t = *a;
    *a = *b;
    *b = t;
}

static uint16_t cbw(uint8_t al) { return (uint16_t)(int16_t)(int8_t)al; }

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
#define PIECE_KIND(list) get8((uint16_t)((list) + 0x21))

static uint16_t piece_info(uint16_t code, int k)
{
    return get16((uint16_t)(0x073E + (code & 0xB8) + 2 * k));
}

/* The undo records, from 1FBC on: for each square the old contents and
 * the address, restored, the pieces' lists and attacks with them, to the
 * saved balance (a non-zero word). The registers at the end are Lang's
 * (the search reads them: BX as the move tried before, 13AC): AX the
 * balance, and BX, CX, DX, DI as the last record left them. */
static uint32_t unmake_records(struct psion_regs *r)
{
    uint16_t bx, cx, dx, di;
    for (;;) {
        uint16_t addr = upop();         /* the square's address */
        uint16_t old = upop();          /* its old contents */
        set16(addr, old);
        uint16_t list = PIECE_LIST(old);
        uint16_t was = get16(list);     /* where the piece was */
        set16(list, addr);
        bx = list;
        dx = addr;
        if ((was >> 8) != (addr >> 8)) {
            /* A captured piece comes back (it was off the board, at
             * 5ABA): its handlers and its attacks. */
            set16((uint16_t)(list - 0x40), piece_info(old, 0));
            set16((uint16_t)(list - 0x20), piece_info(old, 1));
            uint8_t kind = (uint8_t)(piece_info(old, 2) >> 8);
            if (kind)
                bx = psion_attacks_add((uint8_t)addr, kind);
            cx = old & 0xB8;
            di = r->si;
        } else {
            /* The piece that moved goes back, off the square it went to
             * (with what it became there). */
            uint8_t to = (uint8_t)was;
            uint16_t became = get16(was);
            set16(was, 0);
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
                set16((uint16_t)(list - 0x40), piece_info(old, 0));
                set16((uint16_t)(list - 0x20), piece_info(old, 1));
                set16((uint16_t)(list + 0x20), pawn);
                uint16_t at = (uint16_t)(list - 0x40);
                uint16_t end = get16(0x5A48) == at ? 0x5A48
                             : get16(0x5A4A) == at ? 0x5A4A : 0;
                if (end) {
                    do
                        at = (uint16_t)(at + 2);
                    while (get16((uint16_t)(at + 0x60)) == pawn);
                    set16(end, at);
                }
                bx = psion_attacks_add((uint8_t)addr, (uint8_t)(pawn >> 8));
                cx = old & 0xB8;
                di = r->si;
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
            set16(0x5A42, w);           /* the balance */
            end_block();
            r->ax = w;
            r->bx = bx;
            r->cx = cx;
            r->dx = dx;
            r->di = di;
            flags16(r, w, 0);
            return HAND_RET;
        }
    }
}

/* 1FB8 */
uint32_t psion_unmake(struct psion_regs *r)
{
    return unmake_records(r);
}

/* 1C1F: the move does not answer the check. */
static uint32_t not_legal(struct psion_regs *r)
{
    r->bp = 0;
    flags16(r, 0, 0);
    return HAND_RET;
}

static uint32_t make_move(struct psion_regs *r);

/* 1C22: in check (5A71): the move must take the checker (5A70), block
 * its line, or move the king (5A6E: the checker's line is not where the
 * king goes). Entered with the flags of add al,al. */
static uint32_t answer_check(struct psion_regs *r)
{
    if (!r->sf) {
        uint8_t b = log8(r, (uint8_t)(RB(r->si + 3) | 0x20));
        WB(r->si + 3, b);
    }
    r->bx = 0x5BEE;
    set_lo(&r->bx, log8(r, lo(r->bx) & hi(r->dx)));
    set_lo(&r->ax, RB(r->bx));
    log8(r, lo(r->ax) & 0x3A);
    if ((lo(r->ax) & 0x3A) == 0)
        return make_move(r);            /* the king moves */
    xchg(&r->cx, &r->ax);
    set_lo(&r->ax, RB(0x5A70));
    log8(r, lo(r->ax) & 0x01);
    if (lo(r->ax) & 0x01)
        return not_legal(r);            /* a double check */
    set_lo(&r->ax, log8(r, lo(r->ax) & 0xEE));
    set_lo(&r->bx, lo(r->ax));
    r->bp = r->bx;
    set_lo(&r->bx, log8(r, (uint8_t)(0xEE & lo(r->dx))));
    sub8(r, lo(r->bx), lo(r->dx));
    if (r->zf)
        goto L_1BEE;
    sub8(r, lo(r->ax), lo(r->bx));
    if (r->zf)
        return make_move(r);            /* it takes the checker */
    set_hi(&r->ax, log8(r, RB(r->bx)));
    if (hi(r->ax) != 0)
        return not_legal(r);
    sub8(r, lo(r->ax), RB(0x5A6E));
    if (r->zf)
        return make_move(r);            /* en passant of the checker */
    r->bp = 0;
    flags16(r, 0, 0);
    return HAND_RET;
L_1BEE:
    /* Does the move block the checker's line to the king? */
    r->di = 0x055C;
    r->ax = RW(0x67DE);
    log8(r, lo(r->cx));
    if (!(lo(r->cx) & 0x80))
        set_lo(&r->ax, RB(0x675E));
    r->bx = sub16(r, r->bx, r->ax);
    set_lo(&r->cx, log8(r, RB(r->bx + 0x055C)));
    if (lo(r->cx) == 0)
        return not_legal(r);
    r->bp = sub16(r, r->bp, r->ax);
    sub8(r, lo(r->cx), RB(r->bp + 0x055C));
    if (!r->zf)
        return not_legal(r);
    r->bx = add16(r, r->bx, r->ax);
    xchg(&r->di, &r->ax);
    set_lo(&r->ax, lo(r->cx));
    r->ax = cbw(lo(r->ax));
    set_lo(&r->cx, sub8(r, lo(r->cx), lo(r->cx)));
    for (;;) {
        r->di = add16(r, r->di, r->ax);
        sub16(r, r->di, r->bx);
        if (r->zf)
            return make_move(r);
        set_lo(&r->cx, log8(r, (uint8_t)(lo(r->cx) | RB(r->di))));
        if (lo(r->cx) != 0)
            return not_legal(r);
    }
}

/* 1E1B: illegal: take it back. */
static uint32_t take_back(struct psion_regs *r)
{
    r->bp = 0;
    flags16(r, 0, 0);
    return unmake_records(r);
}

/* A piece code's entry in the table at 073E (8 bytes: the evaluation
 * and move-generation handlers, the kind word, and its value table: the
 * page and the start of the piece's values by square). */
#define PIECE_ENTRY(code) ((uint16_t)(0x073E + ((code) & 0xB8)))

static uint8_t entry_kind(uint16_t e) { return get8((uint16_t)(e + 5)); }

/* The piece's value at a square: in its table's page, from its start. */
static uint16_t value_at(uint16_t e, uint8_t sq)
{
    uint16_t table = get16((uint16_t)(e + 6));
    return get16((uint16_t)((table & 0xFF00) | (uint8_t)(table + sq)));
}

static uint16_t swap_bytes(uint16_t w) { return (uint16_t)(w << 8 | w >> 8); }

static void add_balance(uint16_t v) { set16(0x5A42, (uint16_t)(get16(0x5A42) + v)); }

/* 1C63: make the move in DX (its entry at SI). For each square it
 * changes, the old contents and the address go on the undo stack, after
 * the balance (5A42). BP at the end: 2, or for a move back (it takes
 * back the side's move two plies before) FF02h if the other side's move
 * in between can be taken back too; 0 (the move taken back) if it leaves
 * the king attacked. */
static uint32_t make_move(struct psion_regs *r)
{
    const uint16_t entry = r->si;
    uint16_t move = r->dx;              /* DH from, DL to, bits 11h special */
    uint16_t piece_move = move & 0xEEEE;
    uint16_t left = 0;                  /* what stays on the from square */
    begin_block();
    upush(get16(0x5A42));
    if (move & 0x11) {
        /* A capture (or a special move): the captured piece off its
         * square (en passant: beside the to square), off its list
         * (5ABA, no handlers), its value and its attacks. */
        set8((uint16_t)(entry + 3), get8((uint16_t)(entry + 3)) | 0x20);
        uint16_t at = (uint16_t)(0x5B00 | (move & 0xEE));
        uint16_t captured = get16(at);
        if (captured == 0) {
            at = (uint16_t)(0x5B00 | (uint8_t)(((move >> 8) & 0xE0) + (move & 0x0E)));
            captured = get16(at);
            set16(at, 0);
        }
        upush(captured);
        upush(at);
        uint16_t list = PIECE_LIST(captured);
        set16(list, 0x5ABA);
        set16((uint16_t)(list - 0x40), 0x2989);
        set16((uint16_t)(list - 0x20), 0x30DA);
        uint16_t e = PIECE_ENTRY(captured);
        add_balance((uint16_t)-value_at(e, (uint8_t)at));
        upush(0);
        if (entry_kind(e))
            psion_attacks_remove((uint8_t)at, entry_kind(e));
    }
    uint16_t e;
    uint8_t kind;
    uint16_t diff;
    uint16_t bp = r->bp;                /* Lang's BP, for the registers */
move_piece: {
        /* 1CCD: the piece from its square to the new one, its code
         * marked as moved (bit 2; bit 6 by parity). */
        uint8_t f = (uint8_t)(piece_move >> 8), t = (uint8_t)piece_move;
        uint16_t from_at = (uint16_t)(0x5B00 | f), to_at = (uint16_t)(0x5B00 | t);
        uint16_t piece = get16(from_at);
        set16(from_at, left);
        upush(piece);
        upush(from_at);
        uint16_t list = PIECE_LIST(piece);
        set8(list, t);
        bp = list;
        uint8_t c = (uint8_t)(piece | 0x04);
        if (psion_parity[c])
            c ^= 0x40;
        uint16_t code = (uint16_t)((piece & 0xFF00) | c);
        set16(to_at, code);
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
            uint8_t promo = get8((uint16_t)(entry + 1)) & 0x11;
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
                        psion_attacks_add(get8(list), get8((uint16_t)(ne - 1)));
                        newcode = 0x64;
                    }
                }
            }
            /* 1D3F */
            uint16_t sq_at = get16(list);
            uint16_t head = (uint16_t)(list - 0x40);
            bp = head;
            uint16_t end = 0x5A48;
            if (sq_at & 0x80) {
                newcode ^= 0x84;
                end = 0x5A4A;
            }
            if (head < get16(end))
                set16(end, head);
            set8(sq_at, newcode);
            add_balance(get16((uint16_t)(get16(ne) + (uint8_t)sq_at)));
            set16((uint16_t)(head + 0x60), get16((uint16_t)(ne - 2)));
            set16((uint16_t)(head + 0x20), get16((uint16_t)(ne - 4)));
            set16(head, get16((uint16_t)(ne - 6)));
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
            set8((uint16_t)(entry + 3), get8((uint16_t)(entry + 3)) | 0x20);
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
        uint8_t side = get8(V_SIDE);
        uint8_t king = get8((side & 0x80) ? 0x67DE : 0x675E);
        uint16_t diffsq = (uint16_t)(((move >> 8) & 0xEE) - king);
        uint16_t line = (uint16_t)(0x055C + diffsq);
        int8_t step = (int8_t)get8(line);
        r->bx = (uint16_t)(side << 8);
        r->cx = diffsq;
        if (step) {
            uint16_t at = (uint16_t)(0x5B00 + king);
            uint8_t c;
            do {
                at = (uint16_t)(at + (uint16_t)(int16_t)step);
                c = get8(at);
            } while (c == 0);
            r->bx = at;
            r->cx = (uint16_t)(side << 8 | c);
            if (!psion_parity[c]) {
                r->cx = (uint16_t)((side ^ c) << 8 | c);
                if ((side ^ c) & 0x80) {
                    r->cx = (uint16_t)((side ^ c) << 8 | (c & 0x12 & get8((uint16_t)(line + 1))));
                    if ((uint8_t)r->cx)
                        return take_back(r);
                }
            }
        }
    }
legal: {
        /* 1DE0: the move into the history (7264 + ply); a move back of
         * the side's move two plies before is looked at (1E68). */
        uint16_t hist = (uint16_t)(get16(0x7264) + get16(0x7076));
        set16((uint16_t)(hist - 2), move);
        uint16_t back = swap_bytes(move);
        r->di = hist;
        r->dx = back;
        if (back == get16((uint16_t)(hist - 6))) {
            /* 1E68: unless a special move came in between, whether the
             * other side's move in between can be taken back (1A51). */
            uint16_t between = get16((uint16_t)(hist - 4));
            if (!(between & 0x1111)) {
                r->ax = back;
                r->bp = bp;
                r->si = entry;
                r->dx = swap_bytes(between);
                set8(V_SIDE, (uint8_t)~get8(V_SIDE));
                psion_call(0x1A51, 0x1E7A, r);
                set8(V_SIDE, (uint8_t)~get8(V_SIDE));
                set8(0x5A68, 0x02);
                r->ax = r->bp;
                r->bp = r->zf ? 0x0002 : 0xFF02;
                return HAND_RET;
            }
            flags16(r, between & 0x1111, 0);
        } else {
            flags16(r, (uint16_t)(back - get16((uint16_t)(hist - 6))), back < get16((uint16_t)(hist - 6)));
        }
        set8(0x5A68, 0x02);             /* 1DF2 */
        r->ax = bp;
        r->bp = 2;
        return HAND_RET;
    }
king: {
        /* 1E20: the king: not to an attacked square (1B69, the other
         * side's list), its value by its place (5A62, 5A64). Castling
         * (bit 0 of the from square): not out of or through check
         * (1B4B), and the rook's move as a second record. */
        uint16_t to_at = (uint16_t)(0x5B00 | (move & 0xEE));
        int black = kind & 0x80;
        r->bx = to_at;
        r->bp = move;
        bp = move;
        r->cx = (uint16_t)((diff & 0xFF00) | kind);
        r->dx = move;
        r->di = (uint16_t)(e + 6);
        r->si = entry;
        r->ax = get16(black ? 0x5A48 : 0x5A4A);
        psion_call(0x1B69, black ? 0x1E3E : 0x1E31, r);
        if (!r->zf)
            return take_back(r);
        uint16_t v = get16(black ? 0x5A64 : 0x5A62);
        if (!(move & 0x0100)) {
            add_balance((uint16_t)-v);
            goto legal;
        }
        uint8_t c;
        if (move & 0x08) {
            r->bx = (uint16_t)(to_at - 2);
            c = 0x80 & get8(to_at);
        } else {
            r->bx = (uint16_t)(to_at + 2);
            c = 0x80 & get8(to_at);
        }
        r->cx = (uint16_t)((r->cx & 0xFF00) | c);
        flags8(r, c, 0);
        r->ax = v;
        psion_call(0x1B4B, (move & 0x08) ? 0x1E61 : 0x1E95, r);
        if (!r->zf)
            return take_back(r);
        piece_move = (uint16_t)(move + ((move & 0x08) ? 0x04FE : 0xF702));
        left = 0;
        upush(0);
        goto move_piece;
    }
}

/* 1C5C */
uint32_t psion_make(struct psion_regs *r)
{
    uint8_t al = RB(0x5A71);
    set_lo(&r->ax, al);
    unsigned s = (unsigned)al + al;
    flags8(r, (uint8_t)s, s > 0xFF);
    set_lo(&r->ax, (uint8_t)s);
    if (r->cf)
        return answer_check(r);
    return make_move(r);
}
