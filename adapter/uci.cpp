// The UCI controller. Written for this project, from psion-uci's adapter
// logic (the same author).
//
// Lang's game and search are functions (psion_engine/game.c,
// psion_game_...()): the controller sets the position, asks for Psion's
// move, and decides what comes next. During a search it takes over at
// every poll of the search (and every 1024 makes): there it reads the
// input, runs Psion's clock, sends the analysis and decides when to stop
// the search (MOVE-NOW).

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif

#include "../psion_engine/psion_engine.h"
#include "chess.h"
#include "host.h"
#include "nodes.h"
#include "psion_io.h"
#include "uci.h"

unsigned int GetTicks() {
    static bool firsttime = true;
#ifndef _WIN32
    // A monotonic clock: the wall clock can be stepped (by NTP, say).
    static double msec_first;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    double msec = ts.tv_sec * 1000.0 + ts.tv_nsec / 1000000.0;
    if (firsttime) {
        msec_first = msec;
        firsttime = false;
    }
    return (unsigned int)(msec - msec_first);
#else
    static LARGE_INTEGER frequency, first;
    LARGE_INTEGER now;
    if (firsttime) {
        QueryPerformanceFrequency(&frequency);
        QueryPerformanceCounter(&first);
        firsttime = false;
    }
    QueryPerformanceCounter(&now);
    return (unsigned int)((now.QuadPart - first.QuadPart) * 1000 /
                          frequency.QuadPart);
#endif
}

namespace psion {

    static bool uci_mode = false;
    static bool verbose = false;
    static bool time_options = false;
    void SetVerbose(bool on) { verbose = on; }
    void SetTimeOptions(bool on) { time_options = on; }

    // Writes complete lines only, each with a single write, so that a GUI
    // that merges stderr with stdout never splits a line of either.
    static void WriteLines(FILE *out, std::string &pending, const char *text) {
        pending += text;
        size_t end = pending.rfind('\n');
        if (end == std::string::npos) {
            return;
        }
        fwrite(pending.data(), 1, end + 1, out);
        fflush(out);
        pending.erase(0, end + 1);
    }

    // Diagnostics, only with --verbose (or "debug on"): to stderr in UCI
    // mode, where stdout is reserved for the protocol, else to stdout.
    static void say(const char *format, ...) {
        static std::string pending;
        if (!verbose) {
            return;
        }
        char buf[4096];
        va_list args;
        va_start(args, format);
        vsnprintf(buf, sizeof(buf), format, args);
        va_end(args);
        WriteLines(uci_mode ? stderr : stdout, pending, buf);
    }

    static void uci_send(const char *format, ...) {
        va_list args;
        va_start(args, format);
        vfprintf(stdout, format, args);
        va_end(args);
        fflush(stdout);
    }

    // Exits at once. (exit() would flush stdin too, whose lock the input
    // thread holds while it waits for a line.)
    static void quit_now(int code) {
        fflush(stdout);
        fflush(stderr);
        _exit(code);
    }

    /* Input: a thread reads the lines of stdin into a queue. */

    static std::mutex input_lock;
    static std::condition_variable input_cond;
    static std::deque<std::string> input_lines;
    static bool input_eof = false;

    static void add_input_line(const std::string &line) {
        std::lock_guard<std::mutex> g(input_lock);
        input_lines.push_back(line);
        input_cond.notify_one();
    }

#ifdef _WIN32
    // A console echoes what is typed relative to where the cursor was when
    // the read started, so output written while a read is pending (always,
    // with this thread) would make the echo jump back. Hence a console is
    // read key by key, and the thread echoes the keys itself (as in
    // psion-uci).
    static void read_console(HANDLE in) {
        HANDLE out = CreateFileA("CONOUT$", GENERIC_READ | GENERIC_WRITE,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                 OPEN_EXISTING, 0, NULL);
        std::string line;
        for (;;) {
            INPUT_RECORD event;
            DWORD n;
            if (!ReadConsoleInputA(in, &event, 1, &n)) {
                return;
            }
            if (n == 0 || event.EventType != KEY_EVENT ||
                !event.Event.KeyEvent.bKeyDown) {
                continue;
            }
            char c = event.Event.KeyEvent.uChar.AsciiChar;
            const char *echo = NULL;
            std::string typed;
            if (event.Event.KeyEvent.wVirtualKeyCode == VK_RETURN ||
                c == '\r' || c == '\n') {
                add_input_line(line + "\n");
                line.clear();
                echo = "\r\n";
            } else if (c == '\b' || c == 127) {
                if (line.empty()) {
                    continue;
                }
                line.erase(line.size() - 1);
                echo = "\b \b";
            } else if (c == 26) { // Ctrl-Z: end of input
                return;
            } else if ((unsigned char)c >= 32) {
                line += c;
                typed = std::string(1, c);
                echo = typed.c_str();
            } else {
                continue;
            }
            if (out != INVALID_HANDLE_VALUE) {
                DWORD written;
                WriteConsoleA(out, echo, (DWORD)strlen(echo), &written, NULL);
            }
        }
    }
#endif

    static void input_thread() {
#ifdef _WIN32
        HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
        DWORD mode;
        if (GetConsoleMode(in, &mode)) {
            read_console(in);
        } else
#endif
        {
            char line[65536];
            while (fgets(line, sizeof(line), stdin)) {
                add_input_line(line);
            }
        }
        std::lock_guard<std::mutex> g(input_lock);
        input_eof = true;
        input_cond.notify_one();
    }

    // A line if one is there; eof at the end of the input.
    static bool read_input_line(std::string &line, bool &eof) {
        std::lock_guard<std::mutex> g(input_lock);
        eof = false;
        if (!input_lines.empty()) {
            line = input_lines.front();
            input_lines.pop_front();
            return true;
        }
        eof = input_eof;
        return false;
    }

    // Blocks until a line (or the end of the input) is there.
    static void wait_for_input() {
        std::unique_lock<std::mutex> g(input_lock);
        input_cond.wait(g, [] { return !input_lines.empty() || input_eof; });
    }

    /* Psion's state, from the engine (psion_game_...()). */

    const unsigned char LEVEL_11 = 0x0B, LEVEL_INFINITE = 0x0D;

    struct GameState {
        StartPosition start;            // the position the game started from
        std::vector<std::string> moves; // from start
        bool thinking;
    };
    static GameState game_state;

    static void set_level(unsigned char level) { psion_game_set_level(psion_io_engine, level); }

    // Whether Psion considers the game a draw, by repetition or the 50
    // moves (it ignores castling and en passant rights: docs/bugs.md, 1).
    // Mates and stalemates the controller sees itself (GameOver()).
    static bool psion_draw() { return psion_game_drawn(psion_io_engine) != 0; }

    // The board on Psion's search board (which holds the game position
    // outside its searches).
    static void read_board(Board board) {
        for (int rank = 0; rank < 8; rank++) {
            for (int file = 0; file < 8; file++) {
                board[file][rank] =
                    DecodeSearchSquare(psion_game_square(psion_io_engine, file, rank));
            }
        }
    }

    static void say_board(const Board board) {
        for (int r = 7; r >= 0; r--) {
            for (int f = 0; f < 8; f++) {
                say("%c", board[f][r]);
            }
            say("\n");
        }
    }

