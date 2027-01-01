/* Richard Lang's make and unmake of a move (Psion Chess 2.13).
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * Make (make_move()) takes the move (from-square high, to-square low, with
 * the bits 11h for the special moves) and its entry in the move list. For
 * each square it changes it keeps the old contents in an undo stack, and it
 * keeps up the piece lists, the attack tables, the balance and the move
 * history. Its result: 0 if the move is illegal (then it is taken back, or
 * was not made), else 2, or FF02h/0002h for a move back (the side's move
 * two plies before taken back).
 *
 * Before making it, when the side to move is in check, the move must answer
 * the check: if not, the result is 0.
 *
 * Unmake (unmake_move()) takes the last make's records off the undo stack,
 * back to the saved balance, restoring the squares, the piece lists and the
 * attack tables.
 *
 * Both leave a number behind that the search takes for the move tried
 * before, and compares with the killer and the recapture (struct left). In
 * Lang's code it is whatever a register holds, seldom a move; it is kept as
 * his, because it can decide whether a killer is tried.
 */
#include "psion_engine.h"
#include "board.h"
#include "moves.h"
#include "search.h"
#include "vars_engine.h"

#define EVEN(x) (psion_parity((uint8_t)(x)))

/* What make and unmake leave behind for the search, which compares it with
 * the killer and the recapture as if it were the move tried before
 * (make_first() in psion_engine/search.c). The values are those of Lang's code. */
struct left {
    uint16_t residue;
};

/* The undo stack. Each make adds a block: the balance, then for each square
 * it changes its old contents and the square, with a 0 word between records.
 * Unmake takes the block off. The moves of the game stay made: after each the
 * stack is emptied (psion_stack_reset()). */

static void upush(struct psion_searcher *sr, uint16_t v)
{
    if (sr->nundo >= UNDO_WORDS)
        searcher_fault(sr, "undo stack full");
    sr->undo[sr->nundo++] = v;
}

static uint16_t upop(struct psion_searcher *sr)
{
    if (sr->nundo <= 0)
        searcher_fault(sr, "undo stack empty");
    return sr->undo[--sr->nundo];
}

void psion_stack_reset(struct psion_engine *eng)
{
    eng->sr.nundo = 0;
    eng->sr.nblocks = 0;
}

static void begin_block(struct psion_searcher *sr)
{
    if (sr->nblocks >= UNDO_BLOCKS)
        searcher_fault(sr, "too many undo blocks");
    sr->blocks[sr->nblocks++] = sr->nundo;
}

static void end_block(struct psion_searcher *sr)
{
    if (sr->nblocks <= 0)
        searcher_fault(sr, "no undo block");
    sr->nundo = sr->blocks[--sr->nblocks];
}

/* A piece's slot, by its board word (the high byte: the slot's byte): its
 * side's list and its number. A slot holds the piece's square, its evaluation
 * handler, its move-generation handler and its flags, whose high byte is its
 * kind (how it attacks, see psion_engine/attacks.c; 0 for none). The handlers and
 * the kind of each piece code (& B8h) are in the pieces' table. PIECE_LIST is
 * a value of struct left: in Lang's code the address of the slot's square. */
#define SLOT_LIST(eng, code) PIECES(eng, ((code) >> 15) & 1)
#define SLOT_N(code) (((code) >> 9) & 0x0F)
#define PIECE_LIST(code) ((uint16_t)(PIECES_AT | (uint8_t)(0x40 + ((code) >> 8))))

static uint16_t piece_info(uint16_t code, int k)
{
    return data_word(data_pieces, DATA_PIECES + (code & PIECE_KIND) + 2u * k);
}

/* The undo records: for each square the old contents and the square,
 * restored, the pieces' lists and attacks with them, to the saved balance (a
 * non-zero word). */
