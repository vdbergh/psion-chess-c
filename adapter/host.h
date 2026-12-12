/* The adapter's host functions (see host.c). Written for this project. */
#ifndef PSION_HOST_H
#define PSION_HOST_H

#include <stdint.h>

/* Calls of each stub, indexed by address - 0x3500. */
extern unsigned long host_calls[0x3620 - 0x3500];

/* Keyboard polls (stub 35CD) so far. At poll host_key_poll (if not 0)
 * the poll returns the key host_key (as mapped by Psion's code, e.g.
 * 'M' for MOVE-NOW). */
extern unsigned long host_polls;
extern unsigned long host_key_poll;
extern uint8_t host_key;

/* Called at the start of each keyboard poll (if set), with the
 * registers at the poll; for the clock and other timed events. */
struct psion_regs;
extern void (*host_poll_hook)(unsigned long poll, const struct psion_regs *r);

#endif
