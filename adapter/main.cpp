// psion: Psion Chess 2.13 (1985) as a UCI engine, the engine running in C
// (engine/) instead of under DOSBox. The command line as psion-uci's, less
// its options for the emulated PC. Written for this project.
#include <stdio.h>
#include <stdlib.h>
#include <string>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include "uci.h"
#include "version.h"

static void usage(FILE *f) {
    fprintf(f, "usage: psion [options]\n"
               "\n"
               "  -V, --verbose   write diagnostics to stderr\n"
               "  --alt-tm        let the adapter decide when Psion moves, as "
               "up to\n"
               "                  version 3.5.2 of psion-uci\n"
               "  --clock-factor K\n"
               "                  run Psion's clock K times faster than the "
               "wall clock\n"
               "                  (default 300)\n"
               "  --tm-options    offer the UCI options for tuning the time\n"
               "                  management\n"
               "  -v, --version   print the version and exit\n"
               "  -h, --help      print this help and exit\n");
}

int main(int argc, char *argv[]) {
#ifdef _WIN32
    // Lines end in "\n" only: "\r\n" breaks GUIs that run the Windows
    // engine under Wine (as in psion-uci).
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stderr), _O_BINARY);
#endif
    bool alt_tm = false;
    double clock_factor = 0;
    for (int i = 1; i < argc; i++) {
        std::string arg(argv[i]);
        if (arg == "-h" || arg == "--help") {
            usage(stdout);
            return 0;
        } else if (arg == "-v" || arg == "--version") {
            printf("Psion Chess engine in C %s\n", PSION_VERSION);
            return 0;
        } else if (arg == "-V" || arg == "--verbose") {
            psion::SetVerbose(true);
        } else if (arg == "--tm-options") {
            psion::SetTimeOptions(true);
        } else if (arg == "--alt-tm") {
            alt_tm = true;
        } else if (arg == "--clock-factor") {
            char *end;
            double k = i + 1 < argc ? strtod(argv[++i], &end) : 0;
            if (!(k >= 1 && k <= 1000) || *end) {
                fprintf(stderr, "psion: %s needs a factor from 1 to "
                                "1000\n", arg.c_str());
                return 2;
            }
            clock_factor = k;
        } else {
            fprintf(stderr, "psion: invalid option: %s\n\n", argv[i]);
            usage(stderr);
            return 2;
        }
    }
    // By default Psion's clock counts about as it did in 1985: a search
    // then took some 250 to 300 times longer than now.
    psion::SetAuthenticTm(!alt_tm, clock_factor ? clock_factor
                                                : (alt_tm ? 1 : 300));
    return psion::UciMain();
}