static void unmake_records(struct psion_searcher *sr, struct left *l)
{
    uint16_t residue;
    for (;;) {
        int sq = (int16_t)upop(sr);       /* the square */
        uint16_t old = upop(sr);          /* its old contents */
        set_cell(PSION_POS(sr), sq, old);
        struct pieces *p = SLOT_LIST(sr, old);
        int n = SLOT_N(old);
        uint16_t list = PIECE_LIST(old);
        uint16_t was = p->at[n];        /* where the piece was */
        p->at[n] = (uint16_t)sq;
        residue = list;
        if ((was >> 8) != ((uint16_t)sq >> 8)) {
            /* A captured piece comes back: its handlers and its attacks. */
            p->eval[n] = piece_info(old, 0);
            p->gen[n] = piece_info(old, 1);
            uint8_t kind = (uint8_t)(piece_info(old, 2) >> 8);
            if (kind)
                residue = psion_attacks_add(PSION_POS(sr), (uint8_t)sq, kind);
        } else {
            /* The piece that moved goes back, off the square it went to
             * (with what it became there). */
            uint8_t to = (uint8_t)was;
            uint16_t became = cell_word(PSION_POS(sr), to);
            set_cell(PSION_POS(sr), to, 0);
            if ((uint8_t)became != (uint8_t)old && (old & 0x04)) {
                /* A promotion taken back: the new piece's attacks off, the
                 * pawn's handlers and kind again, and the head of the side's
                 * piece list moved on if it was the new piece's slot, past
                 * the pawns. */
                uint8_t kind = (uint8_t)(p->flags[n] >> 8);
                if (kind)
                    psion_attacks_remove(PSION_POS(sr), to, kind);
                uint16_t pawn = piece_info(old, 2);
                p->eval[n] = piece_info(old, 0);
                p->gen[n] = piece_info(old, 1);
                p->flags[n] = pawn;
                int side = (old >> 15) & 1;
                if (POSV(sr)->head[side] == n) {
                    int m = n;
                    do
                        m++;
                    while (m < 16 && p->flags[m] == pawn);
                    POSV(sr)->head[side] = (int16_t)m;
                }
                residue = psion_attacks_add(PSION_POS(sr), (uint8_t)sq, (uint8_t)(pawn >> 8));
            } else {
                uint8_t kind = (uint8_t)(p->flags[n] >> 8);
                if (kind) {
                    psion_attacks_remove(PSION_POS(sr), to, kind);
                    residue = psion_attacks_add(PSION_POS(sr), (uint8_t)sq, kind);
                }
            }
        }
        uint16_t w = upop(sr);
        if (w != 0) {
            POSV(sr)->balance = w;           /* the balance */
            end_block(sr);
            l->residue = residue;
            return;
        }
    }
}

/* The move does not answer the check: 0. */
static uint16_t not_legal(struct left *l, uint16_t residue)
{
    l->residue = residue;
    return 0;
}

static uint16_t play(struct psion_searcher *sr, uint16_t entry, uint16_t move, struct left *l);

/* In check: the move must move the king, take the checker (its square, bit 0
 * for a double check), take it en passant, or block its line to the king.
 * Unless the checker can be taken (bit 6), the entry is marked (bit 5). */
static uint16_t answer_check(struct psion_searcher *sr, uint16_t entry, uint16_t move, struct left *l)
{
    uint8_t to = (uint8_t)move, from = (uint8_t)(move >> 8);
    if (!(STATE(sr)->last.flags & ENTRY_TAKEABLE))
        ENTRY(sr, entry)->flags |= ENTRY_MATTERS;
    int from_sq = from & 0xEE;
    uint8_t piece = CELL(sr, from_sq).piece;
    if (is_king(piece))
        return play(sr, entry, move, l);            /* the king moves */
    uint8_t checker = STATE(sr)->last.target;
    if (checker & 0x01)
        return not_legal(l, (uint16_t)(BOARD_AT + from_sq));  /* a double check */
    checker &= 0xEE;
    int to_sq = to & 0xEE;
    uint16_t to_at = (uint16_t)(BOARD_AT + to_sq);
    if ((uint8_t)to_sq != to) {
        /* a capture (or a special move) */
        if (checker == (uint8_t)to_sq)
            return play(sr, entry, move, l);        /* it takes the checker */
        if (CELL(sr, to_sq).piece != 0)
            return not_legal(l, to_at);
        if (checker == (uint8_t)emove(&STATE(sr)->last))
            return play(sr, entry, move, l);        /* en passant of the checker */
        return not_legal(l, to_at);
    }
    /* Does the move block the checker's line to the king? (For white's king,
     * the high byte is black's king's: 0 for both.) */
    uint16_t king = PIECES(sr, 1)->at[15];
    if (!(piece & 0x80))
        king = (uint16_t)((king & 0xFF00) | (uint8_t)PIECES(sr, 0)->at[15]);
    uint16_t d = (uint16_t)(to_sq - king);
    int8_t step = (int8_t)data_lines[(uint16_t)(DATA_LINE_STEP + d)];
    if (step == 0)
        return not_legal(l, d);
    if ((uint8_t)step != data_lines[(uint16_t)(DATA_LINE_STEP + (uint16_t)(checker - king))])
        return not_legal(l, d);
    for (int sq = (int16_t)king + step;; sq += step) {
        if (sq == to_sq)
            return play(sr, entry, move, l);
        if (CELL(sr, sq).piece != 0)
            return not_legal(l, to_at);
    }
}

