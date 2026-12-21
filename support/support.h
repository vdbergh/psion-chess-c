/* Support for the engine, written for this project: the parity of a
 * byte (Lang's code uses the parity flag to tell piece codes apart), and
 * the count of the writes of 0 to the search board, which is the
 * analysis's node count. (Until phase 8, docs/porting/plan.md, this was
 * machine/, the model of the 8086 the lifted engine ran on.)
 *
 * Written for this project; contains nothing from Psion Chess.
 */
#ifndef PSION_SUPPORT_H
#define PSION_SUPPORT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Parity of a byte: 1 if the number of set bits is even (PF). */
extern const uint8_t psion_parity[256];

/* The writes of 0 by the engine to the search board (its squares, by their int
 * offset from a8, s): the analysis counts nodes by them, two
 * per node (make lifts the piece from its square, unmake clears the
 * square it went to), as psion-uci does. The count, psion_board_zeros,
 * is the position's (engine/vars_position.h). */
#define PSION_ZERO(eng, s, v) do { if (!(v) && (uint16_t)(s) < 0x100) \
    psion_board_zeros(eng)++; } while (0)

#ifdef __cplusplus
}
#endif

#endif
