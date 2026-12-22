/* The names of the numbers in Lang's data (psion_engine/data.c). The data holds
 * them as addresses in his program: of his tables, his piece handlers and
 * his per-ply routines. Here they are names only: the tables' are offsets
 * for data8() and data16() or handles for eval8() and AT()
 * (vars_position.h), the others the cases of a switch.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_NAMES_H
#define PSION_NAMES_H

/* --- The tables in the data -------------------------------------- */

enum data_table {
    /* The search. */
    DATA_STEP_BUDGET = 0x0408,      /* the depth budget for each step */
    DATA_STEP_PLIES = 0x0416,       /* the plies' routines: words around the
                                       row of 10h bytes for the step's low
                                       bits (ply_schedule()) */
    DATA_LEVEL_TIMES = 0x0417,      /* each level's time per move */
    DATA_BOOK = 0x095C,             /* the opening book (psion_engine/book.c) */

    /* The board. */
    DATA_LINE_STEP = 0x055C,        /* by the difference of two squares: the
                                       step from one to the other, */
    DATA_LINE_KINDS = 0x055D,       /* and the kinds of pieces that move so */
    DATA_FILE_BIT = 0x065C,         /* the files' bits */
    DATA_KING_ESCAPES = 0x067A,     /* the king's steps, for a reply */
    DATA_SLIDER_STEPS = 0x0717,     /* the generator's steps: the queen's,
                                       from the bishop's or the rook's on */
    DATA_BISHOP_STEPS = 0x0717,
    DATA_QUEEN_STEPS = 0x0719,
    DATA_ROOK_STEPS = 0x071B,
    DATA_KNIGHT_STEPS = 0x071E,
    DATA_KING_STEPS = 0x0726,
    DATA_BACK_RANK_BLACK = 0x072E,  /* the start position's back ranks */
    DATA_BACK_RANK_WHITE = 0x0736,
    DATA_PIECES = 0x073E,           /* 8 bytes a piece code: the evaluation's
                                       handler, the generator's, the kind and
                                       the values' table */
    DATA_PINS = 0x077E,             /* 8 bytes a piece code: the side's
                                       sliders' table, the steps, the pin's
                                       handler, the weight */

    /* The evaluation. */
    DATA_EXCHANGES = 0x06EC,        /* 3 bytes: attack counts, what the least
                                       piece among them counts, its value */
    DATA_PIECE_VALUES = 0x082E,     /* the pieces' values after the knight's */
    DATA_STORM_QUEENSIDE = 0x0834,  /* the pawn storms, by black's wing */
    DATA_STORM_KINGSIDE = 0x083D,
    DATA_MATERIAL = 0x0846,         /* the material by kind */
    DATA_CENTRE_PAWNS = 0x084C,     /* the centre pawns' corrections */
    DATA_CORNERS_A = 0x0862,        /* the bishop and knight ending: pairs of
                                       squares, by the bishop's colour, */
    DATA_CORNERS_B = 0x0867,
    DATA_CORNER_EDGE = 0x086C,      /* and the values by the edges */
    DATA_CORNER_EDGE_2 = 0x0873,
    DATA_AROUND = 0x0876,           /* the steps around a square */
    DATA_SHELTER_QUEENSIDE = 0x087F,/* the pawns of the king's shelter */
    DATA_SHELTER_KINGSIDE = 0x088C,

    /* 8 values, by file or by rank, for the pieces' tables */
    DATA_RANKS_MINOR = 0x0899,      /* the knights: before the ending */
    DATA_FILES_MINOR = 0x08A1,
    DATA_FILES_ROOK = 0x08A9,
    DATA_RANKS_ROOK = 0x08B1,
    DATA_FILES_BISHOP = 0x08B9,     /* the queens' too */
    DATA_RANKS_BISHOP = 0x08C1,
    DATA_RANKS_QUEEN = 0x08C9,
    DATA_CENTRE = 0x08D1,           /* the ending's: the knights, the kings */
    DATA_KING_RANKS_LATE = 0x0909,
    DATA_KING_RANKS = 0x08F9,       /* the kings before that */
    DATA_KING_FILES = 0x0901,
    DATA_KING_FILES_ENDING = 0x0921,
    DATA_KING_EDGE = 0x0911,        /* the kings without pawns */

    /* the pawns' values by rank, by the game's phase */
    DATA_PAWNS_OPENING = 0x08D9,
    DATA_PAWNS_MIDDLE = 0x08E1,
    DATA_PAWNS_LATE = 0x08E9,
    DATA_PAWNS_ENDING = 0x08F1,

    /* the pawns' values by file, and what a gap costs */
    DATA_FILES_KINGSIDE = 0x0929,   /* by the king's wing */
    DATA_FILES_QUEENSIDE = 0x0931,
    DATA_FILES_LATE = 0x0939,
    DATA_FILES_ENDING = 0x0941,
    DATA_GAPS_ENDING = 0x0948,
    DATA_GAPS = 0x0950
};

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