/* Illegal: take it back (0). */
static uint16_t take_back(struct psion_searcher *sr, struct left *l)
{
    unmake_records(sr, l);
    return 0;
}

/* A piece code's entry in the pieces' table (8 bytes: the evaluation and
 * move-generation handlers, the kind word, and its values: the table and the
 * side's half). */
#define PIECE_ENTRY(code) ((uint16_t)(DATA_PIECES + ((code) & PIECE_KIND)))

static uint8_t entry_kind(uint16_t e) { return data_pieces[e + 5]; }

/* The piece's value at a square: in its table's page, from its start. */
static uint16_t value_at(struct psion_position *pos, uint16_t e, uint8_t sq)
{
    uint16_t table = data_word(data_pieces, e + 6u);
    return eval16(pos, (uint16_t)((table & 0xFF00) | (uint8_t)(table + sq)));
}

static uint16_t swap_bytes(uint16_t w) { return (uint16_t)(w << 8 | w >> 8); }

static void add_balance(struct psion_position *pos, uint16_t v) { POSV(pos)->balance = (uint16_t)(POSV(pos)->balance + v); }

/* A capture (or a special move): the captured piece off its square (en
 * passant: beside the to square), off its list (no handlers), its
 * value and its attacks. */
static void capture(struct psion_searcher *sr, uint16_t entry, uint16_t move)
{
    ENTRY(sr, entry)->flags |= ENTRY_MATTERS;
    int sq = move & 0xEE;
    uint16_t captured = cell_word(PSION_POS(sr), sq);
    if (captured == 0) {
        sq = (uint8_t)(((move >> 8) & 0xE0) + (move & 0x0E));
        captured = cell_word(PSION_POS(sr), sq);
        set_cell(PSION_POS(sr), sq, 0);
    }
    upush(sr, captured);
    upush(sr, (uint16_t)sq);
    struct pieces *p = SLOT_LIST(sr, captured);
    int n = SLOT_N(captured);
    p->at[n] = CAPTURED;                /* off the board: the first guard */
    p->eval[n] = EVAL_NOTHING;
    p->gen[n] = GEN_NOTHING;
    uint16_t e = PIECE_ENTRY(captured);
    add_balance(PSION_POS(sr), (uint16_t)-value_at(PSION_POS(sr), e, (uint8_t)sq));
    upush(sr, 0);
    if (entry_kind(e))
        psion_attacks_remove(PSION_POS(sr), (uint8_t)sq, entry_kind(e));
}

/* A promotion, of the pawn in slot n (its entry in the table: e),
 * from the square f: the pawn's value and attacks off; the new piece's
 * (by the entry's bits 11h: a queen, a rook, a bishop, a knight) code,
 * handlers, value, and the end of the side's piece list. */
static void promote(struct psion_searcher *sr, uint16_t entry, struct pieces *p, int n, uint16_t e, uint8_t f)
{
    add_balance(PSION_POS(sr), (uint16_t)-value_at(PSION_POS(sr), e, f));
    psion_attacks_remove(PSION_POS(sr), f, entry_kind(e));
    uint8_t promo = ENTRY(sr, entry)->from & 0x11;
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
                psion_attacks_add(PSION_POS(sr), (uint8_t)p->at[n], data_pieces[ne - 1]);
                newcode = 0x64;
            }
        }
    }

    uint8_t sq = (uint8_t)p->at[n];
    int side = 0;                       /* by the promotion's rank */
    if (sq & 0x80) {
        newcode ^= 0x84;
        side = 1;
    }
    if (n < POSV(sr)->head[side])
        POSV(sr)->head[side] = (int16_t)n;
    set_piece(PSION_POS(sr), sq, newcode);
    add_balance(PSION_POS(sr), eval16(sr, (uint16_t)(data_word(data_pieces, ne) + sq)));
    p->flags[n] = data_word(data_pieces, ne - 2u);
    p->gen[n] = data_word(data_pieces, ne - 4u);
    p->eval[n] = data_word(data_pieces, ne - 6u);
}

