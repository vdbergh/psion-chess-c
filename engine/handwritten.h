/* Routines of Lang's engine rewritten by hand (phase 6b, see
 * docs/plan.md). Each replaces the lifted routine at the same address:
 * it takes the registers in *r as the lifted routine would, leaves them
 * and memory as it would, and returns the address its ret pops.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#ifndef PSION_HANDWRITTEN_H
#define PSION_HANDWRITTEN_H

#include "psion_engine.h"

/* engine/movegen.c */
uint32_t psion_gen_moves(struct psion_regs *r);          /* 30B0 */
uint32_t psion_gen_moves_except(struct psion_regs *r);   /* 30B4 */

#endif
