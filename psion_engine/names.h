/* The names of the numbers in Lang's data (psion_engine/data.c). The data holds
 * them as addresses in his program: of his tables, his piece handlers and
 * his per-ply routines. Here they are names only: the tables' are handles
 * for eval8() and AT() (vars_position.h), the others the cases of a switch.
 * The names of the places in his constant tables are in data.h.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_NAMES_H
#define PSION_NAMES_H

/* --- The evaluation's tables ------------------------------------- */

enum eval_table {
    /* Values by square, a word each: AT(). */
    KNIGHTS = 0x6100,
    PAWNS = 0x6200,
    BISHOPS = 0x6300,
    ROOKS = 0x6400,
    QUEENS = 0x6500,
    KINGS = 0x6600,
    /* By an attack count, a byte each. */
    LEAST_VALUE = 0x6800,           /* the value of the least attacker */
    LEAST_OFF = 0x6900,             /* the count without it */
    /* By a byte of file bits, a byte each. */
    FILES_BLACK = 0x6A00,           /* the pawns on these files */
    FILES_WHITE = 0x6B00,
    FILES_PASSED = 0x6C00,          /* the passed pawns */
    FILES_AWAY = 0x6D00             /* the files not on or beside these */
};

enum { WHITE, BLACK };
#define BLACK_HALF 0x10             /* black's values, right of white's */
/* A square by its name: SQ('g', 1). */
#define SQ(file, rank) ((8 - (rank)) * 0x20 + ((file) - 'a') * 2)
/* The value of a side's piece on the square sq. */
#define AT(table, black, sq) ((uint16_t)((table) + ((black) ? BLACK_HALF : 0) + (sq)))

/* --- The pieces' handlers ---------------------------------------- */

/* The evaluation's: what it does with a piece (psion_engine/evaluate.c). */
enum eval_handler {
    EVAL_NOTHING = 0x2989,          /* a knight, a pawn, an empty slot */
    EVAL_WHITE_KING = 0x298C,
    EVAL_WHITE_BISHOP = 0x2E2E,
    EVAL_WHITE_QUEEN = 0x2E36,
    EVAL_WHITE_ROOK = 0x2E3B,
    EVAL_BLACK_KING = 0x2A3B,
    EVAL_BLACK_BISHOP = 0x2F6F,
    EVAL_BLACK_QUEEN = 0x2F77,
    EVAL_BLACK_ROOK = 0x2F7C
};

/* The move generator's (psion_engine/movegen.c). */
enum gen_handler {
    GEN_NOTHING = 0x30DA,           /* an empty slot */
    GEN_QUEEN = 0x3146,
    GEN_ROOK = 0x314B,
    GEN_BISHOP = 0x3153,
    GEN_KNIGHT = 0x31C8,
    GEN_PAWN = 0x3213,
    GEN_BLACK_KING = 0x3320,
    GEN_WHITE_KING = 0x3325
};

/* The pinned pieces' (psion_engine/evalend.c), and the sides' tables of their
 * sliders' attacks (RAYS). */
enum pin_handler {
    PIN_SLIDER = 0x2993,
    PIN_KNIGHT = 0x29C4,
    PIN_PAWN = 0x29DF
};
enum { PIN_WHITE_RAYS = 0x180, PIN_BLACK_RAYS = 0x190 };

/* --- The per-ply routines (psion_engine/plies.c, search.c) ------------- */

enum ply_routine {
    ROUTINE_DEEPER = 0x1633,
    ROUTINE_BUDGET_4 = 0x175A,      /* by the depth budget: 4 more, */
    ROUTINE_BUDGET = 0x1778,        /* or the budget */
    ROUTINE_BOUND = 0x1796,
    ROUTINE_QUIESCENCE = 0x1821,
    ROUTINE_QUIESCENCE_CHECKS = 0x186D,
    ROUTINE_MARGIN_5 = 0x1895,
    ROUTINE_MARGIN_8 = 0x18DA,
    ROUTINE_MARGIN_23 = 0x18FC,
    ROUTINE_MARGIN_44 = 0x1919,
    ROUTINE_MARGIN_96 = 0x1934,
    /* The even steps', which the engine does not have. */
    ROUTINE_EVEN_DEEPER = 0x163A,
    ROUTINE_EVEN_LAST = 0x1706,
    ROUTINE_EVEN_BEYOND = 0x1754
};

#endif