    // A move as the engine gives it (to-square low, from-square high,
    // offsets on the search board, flags in bits 11), in UCI notation,
    // from the position before it.
    static std::string decode_move(unsigned short m, const Board before) {
        int from = (m >> 8) & 0xEE, to = m & 0xEE;
        int ff = (from >> 1) & 7, fr = 7 - (from >> 5);
        int tf = (to >> 1) & 7, tr = 7 - (to >> 5);
        std::string s;
        s += (char)('a' + ff);
        s += (char)('1' + fr);
        s += (char)('a' + tf);
        s += (char)('1' + tr);
        char piece = before[ff][fr];
        if ((piece == 'P' && tr == 7) || (piece == 'p' && tr == 0)) {
            // The piece in bits 11 of the from-square (psion_engine/makemove.c).
            static const char promo[] = "qrbn";
            s += promo[((m >> 8) & 1) | ((m >> 11) & 2)];
        }
        return s;
    }

    /* Events from the engine. */

    static bool searching = false;   // while Psion searches
    static void search_poll(unsigned long poll);
    static void search_makes();

    static void ev_poll(unsigned long poll, void *) {
        if (searching) {
            search_poll(poll);
        }
    }

    // For validation (tests/validate_uci.py): with $PSION_MAKES=file, the
    // makes of each search ("s N" at its start, "m XXXX" per make, "k" at
    // MOVE-NOW), as validation/reference.patch records them in psion-uci.
    static FILE *makes_file = NULL;
    static int makes_search = 0;
    static void makes_open() {
        static bool tried = false;
        if (!tried) {
            tried = true;
            const char *p = getenv("PSION_MAKES");
            if (p) {
                makes_file = fopen(p, "w");
            }
        }
    }

    static unsigned long makes_since_check = 0;
    // "s N" once a search has begun: at its first make or poll, or at
    // its end (a search without either); not if Psion does not search.
    static bool makes_begun = false;
    static void makes_begin() {
        if (makes_file && !makes_begun) {
            makes_begun = true;
            fprintf(makes_file, "s %d\n", ++makes_search);
        }
    }

    static void ev_make(uint16_t move, void *) {
        if (searching && makes_file) {
            makes_begin();
            fprintf(makes_file, "m %04X\n", move);
        }
        if (searching && ++makes_since_check >= 1024) {
            makes_since_check = 0;
            search_makes();
        }
    }

    static void ev_move(uint16_t m, void *) {
        Board before;
        BoardAfter(game_state.start, game_state.moves,
                   game_state.moves.size(), before);
        std::string move = decode_move(m, before);
        game_state.moves.push_back(move);
        if (verbose) {
            for (size_t i = 0; i < game_state.moves.size(); i++) {
                say("%s ", game_state.moves[i].c_str());
            }
            say("\n");
        }
    }

    static bool psion_started = false;

    // The engine's notices (psion_notice: a case Lang's code does not
    // handle, e.g. a king captured in the search), as an info string,
    // once per search.
    static bool notice_sent = false;

    static void notice_hook(const char *what) {
        if (notice_sent) {
            return;
        }
        notice_sent = true;
        uci_send("info string Psion: %s\n", what);
    }

    static bool start_psion() {
        static const struct psion_io_events events = {
            ev_poll, ev_make, ev_move, NULL};
        if (!psion_io_start(&events)) {
            return false;
        }
        host_notice_hook = notice_hook;
        Nodes_Start();
        game_state.start = StandardStart();
        game_state.moves.clear();
        game_state.thinking = false;
        psion_started = true;
        return true;
    }

    // The random choice of Psion's book uses its random number, which Psion
    // counts up while it waits for a key, so it depends on how long
    // the user takes. Here the engine waits for no time at all: the time
    // waited is added instead.
    static unsigned int idle_since = 0;

    // For the equivalence check (tests/equiv.py): with
    // $PSION_DETERMINISTIC set, no time waited is added and Psion's clock
    // does not run, so that a session gives the same searches every time.
    static bool deterministic() {
        static const bool d = getenv("PSION_DETERMINISTIC") != NULL;
        return d;
    }

    static void add_waiting_time() {
        if (deterministic()) {
            return;
        }
        unsigned int now = GetTicks();
        psion_game_add_random(psion_io_engine, (uint16_t)((now - idle_since) * 97u));
    }

    // Strict (--strict, off by default): Psion 2.13 as it was, that is
    // psion-uci's behaviour. The killers and the random number go on from
    // search to search, as in Lang's code and psion-uci, so that a search
    // depends on the ones before it in the process. Otherwise each search
    // starts from the killers of the start-up image and a fresh random
    // number, so that it depends only on the position, the moves before it
    // and the settings, but for the book's choice, which is random as a
    // book's should be (docs/engine.md, "What a search inherits"). Set
    // once, before the first command.
    static bool strict = false;

    void SetStrict(bool on) { strict = on; }

    // OwnBook (on by default): whether Psion plays its book's moves.
    static bool own_book = true;

    // A 16-bit number from the board and the side to move (FNV-1a).
    static uint16_t position_random(const Board board, bool white) {
        uint32_t h = 2166136261u;
        for (int r = 0; r < 8; r++) {
            for (int f = 0; f < 8; f++) {
                h = (h ^ (uint8_t)board[r][f]) * 16777619u;
            }
        }
        h = (h ^ (white ? 1u : 2u)) * 16777619u;
        return (uint16_t)(h ^ (h >> 16));
    }

