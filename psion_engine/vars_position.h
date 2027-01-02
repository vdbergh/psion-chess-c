/* The engine's data, by name (1 of 3): the position's (struct
 * psion_position), and what the three parts share. vars_searcher.h adds the
 * search's part, vars_engine.h the engine's; each includes the one before,
 * so that a file sees only the part it works on (docs/engine.md, "The
 * data").
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_VARS_POSITION_H
#define PSION_VARS_POSITION_H

#include "psion_engine.h"
#include "names.h"
#include "data.h"
#include <string.h>

/* A case the engine can't go on from: the host's fault callback (struct
 * psion_callbacks), with the engine found from what the caller has; without
 * one, or if it returns, abort() (psion_engine/report.c). */
struct psion_position;
struct psion_searcher;
__attribute__((noreturn)) void engine_fault(struct psion_engine *eng, const char *what);
__attribute__((noreturn)) void searcher_fault(struct psion_searcher *sr, const char *what);
__attribute__((noreturn)) void position_fault(struct psion_position *pos, const char *what);
/* The same with no engine (the book's walk): abort(). */
__attribute__((noreturn)) void plain_fault(const char *what);

/* The engine's data, in three nested parts: the engine (vars_engine.h) holds
 * the search (vars_searcher.h), which holds the position (here). A function
 * is given the smallest part that holds what it uses. The macros (POSV(x),
 * STATE(x), psion_o_board(x), ...) are member access, and take the part or
 * a larger one: PSION_POS(x) is the position of x, PSION_SEARCH(x) its
 * search (both _Generic, completed in each header as its part's type is
 * defined; a part beyond those included is a compile error). */
#define PSION_ACCESS static inline __attribute__((always_inline))

/* The piece lists (see PIECES below). */
struct pieces {
    uint16_t eval[16], gen[16], at[16], flags[16];
};

/* The position's part of the state: the side to move and the plies since the
 * last irreversible move, the kings' values. */
struct pos_state {
    uint16_t king_white;    /* the value of the white king's move
                               (castling or not), by the set-up */
    uint16_t king_black;    /* the same for black (negated) */
    uint8_t side;           /* bit 7 the side to move (black), the
                               game's phase in the low bits */
    uint8_t reversible;     /* the plies since the last
                               irreversible move */
};
#define PSTATE(eng) (&PSION_POS(eng)->pstate)

/* The position's variables. */
struct pos_vars {
    uint16_t balance;       /* material and position, 8000h biased */
    int16_t first[2];       /* the first slot in use, by side (white, black) */
    int16_t head[2];        /* the first slot without the pawns, by side */
    uint16_t king_at;       /* the king's square (escape.c) */
    uint8_t pawn_files[16]; /* a byte of file bits per rank and
                               side (the pawns' masks) */
    uint8_t pawn_score;     /* the pawn structure's score */
    uint8_t last_file;      /* the last file bit */
};
#define POSV(eng) (&PSION_POS(eng)->posv)

/* The move generator's and the evaluation's scratch. */
struct scratch {
    uint16_t skip;          /* the generator's second move left out */
    uint16_t slider;        /* the sliders' saved score (sliders.c) */
    uint8_t mine[2];        /* the two largest threats to the side
                               to move */
    uint8_t theirs[2];      /* the two largest to the other side */
    uint8_t threat_sq;      /* the square of the largest */
    uint8_t mark;           /* the moved piece's to-square, or the
                               checking piece's square; bit 4 the other
                               side's turn in the exchanges */
    uint8_t marks;          /* the evaluation's flags for the entry
                               (80h check, 40h, 18h, 10h) */
};
#define SCRATCH(eng) (&PSION_POS(eng)->scratch)

/* The position (see PSION_POS above). */
struct psion_position {
    struct pos_vars posv;
    struct pos_state pstate;
    uint8_t o_board[0x646] __attribute__((aligned(16)));
    uint8_t o_tables[0xD00] __attribute__((aligned(16)));
    struct pieces pieces[2];
    struct scratch scratch;
    /* The writes of 0 to the search board (set_cell()). */
    unsigned long long board_zeros;
};

