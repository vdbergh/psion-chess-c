/* Interface of the Psion Chess engine.
 *
 * The engine (the C files in engine/) is Richard Lang's chess engine of
 * Psion Chess 2.13, translated to C: freely distributable by permission
 * of Richard Lang, and not under this project's MIT licence. This header is the only contact between it and
 * the code written for this project (adapter/): the adapter calls the
 * engine through psion_engine_call(), and the engine calls out only
 * through the host functions declared below, which the adapter
 * implements.
 */
#ifndef PSION_ENGINE_H
#define PSION_ENGINE_H

#include <stdint.h>
#include "../machine/machine.h"
#include "psion_stops.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Run the engine's routine at the given offset (in Psion's code
 * segment 0259) with the registers in *r, until it returns. A return
 * address is pushed on the engine's stack (at r->sp) first. On return,
 * *r holds the registers as the routine left them. */
void psion_engine_call(uint16_t entry, struct psion_regs *r);

/* Goes on from the instruction at entry, as if the engine had got
 * there itself (nothing is pushed: e.g. from a stop point), until it
 * reaches one of the stop points in the mask `stops` (PSION_STOP_xxxx
 * from psion_stops.h, made with tools/lift.py --stops). Returns the
 * address of that stop point, with the registers there in *r. An entry
 * that is itself a stop point goes on past it (so a run can go on from
 * the stop point where the last one ended, and stop there again when
 * the engine gets back to it). The engine
 * must not return from where it was entered (that would pop a return
 * address that is not there). */
uint16_t psion_engine_run(uint16_t entry, uint32_t stops, struct psion_regs *r);

/* The engine's data: the part of its data segment from
 * psion_engine_data_offset on (engine/data.c), as Psion's files have it
 * before Psion starts. */
extern const uint16_t psion_engine_data_offset, psion_engine_data_size;

/* With -DPSION_ACCESS (the harness's build): when set, each routine
 * rewritten by hand runs its lifted version instead, so that the two can
 * be compared over whole searches (tests/handdiff.sh). */
extern int psion_lifted_only;
extern const uint8_t psion_engine_data[];

/* Implemented by the adapter. */

/* The engine calls or jumps to an address outside its own code: one of
 * the stubs that call Psion's compiled code (3510..361A). The registers
 * are in *r and may be changed. Returns 0 if the address is unknown.
 * After the call the engine continues as after a near return (for a
 * call) or returns itself (for a jump). */
int psion_host_call(uint16_t addr, struct psion_regs *r);

/* The engine hit something the model does not handle (a division
 * fault, an unknown address). Does not return. */
void psion_fault(uint16_t ip, const char *what);

/* The engine met a case that Lang's code does not handle, and went on in
 * a way of its own (e.g. a king captured in the search: see
 * engine/evaluate.c). For the adapter to report. */
void psion_notice(const char *what);

/* Only when the engine is compiled with -DPSION_TRACE: called at the
 * instructions chosen with tools/lift.py --trace (by default make, at
 * 1C5C, and the recording of a move in the game, at 0C26), with the
 * registers at that point. */
void psion_trace(uint16_t addr, const struct psion_regs *r);

#ifdef __cplusplus
}
#endif

#endif
