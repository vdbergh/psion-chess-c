#!/usr/bin/env python3
"""Filter psion-harness replay output: print the register and memory
differences that are not known to be outside the engine's state.

Known differences, which the port does not model:
  0100..03FF   Psion's runtime and keyboard data (e.g. the raw key)
  5140..515F   display text (the clock shown on the screen)
  5910..592F   display data
  8000..947B   the move lists and the stack below the search's SP: the
               move generator points SP into the lists, so in DOSBox the
               timer interrupt's frames land there too, as do the frames
               of Psion's compiled code (dead data, written before read)
  5A7C, 7268   the time of the search and the time account: the clock
               runs at the polls in the port, but at any instruction in
               DOSBox, so a tick can be lost differently (off by a few)

Of the registers at the end of a search (244D, the return of 0FFD) only
those the game loop reads before it writes them are compared: AX (read
on the path of 247A..2497), SI (the root list), SP, ZF (244D) and DF.
BX, CX, DX, DI, BP and the other flags are dead there: the C code need
not leave the values Lang's code leaves in them.
"""
import re
import sys

IGNORE = [(0x0100, 0x03FF), (0x5140, 0x515F), (0x5910, 0x592F),
          (0x8000, 0x947B), (0x5A7C, 0x5A7D), (0x7268, 0x7269)]

for line in sys.stdin:
    m = re.match(r"memory ([0-9A-F]{4})\.\.([0-9A-F]{4}) differs", line)
    if m:
        a, b = int(m.group(1), 16), int(m.group(2), 16)
        if any(lo <= a and b <= hi for lo, hi in IGNORE):
            continue
        print(line.rstrip())
    elif re.match(r"(ax|si|sp|zf|df) ", line):
        print(line.rstrip())
