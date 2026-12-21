/* The engine's data, by name (1 of 3): the position's (struct
 * psion_position), and what the three parts share: Psion's variables,
 * once in its 64 KB data segment, as C objects, and where the code still
 * reaches data by Lang's addresses (the board, the evaluation's tables,
 * the piece lists), psion_place() and the helpers below say where it
 * lives. vars_searcher.h adds the search's part, vars_engine.h the
 * engine's; each includes the one before, so that a file sees only the
 * part it works on (docs/engine.md, "The data").
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_VARS_POSITION_H
#define PSION_VARS_POSITION_H

#include "psion_engine.h"
#include <string.h>

/* The engine's data, in three nested parts (phase 11 of
 * docs/porting/plan.md): the engine (vars_engine.h) holds the search
 * (vars_searcher.h), which holds the position (here). A function is
 * given the smallest part that holds what it uses. The macros reach a
 * part's objects through an accessor of that part, and take the part
 * or a larger one: PSION_POS(x) is the position of x, PSION_SEARCH(x)
 * its search (both _Generic, completed in each header as its part's
 * type is defined; a part beyond those included is a compile error). */
#define PSION_ACCESS static inline __attribute__((always_inline))
#define VIEW_CHECK(type, field, at, base) \
    _Static_assert(__builtin_offsetof(type, field) == (at) - (base), \
                   #type "." #field " at " #at)

/* The piece lists (see PIECES below). */
struct pieces {
    uint16_t eval[16], gen[16], at[16], flags[16];
};

/* The position's part of Lang's state: the side to move and the plies
 * since the last irreversible move, the kings' values (at their own
 * addresses in Lang's data, loaded so: engine/views.c). */
struct pos_state {
    uint16_t king_white;    /* 5A62: the value of the white king's move
                               (castling or not), by the set-up */
    uint16_t king_black;    /* 5A64: the same for black (negated) */
    uint8_t side;           /* 5A72: bit 7 the side to move (black), the
                               game's phase in the low bits */
    uint8_t reversible;     /* 5A73: the plies since the last
                               irreversible move */
};
#define PSTATE(eng) (&psion_pstate(eng))

/* The position's variables (5A42..5A61). */
struct __attribute__((may_alias)) pos_vars {
    uint16_t balance;       /* 5A42: material and position, 8000h biased */
    int16_t first[2];       /* 5A44 white, 5A46 black: the first slot in
                               use, by number (Lang's: the address of
                               its square's word; while the set-up fills
                               the lists, the next slot's - 40h) */
    int16_t head[2];        /* 5A48, 5A4A: the first slot without the
                               pawns, by number (Lang's: the address of
                               its handler) */
    uint16_t king_at;       /* 5A4C: the king's square (escape.c; Lang's
                               board address, the same low byte) */
    uint8_t parity;         /* the repetition test's parity (repeat.c;
                               in Lang's code the low byte of 5A4C: each
                               use writes it before it reads it) */
    uint8_t unused;
    uint8_t pawn_files[16]; /* 5A50: a byte of file bits per rank and
                               side (the pawns' masks) */
    uint8_t pawn_score;     /* 5A60: the pawn structure's score */
    uint8_t last_file;      /* 5A61: the last file bit */
};
VIEW_CHECK(struct pos_vars, first, 0x5A44, 0x5A42);
VIEW_CHECK(struct pos_vars, head, 0x5A48, 0x5A42);
VIEW_CHECK(struct pos_vars, king_at, 0x5A4C, 0x5A42);
VIEW_CHECK(struct pos_vars, pawn_files, 0x5A50, 0x5A42);
VIEW_CHECK(struct pos_vars, pawn_score, 0x5A60, 0x5A42);
_Static_assert(sizeof(struct pos_vars) == 0x20, "pos_vars");
#define POSV(eng) (&psion_posv(eng))

/* The move generator's and the evaluation's scratch (06FC..0709). */
struct scratch {
    uint16_t skip;          /* 06FC: the generator's second move left out */
    uint16_t unused_06fe;   /* 06FE: the generator's SP in Lang's code */
    uint16_t slider;        /* 0700: the sliders' saved score (sliders.c) */
    uint8_t mine[2];        /* 0702: the two largest threats to the side
                               to move */
    uint8_t theirs[2];      /* 0704: the two largest to the other side */
    uint8_t threat_sq;      /* 0706: the square of the largest */
    uint8_t unused_0707;
    uint8_t mark;           /* 0708: the moved piece's to-square, or the
                               checking piece's slot; bit 4 the other
                               side's turn in the exchanges */
    uint8_t marks;          /* 0709: the evaluation's flags for the entry
                               (80h check, 40h, 18h, 10h) */
};
_Static_assert(sizeof(struct scratch) == 0x0E, "scratch");
#define SCRATCH(eng) (&psion_scratch(eng))

/* The position (see PSION_POS above). */
struct psion_position {
    struct pos_vars posv;
    struct pos_state pstate;
    uint8_t o_board[0x646] __attribute__((aligned(16)));
    uint8_t o_tables[0xD00] __attribute__((aligned(16)));
    struct pieces pieces[2];
    struct scratch scratch;
    /* The writes of 0 to the search board (support/support.h). */
    unsigned long long board_zeros;
};

PSION_ACCESS unsigned long long *psion_board_zeros_(struct psion_position *pos) { return &pos->board_zeros; }
PSION_ACCESS struct pos_vars *psion_posv_(struct psion_position *pos) { return &pos->posv; }
PSION_ACCESS struct pos_state *psion_pstate_(struct psion_position *pos) { return &pos->pstate; }
PSION_ACCESS uint8_t *psion_o_board_(struct psion_position *pos) { return pos->o_board; }
PSION_ACCESS uint8_t *psion_o_tables_(struct psion_position *pos) { return pos->o_tables; }
PSION_ACCESS struct pieces *psion_pieces_(struct psion_position *pos) { return pos->pieces; }
PSION_ACCESS struct scratch *psion_scratch_(struct psion_position *pos) { return &pos->scratch; }
PSION_ACCESS struct psion_position *psion_pos_self_(struct psion_position *pos) { return pos; }
#define PSION_POS(x) (_Generic((x), struct psion_position *: psion_pos_self_)(x))
#define psion_board_zeros(eng) (*psion_board_zeros_(PSION_POS(eng)))
#define psion_posv(eng) (*psion_posv_(PSION_POS(eng)))
#define psion_pstate(eng) (*psion_pstate_(PSION_POS(eng)))
#define psion_o_board(eng) (psion_o_board_(PSION_POS(eng)))
#define psion_o_tables(eng) (psion_o_tables_(PSION_POS(eng)))
#define psion_pieces(eng) (psion_pieces_(PSION_POS(eng)))
#define psion_scratch(eng) (*psion_scratch_(PSION_POS(eng)))

/* Lang's addresses still named: his data's time per move for each level
 * and depth budget for each step, and the entry of the move made last
 * (5A6E, in the state: ENTRY(V_LAST_MOVE)). */
#define V_LEVEL_TIMES     0x0417  /* bytes: each level's time per move */
#define V_STEP_DEPTH      0x0408  /* bytes: the depth budget for each step */
#define V_LAST_MOVE       0x5A6E  /* the move made last (its entry) */

/* The engine's data in C objects (docs/porting/data.md): structures with named
 * fields, and byte arrays for the regions still reached by Lang's
 * addresses (the move lists, the history, the evaluation's tables, the
 * board).
 *
 * Any byte order (phase 8, step 5): a word Lang's code also reads as
 * two bytes is kept as its two bytes, low first (struct entry, struct
 * cell, struct att, and ml16(), eval16() over the byte
 * arrays); a word kept as a uint16_t is only read as that word. */
/* Where Lang's address `a` lives, for the data still reached by his
 * addresses: in the object of its region (engine/views.c), laid out as
 * his. Anything else is a fault. With a constant address the choice is
 * made by the compiler. */
#define PLACE(obj, base, a) ((obj) + (uint16_t)((uint16_t)(a) - (base)))
#define IN(a, lo, hi) ((uint16_t)((uint16_t)(a) - (lo)) <= (hi) - (lo))
#define BOARD_PLACE(eng, a) PLACE(psion_o_board(eng), 0x5ABA, a)   /* 5ABA..60FF */
/* The regions of psion_place(), in its order (the first that holds an
 * address wins): the object, its base address, the region's range; the
 * position's here, the rest of the search's and of the engine's in
 * their headers. */
#define PSION_REGIONS_POSITION(eng, X) \
    X(psion_o_board(eng), 0x5ABA, 0x5ABA, 0x60FF) \
    X((uint8_t *)psion_pieces(eng), 0x6700, 0x6700, 0x67FF) \
    X(psion_o_tables(eng), 0x6100, 0x6100, 0x6DFF) \
    X((uint8_t *)&psion_posv(eng), 0x5A42, 0x5A42, 0x5A61)

__attribute__((noreturn)) void psion_place_fault(uint16_t a);

/* The region's object, by comparing with each region in turn: chosen by
 * the compiler for a constant address. The move entries, which most of
 * the addresses not known when compiling are, have ENTRY() below; the
 * others are few (phase 11: the 64 KB table that mapped every address
 * to its region is gone). psion_place() takes the engine, the search or
 * the position, and reaches their regions only: a constant address
 * beyond them is an error when compiling (psion_place_beyond()). */
void psion_place_beyond(void) __attribute__((error("an address beyond the part of the engine given")));
#define PSION_PLACE_X(obj, base, lo, hi) \
    if (IN(a, lo, hi)) return PLACE(obj, base, a);
static inline __attribute__((always_inline)) uint8_t *psion_place_position_(struct psion_position *pos, uint16_t a)
{
    PSION_REGIONS_POSITION(pos, PSION_PLACE_X)
    if (__builtin_constant_p(a))
        psion_place_beyond();
    psion_place_fault(a);
}
#define psion_place(x, a) (_Generic((x), struct psion_position *: psion_place_position_)((x), (a)))
#define VIEW(eng, type, at) ((type *)(void *)psion_place(eng, (uint16_t)(at)))

/* Lang's constant data: the tables and the book (DS:0360..263F, from
 * Chess2.ovl: engine/data.c), read from there rather than from the data
 * segment's image. Only for the parts the engine never writes
 * (docs/porting/data.md). */
#define LANG_DATA_OFFSET 0x0360
static inline uint8_t data8(uint16_t a)
{
    return psion_engine_data[(uint16_t)(a - LANG_DATA_OFFSET)];
}
static inline uint16_t data16(uint16_t a)
{
    return (uint16_t)(data8(a) | data8((uint16_t)(a + 1)) << 8);
}

/* The evaluation's tables (DS:6100..6DFF): built before each search, or
 * at the start of a game. 6100..66FF are 0x88 tables of words (a row of
 * 20h bytes a rank: the pieces' at 6100, 6300, 6400, 6500, the squares'
 * at 6200, the kings' at 6600); 6800..6DFF bytes by rank and file
 * (6800, 6900), by a byte of eight files' bits (6A00..6CFF) and whether
 * a byte is a square (6D00). The engine addresses them as Lang does, by
 * his addresses (a table's base and a square's offset: his data names
 * the tables so), a byte at a time. (6700..67FF, the piece lists, are
 * the position's.) */
/* They are the position's: the helpers take the position, and through
 * the macros an engine or a position (PSION_POS). */
static inline uint8_t *eval_at_(struct psion_position *pos, uint16_t a)
{
    return psion_o_tables(pos) + (uint16_t)(a - 0x6100);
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
#define eval_at(x, a) eval_at_(PSION_POS(x), a)
#define eval8(x, a) eval8_(PSION_POS(x), a)
#define eval16(x, a) eval16_(PSION_POS(x), a)
#define set_eval8(x, a, v) set_eval8_(PSION_POS(x), a, v)
#define set_eval16(x, a, v) set_eval16_(PSION_POS(x), a, v)

/* The position (docs/porting/data.md, "The position"). A square is Lang's byte:
 * row × 20h + file × 2 (a8 = 00, h1 = EEh). The code computes with a
 * square as an int offset from a8 (the guards are at -46h..-1 and
 * 100h..145h), and these say where its data is: one object laid out as
 * Lang's memory from 5ABA to 60FF (the board, the sliders' and the
 * attack tables), and the piece lists. A slot keeps its square
 * (SQUARE_OF; CAPTURED for a captured piece), as a uint16_t: Lang's
 * board address less BOARD_AT, whose low byte is 0, so that the low byte
 * and the differences are his. */

/* The search board (5ABA..5C45): a word per square, the piece's code and
 * its slot's byte (the low byte of the slot's address: 00..1E white,
 * 80..9E black); FFFF off the board. Its writes of 0 are the node count
 * (support.h, PSION_ZERO). */
struct cell {
    uint8_t piece, slot;    /* as a word (cell_word()), the piece low */
};
#define BOARD_AT 0x5B00
#define GUARD 0x46      /* the guard rows: squares -46h..-1, 100h..145h */
#define CELL(eng, s) (*(struct cell *)(void *)BOARD_PLACE(eng, BOARD_AT + (s)))
static inline uint16_t cell_word(struct psion_position *pos, int s)
{
    return (uint16_t)(CELL(pos, s).piece | CELL(pos, s).slot << 8);
}
static inline void set_cell(struct psion_position *pos, int s, uint16_t v)
{
    PSION_ZERO(pos, (uint16_t)(BOARD_AT + s), v);
    CELL(pos, s).piece = (uint8_t)v;
    CELL(pos, s).slot = (uint8_t)(v >> 8);
}
static inline void set_piece(struct psion_position *pos, int s, uint8_t v)
{
    PSION_ZERO(pos, (uint16_t)(BOARD_AT + s), v);
    CELL(pos, s).piece = v;
}
static inline void set_slot(struct psion_position *pos, int s, uint8_t v)
{
    PSION_ZERO(pos, (uint16_t)(BOARD_AT + s + 1), v);
    CELL(pos, s).slot = v;
}

/* The piece lists (6700 white, 6780 black): 16 slots a side, the king's
 * the last. A slot's four words are 20h bytes apart: the evaluation's
 * handler, the move generator's, the square (SQUARE_OF(); CAPTURED for
 * a captured piece: Lang's 5ABA, the first guard) and the flags. */
#define PIECES(eng, black) (&psion_pieces(eng)[(black) ? 1 : 0])
#define SQUARE_OF(eng, black, n) ((int)(int16_t)PIECES(eng, black)->at[n])
#define CAPTURED ((uint16_t)-GUARD)     /* a captured piece's square
                                           (Lang's 5ABA, the first guard) */
/* A slot's byte on the board. */
#define SLOT_BYTE(black, n) ((uint8_t)(((black) ? 0x80 : 0) | (n) << 1))
/* Lang's address of a slot's square word (6740.., 67C0..): where the
 * attack test's walk of a list stands (it can go past the list's end). */
#define SLOT_AT(black, n) ((uint16_t)(((black) ? 0x67C0 : 0x6740) + 2 * (n)))
/* A slot's square word by its address (6740..675F, 67C0..67DF), as
 * Lang's code walks the lists. A walk can run past a list's end when a
 * king has been captured (engine/evaluate.c), and reads on as Lang's. */
static inline uint16_t at_word(struct psion_position *pos, uint16_t a)
{
    if ((uint16_t)(a - 0x6740) < 0x20 || (uint16_t)(a - 0x67C0) < 0x20)
        return PIECES(pos, (a & 0x80) != 0)->at[(a >> 1) & 0x0F];
    /* Past a list's end: another word, which Lang's code takes as a
     * board address (BOARD_AT + the square). */
    uint16_t w;
    if (IN(a, 0x6700, 0x67FE) && !(a & 1))
        w = ((const uint16_t *)psion_pieces(pos))[(a - 0x6700) / 2];
    else {
        /* The piece lists' other bytes, or the evaluation's tables
         * around them (6100..6DFF): the only regions a walk reaches. */
        const uint8_t *p;
        if (IN(a, 0x6700, 0x67FE))
            p = (const uint8_t *)psion_pieces(pos) + (a - 0x6700);
        else if (a == 0x67FF)           /* a byte of each */
            return (uint16_t)((((const uint8_t *)psion_pieces(pos))[0xFF] |
                               psion_o_tables(pos)[0x6800 - 0x6100] << 8) - BOARD_AT);
        else if (IN(a, 0x6100, 0x6DFE))
            p = psion_o_tables(pos) + (a - 0x6100);
        else
            psion_place_fault(a);
        w = (uint16_t)(p[0] | p[1] << 8);
    }
    return (uint16_t)(w - BOARD_AT);
}

/* The attack counts (5E00 white, 5F80 black, + the attacked square): the
 * even byte counts pawns (40h each) and knights (1 each), the odd byte
 * the king's and the other steps. */
struct att {
    uint8_t near, steps;    /* as a word (att_word()), near low */
};
#define ATTACKS(eng, black, s) (*(struct att *)(void *)BOARD_PLACE(eng, ((black) ? 0x5F80 : 0x5E00) + (s)))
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
        psion_fault((uint16_t)(BOARD_AT + s), "a square off the position");
    return *BOARD_PLACE(pos, BOARD_AT + s);
}

/* A square plus a step, as Lang's 16-bit addition of the board
 * addresses (a step may be a word with a high byte of its own). */
static inline int square_add(int s, uint16_t step)
{
    return (int)(uint16_t)(BOARD_AT + s + step) - BOARD_AT;
}

/* The sliders' and the attack tables (5C80..607F, with the gap and
 * guards between them), cleared. */
static inline void clear_attack_tables(struct psion_position *pos)
{
    memset(BOARD_PLACE(pos, 0x5C80), 0, 0x400);
}

/* The sliders' attacks, written by the evaluation (5C80 white, 5C90
 * black, + the square: the left and right halves of each row): the first
 * piece a slider meets on a line (the even byte), and the pieces behind
 * it (x-rays, the odd byte). */
struct __attribute__((may_alias)) ray { uint8_t first, xray; };
#define RAYS(eng, black, s) (*(struct ray *)(void *)BOARD_PLACE(eng, ((black) ? 0x5C90 : 0x5C80) + (s)))

#endif
