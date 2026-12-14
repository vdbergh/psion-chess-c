/* Psion in-process (see psion_io.h). Written for this project.
 *
 * The engine's game loop (engine/game.c) runs when the controller gives
 * it a command; this module answers the engine's calls into Psion's
 * code (host.c): the keyboard poll of the search goes to the
 * controller, the messages are recorded, all else is a no-op.
 */
#include <stdio.h>
#include <string.h>
#include "../engine/psion_engine.h"
#include "host.h"
#include "psion_io.h"
#include "psionmem.h"

static struct psion_io_events ev;

static int poll_hook(unsigned long poll, const struct psion_regs *r)
{
    (void)r;
    return ev.poll ? ev.poll(poll, ev.ctx) : 0;
}

static void trace_hook(uint16_t addr, const struct psion_regs *r)
{
    switch (addr) {
    case 0x1C5C:
        if (ev.make)
            ev.make(r->dx, ev.ctx);
        break;
    case 0x0C26:
        if (ev.move)
            ev.move(r->dx, ev.ctx);
        break;
    }
}

static void message_hook(uint16_t stub, const struct psion_regs *r)
{
    if (stub == 0x35C0 && ev.message)
        ev.message((uint8_t)r->ax, ev.ctx);
}

int psion_io_start(const struct psion_io_events *events)
{
    if (events)
        ev = *events;
    psion_load_memory();
    psion_views_load();
    host_poll_hook = poll_hook;
    host_trace_hook = trace_hook;
    host_stub_hook = message_hook;
    return psion_game_start() == PSION_GAME_INPUT;
}

void psion_io_clock_tick(void)
{
    void (*save)(uint16_t, const struct psion_regs *) = host_trace_hook;
    host_trace_hook = NULL;
    psion_game_clock_tick();
    host_trace_hook = save;
}

/* The messages: length-prefixed texts in the block of Chess7.ovl at
 * DS:4038, from offset 43 on (the first is "YOUR MOVE"). */
const char *psion_io_message(int index)
{
    static char buf[64];
    unsigned a = 0x4038 + 43;
    for (int i = 0; i < index; i++) {
        a += 1 + psion_mem[a];
        if (a >= 0x4038 + 0x796)
            return "";
    }
    unsigned n = psion_mem[a];
    if (n >= sizeof buf)
        n = sizeof buf - 1;
    memcpy(buf, psion_mem + a + 1, n);
    buf[n] = 0;
    while (n > 0 && buf[n - 1] == ' ')
        buf[--n] = 0;
    return buf;
}
