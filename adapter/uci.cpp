// The UCI controller: psion-uci's adapter logic (psion.cpp, the same
// author) without DOSBox. Written for this project.
//
// psion-uci drives Psion Chess with key presses and reads it back from
// the screen and memory, while DOSBox runs it in real time. Here Lang's
// game loop (engine/game.c) runs only while the controller calls it: it
// gives the loop Psion's commands (psion_game_...()), the ones psion-uci
// types, at the same places, so Psion goes through the same states. The
// messages Psion would show come from its message stub (psion_io).
// During a search the controller takes over at every keyboard poll of
// the search (and every 1024 makes): there it reads the input, runs
// Psion's clock, sends the analysis and decides when to press MOVE-NOW,
// as psion-uci does at each tick.

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif

#include "../engine/psion_engine.h"
#include "chess.h"
#include "host.h"
#include "nodes.h"
#include "psion_io.h"
#include "psionmem.h"
#include "tracer.h"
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
    // Psion's own time management with a clock (the default; not with
    // --alt-tm), its clock running this many times faster than the wall
    // clock (--clock-factor), less for long searches.
    static bool authentic_tm = true;
    static double authentic_clock_factor = 300;
    static double clock_factor = 300; // the factor in use

    void SetVerbose(bool on) { verbose = on; }
    void SetTimeOptions(bool on) { time_options = on; }
    void SetAuthenticTm(bool on, double factor) {
        authentic_tm = on;
        authentic_clock_factor = factor;
        clock_factor = factor;
    }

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
#ifdef PSION_ACCESS_SITES
        psion_tracer_dump();
