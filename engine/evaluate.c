/* Richard Lang's evaluation (Psion Chess 2.13, 0259:2974..2992), its
 * start and the loop over the pieces, rewritten by hand from the lifted
 * code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The evaluation runs the handlers of the pieces in the order of the
 * piece lists: white's from its head (5A48) up to the white king, whose
 * handler goes on with black's list (from 5A4A), up to the black king,
 * whose handler finishes the evaluation (docs/stack.md, patterns 2 and
 * 5). In Lang's code this is threaded code: each handler ends with
 * lodsw; jmp ax. Here it is a loop over the handler addresses:
 *
 *   2989  nothing (a knight, a pawn, or a captured piece's slot)
 *   298C  the white king: on with black's list
 *   2E2E, 2E36, 2E3B, 2F6F, 2F77, 2F7C  the sliders (engine/sliders.c)
 *   2A3B  the black king: the end (engine/evalend.c)
 *
 * The state (struct eval) is the score so far (Lang's BP) and the work
 * list of the pins the sliders find (Lang's stack). 2974 keeps Lang's
 * registers for its callers (the search, the per-ply routines and the
 * game loop), checked at each call: the results in BP, DI, CX, SI, BX
 * and DX.
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

/* A king has been captured: a case Lang's code does not handle. Psion
 * lets a king move next to the other king when the square is defended
 * (1BD7: the enemy king does not count as an attacker of a defended
 * square, and the moving king defends the squares around it), and the
 * other king can then be taken. Make takes the king's slot out of its
 * list (the handler 2989, the square 5ABA), and the walk above runs past
 * the end of the list, into the move generator's handlers (6720 or
 * 67A0): in Lang's code a jump into whatever is there.
 *
 * Here the evaluation ends with a decisive score against the side whose
 * king is gone (black: whose list ran past 67A0): for the side that
 * moved, E000h if it took the king, 2000h if its own king is gone
 * (scores are biased by 8000h). The results are those of the normal end
 * (2CCB: BX 704C + the ply, DX the bound below it, CX and DI the score;
 * the move's flags 0), and the adapter is told (psion_notice). */
static void king_captured(struct eval *e, int black_king)
{
    psion_notice("a king was captured in the search (Psion 2.13 allows a king "
                 "next to the other king); scored as lost for its side");
    uint8_t to = (uint8_t)(get8(e->entry) & 0xEE);
    int mover_black = (get8((uint16_t)(0x5B00 + to)) & 0x80) != 0;
    e->score = (uint16_t)(mover_black != black_king ? 0xE000 : 0x2000);
    e->before = e->score;
    e->threats = e->score;
    set8((uint16_t)(e->entry + 2), 0);
    e->bound_at = (uint16_t)(0x704C + get16(0x7076));
    e->bound = get16((uint16_t)(e->bound_at - 2));
}

/* 2974: evaluate the position after the move whose entry in the move
 * list is `entry`. */
void evaluation(uint16_t entry, struct eval *e)
{
    /* The threats (702..707) and the flags (708, from the move's first
     * byte) cleared. */
    e->entry = entry;
    e->score = 0;
    e->nitems = 0;
    set16(0x0702, 0);
    set16(0x0704, 0);
    set16(0x0706, 1);
    set16(0x0708, (uint16_t)(get8(entry) & 0xEE));
    /* The pieces. */
    uint16_t at = get16(0x5A48);
    uint16_t handler = get16(at);
    at = (uint16_t)(at + 2);
    for (;;) {
        switch (handler) {
        case 0x2989:
            break;
        case 0x298C:
            at = get16(0x5A4A);
            break;
        case 0x2E2E: scan_slider(e, at, 0, BISHOP); break;
        case 0x2E36: scan_slider(e, at, 0, QUEEN); break;
        case 0x2E3B: scan_slider(e, at, 0, ROOK); break;
        case 0x2F6F: scan_slider(e, at, 1, BISHOP); break;
        case 0x2F77: scan_slider(e, at, 1, QUEEN); break;
        case 0x2F7C: scan_slider(e, at, 1, ROOK); break;
        case 0x2A3B:
            eval_finish(e);
            return;
        default:
            if ((uint16_t)(at - 2 - 0x6720) < 0x20) {
                king_captured(e, 0);
                return;
            }
            if ((uint16_t)(at - 2 - 0x67A0) < 0x20) {
                king_captured(e, 1);
                return;
            }
            psion_fault(handler, "evaluation: unknown handler");
            return;
        }
        handler = get16(at);            /* lodsw; jmp ax */
        at = (uint16_t)(at + 2);
    }
}

/* 2974 with Lang's registers: SI the move's entry; the results in BP,
 * DI, CX, SI, BX and DX. */
uint32_t psion_evaluate(struct psion_regs *r)
{
    if (r->df)
        psion_fault(0x2974, "evaluation with the direction flag set");
    struct eval e;
    evaluation(r->si, &e);
    r->bp = e.score;
    r->di = e.threats;
    r->cx = e.before;
    r->bx = e.bound_at;
    r->dx = e.bound;
    return HAND_RET;
}
