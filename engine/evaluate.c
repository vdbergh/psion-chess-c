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
 * The memory and the registers are those of Lang's code. Built with
 * -DPSION_CHECK_HANDWRITTEN, every call runs both versions and compares
 * them (see tools/lift.py).
 */
#include "psion_engine.h"
#include "handwritten.h"

#define RB(a) psion_rb((uint16_t)(a))
#define RW(a) psion_rw((uint16_t)(a))
#define WB(a, v) psion_wb((uint16_t)(a), (uint8_t)(v))
#define WW(a, v) psion_ww((uint16_t)(a), (uint16_t)(v))

static void push(struct psion_regs *r, uint16_t v)
{
    r->sp = (uint16_t)(r->sp - 2);
    WW(r->sp, v);
}

static uint16_t pop(struct psion_regs *r)
{
    uint16_t v = RW(r->sp);
    r->sp = (uint16_t)(r->sp + 2);
    return v;
}

static uint16_t lodsw(struct psion_regs *r)
{
    uint16_t v = RW(r->si);
    r->si = (uint16_t)(r->si + 2);
    return v;
}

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
 * (scores are biased by 8000h). The registers are those of the normal
 * end (2CCB: SI the move's entry, BX 704C + the ply, DX the bound below
 * it, CX and DI the score; the move's flags 0), the stack as at the
 * start, and the adapter is told (psion_notice). */
static uint32_t king_captured(struct psion_regs *r, uint16_t sp_entry, int black_king)
{
    psion_notice("a king was captured in the search (Psion 2.13 allows a king "
                 "next to the other king); scored as lost for its side");
    r->sp = sp_entry;
    r->si = pop(r);
    uint8_t to = (uint8_t)(RB(r->si) & 0xEE);
    int mover_black = (RB(0x5B00 + to) & 0x80) != 0;
    r->bp = (uint16_t)(mover_black != black_king ? 0xE000 : 0x2000);
    r->cx = r->bp;
    r->di = r->bp;
    WB(r->si + 2, 0);
    uint16_t ply = RW(0x7076);
    uint32_t sum = (uint32_t)0x704C + ply;
    r->bx = (uint16_t)sum;
    r->cf = (uint8_t)(sum >> 16);
    r->zf = r->bx == 0;
    r->sf = (uint8_t)(r->bx >> 15);
    r->pf = psion_parity[(uint8_t)r->bx];
    r->dx = RW(r->bx - 2);
    return HAND_RET;
}

/* 2974: evaluate the position after the move whose entry in the move
 * list is at SI. Returns the address its ret pops; the score is in BP
 * (see psion_eval_finish). */
uint32_t psion_evaluate(struct psion_regs *r)
{
    if (r->df)
        psion_fault(0x2974, "evaluation with the direction flag set");

    /* The move's entry, for the end (2CCC); the threats (702..707) and
     * the flags (708, from the move's first byte) cleared. */
    push(r, r->si);
    WW(0x0702, 0);
    WW(0x0704, 0);
    WW(0x0706, 1);
    r->ax = (uint16_t)(RB(r->si) & 0xEE);
    r->si = (uint16_t)(r->si + 1);
    WW(0x0708, r->ax);
    r->di = 0x070A;
    r->bp = 0;
    push(r, r->bp);             /* the end of the work list */
    uint16_t sp_entry = (uint16_t)(r->sp + 2);  /* the move's entry on top */

    /* The pieces. */
    r->si = RW(0x5A48);
    r->ax = lodsw(r);
    for (;;) {
        uint32_t res;
        switch (r->ax) {
        case 0x2989:
            r->ax = lodsw(r);
            continue;
        case 0x298C:
            r->si = RW(0x5A4A);
            r->ax = lodsw(r);
            continue;
        case 0x2E2E:
            res = psion_scan_bishop_white(r);
            break;
        case 0x2E36:
            res = psion_scan_queen_white(r);
            break;
        case 0x2E3B:
            res = psion_scan_rook_white(r);
            break;
        case 0x2F6F:
            res = psion_scan_bishop_black(r);
            break;
        case 0x2F77:
            res = psion_scan_queen_black(r);
            break;
        case 0x2F7C:
            res = psion_scan_rook_black(r);
            break;
        case 0x2A3B:
            return psion_eval_finish(r);
        default:
            if ((uint16_t)(r->si - 2 - 0x6720) < 0x20)
                return king_captured(r, sp_entry, 0);
            if ((uint16_t)(r->si - 2 - 0x67A0) < 0x20)
                return king_captured(r, sp_entry, 1);
            psion_fault(r->ax, "evaluation: unknown handler");
            return 0;
        }
        if (!(res & HAND_JUMP))
            psion_fault(r->ax, "evaluation: a handler returned");
        /* The handler has loaded the next one into AX (lodsw). */
    }
}
