// The xboard (CECP, protocol version 2) controller: the program starts in
// it, and hands over to the UCI controller (uci.cpp) at "uci". Written for
// this project.
//
// Like the UCI controller it knows no chess: the engine says which moves
// are legal, whether the game is over, and what it found; the notation
// (FEN, coordinate moves, scores) is chess.cpp's. Psion plays in the
// default mode (the fixes of docs/bugs.md); --strict is for UCI only.
//
// The search runs on this thread; at each poll of the search the
// controller reads the input. A command that needs the search to end
// (force, new, a move while analysing, ...) stops it and is kept for
// after it, in order; "?" stops it and the move is played.
//
// Pondering (after "hard"): after its move Psion plays the reply it
// expects and searches the position after it, with the times for its
// next move held (psion_game_time_ponder()). If the opponent plays that
// move, the search goes on as Psion's (psion_game_time_ponderhit());
// any other move or command stops it, the expected move is taken back,
// and the command is carried out.

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <algorithm>
#include <chrono>
#include <deque>
#include <string>
#include <vector>
#include "../psion_engine/psion_engine.h"
#include "chess.h"
#include "host.h"
#include "input.h"
#include "uci.h"
#include "version.h"
#include "xboard.h"

namespace psion {

    static void send(const char *format, ...) {
        va_list args;
        va_start(args, format);
        vfprintf(stdout, format, args);
        va_end(args);
        fflush(stdout);
    }

    static void quit(int code) {
        // As in uci.cpp: not exit(), whose flush of stdin would wait for
        // the input thread's lock.
        fflush(stdout);
        fflush(stderr);
        _exit(code);
    }

    enum Side { NONE, WHITE, BLACK };

    static struct {
        // The game: from the start position or a setboard's, and its moves.
        bool set_up;
        struct psion_setup start;
        std::vector<struct psion_move> moves;
        Side engine;            // the side Psion plays; NONE in force mode
        bool analyzing;
        bool analysis_due;      // a search to run in analysis mode
        bool post;
        // Time: level (moves per control, base, increment), st, sd, and
        // the clocks from "time" and "otim".
        int mps;
        long long base_ms, inc_ms;
        long long st_ms;        // -1 without st
        int sd;
        long long time_ms, otim_ms;
        // The options (as the UCI controller's of the same names).
        bool own_book;
        unsigned int overhead_ms;   // Move Overhead
        unsigned int buffer_ms;     // Clock Buffer
        // The reply Psion expects after its last move, for "hint" and
        // pondering.
        struct psion_move hint;
        size_t hint_at;         // the game's moves when it is valid
        bool ponder;            // "hard"; off after "easy" (and at start)
        bool ponder_due;        // a ponder search to run, after Psion's move
    } xb;

    // During a search.
    static struct {
        bool running;
        bool stop_sent;
        bool abort;             // the search ends without its move played
        unsigned int start;
        unsigned int stop_at;   // ms from the start; 0 for none
        unsigned long makes;
        struct psion_move root_move;
        bool have_root_move;
        bool pondering;         // on the expected move, not yet played
        bool hit;               // the expected move was played
        unsigned int hit_stop;  // after a hit, stop_at from the hit (0: none)
    } search;

    // Commands for after the search, in order.
    static std::deque<std::string> pending;

    static const unsigned int MAX_OPTION_MS = 5000;
    static const unsigned int OWN_TM_SLACK_MS = 30;
    static const int OWN_TM_MAX = 300;

    static bool white_to_move() {
        struct psion_setup p;
        psion_game_get_position(host_engine, &p);
        return p.white != 0;
    }

    static Side side_to_move() { return white_to_move() ? WHITE : BLACK; }

    // The game as the engine should hold it, set up again.
    static void replay() {
        psion_game_set_position(host_engine, xb.set_up ? &xb.start : NULL);
        for (size_t i = 0; i < xb.moves.size(); i++) {
            psion_game_play(host_engine, &xb.moves[i]);
        }
    }

