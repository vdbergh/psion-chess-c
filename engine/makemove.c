/* Richard Lang's make and unmake of a move (Psion Chess 2.13, 0259:
 * 1BEE..1EA1 and 1FB8..2069), rewritten by hand from the lifted code
 * (tools/lift.py).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * Make (1C5C, make_move()) takes the move (from-square high, to-square
 * low: the squares' bytes, with the bits 11h for the special moves; in
 * Lang's code DX) and its entry in the move list (SI). For each
 * square it changes it keeps the old contents in an undo stack (Lang
 * kept them on the machine stack, below the caller's SP: docs/porting/stack.md,
 * pattern 3), and it keeps the piece lists (6740, the pieces' squares;
 * 6700/6720, their evaluation and move-generation handlers), the attack
 * tables (1F16, 1F4A), the balance (5A42, from the tables at 0744) and
 * the move history. Its result (Lang's BP): 0 if the move is illegal
 * (then it is taken back, or was not made), else 2, or FF02h/0002h for a
 * move back (the side's move two plies before taken back), by 1A51.
 *
 * Before making it, when the side to move is in check (5A71), the move
 * must answer the check (1C22..1C5B, 1BEE..1C21): if not, the result is
 * 0.
 *
 * Unmake (1FB8, unmake_move()) takes the last make's records off the undo stack, back to
 * the saved balance, restoring the squares, the piece lists and the
 * attack tables. Make goes on into it (1FBC) to take back an illegal
 * move.
 *
 * The code is plain C over named values: make_move() and unmake_move().
 * What Lang's code leaves in BX is kept (struct left): the search compares
 * it with the killer and the recapture (13AC, 136C: the move tried
 * before).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

#define EVEN(x) (psion_parity[(uint8_t)(x)])

/* What make and unmake leave in Lang's BX: the search compares it with
 * the killer and the recapture (13AC, 136C: the move tried before). (A
 * register Lang's code does not write keeps its value.) */
struct left {
    uint16_t bx;
};

/* The undo stack (Lang kept it on the machine stack, below the
 * caller's SP: docs/porting/stack.md, pattern 3). Each make adds a block: the
 * balance 5A42, then for each square it changes its old contents and
 * the square, with a 0 word between records (the words Lang pushed, but
 * squares for his board addresses).
 * Unmake takes the block off. The game loop leaves the moves of the game
 * made, and starts again with an empty stack (mov sp,947C): then the
 * blocks are dropped too (psion_stack_reset). */

static void upush(struct psion_searcher *eng, uint16_t v)
{
    if (eng->nundo >= UNDO_WORDS)
        psion_fault(0x1C5C, "undo stack full");
    eng->undo[eng->nundo++] = v;
}

static uint16_t upop(struct psion_searcher *eng)
{
    if (eng->nundo <= 0)
        psion_fault(0x1FB8, "undo stack empty");
    return eng->undo[--eng->nundo];
}

void psion_stack_reset(struct psion_engine *eng)
{
    eng->sr.nundo = 0;
    eng->sr.nblocks = 0;
    psion_search_reset(eng);
}

static void begin_block(struct psion_searcher *eng)
{
    if (eng->nblocks >= UNDO_BLOCKS)
        psion_fault(0x1C5C, "too many undo blocks");
    eng->blocks[eng->nblocks++] = eng->nundo;
}

static void end_block(struct psion_searcher *eng)
{
    if (eng->nblocks <= 0)
        psion_fault(0x1FB8, "no undo block");
    eng->nundo = eng->blocks[--eng->nblocks];
}

/* A piece's slot, by its board word (the high byte: the slot's byte):
 * its side's list and its number. A slot holds the piece's square (as
 * Lang's board address), its evaluation handler, its move-generation
 * handler and its flags, whose high byte is its kind (how it attacks,
 * see engine/attacks.c; 0 for none). The handlers and the kind of each
 * piece code (& B8h) are in the table at 073E, 6 bytes each.
 * PIECE_LIST is the address of the slot's square word (6740 + the
 * slot's byte), which Lang's code leaves in BX. */
#define SLOT_LIST(eng, code) PIECES(eng, ((code) >> 15) & 1)
#define SLOT_N(code) (((code) >> 9) & 0x0F)
#define PIECE_LIST(code) ((uint16_t)(0x6700 | (uint8_t)(0x40 + ((code) >> 8))))

