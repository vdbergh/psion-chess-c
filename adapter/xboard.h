// The xboard controller (xboard.cpp). Written for this project.
#ifndef PSION_XBOARD_H
#define PSION_XBOARD_H

namespace psion {
    // Reads xboard commands from stdin until "quit" or the end of the
    // input; at "uci" the UCI controller takes over (UciMain()). Returns
    // the exit code.
    int XboardMain();
}

#endif