PSION_ACCESS struct psion_position *psion_pos_self_(struct psion_position *pos) { return pos; }
#define PSION_POS(x) (_Generic((x), struct psion_position *: psion_pos_self_)(x))
#define psion_board_zeros(eng) (PSION_POS(eng)->board_zeros)
#define psion_o_board(eng) (PSION_POS(eng)->o_board)
#define psion_o_tables(eng) (PSION_POS(eng)->o_tables)
#define psion_pieces(eng) (PSION_POS(eng)->pieces)

/* The handle of the move made last (its entry, in the search's state:
 * ENTRY(LAST_MOVE)). */
#define LAST_MOVE 0x5A6E

/* The engine's data in C objects (docs/porting/data.md): structures with
 * named fields, and byte arrays for the regions still reached by handles (the
 * move lists, the evaluation's tables, the board).
 *
 * Any byte order: a word the engine also reads as two bytes is kept as its
 * two bytes, low first (struct entry, struct cell, struct att, and ml16(),
 * eval16() over the byte arrays); a word kept as a uint16_t is only read as
 * that word. */

/* Lang's constant data: his tables and the book, as named arrays
 * (psion_engine/data.h, generated). */
/* The evaluation's tables: built before each search, or at the start of a
 * game. First the pieces' values by square: 0x88 tables of words, a row of
 * 20h bytes a rank, white's in the left half and black's in the right. Then
 * tables by an attack count and by a byte of eight files' bits. They are
 * reached by handles, a table's base and an offset, a byte at a time: Lang's
 * data names the tables so. */
/* They are the position's: the helpers take the position, and through
 * the macros an engine or a position (PSION_POS). */
static inline uint8_t *eval_at_(struct psion_position *pos, uint16_t a)
{
    return psion_o_tables(pos) + (uint16_t)(a - KNIGHTS);
}
static inline uint8_t eval8_(struct psion_position *pos, uint16_t a) { return *eval_at_(pos, a); }
static inline uint16_t eval16_(struct psion_position *pos, uint16_t a)
{
    return (uint16_t)(eval8_(pos, a) | eval8_(pos, (uint16_t)(a + 1)) << 8);
}
static inline void set_eval8_(struct psion_position *pos, uint16_t a, uint8_t v) { *eval_at_(pos, a) = v; }
static inline void set_eval16_(struct psion_position *pos, uint16_t a, uint16_t v)
{
    set_eval8_(pos, a, (uint8_t)v);
    set_eval8_(pos, (uint16_t)(a + 1), (uint8_t)(v >> 8));
}
#define eval8(x, a) eval8_(PSION_POS(x), a)
#define eval16(x, a) eval16_(PSION_POS(x), a)
#define set_eval8(x, a, v) set_eval8_(PSION_POS(x), a, v)
#define set_eval16(x, a, v) set_eval16_(PSION_POS(x), a, v)

/* The position. A square is a byte: row * 20h + file * 2 (a8 = 00, h1 = EEh).
 * The code computes with a square as an int offset from a8 (the guards are at
 * -46h..-1 and 100h..145h), and these say where its data is: one object (the
 * board, the sliders' and the attack tables, laid out as in Lang's data), and
 * the piece lists. A slot keeps its square (SQUARE_OF; CAPTURED for a
 * captured piece) as a uint16_t. */

/* A piece's code (decoded by psion_game_get_position()): bit 7 black, and
 * of the low six bits: 10h moves along diagonals, 02h along ranks and files;
 * 28h both set a pawn; 3Ah all clear a king; 04h set on a king or rook that
 * has moved (and on the pawns, knights and bishops); B8h the side and kind,
 * the piece's row in Lang's tables (8 bytes a kind). */