static uint16_t piece_info(uint16_t code, int k)
{
    return data16((uint16_t)(0x073E + (code & 0xB8) + 2 * k));
}

/* The undo records, from 1FBC on: for each square the old contents and
 * the address, restored, the pieces' lists and attacks with them, to the
 * saved balance (a non-zero word). BX is left as the last record left
 * it. */
static void unmake_records(struct psion_searcher *eng, struct left *l)
{
    uint16_t bx;
    for (;;) {
        int sq = (int16_t)upop(PSION_SEARCH(eng));       /* the square */
        uint16_t old = upop(PSION_SEARCH(eng));          /* its old contents */
        set_cell(PSION_POS(eng), sq, old);
        struct pieces *p = SLOT_LIST(eng, old);
        int n = SLOT_N(old);
        uint16_t list = PIECE_LIST(old);
        uint16_t was = p->at[n];        /* where the piece was */
        p->at[n] = (uint16_t)sq;
        bx = list;
        if ((was >> 8) != ((uint16_t)sq >> 8)) {
            /* A captured piece comes back (it was off the board, at
             * 5ABA): its handlers and its attacks. */
            p->eval[n] = piece_info(old, 0);
            p->gen[n] = piece_info(old, 1);
            uint8_t kind = (uint8_t)(piece_info(old, 2) >> 8);
            if (kind)
                bx = psion_attacks_add(PSION_POS(eng), (uint8_t)sq, kind);
        } else {
            /* The piece that moved goes back, off the square it went to
             * (with what it became there). */
            uint8_t to = (uint8_t)was;
            uint16_t became = cell_word(PSION_POS(eng), to);
            set_cell(PSION_POS(eng), to, 0);
            if ((uint8_t)became != (uint8_t)old && (old & 0x04)) {
                /* 201D: a promotion taken back: the new piece's attacks
                 * off, the pawn's handlers and kind again, and the end of
                 * the side's piece list (5A48, 5A4A: the address of a
                 * slot's evaluation word) moved on if it was the new
                 * piece's slot, past the pawns. */
                uint8_t kind = (uint8_t)(p->flags[n] >> 8);
                if (kind)
                    psion_attacks_remove(PSION_POS(eng), to, kind);
                uint16_t pawn = piece_info(old, 2);
                p->eval[n] = piece_info(old, 0);
                p->gen[n] = piece_info(old, 1);
                p->flags[n] = pawn;
                int side = (old >> 15) & 1;
                if (POSV(eng)->head[side] == n) {
                    int m = n;
                    do
                        m++;
                    while (m < 16 && p->flags[m] == pawn);
                    POSV(eng)->head[side] = (int16_t)m;
                }
                bx = psion_attacks_add(PSION_POS(eng), (uint8_t)sq, (uint8_t)(pawn >> 8));
            } else {
                uint8_t kind = (uint8_t)(p->flags[n] >> 8);
                if (kind) {
                    psion_attacks_remove(PSION_POS(eng), to, kind);
                    bx = psion_attacks_add(PSION_POS(eng), (uint8_t)sq, kind);
                }
            }
        }
        uint16_t w = upop(PSION_SEARCH(eng));            /* 2011 */
        if (w != 0) {
            POSV(eng)->balance = w;           /* the balance */
            end_block(PSION_SEARCH(eng));
            l->bx = bx;
            return;
        }
    }
}

/* 1C1F: the move does not answer the check: 0, and BX as Lang's code
 * leaves it. */
static uint16_t not_legal(struct left *l, uint16_t bx)
{
    l->bx = bx;
    return 0;
}

static uint16_t play(struct psion_searcher *eng, uint16_t entry, uint16_t move, struct left *l);

/* 1C22: in check (5A71): the move must move the king, take the checker
 * (5A70: its square, bit 0 for a double check), take it en passant, or
 * block its line to the king. Not in a double check (bit 6 of 5A71:
 * the moves that matter), the entry is marked (bit 5). */
