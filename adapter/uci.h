// The UCI controller (uci.cpp). Written for this project.
#ifndef PSION_UCI_H
#define PSION_UCI_H

unsigned int GetTicks();

namespace psion {
    void SetVerbose(bool on);
    // Whether the "TM ..." options are listed and accepted (--tm-options).
    void SetTimeOptions(bool on);
    // Psion's own time management with a clock (on), its clock running
    // factor times faster than the wall clock; off (--alt-tm): the
    // adapter's (psion-uci's) time management, with MOVE-NOW.
    void SetAuthenticTm(bool on, double factor);
    // Reads UCI commands (or moves, in the interactive mode) from stdin
    // until "quit" or the end of the input. Returns the exit code.
    int UciMain();
}

#endif
