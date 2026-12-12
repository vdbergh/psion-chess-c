/* Psion in-process (see psion_io.h). Written for this project.
 *
 * The engine runs Lang's game loop; this module stops it at a few
 * places (stop points, see psion_stops.h) and answers its calls into
 * Psion's code (host.c): the keyboard poll gets the next key, the
 * messages are recorded, all else is a no-op.
 */
#include <stdio.h>
#include <string.h>
#include "../engine/psion_engine.h"
#include "host.h"
#include "psion_io.h"
#include "psionmem.h"

#define MEM_CURSOR 0x0352

static struct psion_io_events ev;
static struct psion_regs regs;
static uint16_t stopped_at;     /* the stop point the engine is at */
static int key_pending;         /* a key for the next input poll */
static uint8_t key_value;
static int in_input;            /* in the input poll 055C */
unsigned long psion_io_polls;

static int poll_hook(unsigned long poll, const struct psion_regs *r)
{
    (void)r;
    psion_io_polls++;
    if (in_input && key_pending) {
        key_pending = 0;
        return key_value;
    }
    return ev.poll ? ev.poll(psion_io_polls, ev.ctx) : 0;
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

/* The places where Psion waits for a key: its input poll (055C), and
 * the keyboard poll of the promotion prompt (075C, in a loop that shows
 * the pieces in turn on the square). */
#define STOPS (PSION_STOP_055C | PSION_STOP_075C | PSION_STOP_244A | \
               PSION_STOP_244D)

static int waiting(uint16_t at)
{
    return at == 0x055C || at == 0x075C;
}

/* Runs from where the engine stopped until the next stop point; a
 * place where Psion waits counts only once the key given has been
 * taken. */
static int go_on(void)
{
    for (;;) {
        in_input = waiting(stopped_at);
        stopped_at = psion_engine_run(stopped_at, STOPS, &regs);
        in_input = 0;
        if (waiting(stopped_at) && key_pending)
            continue;   /* the key is for this poll */
        break;
    }
    return psion_io_state();
}

int psion_io_state(void)
{
    switch (stopped_at) {
    case 0x244A: return PSION_IO_SEARCH;
    case 0x244D: return PSION_IO_SEARCHED;
    default: return PSION_IO_IDLE;
    }
}

int psion_io_start(const struct psion_io_events *events)
{
    if (events)
        ev = *events;
    if (!psion_load_memory())
        return 0;
    host_poll_hook = poll_hook;
    host_trace_hook = trace_hook;
    host_stub_hook = message_hook;
    memset(&regs, 0, sizeof regs);
    /* SP and BP as start-up leaves them at 0368, which jumps to 23B5. */
    regs.sp = 0x988A;
    regs.bp = 0x988C;
    stopped_at = 0x23B5;
    key_pending = 0;
    return go_on() == PSION_IO_IDLE;
}

int psion_io_key(uint8_t key)
{
    if (!waiting(stopped_at))
        return psion_io_state();
    key_pending = 1;
    key_value = key;
    psion_io_polls = 0;
    return go_on();
}

int psion_io_run(void)
{
    psion_io_polls = 0;
    return go_on();
}

void psion_io_cursor(int file, int rank)
{
    psion_mem[MEM_CURSOR] = (uint8_t)((7 - rank) * 8 + file);
}

void psion_io_clock_tick(void)
{
    /* As the timer interrupt: on the engine's stack below SP, with all
     * registers kept (the handler at 00E1 saves them). */
    struct psion_regs t = regs;
    void (*save)(uint16_t, const struct psion_regs *) = host_trace_hook;
    host_trace_hook = NULL;
    psion_engine_call(0x0B7B, &t);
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