static uint16_t answer_check(struct psion_searcher *eng, uint16_t entry, uint16_t move, struct left *l)
{
    uint8_t to = (uint8_t)move, from = (uint8_t)(move >> 8);
    if (!(STATE(eng)->last.flags & 0x40))
        ENTRY(eng, entry)->flags |= 0x20;
    int from_sq = from & 0xEE;
    uint8_t piece = CELL(eng, from_sq).piece;
    if ((piece & 0x3A) == 0)
        return play(PSION_SEARCH(eng), entry, move, l);            /* the king moves */
    uint8_t checker = STATE(eng)->last.target;
    if (checker & 0x01)
        return not_legal(l, (uint16_t)(BOARD_AT + from_sq));  /* a double check */
    checker &= 0xEE;
    int to_sq = to & 0xEE;
    uint16_t to_at = (uint16_t)(BOARD_AT + to_sq);      /* for BX */
    if ((uint8_t)to_sq != to) {
        /* a capture (or a special move) */
        if (checker == (uint8_t)to_sq)
            return play(PSION_SEARCH(eng), entry, move, l);        /* it takes the checker */
        if (CELL(eng, to_sq).piece != 0)
            return not_legal(l, to_at);
        if (checker == (uint8_t)emove(&STATE(eng)->last))
            return play(PSION_SEARCH(eng), entry, move, l);        /* en passant of the checker */
        return not_legal(l, to_at);
    }
    /* 1BEE: does the move block the checker's line to the king? (The
     * king's board address: the high byte black's, as Lang's.) */
    uint16_t king = PIECES(eng, 1)->at[15];
    if (!(piece & 0x80))
        king = (uint16_t)((king & 0xFF00) | (uint8_t)PIECES(eng, 0)->at[15]);
    uint16_t d = (uint16_t)(to_sq - king);
    int8_t step = (int8_t)data8((uint16_t)(0x055C + d));
    if (step == 0)
        return not_legal(l, d);
    if ((uint8_t)step != data8((uint16_t)(0x055C + (uint16_t)(checker - king))))
        return not_legal(l, d);
    for (int sq = (int16_t)king + step;; sq += step) {
        if (sq == to_sq)
            return play(PSION_SEARCH(eng), entry, move, l);
        if (CELL(eng, sq).piece != 0)
            return not_legal(l, to_at);
    }
}

/* 1E1B: illegal: take it back (0). */
static uint16_t take_back(struct psion_searcher *eng, uint16_t entry, struct left *l)
{
    unmake_records(PSION_SEARCH(eng), l);
    return 0;
}

/* A piece code's entry in the table at 073E (8 bytes: the evaluation
 * and move-generation handlers, the kind word, and its value table: the
 * page and the start of the piece's values by square). */
#define PIECE_ENTRY(code) ((uint16_t)(0x073E + ((code) & 0xB8)))

static uint8_t entry_kind(uint16_t e) { return data8((uint16_t)(e + 5)); }

/* The piece's value at a square: in its table's page, from its start. */
static uint16_t value_at(struct psion_position *eng, uint16_t e, uint8_t sq)
{
    uint16_t table = data16((uint16_t)(e + 6));
    return eval16(eng, (uint16_t)((table & 0xFF00) | (uint8_t)(table + sq)));
}

static uint16_t swap_bytes(uint16_t w) { return (uint16_t)(w << 8 | w >> 8); }

static void add_balance(struct psion_position *eng, uint16_t v) { POSV(eng)->balance = (uint16_t)(POSV(eng)->balance + v); }

/* 1C63: make the move in DX (its entry at SI). For each square it
 * changes, the old contents and the address go on the undo stack, after
 * the balance (5A42). BP at the end: 2, or for a move back (it takes
 * back the side's move two plies before) FF02h if the other side's move
 * in between can be taken back too; 0 (the move taken back) if it leaves
 * the king attacked. */