#define PIECE_BLACK 0x80
#define PIECE_SLIDES 0x12       /* a bishop's, rook's or queen's lines */
#define PIECE_PAWN 0x28
#define PIECE_NOT_KING 0x3A
#define PIECE_MOVED 0x04
#define PIECE_KIND 0xB8
static inline int is_pawn(uint8_t code) { return (code & PIECE_PAWN) == PIECE_PAWN; }
static inline int is_king(uint8_t code) { return (code & PIECE_NOT_KING) == 0; }
/* A rook that has not moved (0Ah; 35h: the bits no such rook has). */
static inline int is_unmoved_rook(uint8_t code) { return code != 0 && (code & 0x35) == 0; }

/* The search board: a word per square, the piece's code and its slot's byte
 * (00..1E white, 80..9E black); FFFF off the board. */
struct cell {
    uint8_t piece, slot;    /* as a word (cell_word()), the piece low */
};
#define BOARD_AT 0x5B00 /* a8, where the code still computes with a 16-bit
                           board address (square_add(), at_word(), struct
                           left): the low byte 0 */
#define GUARD 0x46      /* the guard rows: squares -46h..-1, 100h..145h */
/* The byte at a square's place in the position's object, for what is beyond
 * the board too: the sliders' attacks 180h from it, the attack counts 300h. */
#define AT_SQUARE(eng, s) (psion_o_board(eng) + (uint16_t)(GUARD + (s)))
#define CELL(eng, s) (*(struct cell *)(void *)AT_SQUARE(eng, s))
static inline uint16_t cell_word(struct psion_position *pos, int s)
{
    return (uint16_t)(CELL(pos, s).piece | CELL(pos, s).slot << 8);
}
/* The parity of a byte, as the 8086's parity flag gives it: 1 if the
 * number of its set bits is even. Lang's code tells piece codes apart by
 * it. A table, built by the compiler (faster than computing it). */
#define PARITY2(n) n, n ^ 1, n ^ 1, n
#define PARITY4(n) PARITY2(n), PARITY2(n ^ 1), PARITY2(n ^ 1), PARITY2(n)
#define PARITY6(n) PARITY4(n), PARITY4(n ^ 1), PARITY4(n ^ 1), PARITY4(n)
static const uint8_t parity_table[256] = {
    PARITY6(1), PARITY6(0), PARITY6(0), PARITY6(1)
};
#define psion_parity(x) (parity_table[(uint8_t)(x)])

/* The writes of 0 to the search board, on its squares (by their offset
 * from a8): two a node (make lifts the piece from its square, unmake
 * clears the square it went to), Psion's node count, which psion-uci
 * reports and --strict keeps (psion_board_zero_writes()). */
static inline void count_zero(struct psion_position *pos, int s, unsigned v)
{
    if (!v && (unsigned)s < 0x100)
        psion_board_zeros(pos)++;
}

static inline void set_cell(struct psion_position *pos, int s, uint16_t v)
{
    count_zero(pos, s, v);
    CELL(pos, s).piece = (uint8_t)v;
    CELL(pos, s).slot = (uint8_t)(v >> 8);
}
static inline void set_piece(struct psion_position *pos, int s, uint8_t v)
{
    count_zero(pos, s, v);
    CELL(pos, s).piece = v;
}
static inline void set_slot(struct psion_position *pos, int s, uint8_t v)
{
    count_zero(pos, s + 1, v);
    CELL(pos, s).slot = v;
}

/* The piece lists: 16 slots a side, the king's the last. A slot has four
 * words, each in an array of its own: the evaluation's handler, the move
 * generator's, the square (SQUARE_OF(); CAPTURED for a captured piece) and
 * the flags. */
#define PIECES(eng, black) (&psion_pieces(eng)[(black) ? 1 : 0])
#define SQUARE_OF(eng, black, n) ((int)(int16_t)PIECES(eng, black)->at[n])
#define CAPTURED ((uint16_t)-GUARD)     /* a captured piece's square: the
                                           first guard */
