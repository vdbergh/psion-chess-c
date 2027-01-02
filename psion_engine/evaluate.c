/* Richard Lang's evaluation (Psion Chess 2.13): its start and the loop over
 * the pieces.
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The evaluation runs the handlers of the pieces in the order of the piece
 * lists: white's from its head (the pieces but the pawns) up to the white
 * king, whose handler goes on with black's list, up to the black king,
 * whose handler finishes the evaluation (psion_engine/evalend.c). Only the
 * sliders have more to do (psion_engine/sliders.c).
 *
 * The state (struct eval) is the score so far and the list of the pins the
 * sliders find.
 */
#include "psion_engine.h"
#include "eval.h"
#include "vars_searcher.h"

/* A king has been captured: a case Lang's code does not handle. Psion lets a
 * king move next to the other king when the square is defended by another
 * of its pieces (the enemy king does not count as an attacker of a defended
 * square), and the other king can then be taken.
 * Make takes the king's slot out of its list, and the walk below runs past
 * the end of the list, into the move generator's handlers: in Lang's code a
 * jump into whatever is there.
 *
 * Here the evaluation ends with a decisive score against the side whose king
 * is gone: for the side that moved, E000h if it took the king, 2000h if its
 * own king is gone (scores are biased by 8000h). The results are those of the
 * normal end (the move's flags 0), and the adapter is told (struct
 * psion_callbacks' notice). */
static void king_captured(struct psion_searcher *sr, struct eval *e, int black_king)
{
    host_notice_once(sr, NOTICE_KING, "a king was captured in the search (Psion 2.13 allows a king "
                "next to the other king); scored as lost for its side");
    uint8_t to = (uint8_t)(ENTRY(sr, e->entry)->to & 0xEE);
    int mover_black = (CELL(sr, to).piece & 0x80) != 0;
    e->score = (uint16_t)(mover_black != black_king ? 0xE000 : 0x2000);
    e->before = e->score;
    e->threats = e->score;
    ENTRY(sr, e->entry)->target = 0;
    e->bound_p2 = (uint16_t)(PLY2(sr) + 2);
    e->bound = BOUND(sr, PLY2(sr));
}

/* Evaluate the position after the move whose entry in the move
 * list is `entry`. */
void evaluation(struct psion_searcher *sr, uint16_t entry, struct eval *e)
{
    /* The threats and the flags cleared (the mark from the move's to-square). */
    e->entry = entry;
    e->score = 0;
    e->nitems = 0;
    SCRATCH(sr)->mine[0] = SCRATCH(sr)->mine[1] = 0;
    SCRATCH(sr)->theirs[0] = SCRATCH(sr)->theirs[1] = 0;
    SCRATCH(sr)->threat_sq = 1;
    SCRATCH(sr)->mark = ENTRY(sr, entry)->to & 0xEE;
    SCRATCH(sr)->marks = 0;
    /* The pieces: white's from its head, then black's. */
    int black = 0;
    int n = POSV(sr)->head[0];
    for (;; n++) {
        if (n == 16) {
            /* The side's king is gone, and Lang's walk runs past its
             * list. */
            king_captured(sr, e, black);
            return;
        }
        uint16_t handler = PIECES(sr, black)->eval[n];
        switch (handler) {
        case EVAL_NOTHING:
            break;
        case EVAL_WHITE_KING:
            black = 1;
            n = POSV(sr)->head[1] - 1;
            break;
        case EVAL_WHITE_BISHOP: scan_slider(PSION_POS(sr), e, n, 0, BISHOP); break;
        case EVAL_WHITE_QUEEN: scan_slider(PSION_POS(sr), e, n, 0, QUEEN); break;
        case EVAL_WHITE_ROOK: scan_slider(PSION_POS(sr), e, n, 0, ROOK); break;
        case EVAL_BLACK_BISHOP: scan_slider(PSION_POS(sr), e, n, 1, BISHOP); break;
        case EVAL_BLACK_QUEEN: scan_slider(PSION_POS(sr), e, n, 1, QUEEN); break;
        case EVAL_BLACK_ROOK: scan_slider(PSION_POS(sr), e, n, 1, ROOK); break;
        case EVAL_BLACK_KING:
            eval_finish(sr, e);
            return;
        default:
            searcher_fault(sr, "evaluation: unknown handler");
            return;
        }
    }
}