#endif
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

    /* Psion's state, from its memory and its messages. */

    const unsigned int MEM_PLY = 0x7260;        // word
    const unsigned int MEM_MODE = 0x7262;       // 80 in 2-player mode
    const unsigned int MEM_LEVEL = 0x725A;      // 0B level 11, 0D Infinite
    const unsigned int MEM_EASY = 0x725E;       // not 0 in easy mode
    const unsigned int MEM_SETUP_COLOUR = 0x7054; // bit 80: Black
    const unsigned int MEM_SEARCH_BOARD = 0x5B00; // 0x88 words, a8 first
    const unsigned int MEM_TARGET = 0x5A78;     // word, S
    const unsigned int MEM_HARD_LIMIT = 0x5A7A; // word, H
    const unsigned int MEM_SEARCH_TIME = 0x5A7C; // word, this search
    const unsigned int MEM_PONDER_TIME = 0x713C; // word, before ponderhit
    const unsigned int MEM_RANDOM = 0x714E;     // counts input loop passes
    const unsigned char LEVEL_11 = 0x0B, LEVEL_INFINITE = 0x0D;

    // Psion's messages (psion_io_message()): the status line.
    const int MSG_YOUR_MOVE = 0, MSG_CHECKMATE = 2, MSG_STALEMATE = 3,
              MSG_DRAW = 4, MSG_SETUP_WHITE = 5, MSG_SETUP_BLACK = 6;

    struct GameState {
        StartPosition start;            // the position the game started from
        std::vector<std::string> moves; // from start
        bool thinking;
    };
    static GameState game_state;

    static int status_message = MSG_YOUR_MOVE; // the status line shown
    static bool illegal_move_seen = false;     // "ILLEGAL MOVE"
    static bool illegal_position_seen = false; // "ILLEGAL POSITION"

    static unsigned short mem_word(unsigned int a) {
        return psion_rw((uint16_t)a);
    }
    static int psion_ply() { return mem_word(MEM_PLY); }
    static bool two_player_mode() { return psion_mem[MEM_MODE] == 0x80; }
    static bool in_setup_mode() {
        return status_message == MSG_SETUP_WHITE ||
               status_message == MSG_SETUP_BLACK;
    }
    static void set_level(unsigned char level) { psion_mem[MEM_LEVEL] = level; }

    static bool game_over_shown() {
        return status_message == MSG_CHECKMATE ||
               status_message == MSG_STALEMATE || status_message == MSG_DRAW;
    }
    static std::string game_over_result() {
        return psion_io_message(status_message);
    }

    // The board on Psion's search board (which holds the game position
    // outside its searches).
    static void read_board(Board board) {
        for (int rank = 0; rank < 8; rank++) {
            for (int file = 0; file < 8; file++) {
                unsigned a = MEM_SEARCH_BOARD + (7 - rank) * 32 + file * 2;
                board[file][rank] = DecodeSearchSquare(psion_mem[a]);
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
            // The piece in bits 11 of the from-square (make at 1D01).
            static const char promo[] = "qrbn";
            s += promo[((m >> 8) & 1) | ((m >> 11) & 2)];
        }
        return s;
    }

    /* Events from the engine. */

    static bool searching = false;   // between 244A and 244D
    static std::string psion_moved;  // the move Psion played last
    static int search_poll(unsigned long poll);
    static void search_makes();

    static int ev_poll(unsigned long poll, void *) {
        return searching ? search_poll(poll) : 0;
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
    static void ev_make(uint16_t move, void *) {
        if (searching && makes_file) {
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
        psion_moved = move;
        illegal_move_seen = false;
        if (verbose) {
            for (size_t i = 0; i < game_state.moves.size(); i++) {
                say("%s ", game_state.moves[i].c_str());
            }
            say("\n");
        }
    }

    static void ev_message(int index, void *) {
        std::string text = psion_io_message(index);
        if (index <= 7) {
            status_message = index;
        }
        if (text == "ILLEGAL MOVE") {
            say("Illegal move!\n");
            illegal_move_seen = true;
        } else if (text.compare(0, 16, "ILLEGAL POSITION") == 0) {
            illegal_position_seen = true;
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
            ev_poll, ev_make, ev_move, ev_message, NULL};
        if (!psion_io_start(&events)) {
            return false;
        }
        host_notice_hook = notice_hook;
        game_state.start = StandardStart();
        game_state.moves.clear();
        game_state.thinking = false;
        // The keys psion-uci types ahead ('C' answers the title screen's
        // question, which the port does not have): 2-player mode.
        psion_game_two_player();
        psion_started = true;
        return true;
    }

    // The random choice of Psion's book (4186) uses DS:714E, which Psion
    // counts up while it waits for a key (25A5), so it depends on how long
    // the user takes. Here the engine waits for no time at all: the time
    // waited is added instead.
    static unsigned int idle_since = 0;
    static void add_waiting_time() {
        unsigned int now = GetTicks();
        unsigned short v = mem_word(MEM_RANDOM);
        v = (unsigned short)(v + (now - idle_since) * 97u);
        psion_mem[MEM_RANDOM] = (uint8_t)v;
        psion_mem[MEM_RANDOM + 1] = (uint8_t)(v >> 8);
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
        {"TM Soft Stop", &TimeParams::soft_stop, 1, 100},
        {"TM Drop", &TimeParams::drop, 1, 240},
        {"TM Drop Extension", &TimeParams::drop_extension, 100, 1000},
        {"TM Max", &TimeParams::max, 100, 1000},
        {"TM Max Share", &TimeParams::max_share, 1, 100},
        {"TM Min Moves", &TimeParams::min_moves, 0, 100},
        {"TM Min Moves Window", &TimeParams::min_moves_window, 0, 1},
        {"TM Fail Low Max", &TimeParams::fail_low_max, 0, 1},
        {"TM Fail Low Cap", &TimeParams::fail_low_cap, 0, 1000},
        {"TM Window Cap", &TimeParams::window_cap, 0, 1000},
    };
    static const int TIME_OPTION_COUNT =
        sizeof(TIME_OPTIONS) / sizeof(TIME_OPTIONS[0]);

    const int MAX_RETRIES = 3;
    const int MAX_TWO_PLAYER_PRESSES = 5;
    const int MAX_SYNC_STEPS = 2000;

    enum SearchState { SEARCH_NONE, SEARCH_RUNNING, SEARCH_HOLDING };

    static struct {
        bool has_target;  // a position has been given
        bool unsupported; // ... but we cannot set it up
        StartPosition target_start;
        std::vector<std::string> target; // moves from target_start
        bool new_game;        // ucinewgame: '$' before the next position
        bool move_added;      // Psion's move was added to the target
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
        unsigned char iteration;
        bool iteration_started;
        unsigned int iteration_ticks;
        bool target_reached;
        bool min_moves_wait;
        unsigned char wait_iteration;
        bool own_tm;
        unsigned int own_tm_fallback;
        unsigned int search_start;   // when "go" was received
        unsigned int thinking_start; // when Psion started to think
        bool movenow_sent;
        bool movenow_key;            // 'M' for the next poll
        bool below_window;
        unsigned short below_alpha;
        int below_depth;
        std::string held_move;
        bool last_info_sent;
        Board search_board;
        bool search_white;
        int retries;
        bool level_set;
        int easy_presses;
        int two_player_presses;
        std::string info_move;
        std::string info_ponder;
        std::vector<std::string> info_pv;
        bool info_mate;
        int info_score;
        std::string info_bound;
        int info_depth;
        int info_seldepth;
        // Psion's clock: its seconds counted in this search.
        unsigned long clock_seconds;
    } uci;

    static unsigned long long search_start_nodes = 0;
    static unsigned long search_nodes() {
        return (unsigned long)(Nodes_Count() - search_start_nodes);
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

    // MOVE-NOW: 'M' at the next poll of the search, and level 11, so that
    // a search that does not poll ends too (as psion-uci does).
    static void press_move_now(unsigned int now) {
        (void)now;
        uci.below_window = Nodes_BelowWindow(uci.below_alpha);
        uci.below_depth = IterationDepth(Nodes_Iteration());
        uci.movenow_key = true;
        set_level(LEVEL_11);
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
        if (move == uci.info_move && !uci.info_ponder.empty()) {
            uci_send("bestmove %s ponder %s\n", move.c_str(),
                     uci.info_ponder.c_str());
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
        psion_game_two_player(); // back to 2-player mode
        if (uci.has_target && !uci.unsupported) {
            uci.target.push_back(move);
            uci.move_added = true;
        }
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
        if (uci.move_added) {
            // A "go" without a new "position": the GUI's position is still
            // the one before Psion's last move, which is taken back.
            uci.move_added = false;
            uci.target.pop_back();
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

    static void UciPosition(const std::vector<std::string> &tokens) {
        PositionRequest req = ParsePosition(tokens);
        uci.has_target = true;
        uci.unsupported = !req.supported;
        uci.target_start = req.start;
        uci.target = req.moves;
        uci.move_added = false;
        uci.retries = 0;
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
            uci.new_game = true;
            uci.has_target = true;
            uci.unsupported = false;
            uci.target_start = StandardStart();
            uci.target.clear();
            uci.move_added = false;
            uci.retries = 0;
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
            uci.iteration_started = false;
            uci.target_reached = false;
            uci.min_moves_wait = false;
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
            if (SameOptionName(name, "Move Overhead")) {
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

    // Level Infinite, with 'l' (Psion goes round its levels).
    static bool level_set_check() {
        if (uci.level_set) {
            return true;
        }
        for (int i = 0; i < 32 && psion_mem[MEM_LEVEL] != LEVEL_INFINITE; i++) {
            psion_game_next_level();
        }
        uci.level_set = true;
        say("Level %s\n", psion_mem[MEM_LEVEL] == LEVEL_INFINITE
                              ? "Infinite" : "not set");
        return true;
    }

    const int MAX_EASY_PRESSES = 4;
    static bool easy_check() {
        while (!psion_mem[MEM_EASY] && uci.easy_presses < MAX_EASY_PRESSES) {
            uci.easy_presses++;
            psion_game_easy();
        }
        if (psion_mem[MEM_EASY]) {
            uci.easy_presses = 0;
        }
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
            if (!CheckPv(uci.search_board, uci.search_white, a.pv)) {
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

    // Psion's square for the cursor: 0 = a8, 7 = h8, 8 = a7, ..., 63 = h1.
    static int cursor_square(int file, int rank) {
        return (7 - rank) * 8 + file;
    }

    // Psion's set-up mode: F3, then the keys from SetupKeys() (the cursor
    // keys only move the cursor, which the port keeps itself), then F3
    // again to leave it. Returns false if Psion refuses the position.
    static bool set_up(const StartPosition &target) {
        say("Setting up the position\n");
        illegal_position_seen = false;
        psion_game_setup_mode();
        if (!in_setup_mode()) {
            say("Not in set-up mode\n");
            return false;
        }
        bool colour_white = status_message == MSG_SETUP_WHITE;
        std::string keys = SetupKeys(target, colour_white);
        // The cursor starts on a2 (White) or a7 (see SetupKeys()).
        int file = 0, rank = colour_white ? 1 : 6;
        for (size_t i = 0; i < keys.size(); i++) {
            char k = keys[i];
            switch (k) {
            case 'U': rank = std::min(rank + 1, 7); break;
            case 'D': rank = std::max(rank - 1, 0); break;
            case 'L': file = std::max(file - 1, 0); break;
            case 'R': file = std::min(file + 1, 7); break;
            case 'c': psion_game_setup_colour(); break;
            case 'e': psion_game_setup_clear(); break;
            default:
                psion_game_setup_put(cursor_square(file, rank),
                                     (uint8_t)toupper((unsigned char)k));
                break;
            }
        }
        psion_game_setup_mode();
        if (illegal_position_seen || in_setup_mode()) {
            return false;
        }
        game_state.start = target;
        game_state.moves.clear();
        return true;
    }

    static void setup_failed() {
        say("Set-up failed\n");
        uci_send("info string Cannot set up the position\n");
        uci.unsupported = true;
        psion_game_new(); // leaves set-up mode: a new game
        game_state.start = StandardStart();
        game_state.moves.clear();
    }

    // A new game: '$'.
    static void new_game() {
        psion_game_new();
        game_state.start = StandardStart();
        game_state.moves.clear();
    }

    // Starts the game at uci.target_start: a new game, and then the
    // set-up (only from a new game in the start position).
    static void start_target_game() {
        if (uci.target_start.standard || !game_state.start.standard ||
            !game_state.moves.empty() || psion_ply() != 0) {
            new_game();
        } else if (!set_up(uci.target_start)) {
            setup_failed();
        }
    }

    // Takes back the moves Psion has played beyond those of the target.
    static void take_back() {
        std::vector<std::string> &moves = game_state.moves;
        size_t n = moves.size() - CommonMoves(moves, uci.target);
        for (size_t i = 0; i < n; i++) {
            int ply = psion_ply();
            psion_game_take_back();
            if (psion_ply() == ply - 1 && !moves.empty()) {
                moves.pop_back();
            } else {
                say("Takeback did not work\n");
                break;
            }
        }
    }

    // Enters a move as psion-uci does: F3 F3 (set-up mode in and out,
    // which puts the cursor back and goes through the game loop again),
    // the cursor on the from-square and Enter, on the to-square and
    // Enter, and at the promotion prompt the piece.
    static bool send_move(const std::string &m) {
        illegal_move_seen = false;
        size_t before = game_state.moves.size();
        psion_game_setup_mode();
        psion_game_setup_mode();
        psion_game_enter(cursor_square(m[0] - 'a', m[1] - '1'));
        psion_game_enter(cursor_square(m[2] - 'a', m[3] - '1'));
        if (psion_game_state() == PSION_GAME_PROMOTION) {
            psion_game_promote(m.size() == 5
                                   ? (uint8_t)toupper((unsigned char)m[4])
                                   : 'Q');
        }
        return game_state.moves.size() == before + 1 &&
               game_state.moves.back() == m;
    }

    // Brings Psion to the position the GUI asked for, as psion-uci's
    // UciStep does step by step. Returns false if it cannot.
    static void sync_position() {
        for (int step = 0; step < MAX_SYNC_STEPS && !uci_synced(); step++) {
            std::vector<std::string> &moves = game_state.moves;
            if (uci.new_game) {
                uci.new_game = false;
                if (!moves.empty()) {
                    new_game();
                    continue;
                }
            }
            if (!two_player_mode() &&
                SameStart(game_state.start, uci.target_start) &&
                PlanSync(moves, uci.target) == SYNC_TAKEBACK) {
                take_back();
                continue;
            }
            if (!two_player_mode()) {
                if (++uci.two_player_presses > MAX_TWO_PLAYER_PRESSES) {
                    say("Psion does not switch to 2-player mode, starting a new game\n");
                    uci.two_player_presses = 0;
                    new_game();
                } else {
                    psion_game_two_player();
                }
                continue;
            }
            uci.two_player_presses = 0;
            if (!SameStart(game_state.start, uci.target_start)) {
                start_target_game();
                continue;
            }
            if (moves.size() < uci.target.size() && game_over_shown()) {
                uci_send("info string Psion does not accept %s: game over "
                         "(Psion shows %s)\n",
                         uci.target[moves.size()].c_str(),
                         game_over_result().c_str());
                uci.unsupported = true;
                return;
            }
            switch (PlanSync(moves, uci.target)) {
            case SYNC_SEND_MOVE: {
                const std::string &m = uci.target[moves.size()];
                if (!send_move(m)) {
                    say("Psion did not play %s\n", m.c_str());
                    if (moves.size() > uci.target.size() ||
                        (!moves.empty() && moves.back() != uci.target[moves.size() - 1])) {
                        // Psion played something else: taken back next.
                    }
                    if (++uci.retries > MAX_RETRIES) {
                        uci_send("info string Psion does not accept %s\n",
                                 m.c_str());
                        uci.unsupported = true;
                        return;
                    }
                } else {
                    uci.retries = 0;
                }
                break;
            }
            case SYNC_TAKEBACK:
                take_back();
                break;
            case SYNC_NEW_GAME:
                if (uci.target_start.standard) {
                    new_game();
                } else {
                    start_target_game();
                }
                break;
            case SYNC_DONE:
                break;
            }
        }
        if (!uci_synced()) {
            uci_send("info string Cannot set up the position\n");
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
            uci_send("info string Cannot set up the position\n");
            uci.unsupported = true;
        }
    }

    /* Time management (see psion-uci's docs/implementation.md). */

    const int OWN_TM_MAX = 300;
    const unsigned int OWN_TM_SLACK_MS = 30;
    // Psion's second: 19 ticks of the timer, at a clock factor of 1.
    const double PSION_SECOND_MS = 19 * 65536 * 1000.0 / 1193182;
    const double OWN_TM_MAX_SECONDS = 20000;

    struct OwnTimes {
        unsigned short target, limit; // in Psion's seconds
        double seconds_per_ms;        // Psion's seconds per real ms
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
        double t0 = t > charged ? t - charged : 1;
        double h0 = h > charged ? h - charged : 1;
        double k = std::max(
            std::min(authentic_clock_factor,
                     OWN_TM_MAX_SECONDS * PSION_SECOND_MS / h0),
            1.0);
        clock_factor = k;
        OwnTimes o;
        o.seconds_per_ms = k / PSION_SECOND_MS;
        o.target = (unsigned short)std::min(
            std::max(t0 * o.seconds_per_ms, 1.0), OWN_TM_MAX_SECONDS);
        o.limit = (unsigned short)std::min(
            std::max(h0 * o.seconds_per_ms, 1.0), OWN_TM_MAX_SECONDS);
        o.fallback_ms = MoveNowTime(h, setup) + OWN_TM_SLACK_MS;
        say("Psion's time management: target %u ms, limit %u ms (%u and "
            "%u of its seconds at a clock factor of %.0f)\n",
            t, h, o.target, o.limit, k);
        return o;
    }

    static void mem_write_word(unsigned int a, unsigned short v) {
        psion_mem[a] = (uint8_t)v;
        psion_mem[a + 1] = (uint8_t)(v >> 8);
    }

    static void own_tm_ponderhit(unsigned int now) {
        Nodes_ClearSearchTimeCap();
        OwnTimes o = own_tm_times(0);
        double pondered = (double)(now - uci.thinking_start) * o.seconds_per_ms;
        mem_write_word(MEM_TARGET, o.target);
        mem_write_word(MEM_HARD_LIMIT, o.limit);
        mem_write_word(MEM_PONDER_TIME,
                       (unsigned short)std::min(pondered, (double)o.target));
        mem_write_word(MEM_SEARCH_TIME, 0);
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
        if (Nodes_CompletedIteration() == 0 &&
            now - uci.thinking_start < MIN_THINK_MS) {
            return false;
        }
        unsigned int setup = setup_time();
        unsigned int elapsed = now - uci.search_start;
        if (!uci.clock_search) {
            return elapsed >= MoveNowTime(uci.think_ms, setup);
        }
        int drop;
        bool drop_known = Nodes_FirstLineDrop(drop);
        int e = ExtensionPercent(time_params, drop_known, drop);
        if (elapsed >= MoveNowTime(ScaledThinkTime(uci.allocated_ms,
                                                   uci.remaining_ms,
                                                   move_overhead_ms,
                                                   time_params, e),
                                   setup)) {
            int done = Nodes_RootMovesDone();
            bool no_line = time_params.min_moves_window && !Nodes_HaveLine();
            bool fail_low_max = time_params.fail_low_max && Nodes_FailLowSeen();
            bool more = done < time_params.min_moves || no_line || fail_low_max;
            if (!uci.target_reached) {
                uci.target_reached = true;
                uci.min_moves_wait =
                    (done >= 1 || (no_line && Nodes_FailLowOpen()) ||
                     fail_low_max) && more;
                uci.wait_iteration = Nodes_Iteration();
            }
            unsigned int max_ms =
                fail_low_max ? FailLowMaxTime(uci.allocated_ms,
                                              uci.remaining_ms,
                                              move_overhead_ms, time_params)
                             : MaxThinkTime(uci.allocated_ms,
                                            uci.remaining_ms,
                                            move_overhead_ms, time_params);
            if (no_line) {
                max_ms = std::max(max_ms,
                                  WindowMaxTime(uci.allocated_ms,
                                                uci.remaining_ms,
                                                move_overhead_ms,
                                                time_params));
            }
            if (uci.min_moves_wait && more &&
                Nodes_Iteration() == uci.wait_iteration &&
                elapsed < MoveNowTime(max_ms, setup)) {
                return false;
            }
            say("Time up after %u ms: target %d%%\n", elapsed, e);
            return true;
        }
        if (uci.iteration_started &&
            uci.iteration_ticks - uci.search_start >=
                MoveNowTime(ScaledThinkTime(uci.allocated_ms,
                                            uci.remaining_ms,
                                            move_overhead_ms, time_params,
                                            time_params.soft_stop),
                            setup)) {
            say("Time up after %u ms: iteration %02X started after %u ms\n",
                elapsed, uci.iteration, uci.iteration_ticks - uci.search_start);
            return true;
        }
        return false;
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

    // What psion-uci does at every tick of a search: the input, Psion's
    // clock, the analysis, and whether to press MOVE-NOW.
    static void search_step() {
        unsigned int now = GetTicks();
        std::string line;
        bool eof;
        while (read_input_line(line, eof)) {
            UciCommand(line.c_str());
        }
        if (eof) {
            quit_now(0);
        }
        // Psion's clock: one call of its clock routine per Psion's second.
        unsigned long seconds = (unsigned long)((now - uci.thinking_start) *
                                                clock_factor / PSION_SECOND_MS);
        while (uci.clock_seconds < seconds) {
            uci.clock_seconds++;
            psion_io_clock_tick();
        }
        UciAnalysis();
        unsigned char it = Nodes_Iteration();
        if (it != uci.iteration) {
            if (uci.iteration != 0) {
                uci.iteration_started = true;
                uci.iteration_ticks = now;
            }
            uci.iteration = it;
        }
        if (!uci.movenow_sent && (time_up(now) || search_limit_reached())) {
            press_move_now(now);
        }
    }

    // For validation (tests/validate_uci.py): with $PSION_VALIDATE_DEPTH=N,
    // MOVE-NOW at the first poll of the search at which the iteration
    // counter (5A67) has changed since the previous poll and the iteration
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
        unsigned char it = psion_mem[0x5A67];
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

    static int search_poll(unsigned long) {
        if (validate_stop()) {
            if (makes_file) {
                fprintf(makes_file, "k\n");
            }
            return 'M';
        }
        search_step();
        if (uci.movenow_key) {
            uci.movenow_key = false;
            if (makes_file) {
                fprintf(makes_file, "k\n");
            }
            return 'M';
        }
        return 0;
    }

    // Every 1024 makes: for a search that does not poll (psion-uci's
    // reason for level 11 at MOVE-NOW), MOVE-NOW by memory, as 0662 does.
    static void search_makes() {
        search_step();
        if (uci.movenow_key && uci.movenow_sent) {
            psion_mem[0x7262] = 0;
            psion_mem[0x5A6D] = 1;
        }
    }

    // Psion searches the target position and plays its move.
    static void run_search() {
        notice_sent = false;
        uci.own_tm = authentic_tm && uci.clock_search &&
                     (!uci.infinite || uci.ponder);
        if (!uci.own_tm) {
            clock_factor = authentic_tm ? authentic_clock_factor : clock_factor;
        }
        Nodes_ClearSearchTimeCap();
        if (uci.own_tm) {
            OwnTimes t = own_tm_times(GetTicks() - uci.search_start);
            Nodes_SetSearchTimes(t.target, t.limit);
            uci.own_tm_fallback = t.fallback_ms;
            if (uci.ponder) {
                Nodes_CapSearchTime(t.target / 4);
            }
        } else {
            Nodes_ClearSearchTimes();
        }
        set_level(uci.own_tm ? LEVEL_11 : LEVEL_INFINITE);
        BoardAfter(game_state.start, game_state.moves, game_state.moves.size(),
                   uci.search_board);
        uci.search_white = game_state.start.white ==
                           (game_state.moves.size() % 2 == 0);
        search_start_nodes = Nodes_Count();
        Nodes_ClearPv();
        uci.info_move.clear();
        uci.info_ponder.clear();
        uci.info_pv.clear();
        uci.info_bound.clear();
        uci.info_depth = 0;
        uci.info_seldepth = 0;
        uci.movenow_sent = false;
        uci.movenow_key = false;
        uci.below_window = false;
        uci.iteration = 0;
        uci.iteration_started = false;
        uci.target_reached = false;
        uci.min_moves_wait = false;
        uci.last_info_sent = false;
        uci.clock_seconds = 0;
        add_waiting_time();
        uci.thinking_start = GetTicks();
        uci.search = SEARCH_RUNNING;
        game_state.thinking = true;
        psion_moved.clear();
        if (psion_game_compute() != PSION_GAME_SEARCH) {
            // Psion ignored the 'c': it considers the game over.
            uci_send("info string Game over (Psion shows %s)\n",
                     game_over_result().c_str());
            report_move("0000");
            return;
        }
        searching = true;
        makes_since_check = 0;
        validate_last = 0;
        validate_stopped = false;
        makes_open();
        if (makes_file) {
            fprintf(makes_file, "s %d\n", ++makes_search);
        }
        // For validation: with $PSION_DUMPS=dir, the data segment at the
        // call of the search, as dir/NNN-before.bin (as
        // validation/reference.patch writes it, without the registers).
        if (const char *dumps = getenv("PSION_DUMPS")) {
            static int dump_n = 0;
            char path[4096];
            snprintf(path, sizeof(path), "%s/%03d-before.bin", dumps, ++dump_n);
            if (FILE *f = fopen(path, "wb")) {
                fwrite(psion_mem, 1, 65536, f);
                fclose(f);
            }
        }
        int state = psion_game_search();
        if (makes_file) {
            fprintf(makes_file, "e\n");
            fflush(makes_file);
        }
        searching = false;
        if (state == PSION_GAME_SEARCHED) {
            psion_moved.clear();
            psion_game_play(); // Psion plays its move
        }
        UciAnalysis();
        say("Searched %u ms, %lu nodes\n", GetTicks() - uci.thinking_start,
            search_nodes());
        if (psion_moved.empty()) {
            say("Psion did not move\n");
            psion_game_two_player();
            finish_search("0000");
            return;
        }
        UciEngineMoved(psion_moved);
    }

    // Drives Psion towards the state the GUI asked for, after commands.
    static void UciStep() {
        if (uci.search != SEARCH_NONE) {
            return;
        }
        if (!level_set_check() || !easy_check()) {
            return;
        }
        if (!uci_synced()) {
            sync_position();
        }
        if (uci.readyok_pending) {
            uci.readyok_pending = false;
            uci_send("readyok\n");
        }
        if (uci.go_pending && uci.has_target && uci.unsupported) {
            uci.go_pending = false;
            uci_send("bestmove 0000\n");
        }
        std::string over = uci.go_pending && uci.has_target && !uci.unsupported
                               ? GameOver(uci.target_start, uci.target)
                               : "";
        if (uci.go_pending && (!over.empty() || game_over_shown())) {
            uci.go_pending = false;
            uci.info_move.clear();
            uci.info_ponder.clear();
            uci.info_pv.clear();
            uci.info_bound.clear();
            if (over.empty()) {
                uci_send("info string Game over (Psion shows %s)\n",
                         game_over_result().c_str());
            } else {
                uci_send("info string Game over (%s)\n",
                         over == "CHECKMATE" ? "checkmate" : "stalemate");
            }
            uci.thinking_start = GetTicks();
            report_move("0000");
        }
        if (uci.go_pending) {
            uci.go_pending = false;
            run_search();
        }
    }

    // The interactive mode (no "uci"): the user plays White, typing moves;
    // Psion answers at its own level (as psion-uci's).
    static void interactive_line(const std::string &line) {
        std::string move(line);
        move.erase(move.find_last_not_of(" \r\n") + 1);
        if (!IsMoveString(move)) {
            return;
        }
        uci.has_target = true;
        uci.unsupported = false;
        uci.target_start = game_state.start;
        uci.target = game_state.moves;
        uci.target.push_back(move);
        sync_position();
        if (uci.unsupported || !uci_synced()) {
            say("Psion does not accept %s\n", move.c_str());
            uci.unsupported = false;
            return;
        }
        // Psion thinks at its level, by its own clock.
        clock_factor = authentic_clock_factor;
        uci.thinking_start = GetTicks();
        uci.clock_seconds = 0;
        uci.think_ms = 0;
        uci.infinite = false;
        uci.own_tm = false;
        uci.search = SEARCH_RUNNING;
        uci.movenow_sent = true; // no MOVE-NOW
        add_waiting_time();
        psion_moved.clear();
        if (psion_game_compute() == PSION_GAME_SEARCH) {
            searching = true;
            if (psion_game_search() == PSION_GAME_SEARCHED) {
                psion_moved.clear();
                psion_game_play();
            }
            searching = false;
        }
        uci.search = SEARCH_NONE;
        psion_game_two_player();
        if (!psion_moved.empty()) {
            printf("%s\n", psion_moved.c_str());
            fflush(stdout);
        }
        Board b;
        read_board(b);
        say_board(b);
    }

    int UciMain() {
        std::thread(input_thread).detach();
        if (!start_psion()) {
            return 1;
        }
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
            } else if (read_input_line(line, eof)) {
                std::vector<std::string> tokens = Tokenize(line.c_str());
                if (uci_mode || (!tokens.empty() && tokens[0] == "uci")) {
                    UciCommand(line.c_str());
                } else if (tokens.size() == 1 && tokens[0] == "quit") {
                    quit_now(0);
                } else {
                    interactive_line(line);
                }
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