/* A slot's byte on the board. */
#define SLOT_BYTE(black, n) ((uint8_t)(((black) ? 0x80 : 0) | (n) << 1))
/* Where the attack test's walk of a list stands: a slot's square word, by a
 * number as in Lang's code (his address of it). A walk can run past a list's
 * end when a king has been captured (psion_engine/evaluate.c), and reads on in what
 * his memory has there: the piece lists' other words, or the evaluation's
 * tables around them. */
#define PIECES_AT 0x6700
#define PIECES_SIZE 0x100
#define SLOT_AT(black, n) ((uint16_t)(PIECES_AT + ((black) ? 0xC0 : 0x40) + 2 * (n)))
static inline uint8_t past_list(struct psion_position *pos, uint16_t a)
{
    if ((uint16_t)(a - PIECES_AT) < PIECES_SIZE)
        return ((const uint8_t *)psion_pieces(pos))[a - PIECES_AT];
    if ((uint16_t)(a - KNIGHTS) >= sizeof pos->o_tables)
        position_fault(pos, "attack test: beyond the piece lists");
    return *eval_at_(pos, a);
}
static inline uint16_t at_word(struct psion_position *pos, uint16_t a)
{
    if ((uint16_t)(a - SLOT_AT(0, 0)) < 0x20 || (uint16_t)(a - SLOT_AT(1, 0)) < 0x20)
        return PIECES(pos, (a & 0x80) != 0)->at[(a >> 1) & 0x0F];
    /* Another word, which Lang's code takes as a board address. */
    uint16_t w;
    if ((uint16_t)(a - PIECES_AT) < PIECES_SIZE && !(a & 1))
        w = ((const uint16_t *)psion_pieces(pos))[(a - PIECES_AT) / 2];
    else
        w = (uint16_t)(past_list(pos, a) | past_list(pos, (uint16_t)(a + 1)) << 8);
    return (uint16_t)(w - BOARD_AT);
}

/* The attack counts by the attacked square: the near byte counts pawns (40h
 * each) and knights (1 each), the steps' byte the king's and the other steps. */
struct att {
    uint8_t near, steps;    /* as a word (att_word()), near low */
};
#define ATTACKS(eng, black, s) (*(struct att *)(void *)AT_SQUARE(eng, ((black) ? 0x480 : 0x300) + (s)))
static inline uint16_t att_word(struct psion_position *pos, int black, int s)
{
    return (uint16_t)(ATTACKS(pos, black, s).near | ATTACKS(pos, black, s).steps << 8);
}

/* The byte at square s's place in the position, for a walk that may go
 * past the board's guards (the board object reaches from -46h to 5FFh:
 * the guards, then the sliders' and the attack tables); a fault beyond. */
static inline uint8_t board_byte(struct psion_position *pos, int s)
{
    if (s < -GUARD || s > 0x5FF)
        position_fault(pos, "a square off the position");
    return *AT_SQUARE(pos, s);
}

/* A square plus a step, as Lang's 16-bit addition of the board
 * addresses (a step may be a word with a high byte of its own). */
static inline int square_add(int s, uint16_t step)
{
    return (int)(uint16_t)(BOARD_AT + s + step) - BOARD_AT;
}

/* The sliders' and the attack tables (with the gap and
 * guards between them), cleared. */
static inline void clear_attack_tables(struct psion_position *pos)
{
    memset(AT_SQUARE(pos, 0x180), 0, 0x400);
}

/* The sliders' attacks, written by the evaluation, by the attacked square:
 * the first piece a slider meets on a line, and the pieces behind it
 * (x-rays). */
struct __attribute__((may_alias)) ray { uint8_t first, xray; };
#define RAYS(eng, black, s) (*(struct ray *)(void *)AT_SQUARE(eng, ((black) ? 0x190 : 0x180) + (s)))

#endif