    // A fresh random number for each search: a generator (splitmix64)
    // seeded from the clock and this process, mixed with the position. It
    // decides only the book's choice (and at level 0, which UCI does not
    // use, among the best moves). With $PSION_DETERMINISTIC, the
    // position's only.
    static uint16_t search_random(uint16_t position) {
        if (deterministic()) {
            return position;
        }
        static uint64_t state = (uint64_t)std::chrono::high_resolution_clock::
            now().time_since_epoch().count() ^
            ((uint64_t)(uintptr_t)&state << 16) ^ (uint64_t)getpid();
        uint64_t z = (state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        z ^= z >> 31;
        return (uint16_t)(position ^ z ^ (z >> 16) ^ (z >> 32) ^ (z >> 48));
    }

    // Before Psion is asked to move (and so before its book).
    static void start_search_state() {
        if (strict) {
            add_waiting_time();
            return;
        }
        Board board;
        BoardAfter(game_state.start, game_state.moves,
                   game_state.moves.size(), board);
        bool white = game_state.start.white ==
                     (game_state.moves.size() % 2 == 0);
        psion_game_clear_killers(psion_io_engine);
        psion_game_set_random(psion_io_engine,
                              search_random(position_random(board, white)));
    }

    /* UCI */

    const unsigned int DEFAULT_MOVE_OVERHEAD_MS = 10;
    const unsigned int MAX_MOVE_OVERHEAD_MS = 5000;
    static unsigned int move_overhead_ms = DEFAULT_MOVE_OVERHEAD_MS;
    const unsigned int DEFAULT_CLOCK_BUFFER_MS = 100;
    const unsigned int MAX_CLOCK_BUFFER_MS = 5000;
    static TimeParams time_params = DefaultTimeParams();
    struct TimeOption {
        const char *name;
        int TimeParams::*field;
        int min, max;
    };
    static const TimeOption TIME_OPTIONS[] = {
        {"TM Moves", &TimeParams::moves, 1, 200},
        {"TM Moves Sudden Death", &TimeParams::moves_sudden_death, 1, 200},
        {"TM Moves Slope", &TimeParams::moves_slope, 0, 1000},
        {"TM Moves Min", &TimeParams::moves_min, 1, 200},
        {"TM Increment", &TimeParams::increment, 0, 100},
        {"TM Scale", &TimeParams::scale, 50, 200},
        {"TM Target", &TimeParams::target, 10, 1000},
        {"TM Max Share", &TimeParams::max_share, 1, 100},
    };
    static const int TIME_OPTION_COUNT =
        sizeof(TIME_OPTIONS) / sizeof(TIME_OPTIONS[0]);


    enum SearchState { SEARCH_NONE, SEARCH_RUNNING, SEARCH_HOLDING };

    static struct {
        bool has_target;  // a position has been given
        bool unsupported; // ... but we cannot set it up
        StartPosition target_start;
        std::vector<std::string> target; // moves from target_start
        bool readyok_pending;
        bool go_pending;
        SearchState search;
        bool infinite;
        bool ponder;
        bool stop_received;
        unsigned int think_ms;
        int depth_limit;
        unsigned long nodes_limit;
        int mate_limit;
        unsigned int ponderhit_ms;
        bool clock_search;
        long long allocated_ms;
        long long remaining_ms;
        bool clock_base_known;
        long long clock_base_ms;
        int clock_base_move;
        bool own_tm;
        unsigned int own_tm_fallback;
        unsigned int search_start;   // when "go" was received
        unsigned int thinking_start; // when Psion started to think
        bool movenow_sent;
        bool stop_pending;           // stop at the next poll
        bool below_window;
        unsigned short below_alpha;
        int below_depth;
        std::string held_move;
        bool last_info_sent;
        Board search_board;
        bool search_white;
        bool level_set;
        std::string info_move;
        std::string info_ponder;
        // Not strict: for each first move of the search's lines, the
        // second of the last line that had one (the move to ponder on
        // after a fail high, or a move played that was not the last
        // line's), and the book's reply after a book move.
        std::map<std::string, std::string> replies;
        std::string book_reply;
        // go searchmoves (not strict): the legal ones of them.
        std::vector<std::string> searchmoves;
        std::vector<std::string> info_pv;
        bool info_mate;
        int info_score;
        std::string info_bound;
        int info_depth;
        int info_seldepth;
        // Psion's clock: the ms of this search given to it.
        unsigned int clock_ms;
    } uci;

    // A search's nodes: the moves it made (not those refused), each a
    // node (psion_game_nodes()). When strict as
    // psion-uci counts them: the writes of 0 to the search board
    // (Nodes_Writes()), two a node, the difference of the halved totals
    // (which can be one more or less after other searches).
    static unsigned long long search_start_writes = 0;
    static unsigned long long search_start_nodes = 0;
    static unsigned long search_nodes() {
        if (strict) {
            unsigned long long w = Nodes_Writes();
            return (unsigned long)(w / 2 - search_start_writes / 2);
        }
        return (unsigned long)(psion_game_nodes(psion_io_engine) -
                               search_start_nodes);
    }

    static std::string info_head(bool mate, int score) {
        unsigned int time_ms = GetTicks() - uci.thinking_start;
        unsigned long nodes = search_nodes();
        std::string info;
        char buf[80];
        snprintf(buf, sizeof(buf), "info depth %d seldepth %d time %u",
                 uci.info_depth, uci.info_seldepth, time_ms);
        info = buf;
        if (nodes > 0) {
            // nps also for a line at time 0 (counted as 1 ms): the port
            // can find a line within a millisecond, which psion-uci, under
            // DOSBox, hardly ever does (it leaves nps out then).
            snprintf(buf, sizeof(buf), " nodes %lu nps %lu", nodes,
                     (unsigned long)(nodes * 1000.0 / std::max(time_ms, 1u)));
            info += buf;
        }
        snprintf(buf, sizeof(buf), " score %s %d", mate ? "mate" : "cp", score);
        return info + buf;
    }

    static unsigned int setup_time() {
        return uci.thinking_start > uci.search_start
                   ? uci.thinking_start - uci.search_start
                   : 0;
    }

    static bool uci_synced() {
        return !uci.has_target || uci.unsupported ||
               (SameStart(game_state.start, uci.target_start) &&
                game_state.moves == uci.target);
    }

    const unsigned long BOOK_MOVE_NODES = 200;

    // MOVE-NOW: a stop at the next poll of the search, or within 1024
    // makes for a search that does not poll (search_makes()). psion-uci
    // also sets level 11 for that; here it is not needed.
    static void press_move_now(unsigned int now) {
        (void)now;
        uci.below_window = Nodes_BelowWindow(uci.below_alpha);
        uci.below_depth = IterationDepth(Nodes_Iteration());
        uci.stop_pending = true;
        uci.movenow_sent = true;
    }

    static void send_last_info(const std::string &move);
    static void send_bestmove(const std::string &move);

    static void finish_search(const std::string &move) {
        uci.search = SEARCH_NONE;
        game_state.thinking = false;
        send_bestmove(move);
    }

    // The last line of the search, for the move Psion played.
    static void send_last_info(const std::string &move) {
        int alpha_cp;
        if (!uci.info_move.empty() && move != uci.info_move && move != "0000") {
            std::string info = info_head(uci.info_mate, uci.info_score);
            std::vector<std::string> pv = uci.info_pv;
            if (move.size() == 5 && uci.info_move.size() == 5 &&
                move.compare(0, 4, uci.info_move, 0, 4) == 0 &&
                CorrectPromotion(uci.search_board, uci.search_white, pv,
                                 move)) {
                // Psion shows a promotion without the piece, and the one
                // guessed was not the one played: the same line and score,
                // with the right piece, if all of the line still works.
                info += uci.info_bound + " pv";
                for (size_t i = 0; i < pv.size(); i++) {
                    info += " " + pv[i];
                }
                uci.info_move = move;
                uci.info_ponder = pv.size() > 1 ? pv[1] : "";
            } else {
                // Stopped by MOVE-NOW, Psion plays the best move found so
                // far, which it may not have displayed yet: a lower bound.
                info += " lowerbound pv " + move;
            }
            uci_send("%s\n", info.c_str());
        } else if (!uci.info_move.empty() && move == uci.info_move &&
                   search_nodes() > 0 && uci.below_window &&
                   ScoreCentipawns(uci.below_alpha, alpha_cp)) {
            // Stopped while the move played was below the window.
            uci.info_depth = uci.below_depth;
            uci.info_seldepth = std::max(uci.info_seldepth, uci.below_depth);
            std::string info = info_head(false, alpha_cp) +
                               " upperbound pv " + move;
            uci_send("%s\n", info.c_str());
        } else if (!uci.info_move.empty() && move == uci.info_move &&
                   search_nodes() > 0) {
            // The last line again, with the time and nodes of the whole
            // search.
            std::string info = info_head(uci.info_mate, uci.info_score) +
                               uci.info_bound + " pv";
            for (size_t i = 0; i < uci.info_pv.size(); i++) {
                info += " " + uci.info_pv[i];
            }
            uci_send("%s\n", info.c_str());
        } else if (uci.info_move.empty() && move != "0000") {
            // Psion showed no line: a book move (then the board was hardly
            // searched: a few dozen nodes at most), or a search stopped
            // before Psion showed anything. (A single legal move does get a
            // line: Psion searches it to depth 2 or 3 before playing it.)
            unsigned int time_ms = GetTicks() - uci.thinking_start;
            unsigned long nodes = search_nodes();
            if (nodes < BOOK_MOVE_NODES) {
                nodes = 1;
            }
            uci_send("info depth 1 time %u nodes %lu pv %s\n", time_ms, nodes,
                     move.c_str());
        }
    }

    static void send_bestmove(const std::string &move) {
        if (!uci.last_info_sent) {
            send_last_info(move);
        }
        uci.last_info_sent = false;
        std::string ponder;
        if (move == uci.info_move && !uci.info_ponder.empty()) {
            ponder = uci.info_ponder;
        } else if (!strict && uci.info_move.empty()) {
            ponder = uci.book_reply;
        } else if (!strict && uci.replies.count(move)) {
            ponder = uci.replies[move];
        }
        if (!ponder.empty() && move != "0000") {
            uci_send("bestmove %s ponder %s\n", move.c_str(),
                     ponder.c_str());
        } else {
            uci_send("bestmove %s\n", move.c_str());
        }
    }

    static void report_move(const std::string move) {
        if (uci.infinite && !uci.stop_received) {
            // Known now: its line now, bestmove after "stop" or
            // "ponderhit".
            uci.held_move = move;
            uci.search = SEARCH_HOLDING;
            send_last_info(move);
            uci.last_info_sent = true;
        } else {
            finish_search(move);
        }
    }

    static void UciAnalysis();
    static void own_tm_ponderhit(unsigned int now);

    // Called when Psion has played a move in a search.
    static void UciEngineMoved(const std::string &move) {
        game_state.thinking = false;
        UciAnalysis();
        if (!uci.movenow_sent) {
            // Psion stopped by itself (its own time management).
            uci.below_window = Nodes_BelowWindow(uci.below_alpha);
            uci.below_depth = IterationDepth(Nodes_Iteration());
        }
        report_move(move);
    }

    static const TimeOption *time_option(const std::string &name) {
        for (int i = 0; time_options && i < TIME_OPTION_COUNT; i++) {
            if (SameOptionName(name, TIME_OPTIONS[i].name)) {
                return &TIME_OPTIONS[i];
            }
        }
        return 0;
    }

    static void UciGo(const std::vector<std::string> &tokens) {
        GoParams go = ParseGo(tokens);
        if (!uci.has_target) {
            uci.has_target = true;
            uci.unsupported = false;
            uci.target_start = StandardStart();
            uci.target.clear();
        }
        if (uci.has_target && uci.unsupported) {
            uci_send("bestmove 0000\n");
            return;
        }
        const StartPosition &start =
            uci.has_target ? uci.target_start : game_state.start;
        size_t plies =
            uci.has_target ? uci.target.size() : game_state.moves.size();
        bool white = start.white == (plies % 2 == 0);
        int move = (int)((plies + (start.white ? 0 : 1)) / 2 + 1);
        if ((white ? go.wtime_given : go.btime_given) &&
            (!uci.clock_base_known || move < uci.clock_base_move)) {
            uci.clock_base_known = true;
            uci.clock_base_ms = white ? go.wtime : go.btime;
            uci.clock_base_move = move;
        }
        long long base = uci.clock_base_known ? uci.clock_base_ms : -1;
        uci.infinite = go.infinite || go.ponder;
        uci.ponder = go.ponder;
        uci.searchmoves.clear();
        if (!strict) {
            const std::vector<std::string> &before =
                uci.has_target ? uci.target : game_state.moves;
            for (size_t i = 0; i < go.searchmoves.size(); i++) {
                if (LegalAfter(start, before, go.searchmoves[i])) {
                    uci.searchmoves.push_back(go.searchmoves[i]);
                } else {
                    uci_send("info string searchmoves: %s is not legal\n",
                             go.searchmoves[i].c_str());
                }
            }
        }
        uci.ponderhit_ms = ThinkTime(go, white, move_overhead_ms, time_params,
                                     move, base, uci.clock_base_move);
        uci.think_ms = go.ponder ? 0 : uci.ponderhit_ms;
        uci.allocated_ms = ClockTime(go, white, time_params, move, base,
                                     uci.clock_base_move);
        uci.clock_search = uci.allocated_ms >= 0;
        uci.remaining_ms = white ? go.wtime : go.btime;
        uci.depth_limit = go.depth;
        uci.nodes_limit = (unsigned long)go.nodes;
        uci.mate_limit = go.mate;
        uci.stop_received = false;
        uci.go_pending = true;
        uci.search_start = GetTicks();
    }

    // A book position: the moves from the start position to it (UCI
    // notation), found by the walk of the book (psion_book_walk()).
    struct BookSearch {
        std::string key;     // the position looked for
        std::vector<std::string> found;
        bool any;
    };

    static int book_visit(const uint16_t *path, int n, int subtree,
                          void *ctx) {
        BookSearch &s = *(BookSearch *)ctx;
        if (!subtree) {
            return 0; // nothing in the book after it
        }
        std::vector<std::string> moves;
        Board board;
        for (int i = 0; i < n; i++) {
            BoardAfter(StandardStart(), moves, moves.size(), board);
            moves.push_back(decode_move(path[i], board));
        }
        std::string key;
        if (PositionKey(StandardStart(), moves, key) && key == s.key) {
            s.found = moves;
            s.any = true;
            return 1;
        }
        return 0;
    }

    // Not strict: a FEN position that is in the book (or comes after one
    // of the first moves; the first if the FEN gave an en passant square)
    // is set up as the start position and the book's moves to it, so that
    // Psion uses its book there as after those moves. The halfmove clock
    // is then the moves'.
    static void book_start(PositionRequest &req) {
        static BookSearch cached; // the last position looked for
        if (req.start.standard || !req.supported) {
            return;
        }
        for (size_t k = 0; k <= std::min<size_t>(req.moves.size(), 1); k++) {
            BookSearch s;
            std::vector<std::string> first(req.moves.begin(),
                                           req.moves.begin() + k);
            if (!PositionKey(req.start, first, s.key)) {
                return;
            }
            if (s.key == cached.key) {
                s = cached;
            } else {
                s.any = false;
                psion_book_walk(book_visit, &s);
                cached = s;
            }
            if (s.any) {
                say("A book position: the start position and %d moves\n",
                    (int)s.found.size());
                std::vector<std::string> moves = s.found;
                moves.insert(moves.end(), req.moves.begin() + k,
                             req.moves.end());
                req.start = StandardStart();
                req.moves = moves;
                return;
            }
        }
    }

    static void UciPosition(const std::vector<std::string> &tokens) {
        PositionRequest req = ParsePosition(tokens);
        if (strict) {
            req.start.halfmoves = 0; // as psion-uci, which ignores it
        } else if (own_book) {
            book_start(req);
        }
        uci.has_target = true;
        uci.unsupported = !req.supported;
        uci.target_start = req.start;
        uci.target = req.moves;
        if (!req.supported) {
            uci_send("info string %s\n", req.error.c_str());
        }
    }

    // Commands kept back until the search has ended (see psion-uci).
    static std::vector<std::string> deferred_commands;

    static bool go_deferred() {
        for (size_t i = 0; i < deferred_commands.size(); i++) {
            std::vector<std::string> tokens =
                Tokenize(deferred_commands[i].c_str());
            if (!tokens.empty() && tokens[0] == "go") {
                return true;
            }
        }
        return false;
    }

    static bool must_wait(const std::vector<std::string> &tokens) {
        return !tokens.empty() &&
               (tokens[0] == "position" || tokens[0] == "go" ||
                tokens[0] == "ucinewgame") &&
               (uci.search != SEARCH_NONE || uci.go_pending);
    }

    static void UciCommand(const char *line, bool from_queue = false) {
        std::vector<std::string> tokens = Tokenize(line);
        if (tokens.empty()) {
            return;
        }
        const std::string &cmd = tokens[0];
        bool for_search = (cmd == "stop" || cmd == "ponderhit") &&
                          !go_deferred();
        if (!from_queue && cmd == "go" && must_wait(tokens) &&
            (!uci.stop_received || go_deferred())) {
            uci_send("info string go ignored: a search is running\n");
            return;
        }
        if (!from_queue && cmd != "quit" && !for_search &&
            (!deferred_commands.empty() || must_wait(tokens))) {
            deferred_commands.push_back(line);
            return;
        }
        if (cmd == "uci") {
            uci_mode = true;
            uci_send("id name Psion Chess 2.13 (1985)\n");
            uci_send("id author Richard Lang\n");
            uci_send("option name Ponder type check default false\n");
            uci_send("option name OwnBook type check default true\n");
            uci_send("option name Move Overhead type spin default %u min 0 "
                     "max %u\n",
                     DEFAULT_MOVE_OVERHEAD_MS, MAX_MOVE_OVERHEAD_MS);
            uci_send("option name Clock Buffer type spin default %u min 0 "
                     "max %u\n",
                     DEFAULT_CLOCK_BUFFER_MS, MAX_CLOCK_BUFFER_MS);
            TimeParams defaults = DefaultTimeParams();
            for (int i = 0; time_options && i < TIME_OPTION_COUNT; i++) {
                const TimeOption &o = TIME_OPTIONS[i];
                uci_send("option name %s type spin default %d min %d max %d\n",
                         o.name, defaults.*o.field, o.min, o.max);
            }
            uci_send("uciok\n");
        } else if (cmd == "isready") {
            if (uci.search != SEARCH_NONE) {
                uci_send("readyok\n");
            } else {
                uci.readyok_pending = true;
            }
        } else if (cmd == "ucinewgame") {
            uci.has_target = true;
            uci.unsupported = false;
            uci.target_start = StandardStart();
            uci.target.clear();
            uci.clock_base_known = false;
        } else if (cmd == "position") {
            if (uci.search == SEARCH_NONE) {
                UciPosition(tokens);
            }
        } else if (cmd == "go") {
            if (uci.search == SEARCH_NONE) {
                UciGo(tokens);
            }
        } else if (cmd == "ponderhit") {
            if (!uci.ponder) {
                return;
            }
            uci.ponder = false;
            uci.infinite = false;
            uci.think_ms = uci.ponderhit_ms;
            uci.search_start = GetTicks();
            if (uci.search == SEARCH_HOLDING) {
                finish_search(uci.held_move);
            } else if (uci.search == SEARCH_RUNNING && uci.own_tm &&
                       !uci.movenow_sent) {
                own_tm_ponderhit(uci.search_start);
            }
        } else if (cmd == "stop") {
            uci.stop_received = true;
            if (uci.go_pending) {
                if (uci.ponder) {
                    uci.go_pending = false;
                    uci.ponder = false;
                    uci_send("bestmove 0000\n");
                } else {
                    uci.infinite = false;
                    uci.think_ms = 1;
                    uci.clock_search = false;
                }
                return;
            }
            uci.ponder = false;
            if (uci.search == SEARCH_HOLDING) {
                finish_search(uci.held_move);
            } else if (uci.search == SEARCH_RUNNING && !uci.movenow_sent) {
                press_move_now(GetTicks());
            }
        } else if (cmd == "setoption") {
            std::string name, value;
            if (!ParseSetOption(tokens, name, value)) {
                return;
            }
            if (SameOptionName(name, "OwnBook")) {
                if (value == "true" || value == "false") {
                    own_book = value == "true";
                    psion_game_set_book(psion_io_engine, own_book);
                } else {
                    uci_send("info string OwnBook must be true or false\n");
                }
            } else if (SameOptionName(name, "Move Overhead")) {
                char *end;
                long v = strtol(value.c_str(), &end, 10);
                if (value.empty() || *end || v < 0 ||
                    v > (long)MAX_MOVE_OVERHEAD_MS) {
                    uci_send("info string Move Overhead must be 0 to %u\n",
                             MAX_MOVE_OVERHEAD_MS);
                } else {
                    move_overhead_ms = (unsigned int)v;
                }
            } else if (SameOptionName(name, "Clock Buffer")) {
                char *end;
                long v = strtol(value.c_str(), &end, 10);
                if (value.empty() || *end || v < 0 ||
                    v > (long)MAX_CLOCK_BUFFER_MS) {
                    uci_send("info string Clock Buffer must be 0 to %u\n",
                             MAX_CLOCK_BUFFER_MS);
                } else {
                    time_params.buffer = (int)v;
                }
            } else if (const TimeOption *o = time_option(name)) {
                char *end;
                long v = strtol(value.c_str(), &end, 10);
                if (value.empty() || *end || v < o->min || v > o->max) {
                    uci_send("info string %s must be %d to %d\n", o->name,
                             o->min, o->max);
                } else {
                    time_params.*o->field = (int)v;
                }
            }
        } else if (cmd == "debug") {
            if (tokens.size() > 1) {
                verbose = tokens[1] == "on";
            }
        } else if (cmd == "quit") {
            quit_now(0);
        }
    }

    // Level Infinite and easy mode (no pondering of Psion's own); each
    // search sets its level again.
    static bool level_set_check() {
        if (!uci.level_set) {
            uci.level_set = true;
            set_level(LEVEL_INFINITE);
        }
        return true;
    }

    static bool easy_check() {
        psion_game_set_easy(psion_io_engine, 1);
        return true;
    }

    static void send_analysis(Analysis &a, const std::string &bound) {
        uci.info_depth = a.depth;
        uci.info_seldepth = a.seldepth;
        std::string info = info_head(a.mate, a.score) + bound + " pv";
        for (size_t i = 0; i < a.pv.size(); i++) {
            info += " " + a.pv[i];
        }
        uci_send("%s\n", info.c_str());
        uci.info_move = a.pv[0];
        uci.info_ponder = a.pv.size() > 1 ? a.pv[1] : "";
        if (a.pv.size() > 1) {
            uci.replies[a.pv[0]] = a.pv[1];
        }
        uci.info_pv = a.pv;
        uci.info_mate = a.mate;
        uci.info_score = a.score;
        uci.info_bound = bound;
    }

    static void UciAnalysis() {
        MemoryPv p;
        while (Nodes_TakePv(p)) {
            if (uci.search != SEARCH_RUNNING) {
                continue;
            }
            if (p.kind == PV_FAIL_LOW) {
                int alpha_cp;
                if (!uci.info_move.empty() &&
                    ScoreCentipawns(p.score, alpha_cp)) {
                    uci.info_depth = IterationDepth(p.iteration);
                    uci.info_seldepth =
                        std::max(uci.info_depth, (int)p.max_ply);
                    uci_send("%s upperbound pv %s\n",
                             info_head(false, alpha_cp).c_str(),
                             uci.info_move.c_str());
                }
                continue;
            }
            Analysis a;
            if (!MemoryAnalysis(p.score, p.moves, a)) {
                continue;
            }
            a.depth = IterationDepth(p.iteration);
            a.seldepth = std::max(a.depth, (int)p.max_ply);
            // A long line (beyond Psion's 8 moves) that does not check
            // is shown as far as Psion would show it.
            // The pieces of promotions from the engine's moves, but for
            // --strict, which guesses them as psion-uci did.
            const std::string *promotions = strict ? 0 : &a.promotions;
            std::vector<std::string> whole = a.pv;
            bool ok = CheckPv(uci.search_board, uci.search_white, a.pv,
                              promotions);
            if (!ok && whole.size() > 8) {
                a.pv.assign(whole.begin(), whole.begin() + 8);
                ok = CheckPv(uci.search_board, uci.search_white, a.pv,
                             promotions);
                say("Long line cut to 8 moves: %04X ...\n", p.moves[0]);
            }
            if (!ok) {
                say("Memory line not used: %04X ...\n", p.moves[0]);
                continue;
            }
            if (p.kind == PV_FAIL_HIGH) {
                send_analysis(a, " lowerbound");
                continue;
            }
            if (a.pv == uci.info_pv && a.mate == uci.info_mate &&
                a.score == uci.info_score && a.depth == uci.info_depth &&
                uci.info_bound.empty()) {
                continue;
            }
            send_analysis(a, "");
        }
    }

    /* Setting up a position. */

    // The engine's square: 0 = a8, 7 = h8, 8 = a7, ..., 63 = h1.
    static int square_number(int file, int rank) {
        return (7 - rank) * 8 + file;
    }

    static void cannot_set_up(const char *why) {
        say("%s\n", why);
        uci_send("info string Cannot set up the position\n");
        uci.unsupported = true;
    }

    // A set-up the engine refused: a new game instead.
    static void setup_failed() {
        cannot_set_up("Set-up failed");
        psion_game_set_position(psion_io_engine, 0, 0, 0, 0);
        game_state.start = StandardStart();
        game_state.moves.clear();
    }

    // A move in UCI notation, for the engine.
    static struct psion_move engine_move(const std::string &m) {
        struct psion_move pm;
        pm.from = (uint8_t)square_number(m[0] - 'a', m[1] - '1');
        pm.to = (uint8_t)square_number(m[2] - 'a', m[3] - '1');
        pm.promotion = m.size() == 5 ? (uint8_t)toupper((unsigned char)m[4])
                                     : 0;
        return pm;
    }

    // The set-up of a position as SetupKeys() types it (chess.cpp): from
    // a new game, the squares whose piece is the start position's keep it
    // (and a king or rook its castling rights), unless the castling is
    // "-" (an empty board first) or a rook has lost its right.
    static void setup_squares(const StartPosition &start,
                              struct psion_setup &s) {
        static const char *initial = "RNBQKBNR"
                                     "PPPPPPPP"
                                     "........"
                                     "........"
                                     "........"
                                     "........"
                                     "pppppppp"
                                     "rnbqkbnr"; // a1..h1, ..., a8..h8
        for (int f = 0; f < 8; f++) {
            for (int r = 0; r < 8; r++) {
                int k = square_number(f, r);
                char c = start.board[f][r];
                s.piece[k] = c == '.' ? 0 : c;
                s.keep[k] = start.castling != "-" &&
                            c == initial[r * 8 + f];
            }
        }
        for (int i = 0; i < 4; i++) {
            int r = i < 2 ? 0 : 7, f = i % 2 == 0 ? 7 : 0;
            if (start.castling.find("KQkq"[i]) == std::string::npos) {
                s.keep[square_number(f, r)] = 0;
            }
        }
        s.white = start.white;
        s.plies = start.plies;
    }

    // Sets Psion's game to the position the GUI asked for, from scratch,
    // before each search and for each new position:
    // psion_game_set_position() starts a new game, sets up a FEN and plays
    // the moves. (Psion's takeback also plays the game again from its
    // start, so the pieces get the same slots as in psion-uci.)
    static void set_position() {
        if (!uci.has_target || uci.unsupported) {
            return;
        }
        game_state.start = StandardStart();
        game_state.moves.clear();
        struct psion_setup setup;
        bool fen = !uci.target_start.standard;
        if (fen) {
            setup_squares(uci.target_start, setup);
        }
        std::vector<struct psion_move> moves;
        for (size_t i = 0; i < uci.target.size(); i++) {
            moves.push_back(engine_move(uci.target[i]));
        }
        if (fen) {
            // The moves are recorded as they are played (ev_move).
            game_state.start = uci.target_start;
        } else {
            game_state.start.halfmoves = uci.target_start.halfmoves;
        }
        // Psion 2.13 as it was when strict (psion-uci's behaviour);
        // otherwise long lines and the fixes of docs/bugs.md.
        psion_game_set_strict(psion_io_engine, strict);
        int played = psion_game_set_position(
            psion_io_engine, fen ? &setup : 0, moves.data(),
            (int)moves.size(), strict);
        if (played < 0) {
            game_state.start = StandardStart();
            game_state.moves.clear();
            setup_failed();
            return;
        }
        if ((size_t)played < moves.size()) {
            const std::string &m = uci.target[played];
            if (psion_draw()) {
                uci_send("info string Psion does not accept %s: game over "
                         "(Psion shows DRAW)\n",
                         m.c_str());
            } else {
                uci_send("info string Psion does not accept %s\n",
                         m.c_str());
            }
            uci.unsupported = true;
            return;
        }
        // A check of the board: Psion's against the game's.
        Board psion_board, game_board;
        read_board(psion_board);
        BoardAfter(game_state.start, game_state.moves, game_state.moves.size(),
                   game_board);
        if (memcmp(psion_board, game_board, sizeof(Board)) != 0) {
            say("Psion's board differs from the game:\n");
            say_board(psion_board);
            cannot_set_up("Set-up failed");
        }
    }

    /* Time management (see psion-uci's docs/implementation.md). */

    const int OWN_TM_MAX = 300;
    const unsigned int OWN_TM_SLACK_MS = 30;

    // Psion's time management, with the times in ms.
    struct OwnTimes {
        unsigned int target, limit;   // ms
        unsigned int fallback_ms;     // MOVE-NOW, after "go"/"ponderhit"
    };

    static OwnTimes own_tm_times(unsigned int setup) {
        TimeParams tp = time_params;
        tp.max = OWN_TM_MAX;
        unsigned int t = ScaledThinkTime(uci.allocated_ms, uci.remaining_ms,
                                         move_overhead_ms, tp, 100);
        unsigned int h = MaxThinkTime(uci.allocated_ms, uci.remaining_ms,
                                      move_overhead_ms, tp);
        unsigned int charged = std::min(setup, MAX_SETUP_MS);
        OwnTimes o;
        o.target = t > charged ? t - charged : 1;
        o.limit = h > charged ? h - charged : 1;
        o.fallback_ms = MoveNowTime(h, setup) + OWN_TM_SLACK_MS;
        say("Psion's time management: target %u ms, limit %u ms\n",
            o.target, o.limit);
        return o;
    }

    static void own_tm_ponderhit(unsigned int now) {
        OwnTimes o = own_tm_times(0);
        unsigned int pondered = now - uci.thinking_start;
        psion_game_set_times(psion_io_engine, o.target, o.limit,
                             std::min(pondered, o.target));
        uci.own_tm_fallback = o.fallback_ms;
    }

    static bool time_up(unsigned int now) {
        if (!uci.think_ms) {
            return false; // pondering, or no limit in time
        }
        if (uci.own_tm) {
            if (now - uci.search_start >= uci.own_tm_fallback) {
                say("Time up after %u ms: fallback of Psion's own time "
                    "management\n", now - uci.search_start);
                return true;
            }
            return false;
        }
        if (uci.clock_search) {
            return false; // go infinite with a clock: only "stop" ends it
        }
        // movetime
        if (Nodes_CompletedIteration() == 0 &&
            now - uci.thinking_start < MIN_THINK_MS) {
            return false;
        }
        return now - uci.search_start >= MoveNowTime(uci.think_ms,
                                                     setup_time());
    }

    static bool search_limit_reached() {
        if (uci.infinite) {
            return false;
        }
        return (uci.depth_limit > 0 &&
                DepthReached(uci.depth_limit, Nodes_CompletedIteration())) ||
               (uci.nodes_limit > 0 && search_nodes() >= uci.nodes_limit) ||
               (uci.mate_limit != 0 && !uci.info_pv.empty() && uci.info_mate &&
                (uci.mate_limit > 0
                     ? uci.info_score > 0 && uci.info_score <= uci.mate_limit
                     : uci.info_score < 0 &&
                           uci.info_score >= uci.mate_limit));
    }

    /* During a search. */

    // At every poll of a search: the input, Psion's clock, the analysis,
    // and whether to stop the search (MOVE-NOW).
    // What is typed in the interactive mode while Psion thinks: for after
    // its move.
    static std::vector<std::string> typed_lines;

    static void search_step() {
        unsigned int now = GetTicks();
        std::string line;
        bool eof;
        while (read_input_line(line, eof)) {
            if (uci_mode) {
                UciCommand(line.c_str());
            } else if (Tokenize(line.c_str()) == std::vector<std::string>{"quit"}) {
                quit_now(0);
            } else {
                typed_lines.push_back(line);
            }
        }
        if (eof) {
            quit_now(0);
        }
        // Psion's clock: the time since the last poll.
        unsigned int elapsed = now - uci.thinking_start;
        if (!deterministic() && elapsed > uci.clock_ms) {
            psion_game_clock(psion_io_engine, elapsed - uci.clock_ms);
            uci.clock_ms = elapsed;
        }
        UciAnalysis();
        if (!uci.movenow_sent && (time_up(now) || search_limit_reached())) {
            press_move_now(now);
        }
    }

    // For validation (tests/validate_uci.py): with $PSION_VALIDATE_DEPTH=N,
    // MOVE-NOW at the first poll of the search at which the iteration
    // counter has changed since the previous poll and the iteration
    // before the change reaches depth N, as validation/reference.patch
    // does in psion-uci. (Use with "go infinite": nothing else stops.)
    static int validate_depth = -1;
    static unsigned char validate_last = 0;
    static bool validate_stopped = false;
    static bool validate_stop() {
        if (validate_depth < 0) {
            const char *d = getenv("PSION_VALIDATE_DEPTH");
            validate_depth = d ? atoi(d) : 0;
        }
        if (!validate_depth || validate_stopped) {
            return false;
        }
        unsigned char it = psion_game_iteration(psion_io_engine);
        if (it == validate_last) {
            return false;
        }
        unsigned char completed = validate_last;
        validate_last = it;
        if ((completed + 1) / 2 >= validate_depth) {
            validate_stopped = true;
            return true;
        }
        return false;
    }

    // MOVE-NOW at a poll of the search, if pending.
    static void search_poll(unsigned long) {
        makes_begin();
        if (validate_stop()) {
            if (makes_file) {
                fprintf(makes_file, "k\n");
            }
            psion_game_move_now(psion_io_engine);
            return;
        }
        search_step();
        if (uci.stop_pending) {
            uci.stop_pending = false;
            if (makes_file) {
                fprintf(makes_file, "k\n");
            }
            psion_game_move_now(psion_io_engine);
        }
    }

    // Every 1024 makes: MOVE-NOW for a search that does not poll.
    static void search_makes() {
        search_step();
        if (uci.stop_pending && uci.movenow_sent) {
            psion_game_move_now(psion_io_engine);
        }
    }

    // Psion searches the target position and plays its move.
    static void run_search() {
        notice_sent = false;
        uci.own_tm = uci.clock_search && (!uci.infinite || uci.ponder);
        if (uci.own_tm) {
            OwnTimes t = own_tm_times(GetTicks() - uci.search_start);
            psion_game_give_times(psion_io_engine, t.target, t.limit,
                                  uci.ponder ? t.target / 4 : PSION_NO_CAP);
            uci.own_tm_fallback = t.fallback_ms;
        } else {
            psion_game_give_times(psion_io_engine, 0, 0, PSION_NO_CAP);
        }
        set_level(uci.own_tm ? LEVEL_11 : LEVEL_INFINITE);
        BoardAfter(game_state.start, game_state.moves, game_state.moves.size(),
                   uci.search_board);
        uci.search_white = game_state.start.white ==
                           (game_state.moves.size() % 2 == 0);
        search_start_writes = Nodes_Writes();
        search_start_nodes = psion_game_nodes(psion_io_engine);
        Nodes_ClearPv();
        uci.info_move.clear();
        uci.info_ponder.clear();
        uci.replies.clear();
        uci.book_reply.clear();
        uci.info_pv.clear();
        uci.info_bound.clear();
        uci.info_depth = 0;
        uci.info_seldepth = 0;
        uci.movenow_sent = false;
        uci.stop_pending = false;
        uci.below_window = false;
        uci.last_info_sent = false;
        uci.clock_ms = 0;
        start_search_state();
        uci.thinking_start = GetTicks();
        uci.search = SEARCH_RUNNING;
        game_state.thinking = true;
        searching = true;
        makes_since_check = 0;
        validate_last = 0;
        validate_stopped = false;
        makes_open();
        makes_begun = false;
        // The search: Psion's move, not played; the next search sets the
        // game from scratch again.
        uint16_t found = 0;
        std::vector<struct psion_move> given;
        for (size_t i = 0; i < uci.searchmoves.size() &&
                           given.size() < PSION_SEARCH_MOVES_MAX; i++) {
            given.push_back(engine_move(uci.searchmoves[i]));
        }
        psion_game_search_moves(psion_io_engine, given.data(),
                                (int)given.size());
        int result = psion_game_think(psion_io_engine, &found);
        if (makes_file && result >= 0) {
            makes_begin();
            fprintf(makes_file, "e\n");
            fflush(makes_file);
        }
        searching = false;
        if (result < 0) {
            // Psion does not search: it considers the game a draw.
            uci_send("info string Game over (Psion shows DRAW)\n");
            report_move("0000");
            return;
        }
        UciAnalysis();
        say("Searched %u ms, %lu nodes\n", GetTicks() - uci.thinking_start,
            search_nodes());
        if (result == 0) {
            say("Psion did not move\n");
            finish_search("0000");
            return;
        }
        std::string move = decode_move(found, uci.search_board);
        uint16_t reply;
        if (!strict && psion_game_book_reply(psion_io_engine, &reply)) {
            // The book's reply, for the move to ponder on (the engine's
            // game is now a move on; the next search sets it again).
            std::vector<std::string> moves = game_state.moves;
            moves.push_back(move);
            Board after;
            BoardAfter(game_state.start, moves, moves.size(), after);
            uci.book_reply = decode_move(reply, after);
        }
        UciEngineMoved(move);
    }

    // Drives Psion towards the state the GUI asked for, after commands.
    static void UciStep() {
        if (uci.search != SEARCH_NONE) {
            return;
        }
        if (!level_set_check() || !easy_check()) {
            return;
        }
        // From scratch before each search, and for a new position.
        if (!uci_synced() || uci.go_pending) {
            set_position();
        }
        if (uci.readyok_pending) {
            uci.readyok_pending = false;
            uci_send("readyok\n");
        }
        if (uci.go_pending && uci.has_target && uci.unsupported) {
            uci.go_pending = false;
            uci_send("bestmove 0000\n");
        }
        // The end of the game: when strict as psion-uci (mates and
        // stalemates by the rules, draws as Psion counts them); otherwise
        // all by the rules, draws with the en passant and castling rights
        // and the FEN's halfmove clock (docs/bugs.md, bug 1).
        std::string over;
        if (uci.go_pending && uci.has_target && !uci.unsupported) {
            over = strict ? GameOver(uci.target_start, uci.target)
                              : GameEnd(uci.target_start, uci.target);
        }
        if (uci.go_pending && (!over.empty() || psion_draw())) {
            uci.go_pending = false;
            uci.info_move.clear();
            uci.info_ponder.clear();
            uci.info_pv.clear();
            uci.info_bound.clear();
            if (over.empty()) {
                uci_send("info string Game over (Psion shows DRAW)\n");
            } else {
                uci_send("info string Game over (%s)\n",
                         over == "CHECKMATE"    ? "checkmate"
                         : over == "STALEMATE"  ? "stalemate"
                         : over == "REPETITION" ? "threefold repetition"
                         : over == "MATERIAL"   ? "insufficient material"
                                                : "fifty-move rule");
            }
            uci.thinking_start = GetTicks();
            report_move("0000");
        }
        if (uci.go_pending) {
            uci.go_pending = false;
            run_search();
        }
    }

    // How the interactive game is over: with --strict as Psion sees it
    // (mates by the rules, its own draws), else by the rules; "" if not.
    static std::string interactive_over() {
        if (!strict) {
            return GameEnd(game_state.start, game_state.moves);
        }
        std::string over = GameOver(game_state.start, game_state.moves);
        if (over.empty() && psion_draw()) {
            over = "DRAW";
        }
        return over;
    }

    // The interactive mode (no "uci"): the user plays White, typing moves;
    // Psion answers at its own level (as psion-uci's).
    static void interactive_line(const std::string &line) {
        std::string move(line);
        move.erase(move.find_last_not_of(" \r\n") + 1);
        if (!IsMoveString(move)) {
            return;
        }
        // The game goes on from move to move here, and with it Psion's
        // clock account (its level's schedule).
        if (strict ? psion_draw() : !interactive_over().empty()) {
            say("The game is over\n");
            return;
        }
        struct psion_move pm = engine_move(move);
        if (!psion_game_play(psion_io_engine, &pm)) {
            say("Psion does not accept %s\n", move.c_str());
            return;
        }
        if (!strict) {
            // The rules may end the game with the user's move.
            std::string over = interactive_over();
            if (!over.empty()) {
                printf("%s\n", over.c_str());
                fflush(stdout);
                return;
            }
        }
        // Psion thinks at its level, by its own clock.
        uci.thinking_start = GetTicks();
        uci.clock_ms = 0;
        uci.think_ms = 0;
        uci.infinite = false;
        uci.own_tm = false;
        uci.search = SEARCH_RUNNING;
        uci.movenow_sent = true; // no MOVE-NOW
        start_search_state();
        uint16_t found = 0;
        searching = true;
        int result = psion_game_think(psion_io_engine, &found);
        searching = false;
        uci.search = SEARCH_NONE;
        if (result > 0) {
            psion_game_play_found(psion_io_engine);
            printf("%s\n", game_state.moves.back().c_str());
        }
        std::string over = interactive_over();
        if (!over.empty()) {
            printf("%s\n", over.c_str());
        }
        fflush(stdout);
        Board b;
        read_board(b);
        say_board(b);
    }

    // A line of input outside a search: a UCI command, or in the
    // interactive mode a move (or "uci" to change to UCI, or "quit").
    static void input_line(const std::string &line) {
        std::vector<std::string> tokens = Tokenize(line.c_str());
        if (uci_mode || (!tokens.empty() && tokens[0] == "uci")) {
            UciCommand(line.c_str());
        } else if (tokens.size() == 1 && tokens[0] == "quit") {
            quit_now(0);
        } else {
            interactive_line(line);
        }
    }

    int UciMain() {
        std::thread(input_thread).detach();
        if (!start_psion()) {
            return 1;
        }
        // Psion 2.13 as it was with --strict, else long lines and the
        // fixes of docs/bugs.md: for the interactive mode too.
        psion_game_set_strict(psion_io_engine, strict);
        idle_since = GetTicks();
        for (;;) {
            std::string line;
            bool eof = false;
            if (uci_mode && !deferred_commands.empty() &&
                !must_wait(Tokenize(deferred_commands.front().c_str()))) {
                line = deferred_commands.front();
                deferred_commands.erase(deferred_commands.begin());
                UciCommand(line.c_str(), true);
                // All the commands that are due, before a search starts:
                // a "stop" after a waiting "go" is for that search.
                if (!deferred_commands.empty() &&
                    !must_wait(Tokenize(deferred_commands.front().c_str()))) {
                    continue;
                }
            } else if (!uci_mode && !typed_lines.empty()) {
                // Typed while Psion thought.
                line = typed_lines.front();
                typed_lines.erase(typed_lines.begin());
                input_line(line);
            } else if (read_input_line(line, eof)) {
                input_line(line);
            } else if (eof) {
                quit_now(0);
            } else {
                if (uci_mode) {
                    UciStep();
                }
                if (!deferred_commands.empty() &&
                    !must_wait(Tokenize(deferred_commands.front().c_str()))) {
                    continue;
                }
                idle_since = GetTicks();
                wait_for_input();
                continue;
            }
            if (uci_mode) {
                UciStep();
            }
        }
    }

} // namespace psion
