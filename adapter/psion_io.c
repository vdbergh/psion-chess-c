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
struct psion_engine *psion_io_engine;

static void poll_hook(unsigned long poll)
{
    if (ev.poll)
        ev.poll(poll, ev.ctx);
}

static void make_hook(uint16_t move)
{
    if (ev.make)
        ev.make(move, ev.ctx);
}

static void move_hook(uint16_t move)
{
    if (ev.move)
        ev.move(move, ev.ctx);
}

static void message_hook(uint8_t m)
{
    if (ev.message)
        ev.message(m, ev.ctx);
}

int psion_io_start(const struct psion_io_events *events)
{
    if (events)
        ev = *events;
    psion_load_memory();
    if (!psion_io_engine)
        psion_io_engine = psion_engine_new();
    if (!psion_io_engine)
        return 0;
    psion_engine_load(psion_io_engine, psion_image);
    host_poll_hook = poll_hook;
    host_make_hook = make_hook;
    host_move_hook = move_hook;
    host_message_hook = message_hook;
    return psion_game_start(psion_io_engine) == PSION_GAME_INPUT;
}

void psion_io_clock_tick(void)
{
    psion_game_clock_tick(psion_io_engine);
}

/* The messages: length-prefixed texts in the block of Chess7.ovl at
 * DS:4038, from offset 43 on (the first is "YOUR MOVE"). */
const char *psion_io_message(int index)
{
    static char buf[64];
    unsigned a = 0x4038 + 43;
    for (int i = 0; i < index; i++) {
        a += 1 + psion_image[a];
        if (a >= 0x4038 + 0x796)
            return "";
    }
    unsigned n = psion_image[a];
    if (n >= sizeof buf)
        n = sizeof buf - 1;
    memcpy(buf, psion_image + a + 1, n);
    buf[n] = 0;
    while (n > 0 && buf[n - 1] == ' ')
        buf[--n] = 0;
    return buf;
}
