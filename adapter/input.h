// The program's input (input.cpp): a thread reads the lines of stdin into
// a queue, which the xboard and UCI controllers read. Written for this
// project.
#ifndef PSION_INPUT_H
#define PSION_INPUT_H

#include <string>

namespace psion {
    // Starts the thread (once; later calls do nothing).
    void StartInput();
    // A line if one is there; eof at the end of the input.
    bool ReadInputLine(std::string &line, bool &eof);
    // Puts a line back at the front of the queue (for the controller that
    // takes over: xboard hands "uci" to the UCI controller).
    void UnreadInputLine(const std::string &line);
    // Blocks until a line (or the end of the input) is there.
    void WaitForInput();
}

#endif