    // A fresh random number for each search (the book's choice): a
    // splitmix64 seeded once from the clock and this process.
    static uint16_t next_random() {
        static uint64_t state = (uint64_t)std::chrono::high_resolution_clock::
            now().time_since_epoch().count() ^
            ((uint64_t)(uintptr_t)&state << 16) ^ (uint64_t)getpid();
        uint64_t z = (state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        z ^= z >> 31;
        return (uint16_t)(z ^ (z >> 16) ^ (z >> 32) ^ (z >> 48));
    }

    /* The engine's callbacks. */

    static void stop_search() {
        if (search.running && !search.stop_sent) {
            search.stop_sent = true;
            psion_game_stop_think(host_engine);
        }
    }

    static void check_time() {
        if (search.stop_at && GetTicks() - search.start >= search.stop_at) {
            stop_search();
        }
    }

    static void command_in_search(const std::string &line);

    static void on_poll(void *) {
        if (!search.running) {
            return;
        }
        std::string line;
        bool eof;
        while (ReadInputLine(line, eof)) {
            command_in_search(line);
        }
        if (eof) {
            quit(0);
        }
        check_time();
    }

    static void on_make(void *, uint16_t) {
        if (search.running && ++search.makes % 1024 == 0) {
            check_time();
        }
    }

    static psion_ms on_time(void *) { return GetTicks(); }

    static void on_iteration(void *, uint8_t step, uint16_t, uint16_t) {
        // The step before this one is complete.
        if (xb.sd > 0 && !xb.analyzing &&
            DepthReached(xb.sd, step > 2 ? (unsigned char)(step - 2) : 0)) {
            stop_search();
        }
    }

    static void on_root_move(void *, const struct psion_move *move) {
        search.root_move = *move;
        search.have_root_move = true;
    }

    // Thinking output: ply, score (centipawns, or 100000 + moves to a mate),
    // time (centiseconds), nodes, the line.
    static void on_line(void *, uint16_t score, const struct psion_move *moves,
                        int n) {
        Analysis a;
        if (!xb.post || !LineAnalysis(score, moves, n, a)) {
            return;
        }
        int s = a.mate ? (a.score > 0 ? 100000 + a.score : -100000 + a.score)
                       : a.score;
        std::string pv;
        for (size_t i = 0; i < a.pv.size(); i++) {
            pv += (i ? " " : "") + a.pv[i];
        }
        send("%d %d %u %llu %s\n",
             IterationDepth(psion_game_iteration(host_engine)), s,
             (GetTicks() - search.start) / 10, psion_game_nodes(host_engine),
             pv.c_str());
    }

    static void set_callbacks() {
        struct psion_callbacks *cb = psion_engine_callbacks(host_engine);
        cb->poll = on_poll;
        cb->make = on_make;
        cb->fault = host_fault;
        cb->time = on_time;
        cb->iteration = on_iteration;
        cb->root_move = on_root_move;
        cb->line = on_line;
    }

    /* Searches. */

    // The time for Psion's move, as the UCI controller's default mode
    // gives it (Psion's own time management with a target and a limit).
    // When pondering, the times are for after the hit.
    static void set_time_for_move(bool ponder);

    static void set_time(bool ponder) {
        set_time_for_move(ponder);
        search.hit_stop = 0;
        if (ponder) {
            search.hit_stop = search.stop_at;
            search.stop_at = 0;     // not before the hit
        }
    }

    static void set_time_for_move(bool ponder) {
        search.stop_at = 0;
        if (xb.analyzing) {
            psion_game_time_infinite(host_engine);
            return;
        }
        if (xb.st_ms >= 0) {
            // A fixed time per move; as st takes whole seconds, GUIs give
            // a shorter one as "st 0" and the clock ("time") before each
            // move. At most the clock.
            long long t = xb.st_ms;
            if (xb.time_ms >= 0 && (t == 0 || xb.time_ms < t)) {
                t = xb.time_ms;
            }
            psion_game_time_infinite(host_engine);
            search.stop_at = (unsigned int)std::max(
                t - (long long)xb.overhead_ms, (long long)MIN_THINK_MS);
            return;
        }
        if (xb.time_ms < 0) {
            // No clock: the depth (sd) alone, or five seconds.
            psion_game_time_infinite(host_engine);
            search.stop_at = xb.sd > 0 ? 0 : 5000;
            return;
        }
        bool white = white_to_move();
        struct psion_setup p;
        psion_game_get_position(host_engine, &p);
        int move = (p.plies >= 0 ? p.plies : 0) / 2 + 1;
        char go[200];
        long long mine = xb.time_ms, theirs = xb.otim_ms >= 0 ? xb.otim_ms : xb.time_ms;
        int togo = xb.mps > 0 ? xb.mps - (move - 1) % xb.mps : 0;
        snprintf(go, sizeof(go), "go wtime %lld btime %lld winc %lld binc %lld",
                 white ? mine : theirs, white ? theirs : mine, xb.inc_ms, xb.inc_ms);
        std::string g = go;
        if (togo > 0) {
            g += " movestogo " + std::to_string(togo);
        }
        GoParams params = ParseGo(Tokenize(g.c_str()));
        TimeParams tp = DefaultTimeParams();
        tp.buffer = (int)xb.buffer_ms;
        long long allocated = ClockTime(params, white, tp, move);
        tp.max = OWN_TM_MAX;
        unsigned int target = ScaledThinkTime(allocated, mine, xb.overhead_ms, tp, 100);
        unsigned int limit = MaxThinkTime(allocated, mine, xb.overhead_ms, tp);
        if (ponder) {
            psion_game_time_ponder(host_engine, target, limit);
        } else {
            psion_game_time_given(host_engine, target, limit);
        }
        search.stop_at = MoveNowTime(limit, 0) + OWN_TM_SLACK_MS;
    }

    static void think(struct psion_think &result, bool ponder = false) {
        psion_game_set_random(host_engine, next_random());
        psion_game_set_book(host_engine, xb.own_book && !xb.analyzing);
        set_time(ponder);
        search.pondering = ponder;
        search.hit = false;
        search.running = true;
        search.stop_sent = false;
        search.abort = false;
        search.start = GetTicks();
        search.makes = 0;
        search.have_root_move = false;
        psion_game_think(host_engine, &result);
        search.running = false;
    }

    // The result, if the game is over as the engine sees it.
    static bool claim_result() {
        enum psion_game_status s = psion_game_status(host_engine);
        if (s == PSION_GAME_ON) {
            return false;
        }
        if (s == PSION_GAME_CHECKMATE) {
            send(white_to_move() ? "0-1 {Black mates}\n" : "1-0 {White mates}\n");
        } else {
            send("1/2-1/2 {%s}\n",
                 s == PSION_GAME_STALEMATE    ? "Stalemate"
                 : s == PSION_GAME_REPETITION ? "Draw by repetition"
                 : s == PSION_GAME_FIFTY      ? "Draw by fifty move rule"
                                              : "Draw by insufficient material");
        }
        return true;
    }

    // Psion's move found: played and sent (or the result, if none).
    static void finish_move(const struct psion_think &r) {
        if (PSION_MOVE_IS_NONE(r.move)) {
            claim_result();
            xb.engine = NONE;
            return;
        }
        psion_game_play(host_engine, &r.move);
        xb.moves.push_back(r.move);
        send("move %s\n", MoveName(r.move).c_str());
        xb.hint = r.ponder;
        xb.hint_at = xb.moves.size();
        xb.ponder_due = true;
        if (claim_result()) {
            xb.engine = NONE;
        }
    }

    static void play_move() {
        struct psion_think r;
        think(r);
        if (!search.abort) {
            finish_move(r);
        }
    }

    // The move of a "usermove M" or a bare "M", if it is one.
    static bool move_command(const std::vector<std::string> &t, std::string &m) {
        if (t[0] == "usermove" && t.size() == 2) {
            m = t[1];
        } else if (t.size() == 1 && IsMoveString(t[0])) {
            m = t[0];
        } else {
            return false;
        }
        return true;
    }

    // The expected move played: the ponder search goes on as Psion's.
    static void ponder_hit() {
        search.pondering = false;
        search.hit = true;
        xb.moves.push_back(xb.hint);    // the engine has played it
        psion_game_time_ponderhit(host_engine);
        if (search.hit_stop) {
            search.stop_at = GetTicks() - search.start + search.hit_stop;
        }
    }

    static bool command_at_once(const std::vector<std::string> &t);
    static void command(const std::string &line);

    // After Psion's move, with "hard": a search of the position after the
    // reply it expects, until the opponent moves.
    static void ponder() {
        xb.ponder_due = false;
        struct psion_move expected = xb.hint;
        if (PSION_MOVE_IS_NONE(expected) ||
            psion_game_play(host_engine, &expected) != 0) {
            return;
        }
        if (psion_game_status(host_engine) != PSION_GAME_ON) {
            replay();
            return;
        }
        struct psion_think r;
        think(r, true);
        if (search.abort) {
            if (!search.hit) {
                replay();               // the expected move taken back
            }
            return;
        }
        if (search.hit) {
            finish_move(r);
            return;
        }
        // The search ended by itself (the book, or all searched): its move
        // is held for the opponent's move.
        for (;;) {
            std::string line, m;
            bool eof;
            if (!ReadInputLine(line, eof)) {
                if (eof) {
                    quit(0);
                }
                WaitForInput();
                continue;
            }
            std::vector<std::string> t = Tokenize(line.c_str());
            if (t.empty() || t[0] == "?" || t[0] == ".") {
                continue;
            }
            if (t[0] == "quit") {
                quit(0);
            }
            if (move_command(t, m) && m == MoveName(expected)) {
                xb.moves.push_back(expected);
                finish_move(r);
                return;
            }
            if (t[0] == "ping" || t[0] == "hint" || t[0] == "bk" ||
                (t[0] != "easy" && command_at_once(t))) {
                command(line);
                continue;
            }
            replay();
            pending.push_back(line);
            return;
        }
    }

    static void analyse() {
        struct psion_think r;
        think(r);
        if (!search.abort) {
            xb.analysis_due = false;    // all searched: wait for a command
        }
    }

    /* Commands. */

    static void features() {
        send("feature myname=\"Psion Chess 2.13 (C %s)\" variants=\"normal\" "
             "setboard=1 usermove=1 ping=1 playother=1 analyze=1 time=1 "
             "san=0 draw=0 sigint=0 sigterm=0 reuse=1 colors=0 ics=0 "
             "name=0 pause=0 nps=0 debug=0 memory=0 smp=0\n",
             PSION_VERSION);
        send("feature option=\"OwnBook -check %d\"\n", xb.own_book ? 1 : 0);
        send("feature option=\"Move Overhead -spin %u 0 %u\"\n", xb.overhead_ms,
             MAX_OPTION_MS);
        send("feature option=\"Clock Buffer -spin %u 0 %u\"\n", xb.buffer_ms,
             MAX_OPTION_MS);
        send("feature done=1\n");
    }

    // An option's name as given, without its spaces: "MoveOverhead" is
    // Move Overhead too.
    static bool is_option(std::string name, const char *option) {
        name.erase(std::remove(name.begin(), name.end(), ' '), name.end());
        return SameOptionName(name, option);
    }

    // "option NAME=VALUE".
    static void option(const std::string &line) {
        size_t start = line.find("option") + 6;
        size_t eq = line.find('=', start);
        std::string name, value;
        if (eq != std::string::npos) {
            name = line.substr(start, eq - start);
            value = line.substr(eq + 1);
            name.erase(0, name.find_first_not_of(" \t"));
            name.erase(name.find_last_not_of(" \t") + 1);
            value.erase(0, value.find_first_not_of(" \t"));
            value.erase(value.find_last_not_of(" \t\r\n") + 1);
        }
        char *end;
        long v = strtol(value.c_str(), &end, 10);
        bool number = !value.empty() && !*end && v >= 0;
        if (is_option(name, "OwnBook") && number && v <= 1) {
            xb.own_book = v == 1;
        } else if (is_option(name, "MoveOverhead") && number &&
                   v <= (long)MAX_OPTION_MS) {
            xb.overhead_ms = (unsigned int)v;
        } else if (is_option(name, "ClockBuffer") && number &&
                   v <= (long)MAX_OPTION_MS) {
            xb.buffer_ms = (unsigned int)v;
        } else {
            std::string given = line.substr(start);
            given.erase(0, given.find_first_not_of(" \t"));
            given.erase(given.find_last_not_of(" \t\r\n") + 1);
            send("Error (bad option): %s\n", given.c_str());
        }
    }

    // Seconds ("30", "1.5") or minutes:seconds ("5", "0:30" for level's
    // base, which is in minutes) as ms; -1 if not a number.
    static long long parse_ms(const std::string &s, bool minutes) {
        char *end;
        size_t colon = s.find(':');
        if (colon != std::string::npos) {
            long m = strtol(s.c_str(), &end, 10);
            if (end != s.c_str() + colon) {
                return -1;
            }
            double sec = strtod(s.c_str() + colon + 1, &end);
            return *end ? -1 : (long long)((m * 60 + sec) * 1000);
        }
        double v = strtod(s.c_str(), &end);
        if (end == s.c_str() || *end || v < 0) {
            return -1;
        }
        return (long long)(v * (minutes ? 60000 : 1000));
    }

    static void new_game() {
        psion_game_new(host_engine);
        xb.set_up = false;
        xb.moves.clear();
        xb.engine = BLACK;
        xb.sd = 0;
        xb.time_ms = xb.otim_ms = xb.base_ms > 0 ? xb.base_ms : -1;
        xb.hint_at = (size_t)-1;
        xb.analysis_due = true;
    }

    static void user_move(const std::string &m) {
        if (!IsMoveString(m)) {
            send("Illegal move: %s\n", m.c_str());
            return;
        }
        struct psion_move move = EngineMove(m);
        if (psion_game_play(host_engine, &move) != 0) {
            send("Illegal move: %s\n", m.c_str());
            return;
        }
        xb.moves.push_back(move);
        xb.analysis_due = true;
        if (!xb.analyzing && xb.engine != NONE && claim_result()) {
            xb.engine = NONE;
        }
    }

    static void set_board(const std::vector<std::string> &tokens) {
        std::vector<std::string> position = {"position", "fen"};
        position.insert(position.end(), tokens.begin() + 1, tokens.end());
        PositionRequest req = ParsePosition(position);
        struct psion_setup setup;
        if (req.supported) {
            EngineSetup(req.start, setup);
        }
        if (!req.supported || psion_game_set_position(host_engine, &setup) != 0) {
            send("tellusererror Illegal position\n");
            send("Error (illegal position): setboard\n");
            replay();
            return;
        }
        xb.set_up = true;
        xb.start = setup;
        xb.moves.clear();
        xb.hint_at = (size_t)-1;
        xb.analysis_due = true;
    }

    static void take_back(size_t n) {
        if (xb.moves.size() < n) {
            send("Error (no moves to take back): %s\n", n == 1 ? "undo" : "remove");
            return;
        }
        xb.moves.resize(xb.moves.size() - n);
        replay();
        xb.analysis_due = true;
    }

    // The book's moves here ("bk"): only in a game from the start position.
    static void book() {
        struct psion_move moves[PSION_BOOK_MOVES_MAX];
        int n = xb.set_up ? -1 : psion_book_moves(xb.moves.data(), (int)xb.moves.size(), moves);
        if (n <= 0) {
            send(" no book moves\n");
        }
        for (int i = 0; i < n; i++) {
            send(" %s\n", MoveName(moves[i]).c_str());
        }
        send("\n");
    }

    static void stat() {
        send("stat01: %u %llu %d 0 0%s%s\n", (GetTicks() - search.start) / 10,
             psion_game_nodes(host_engine),
             IterationDepth(psion_game_iteration(host_engine)),
             search.have_root_move ? " " : "",
             search.have_root_move ? MoveName(search.root_move).c_str() : "");
    }

    // The commands that do not touch the game: answered at once, also
    // during a search.
    static bool command_at_once(const std::vector<std::string> &t) {
        const std::string &cmd = t[0];
        if (cmd == "post") {
            xb.post = true;
        } else if (cmd == "nopost") {
            xb.post = false;
        } else if (cmd == "time" || cmd == "otim") {
            long long cs = t.size() > 1 ? atoll(t[1].c_str()) : 0;
            (cmd == "time" ? xb.time_ms : xb.otim_ms) = std::max(cs, 0LL) * 10;
        } else if (cmd == ".") {
            if (search.running) {
                stat();
            }
        } else if (cmd == "hard" || cmd == "easy") {
            xb.ponder = cmd == "hard";
        } else if (cmd == "xboard" || cmd == "accepted" || cmd == "rejected" ||
                   cmd == "computer" ||
                   cmd == "name" || cmd == "rating" || cmd == "ics" ||
                   cmd == "random" || cmd == "draw" || cmd == "?") {
            // nothing to do: no draw offers
        } else {
            return false;
        }
        return true;
    }

    static int hand_over();

    static void command(const std::string &line) {
        std::vector<std::string> t = Tokenize(line.c_str());
        if (t.empty()) {
            return;
        }
        const std::string &cmd = t[0];
        if (command_at_once(t)) {
            return;
        } else if (cmd == "quit") {
            quit(0);
        } else if (cmd == "uci") {
            UnreadInputLine(line);
            quit(hand_over());
        } else if (cmd == "protover") {
            features();
        } else if (cmd == "option") {
            option(line);
        } else if (cmd == "new") {
            new_game();
        } else if (cmd == "variant") {
            if (t.size() < 2 || t[1] != "normal") {
                send("Error (unsupported variant): %s\n", t.size() > 1 ? t[1].c_str() : "");
            }
        } else if (cmd == "force") {
            xb.engine = NONE;
        } else if (cmd == "go") {
            xb.engine = side_to_move();
        } else if (cmd == "playother") {
            xb.engine = side_to_move() == WHITE ? BLACK : WHITE;
        } else if (cmd == "white") {
            xb.engine = BLACK;
        } else if (cmd == "black") {
            xb.engine = WHITE;
        } else if (cmd == "level" && t.size() == 4) {
            long long base = parse_ms(t[2], true), inc = parse_ms(t[3], false);
            if (base < 0 || inc < 0) {
                send("Error (bad time control): %s\n", line.c_str());
                return;
            }
            xb.mps = std::max(atoi(t[1].c_str()), 0);
            xb.base_ms = base;
            xb.inc_ms = inc;
            xb.st_ms = -1;
            xb.time_ms = xb.otim_ms = base;
        } else if (cmd == "st" && t.size() == 2 && parse_ms(t[1], false) >= 0) {
            xb.st_ms = parse_ms(t[1], false);
        } else if (cmd == "sd" && t.size() == 2) {
            xb.sd = std::max(atoi(t[1].c_str()), 0);
        } else if (cmd == "usermove" && t.size() == 2) {
            user_move(t[1]);
        } else if (IsMoveString(cmd) && t.size() == 1) {
            user_move(cmd);
        } else if (cmd == "ping") {
            send("pong %s\n", t.size() > 1 ? t[1].c_str() : "");
        } else if (cmd == "result") {
            xb.engine = NONE;
        } else if (cmd == "setboard" && t.size() > 1) {
            set_board(t);
        } else if (cmd == "undo") {
            take_back(1);
        } else if (cmd == "remove") {
            take_back(2);
        } else if (cmd == "hint") {
            if (xb.hint_at == xb.moves.size() && !PSION_MOVE_IS_NONE(xb.hint)) {
                send("Hint: %s\n", MoveName(xb.hint).c_str());
            }
        } else if (cmd == "bk") {
            book();
        } else if (cmd == "analyze") {
            xb.analyzing = true;
            xb.analysis_due = true;
        } else if (cmd == "exit") {
            xb.analyzing = false;
        } else {
            send("Error (unknown command): %s\n", cmd.c_str());
        }
    }

    // A command that comes in during a search.
    static void command_in_search(const std::string &line) {
        std::vector<std::string> t = Tokenize(line.c_str());
        if (t.empty()) {
            return;
        }
        const std::string &cmd = t[0];
        // Analysing or pondering: no move of Psion's to wait for.
        bool waiting = xb.analyzing || search.pondering;
        std::string m;
        if (cmd == "quit") {
            quit(0);
        } else if (cmd == "?") {
            if (!waiting) {
                stop_search();  // the move found is played
            }
        } else if (search.pondering && pending.empty() && move_command(t, m) &&
                   m == MoveName(xb.hint)) {
            ponder_hit();
        } else if (search.pondering && cmd == "easy") {
            xb.ponder = false;
            search.abort = true;
            stop_search();
        } else if (pending.empty() && command_at_once(t)) {
            // done
        } else if (cmd == "ping" || cmd == "hint" || cmd == "bk") {
            // Answered after the move; at once when there is none.
            if (waiting && pending.empty()) {
                command(line);
            } else {
                pending.push_back(line);
            }
        } else if (command_at_once(t)) {
            pending.push_back(line);    // in order, after those pending
        } else {
            // It changes the game (or the mode): the search ends, and its
            // move is not played.
            search.abort = true;
            stop_search();
            pending.push_back(line);
        }
    }

    // "uci": the UCI controller takes over the engine, as a new one.
    static int hand_over() {
        psion_engine_callbacks_reset(host_engine);
        psion_game_set_book(host_engine, 1);
        psion_game_time_infinite(host_engine);
        psion_game_new(host_engine);
        return UciMain();
    }

    int XboardMain() {
        StartInput();
        // The first command: "uci" goes straight to the UCI controller,
        // before the engine is made.
        for (;;) {
            std::string line;
            bool eof;
            if (ReadInputLine(line, eof)) {
                std::vector<std::string> t = Tokenize(line.c_str());
                if (t.empty()) {
                    continue;
                }
                UnreadInputLine(line);
                if (t[0] == "uci") {
                    return UciMain();
                }
                break;
            } else if (eof) {
                return 0;
            }
            WaitForInput();
        }
        if (!host_start()) {
            return 1;
        }
        set_callbacks();
        xb.post = true;
        xb.analyzing = false;
        xb.ponder = false;
        xb.own_book = true;
        xb.overhead_ms = 10;
        xb.buffer_ms = (unsigned int)DefaultTimeParams().buffer;
        xb.mps = 0;
        xb.base_ms = xb.inc_ms = 0;
        xb.st_ms = -1;
        new_game();
        for (;;) {
            std::string line;
            bool eof;
            if (!pending.empty()) {
                line = pending.front();
                pending.pop_front();
                command(line);
            } else if (!xb.analyzing && xb.engine == side_to_move() &&
                       psion_game_status(host_engine) == PSION_GAME_ON) {
                play_move();
            } else if (xb.ponder && xb.ponder_due && !xb.analyzing &&
                       xb.engine != NONE && xb.engine != side_to_move() &&
                       xb.hint_at == xb.moves.size() &&
                       psion_game_status(host_engine) == PSION_GAME_ON) {
                ponder();
            } else if (xb.analyzing && xb.analysis_due) {
                analyse();
            } else if (ReadInputLine(line, eof)) {
                command(line);
            } else if (eof) {
                quit(0);
            } else {
                WaitForInput();
            }
        }
    }

} // namespace psion
