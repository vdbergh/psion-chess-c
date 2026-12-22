// The UCI controller (uci.cpp). Written for this project.
#ifndef PSION_UCI_H
#define PSION_UCI_H

unsigned int GetTicks();

namespace psion {
    void SetVerbose(bool on);
    // Whether the "TM ..." options are listed and accepted (--tm-options).
    void SetTimeOptions(bool on);
    // Psion 2.13 as it was, psion-uci's behaviour (--strict).
    void SetStrict(bool on);
    // Psion's clock runs factor times faster than the wall clock (with
    // a clock, Psion's own time management decides when it moves).
    void SetClockFactor(double factor);
    // Reads UCI commands (or moves, in the interactive mode) from stdin
    // until "quit" or the end of the input. Returns the exit code.
    int UciMain();
}

#endif