/* The piece from the square f to t, its code marked as moved (bit
 * 2; bit 6 by parity), the balance by its values, its attacks. Returns
 * its kind (a promoted pawn's: the pawn's). */
static uint8_t move_piece(struct psion_searcher *sr, uint16_t entry, uint8_t f, uint8_t t)
{
    uint16_t piece = cell_word(PSION_POS(sr), f);
    set_cell(PSION_POS(sr), f, 0);
    upush(sr, piece);
    upush(sr, f);
    struct pieces *p = SLOT_LIST(sr, piece);
    int n = SLOT_N(piece);
    p->at[n] = (uint16_t)((p->at[n] & 0xFF00) | t);
    uint8_t c = (uint8_t)(piece | 0x04);
    if (psion_parity(c))
        c ^= 0x40;
    uint16_t code = (uint16_t)((piece & 0xFF00) | c);
    set_cell(PSION_POS(sr), t, code);
    uint16_t e = PIECE_ENTRY(code);
    uint8_t kind = entry_kind(e);
    uint16_t value = value_at(PSION_POS(sr), e, t);
    if (value == 0) {
        promote(sr, entry, p, n, e, f); /* no value for a pawn there */
        return kind;
    }
    /* An ordinary move. */
    add_balance(PSION_POS(sr), (uint16_t)(value - value_at(PSION_POS(sr), e, f)));
    if (kind) {
        psion_attacks_remove(PSION_POS(sr), f, kind);
        psion_attacks_add(PSION_POS(sr), t, kind);
    }
    return kind;
}

/* The king moved: whether to an attacked square (the other
 * side's list), or castling (bit 0 of the from square) through one. */
static int king_attacked(struct psion_searcher *sr, uint16_t move, int black, struct left *l)
{
    int to_sq = move & 0xEE;
    uint16_t to_at = (uint16_t)(BOARD_AT + to_sq);
    l->residue = to_at;
    struct walk w = { 0 };
    int other = !black;
    if (attacked_by_list(PSION_POS(sr), other, POSV(sr)->head[other], (uint16_t)to_sq, &w))
        return 1;
    /* Fix (bug 2, docs/bugs.md): nor next to the other king, which the walk
     * lets a king do onto a square it defends; a killer can bring such a
     * move here. */
    if (!sr->strict) {
        uint8_t k = (uint8_t)PIECES(sr, other)->at[15];
        int df = ((to_sq >> 1) & 7) - ((k >> 1) & 7), dr = (to_sq >> 5) - (k >> 5);
        if (df >= -1 && df <= 1 && dr >= -1 && dr <= 1)
            return 1;
    }
    if (!(move & 0x0100))
        return 0;
    /* The square the king passes, by the colour on its new square. */
    int passed = (move & 0x08) ? -2 : 2;
    uint8_t c = 0x80 & CELL(sr, to_sq).piece;
    l->residue = (uint16_t)(to_at + passed);
    w = (struct walk){ 0 };
    return attacked_by_side(PSION_POS(sr), (uint16_t)(to_sq + passed), c != 0, &w);
}

/* Is the own king now attacked along the line through the square the piece
 * left? The first piece from the king: the other side's, a slider that moves
 * along the line. */
static int line_opened(struct psion_searcher *sr, uint16_t move, struct left *l)
{
    uint8_t side = PSTATE(sr)->side;
    uint8_t king = (uint8_t)PIECES(sr, (side & 0x80) != 0)->at[15];
    uint16_t line = (uint16_t)(DATA_LINE_STEP + ((move >> 8) & 0xEE) - king);
    int8_t step = (int8_t)data_lines[line];
    l->residue = (uint16_t)(side << 8);
    if (step == 0)
        return 0;
    int sq = king;
    uint8_t c;
    do {
        sq += step;
        c = CELL(sr, sq).piece;
    } while (c == 0);
    l->residue = (uint16_t)(BOARD_AT + sq);
    return !psion_parity(c) && ((side ^ c) & 0x80) &&
           (c & PIECE_SLIDES & data_lines[line + 1]);
}

