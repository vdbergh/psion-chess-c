# Psion Chess engine in C

A port of the chess engine of Psion Chess 2.13 (MS-DOS, 1985, engine by
Richard Lang) to portable C, so that it runs without DOSBox.

The sister project [psion-uci](../PSION/psion-uci) runs the original
program under an embedded DOSBox. Its notes on Psion's internals
(`docs/search-internals.md`, `docs/implementation.md`) are the starting
point here. It also serves as the reference that the port is checked
against: the same positions must give the same searches (same nodes and
principal variation in every iteration).

**Layout:** code that comes from Lang's engine is kept apart from the
code written for this project. `engine/` holds only the translated
engine and its interface header. `adapter/` (the UCI front end and the
host functions) and `machine/` (the 8086 model the lifted code runs on)
are this project's own. They are linked together only at the end (see
[docs/plan.md](docs/plan.md#separation-of-the-engine-and-the-adapter)).

**Status:** the engine is translated (`engine/lifted.c`). The harness
plays games through Lang's own game loop, and self-play games recorded
with psion-uci replay exactly, search for search. The UCI front end is
not written yet. See [docs/plan.md](docs/plan.md).

**Distribution:** this repository is local only and must not be
published. The C code is derived from Lang's engine. His permission
covers distributing his part, but it has not been confirmed that it
covers a modified version. Psion's own code (graphics, input/output) is
not translated. Psion's files are not in the repository: the tools read
them from psion-uci's `data` directory (or `$PSION_DIR`) and check their
SHA-256 first.
