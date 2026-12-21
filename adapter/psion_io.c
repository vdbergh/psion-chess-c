/* Psion in-process (see psion_io.h). Written for this project.
 *
 * The engine (engine/game.c) runs when the controller calls it; this
 * module passes its calls out (host.c) on to the controller: the poll of
 * the search, and each move made or played.
 */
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
    psion_game_start(psion_io_engine);
    return 1;
}

void psion_io_clock_tick(void)
{
    psion_game_clock_tick(psion_io_engine);
}