/* The move, legal, into the history. Returns 2, or for a move back (it takes
 * back the side's move two plies before) FF02h if the other side's move in
 * between can be taken back too. */
static uint16_t record_move(struct psion_searcher *sr, uint16_t move)
{
    int hist = GAME(sr)->history_end + PLY2(sr) / 2;    /* the next ply's */
    HIST(sr, hist - 1) = move;
    int back = 0;
    uint16_t between = HIST(sr, hist - 2);
    if (swap_bytes(move) == HIST(sr, hist - 3) && !(between & 0x1111)) {
        /* No special move in between. */
        PSTATE(sr)->side = (uint8_t)((uint8_t)~PSTATE(sr)->side);
        back = move_possible(sr, swap_bytes(between));
        PSTATE(sr)->side = (uint8_t)((uint8_t)~PSTATE(sr)->side);
    }
    STATE(sr)->move_back = 0x02;
    return back ? 0xFF02 : 0x0002;
}

/* Make the move: from-square high, to low, bits 11h special. For each square
 * it changes, the old contents and the square go on the undo stack, after the
 * balance. Returns record_move()'s, or 0 (the move taken back) if it leaves
 * the king attacked. */
static uint16_t play(struct psion_searcher *sr, uint16_t entry, uint16_t move, struct left *l)
{
    begin_block(sr);
    upush(sr, POSV(sr)->balance);
    if (move & 0x11)
        capture(sr, entry, move);
    uint8_t f = (move >> 8) & 0xEE, t = move & 0xEE;
    uint8_t kind = move_piece(sr, entry, f, t);
    switch (kind & 0x03) {
    case 1: {
        /* A pawn: its double steps and its moves to the 7th/2nd rank
         * mark the entry (bit 5). */
        uint16_t ranks = move & 0xE0E0;
        if (ranks == 0x80A0 || ranks == 0x6040 || (uint8_t)ranks == 0x20 || (uint8_t)ranks == 0xC0)
            ENTRY(sr, entry)->flags |= ENTRY_MATTERS;
        move |= 0x10;                   /* irreversible */
        break;
    }
    case 2: {
        int black = (kind & 0x80) != 0;
        if (king_attacked(sr, move, black, l))
            return take_back(sr, l);
        if (!(move & 0x0100)) {
            /* Its value by its place. */
            add_balance(PSION_POS(sr), (uint16_t)-(black ? PSTATE(sr)->king_black : PSTATE(sr)->king_white));
            return record_move(sr, move);
        }
        /* Castling: the rook's move, a second record. */
        upush(sr, 0);
        if (move & 0x08)
            move_piece(sr, entry, (uint8_t)(f + 6), (uint8_t)(t - 2));
        else
            move_piece(sr, entry, (uint8_t)(f - 8), (uint8_t)(t + 2));
        break;
    }
    }
    if (line_opened(sr, move, l))
        return take_back(sr, l);
    return record_move(sr, move);
}

static uint16_t make_any(struct psion_searcher *sr, uint16_t entry, uint16_t move, struct left *l)
{
    if (STATE(sr)->last.flags & ENTRY_CHECK)
        return answer_check(sr, entry, move, l);  /* in check */
    return play(sr, entry, move, l);
}

uint16_t make_move(struct psion_searcher *sr, uint16_t entry, uint16_t move, uint16_t *tried_left)
{
    /* Each make, to the host (where the adapter stops a search that does
     * not poll, and records the makes). */
    host_make(sr, move);
    struct left l = { 0 };
    uint16_t result = make_any(sr, entry, move, &l);
    *tried_left = l.residue;
    if (result && VARS(sr)->clock_on)
        sr->made++;                     /* a node: in a search only */
    return result;
}

int legal_move(struct psion_searcher *sr, uint16_t entry, uint16_t move)
{
    /* Nor the count of the writes of 0 to the board (psion-uci's nodes). */
    unsigned long long zeros = psion_board_zeros(sr);
    struct left l = { 0 };
    int legal = make_any(sr, entry, move, &l) != 0;
    if (legal)
        unmake_records(sr, &l);
    psion_board_zeros(sr) = zeros;
    return legal;
}

uint16_t unmake_move(struct psion_searcher *sr)
{
    struct left l = { 0 };
    unmake_records(sr, &l);
    return l.residue;
}