static uint16_t play(struct psion_searcher *eng, uint16_t entry, uint16_t move, struct left *l)
{
    /* move: DH from, DL to, bits 11h special */
    uint16_t piece_move = move & 0xEEEE;
    uint16_t left = 0;                  /* what stays on the from square */
    begin_block(PSION_SEARCH(eng));
    upush(PSION_SEARCH(eng), POSV(eng)->balance);
    if (move & 0x11) {
        /* A capture (or a special move): the captured piece off its
         * square (en passant: beside the to square), off its list
         * (5ABA, no handlers), its value and its attacks. */
        ENTRY(eng, entry)->flags |= 0x20;
        int sq = move & 0xEE;
        uint16_t captured = cell_word(PSION_POS(eng), sq);
        if (captured == 0) {
            sq = (uint8_t)(((move >> 8) & 0xE0) + (move & 0x0E));
            captured = cell_word(PSION_POS(eng), sq);
            set_cell(PSION_POS(eng), sq, 0);
        }
        upush(PSION_SEARCH(eng), captured);
        upush(PSION_SEARCH(eng), (uint16_t)sq);
        struct pieces *p = SLOT_LIST(eng, captured);
        int n = SLOT_N(captured);
        p->at[n] = CAPTURED;            /* off the board: the first guard */
        p->eval[n] = 0x2989;
        p->gen[n] = 0x30DA;
        uint16_t e = PIECE_ENTRY(captured);
        add_balance(PSION_POS(eng), (uint16_t)-value_at(PSION_POS(eng), e, (uint8_t)sq));
        upush(PSION_SEARCH(eng), 0);
        if (entry_kind(e))
            psion_attacks_remove(PSION_POS(eng), (uint8_t)sq, entry_kind(e));
    }
    uint16_t e;
    uint8_t kind;
    uint16_t diff;
move_piece: {
        /* 1CCD: the piece from its square to the new one, its code
         * marked as moved (bit 2; bit 6 by parity). */
        uint8_t f = (uint8_t)(piece_move >> 8), t = (uint8_t)piece_move;
        uint16_t piece = cell_word(PSION_POS(eng), f);
        set_cell(PSION_POS(eng), f, left);
        upush(PSION_SEARCH(eng), piece);
        upush(PSION_SEARCH(eng), f);
        struct pieces *p = SLOT_LIST(eng, piece);
        int n = SLOT_N(piece);
        p->at[n] = (uint16_t)((p->at[n] & 0xFF00) | t);
        uint8_t c = (uint8_t)(piece | 0x04);
        if (psion_parity[c])
            c ^= 0x40;
        uint16_t code = (uint16_t)((piece & 0xFF00) | c);
        set_cell(PSION_POS(eng), t, code);
        e = PIECE_ENTRY(code);
        uint16_t v_to = value_at(PSION_POS(eng), e, t);
        if (v_to == 0) {
            /* 1D01: a promotion (no value for the pawn there): the
             * pawn's value and attacks off; the new piece's (by the
             * entry's bits 11h: a queen, a rook, a bishop, a knight)
             * code, handlers, value, and the end of the side's piece
             * list (5A48, 5A4A). */
            add_balance(PSION_POS(eng), (uint16_t)-value_at(PSION_POS(eng), e, f));
            psion_attacks_remove(PSION_POS(eng), f, entry_kind(e));
            uint8_t promo = ENTRY(eng, entry)->from & 0x11;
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
                        psion_attacks_add(PSION_POS(eng), (uint8_t)p->at[n], data8((uint16_t)(ne - 1)));
                        newcode = 0x64;
                    }
                }
            }
            /* 1D3F */
            uint8_t sq = (uint8_t)p->at[n];
            int side = 0;               /* by the promotion's rank */
            if (sq & 0x80) {
                newcode ^= 0x84;
                side = 1;
            }
            if (n < POSV(eng)->head[side])
                POSV(eng)->head[side] = (int16_t)n;
            set_piece(PSION_POS(eng), sq, newcode);
            add_balance(PSION_POS(eng), eval16(eng, (uint16_t)(data16(ne) + sq)));
            p->flags[n] = data16((uint16_t)(ne - 2));
            p->gen[n] = data16((uint16_t)(ne - 4));
            p->eval[n] = data16((uint16_t)(ne - 6));
            goto special;
        }
        /* 1D7A: an ordinary move: the balance by the piece's values, its
         * attacks moved. */
        diff = (uint16_t)(v_to - value_at(PSION_POS(eng), e, f));
        add_balance(PSION_POS(eng), diff);
        kind = entry_kind(e);
        if (!kind)
            goto king_line;
        psion_attacks_remove(PSION_POS(eng), f, kind);
        psion_attacks_add(PSION_POS(eng), t, kind);
    }
    switch (kind & 0x03) {
    case 1: {
        /* A pawn: its double steps and its moves to the 7th/2nd rank
         * mark the entry (bit 5). */
        uint16_t ranks = move & 0xE0E0;
        if (ranks == 0x80A0 || ranks == 0x6040 || (uint8_t)ranks == 0x20 || (uint8_t)ranks == 0xC0)
            ENTRY(eng, entry)->flags |= 0x20;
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
        uint8_t side = PSTATE(eng)->side;
        uint8_t king = (uint8_t)PIECES(eng, (side & 0x80) != 0)->at[15];
        uint16_t diffsq = (uint16_t)(((move >> 8) & 0xEE) - king);
        uint16_t line = (uint16_t)(0x055C + diffsq);
        int8_t step = (int8_t)data8(line);
        l->bx = (uint16_t)(side << 8);
        if (step) {
            int sq = king;
            uint8_t c;
            do {
                sq += step;
                c = CELL(eng, sq).piece;
            } while (c == 0);
            l->bx = (uint16_t)(BOARD_AT + sq);
            /* Another side's piece first, a slider of the line's kind. */
            if (!psion_parity[c] && ((side ^ c) & 0x80) &&
                (c & 0x12 & data8((uint16_t)(line + 1))))
                return take_back(PSION_SEARCH(eng), entry, l);
        }
    }
legal: {
        /* 1DE0: the move into the history (7264 + ply); a move back of
         * the side's move two plies before is looked at (1E68). */
        int hist = GAME(eng)->history_end + PLY2(eng) / 2;     /* the next ply's */
        HIST(eng, hist - 1) = move;
        uint16_t back = swap_bytes(move);
        if (back == HIST(eng, hist - 3)) {
            /* 1E68: unless a special move came in between, whether the
             * other side's move in between can be taken back (1A51). */
            uint16_t between = HIST(eng, hist - 2);
            if (!(between & 0x1111)) {
                PSTATE(eng)->side = (uint8_t)((uint8_t)~PSTATE(eng)->side);
                int back_too = move_possible(PSION_SEARCH(eng), swap_bytes(between));
                PSTATE(eng)->side = (uint8_t)((uint8_t)~PSTATE(eng)->side);
                STATE(eng)->move_back = 0x02;
                return back_too ? 0xFF02 : 0x0002;
            }
        }
        STATE(eng)->move_back = 0x02;             /* 1DF2 */
        return 2;
    }
king: {
        /* 1E20: the king: not to an attacked square (1B69, the other
         * side's list), its value by its place (5A62, 5A64). Castling
         * (bit 0 of the from square): not out of or through check
         * (1B4B), and the rook's move as a second record. */
        int to_sq = move & 0xEE;
        uint16_t to_at = (uint16_t)(BOARD_AT + to_sq);  /* for BX, and 1B69 */
        int black = kind & 0x80;
        l->bx = to_at;
        struct walk w = { 0 };
        int other = black ? 0 : 1;
        int attacked = attacked_by_list(PSION_POS(eng), other, POSV(eng)->head[other], (uint16_t)to_sq, &w);
        if (attacked)
            return take_back(PSION_SEARCH(eng), entry, l);
        uint16_t v = black ? PSTATE(eng)->king_black : PSTATE(eng)->king_white;
        if (!(move & 0x0100)) {
            add_balance(PSION_POS(eng), (uint16_t)-v);
            goto legal;
        }
        /* (Lang's square for 1B4B, the one the king passes, in BX; the
         * colour on its square.) */
        uint8_t c = 0x80 & CELL(eng, to_sq).piece;
        l->bx = (uint16_t)((move & 0x08) ? to_at - 2 : to_at + 2);
        w = (struct walk){ 0 };
        attacked = attacked_by_side(PSION_POS(eng), (uint16_t)((move & 0x08) ? to_sq - 2 : to_sq + 2), c != 0, &w);
        if (attacked)
            return take_back(PSION_SEARCH(eng), entry, l);
        piece_move = (uint16_t)(move + ((move & 0x08) ? 0x04FE : 0xF702));
        left = 0;
        upush(PSION_SEARCH(eng), 0);
        goto move_piece;
    }
}

/* 1C5C */
static uint16_t make_any(struct psion_searcher *eng, uint16_t entry, uint16_t move, struct left *l)
{
    if (STATE(eng)->last.flags & 0x80)
        return answer_check(PSION_SEARCH(eng), entry, move, l);  /* in check */
    return play(PSION_SEARCH(eng), entry, move, l);
}

uint16_t make_move(struct psion_searcher *eng, uint16_t entry, uint16_t move, uint16_t *bx)
{
#ifdef PSION_TRACE
    /* The host's hook at each make (the adapter's stop, the record of
     * the makes), as at Lang's 1C5C. */
    psion_trace_make(move);
#endif
    struct left l = { 0 };
    uint16_t bp = make_any(PSION_SEARCH(eng), entry, move, &l);
    *bx = l.bx;
    return bp;
}

/* 1FB8 */
uint16_t unmake_move(struct psion_searcher *eng)
{
    struct left l = { 0 };
    unmake_records(PSION_SEARCH(eng), &l);
    return l.bx;
}

