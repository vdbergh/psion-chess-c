/* The adapter's host functions (see host.c). Written for this project. */
#ifndef PSION_HOST_H
#define PSION_HOST_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct psion_regs;

/* Calls of each stub, indexed by address - 0x3500. */
extern unsigned long host_calls[0x3620 - 0x3500];

/* Keyboard polls (stub 35CD) so far. */
extern unsigned long host_polls;

/* Called at each keyboard poll (if set), with the registers at the
 * poll; returns the key to give the engine (as Psion's code maps it:
 * upper case, e.g. 'M' for MOVE-NOW), or 0 for none. */
extern int (*host_poll_hook)(unsigned long poll, const struct psion_regs *r);

/* Called at every stub (if set), before it is handled, with the
 * registers of the call (e.g. 35C0 shows message AL). */
extern void (*host_stub_hook)(uint16_t stub, const struct psion_regs *r);

/* Called from psion_trace() (if set). */
extern void (*host_trace_hook)(uint16_t addr, const struct psion_regs *r);

/* Called from psion_notice() (if set). */
extern void (*host_notice_hook)(const char *what);

#ifdef __cplusplus
}
#endif

#endif
