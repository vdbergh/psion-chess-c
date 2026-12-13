/* The host functions: what replaces the engine's calls into Psion's
 * compiled code (the stubs at 3510..361A, see docs/code-map.md).
 * Written for this project. */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "../engine/psion_engine.h"
#include "host.h"

unsigned long host_calls[0x3620 - 0x3500];
unsigned long host_polls;
int (*host_poll_hook)(unsigned long poll, const struct psion_regs *r);
void (*host_trace_hook)(uint16_t addr, const struct psion_regs *r);
void (*host_notice_hook)(const char *what);
void (*host_stub_hook)(uint16_t stub, const struct psion_regs *r);

static void set_flags_or(struct psion_regs *r, uint8_t al)
{
    r->cf = 0;
    r->zf = al == 0;
    r->sf = al >> 7;
    r->pf = psion_parity[al];
}

int psion_host_call(uint16_t addr, struct psion_regs *r)
{
    if (addr < 0x3510 || addr > 0x361A)
        return 0;
    host_calls[addr - 0x3500]++;
    if (host_stub_hook)
        host_stub_hook(addr, r);
    switch (addr) {
    case 0x35CD: {
        /* The keyboard poll. 02D4 returns AX = 0 without a key; with
         * one, Psion's code (5B2C) maps it (letters to upper case), and
         * the stub does cld and "or al,al" before it returns. */
        int key = 0;
        host_polls++;
        if (host_poll_hook)
            key = host_poll_hook(host_polls, r);
        r->ax = (uint16_t)(uint8_t)key;
        if (key)
            r->df = 0;
        set_flags_or(r, (uint8_t)key);
        return 1;
    }
    case 0x35C9:
        /* Wait for a key and read it: not used by the adapter. */
        psion_fault(addr, "key read");
        return 0;
    default:
        /* Display and other output: nothing. The stubs end with cld. */
        r->df = 0;
        return 1;
    }
}

void psion_trace(uint16_t addr, const struct psion_regs *r)
{
    if (host_trace_hook)
        host_trace_hook(addr, r);
}

void psion_notice(const char *what)
{
    if (host_notice_hook)
        host_notice_hook(what);
}

void psion_fault(uint16_t ip, const char *what)
{
    fprintf(stderr, "engine fault at %04X: %s\n", ip, what);
    /* Not exit(): the UCI program's input thread may hold the lock on
     * stdin, which exit() waits for (as in quit_now() in uci.cpp). */
    fflush(stdout);
    fflush(stderr);
    _exit(2);
}
