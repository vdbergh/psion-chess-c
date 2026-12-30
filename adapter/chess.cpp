#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>

#include "chess.h"

namespace psion {

    // More plies than this to take back and a new game is used instead.
    // Psion takes back many plies at once in a fraction of a second (100
    // in a 142-ply game in 0.5 s), while a new game replays every move
    // (about 0.35 s a ply).
    const size_t MAX_TAKEBACKS = 100;

    bool IsStartPosition(const Board board) {
        const char *rank1 = "RNBQKBNR";
        const char *rank8 = "rnbqkbnr";
        int f, r;
        for (f = 0; f < 8; f++) {
            if (board[f][0] != rank1[f] || board[f][1] != 'P' ||
                board[f][6] != 'p' || board[f][7] != rank8[f]) {
                return false;
            }
            for (r = 2; r < 6; r++) {
                if (board[f][r] != '.') {
                    return false;
                }
            }
        }
        return true;
    }

    // Plays move (UCI notation) on b: castling also moves the rook, en
    // passant removes the pawn taken.
    static void make_move(Board b, const std::string &move) {
        int ff = move[0] - 'a', fr = move[1] - '1', tf = move[2] - 'a',
            tr = move[3] - '1';
        char p = b[ff][fr];
        bool white = isupper(p) != 0;
        if (toupper(p) == 'K' && abs(tf - ff) == 2) {
            int rf = tf > ff ? 7 : 0, rt = tf > ff ? 5 : 3;
            b[rt][fr] = b[rf][fr];
            b[rf][fr] = '.';
        }
        if (toupper(p) == 'P' && ff != tf && b[tf][tr] == '.') {
            b[tf][fr] = '.';
        }
        if (move.size() == 5) {
            p = white ? toupper(move[4]) : move[4];
        }
        b[ff][fr] = '.';
        b[tf][tr] = p;
    }

    bool IsMoveString(const std::string &m) {
        if (m.size() != 4 && m.size() != 5) {
            return false;
        }
        if (m[0] < 'a' || m[0] > 'h' || m[1] < '1' || m[1] > '8' ||
            m[2] < 'a' || m[2] > 'h' || m[3] < '1' || m[3] > '8') {
            return false;
        }
        return m.size() == 4 || (m[4] != 0 && strchr("qrbn", m[4]) != NULL);
    }

    int IterationDepth(unsigned char counter) {
        return (counter + 1) / 2;
    }

    bool DepthReached(int depth, unsigned char completed) {
        return completed != 0 && IterationDepth(completed) >= depth;
    }

    static std::string square_name(int square) {
        std::string s;
        s += (char)('a' + (square & 7));
        s += (char)('8' - (square >> 3));
        return s;
    }

    std::string MoveName(const struct psion_move &m) {
        std::string s = square_name(m.from) + square_name(m.to);
        if (m.promotion) {
            s += (char)tolower((unsigned char)m.promotion);
        }
        return s;
    }

    bool LineAnalysis(unsigned short score, const struct psion_move *moves,
                      int n, Analysis &a) {
        a.mate = false;
        a.score = 0;
        a.pv.clear();
        a.promotions.clear();
        a.depth = 0;
        a.seldepth = 0;
        for (int i = 0; i < n; i++) {
            // The squares only; a promotion's piece apart, for CheckPv().
            a.pv.push_back(square_name(moves[i].from) +
                           square_name(moves[i].to));
            a.promotions += moves[i].promotion
                                ? (char)tolower((unsigned char)moves[i].promotion)
                                : 'q';
        }
        if (a.pv.empty()) {
            return false;
        }
        int value = (int)score - 0x8000;
        int units = abs(value);
        if (units / 24 >= 256) {
            // A mate (shown as 99.9): 2 units per ply to the mate, from
            // 10000 down when the side to move mates, from 0 up when it is
            // mated (see docs/search-internals.md, "Mate scores").
            a.mate = true;
            if (value > 0) {
                int plies = (0x10000 - score) / 2;
                a.score = std::max(1, (plies + 1) / 2);
            } else {
                int plies = score / 2;
                a.score = -std::max(1, plies / 2);
            }
        } else {
            ScoreCentipawns(score, a.score);
        }
        return true;
    }

    bool ScoreCentipawns(unsigned short score, int &cp) {
        int value = (int)score - 0x8000;
        int units = abs(value);
        if (units / 24 >= 256) {
            return false;
        }
        cp = (value < 0 ? -1 : 1) * ((units * 100 + 12) / 24);
        return true;
    }

    // The engine's square: 0 = a8, 7 = h8, 8 = a7, ..., 63 = h1.
    static int engine_square(int file, int rank) {
        return (7 - rank) * 8 + file;
    }

    struct psion_move EngineMove(const std::string &m) {
        struct psion_move pm;
        pm.from = (uint8_t)engine_square(m[0] - 'a', m[1] - '1');
        pm.to = (uint8_t)engine_square(m[2] - 'a', m[3] - '1');
        pm.promotion = m.size() == 5 ? (uint8_t)toupper((unsigned char)m[4])
                                     : 0;
        return pm;
    }

    void EngineSetup(const StartPosition &start, struct psion_setup &s) {
        for (int f = 0; f < 8; f++) {
            for (int r = 0; r < 8; r++) {
                char c = start.board[f][r];
                s.piece[engine_square(f, r)] = c == '.' ? 0 : c;
            }
        }
        static const unsigned rights[4] = {PSION_CASTLE_WK, PSION_CASTLE_WQ,
                                           PSION_CASTLE_BK, PSION_CASTLE_BQ};
        s.castling = 0;
        for (int i = 0; i < 4; i++) {
            if (start.castling.find("KQkq"[i]) != std::string::npos) {
                s.castling |= rights[i];
            }
        }
        s.ep = -1;
        s.white = start.white;
        s.plies = start.plies;
        s.halfmoves = start.halfmoves;
    }

    // The rules are the engine's: an engine of the adapter's own (not the
    // one that plays), on which games are played out to see whether they
    // are legal. Not strict (a new engine is): Psion's own draw does not
    // end its games.
    static struct psion_engine *new_rules_engine() {
        struct psion_engine *e = psion_engine_new();
        psion_game_set_strict(e, 0);
        return e;
    }

    static struct psion_engine *rules_engine() {
        static struct psion_engine *e = new_rules_engine();
        return e;
    }

    // The first n of moves played from the set-up s (0: the start
    // position) on the rules engine: the number played (n if all are
    // legal), or -1 if s cannot be set up.
    static int play_setup(const struct psion_setup *s,
                          const std::vector<std::string> &moves, size_t n) {
        std::vector<struct psion_move> m;
        for (size_t i = 0; i < n && i < moves.size(); i++) {
            m.push_back(EngineMove(moves[i]));
        }
        return psion_game_set_position(rules_engine(), s, m.data(),
                                       (int)m.size());
    }

    // The same from start.
    static int play_out(const StartPosition &start,
                        const std::vector<std::string> &moves, size_t n) {
        struct psion_setup s;
        if (!start.standard) {
            EngineSetup(start, s);
        }
        return play_setup(start.standard ? 0 : &s, moves, n);
    }

    // Whether line, from i on, can be played from root (all of it before i
    // is legal); a promotion without its piece gets one (see CheckPv()).
    static bool line_from(const struct psion_setup &root,
                          std::vector<std::string> &line, size_t i,
                          const std::string *promotions) {
        if (i == line.size()) {
            return true;
        }
        std::string m = line[i];
        if (m.size() == 5) { // given with its piece
            return play_setup(&root, line, i + 1) == (int)i + 1 &&
                   line_from(root, line, i + 1, promotions);
        }
        line[i] = m + 'q';
        if (play_setup(&root, line, i + 1) != (int)i + 1) {
            line[i] = m; // not a promotion
            return play_setup(&root, line, i + 1) == (int)i + 1 &&
                   line_from(root, line, i + 1, promotions);
        }
        std::string pieces = "qnrb"; // the first with which the rest works
        if (promotions && i < promotions->size()) {
            pieces = std::string(1, (*promotions)[i]);
        }
        for (size_t k = 0; k < pieces.size(); k++) {
            line[i] = m + pieces[k];
            if (line_from(root, line, i + 1, promotions)) {
                return true;
            }
        }
        line[i] = m;
        return false;
    }

    bool CheckPv(const struct psion_setup &root, std::vector<std::string> &pv,
                 const std::string *promotions) {
        std::vector<std::string> line(pv);
        if (!line_from(root, line, 0, promotions)) {
            return false;
        }
        pv = line;
        return true;
    }

    bool CorrectPromotion(const struct psion_setup &root,
                          std::vector<std::string> &pv,
                          const std::string &move) {
        std::vector<std::string> line(pv);
        line[0] = move;
        for (size_t i = 1; i < line.size(); i++) {
            line[i] = line[i].substr(0, 4); // the pieces were guessed
        }
        if (!CheckPv(root, line)) {
            return false;
        }
        pv = line;
        return true;
    }

    std::vector<std::string> Tokenize(const char *line) {
        std::vector<std::string> tokens;
        const char *c = line;
        while (*c) {
            while (*c && isspace(*c)) {
                c++;
            }
            const char *b = c;
            while (*c && !isspace(*c)) {
                c++;
            }
            if (c > b) {
                tokens.push_back(std::string(b, c - b));
            }
        }
        return tokens;
    }

    // A "go" value: 0 if missing or not a number, else clamped to
    // 0 .. INT_MAX.
    static int go_value(const std::vector<std::string> &tokens, size_t i) {
        if (i >= tokens.size()) {
            return 0;
        }
        long v = strtol(tokens[i].c_str(), NULL, 10); // saturates on overflow
        return (int)std::min(std::max(v, 0L), (long)INT_MAX);
    }

    GoParams ParseGo(const std::vector<std::string> &tokens) {
        GoParams go;
        size_t i;
        go.wtime_given = go.btime_given = go.movetime_given = false;
        go.wtime = go.btime = 0;
        go.winc = go.binc = go.movestogo = go.movetime = 0;
        go.infinite = go.ponder = false;
        go.depth = go.nodes = go.mate = 0;
        for (i = 1; i < tokens.size(); i++) {
            const std::string &t = tokens[i];
            int v = go_value(tokens, i + 1);
            if (t == "wtime") {
                go.wtime = v;
                go.wtime_given = true;
            } else if (t == "btime") {
                go.btime = v;
                go.btime_given = true;
            } else if (t == "winc") {
                go.winc = v;
            } else if (t == "binc") {
                go.binc = v;
            } else if (t == "movestogo") {
                go.movestogo = v;
            } else if (t == "movetime") {
                go.movetime = v;
                go.movetime_given = true;
            } else if (t == "infinite") {
                go.infinite = true;
            } else if (t == "ponder") {
                go.ponder = true;
            } else if (t == "depth") {
                go.depth = std::max(v, 1); // given: at least the smallest
            } else if (t == "nodes") {
                go.nodes = std::max(v, 1);
            } else if (t == "mate") {
                // Negative: being mated (in at most -mate moves).
                long m = i + 1 < tokens.size()
                             ? strtol(tokens[i + 1].c_str(), NULL, 10)
                             : 0;
                m = std::min(std::max(m, (long)-INT_MAX), (long)INT_MAX);
                go.mate = m == 0 ? 1 : (int)m;
            } else if (t == "searchmoves") {
                // The moves up to the next word that is not one.
                while (i + 1 < tokens.size() && IsMoveString(tokens[i + 1])) {
                    go.searchmoves.push_back(tokens[++i]);
                }
            }
        }
        return go;
    }

    long long ClockTime(const GoParams &go, bool white,
                        const TimeParams &tp, int move, long long base,
                        int base_move) {
        // long long: 100 * INT_MAX must not overflow.
        long long time = white ? go.wtime : go.btime;
        long long inc = white ? go.winc : go.binc;
        bool clock = white ? go.wtime_given : go.btime_given;
        if (go.infinite || go.movetime_given || !clock) {
            return -1;
        }
        // In sudden death a smaller share: the overhead of a move is a
        // fixed cost, so the remaining time must last for many moves.
        // n in hundredths of a move.
        long long n = 100LL * go.movestogo;
        long long virtual_time = time;
        bool scaled = false;
        if (go.movestogo <= 0) {
            long long n0 = inc > 0 ? tp.moves : tp.moves_sudden_death;
            n = std::max(100 * n0 - (long long)tp.moves_slope * move,
                         100 * std::min(n0, (long long)tp.moves_min));
            // If every move takes k times what the virtual clock allows,
            // that clock follows the real one at 1/k of its use.
            if (tp.scale != 100 && base >= 0) {
                long long given = base + std::max(move - base_move, 0) * inc;
                virtual_time = std::max(
                    (100 * time + (tp.scale - 100) * given) / tp.scale, 0LL);
                scaled = true;
            }
        }
        long long t = 100 * virtual_time / n + inc * tp.increment / 100;
        if (scaled) {
            t = t * tp.scale / 100;
        }
        return std::min(t, std::min(3 * time / 4,
                                    std::max(time - tp.buffer, 0LL)));
    }

    static unsigned int less_overhead(long long t, unsigned int overhead) {
        // Over the n moves this keeps overhead per move in reserve:
        // time/n - overhead = (time - n * overhead) / n.
        // At least 1 (0 means no limit), at most INT_MAX, so it fits.
        return (unsigned int)std::max(t - (long long)overhead, 1LL);
    }

    unsigned int ThinkTime(const GoParams &go, bool white,
                           unsigned int overhead, const TimeParams &tp,
                           int move, long long base, int base_move) {
        long long t = ClockTime(go, white, tp, move, base, base_move);
        if (go.infinite) {
            return 0;
        }
        if (go.movetime_given) {
            t = go.movetime; // 0: as little as possible
        } else if (t >= 0) {
            // a clock
        } else if (go.depth > 0 || go.nodes > 0 || go.mate != 0) {
            return 0; // until the depth, the nodes or a mate is reached
        } else {
            t = 5000; // a go without any limit
        }
        return less_overhead(t, overhead);
    }

    TimeParams DefaultTimeParams() {
        TimeParams tp;
        tp.moves = 30;
        tp.moves_sudden_death = 60;
        tp.moves_slope = 0;
        tp.moves_min = 1;
        tp.increment = 75;
        tp.scale = 100;
        tp.target = 100;
        tp.max = 200;
        tp.max_share = 75;
        tp.buffer = 100;
        return tp;
    }

    unsigned int ScaledThinkTime(long long allocated, long long remaining,
                                 unsigned int overhead, const TimeParams &tp,
                                 int percent) {
        // allocated and remaining are at most INT_MAX, the percentages at
        // most a few thousand: no overflow.
        long long t = allocated * tp.target / 100 * percent / 100;
        return std::min(less_overhead(t, overhead),
                        MaxThinkTime(allocated, remaining, overhead, tp));
    }

    unsigned int MaxThinkTime(long long allocated, long long remaining,
                              unsigned int overhead, const TimeParams &tp) {
        // Whatever the share, the buffer stays on the clock: at a low
        // remaining time the share alone leaves too little for a delay.
        long long share = std::min(remaining * tp.max_share / 100,
                                   std::max(remaining - tp.buffer, 0LL));
        return less_overhead(std::min(allocated * tp.max / 100, share),
                             overhead);
    }

    unsigned int MoveNowTime(unsigned int think_ms, unsigned int setup_ms) {
        long long setup = setup_ms;
        long long t =
            (long long)think_ms - std::min(setup, (long long)MAX_SETUP_MS);
        // The sum can exceed UINT_MAX (but not a long long).
        return (unsigned int)std::min(
            setup + std::max(t, 0LL), (long long)UINT_MAX);
    }

    bool ParseSetOption(const std::vector<std::string> &tokens,
                        std::string &name, std::string &value) {
        name.clear();
        value.clear();
        std::string *part = NULL;
        for (size_t i = 1; i < tokens.size(); i++) {
            if (tokens[i] == "name" && part != &value) {
                part = &name;
            } else if (tokens[i] == "value" && part == &name) {
                part = &value;
            } else if (part) {
                if (!part->empty()) {
                    *part += ' ';
                }
                *part += tokens[i];
            }
        }
        return !name.empty();
    }

    bool SameOptionName(const std::string &a, const std::string &b) {
        if (a.size() != b.size()) {
            return false;
        }
        for (size_t i = 0; i < a.size(); i++) {
            if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) {
                return false;
            }
        }
        return true;
    }

    StartPosition StandardStart() {
        StartPosition s;
        s.standard = true;
        memset(s.board, '.', sizeof(s.board));
        s.white = true;
        s.castling = "KQkq";
        s.halfmoves = 0;
        s.plies = 0;
        return s;
    }

    bool SameStart(const StartPosition &a, const StartPosition &b) {
        if (a.halfmoves != b.halfmoves || a.plies != b.plies) {
            return false;
        }
        if (a.standard || b.standard) {
            return a.standard == b.standard;
        }
        return a.white == b.white && a.castling == b.castling &&
               memcmp(a.board, b.board, sizeof(a.board)) == 0;
    }

    // Whether the engine can set up board with white to move (not if the
    // side not to move is in check), without castling rights.
    static bool can_set_up(const Board b, bool white) {
        StartPosition p;
        p.standard = false;
        memcpy(p.board, b, sizeof(p.board));
        p.white = white;
        p.castling = "-";
        p.halfmoves = 0;
        p.plies = -1;
        return play_out(p, std::vector<std::string>(), 0) >= 0;
    }

    // Parses a FEN into req.start (of the move counters only the halfmove
    // clock, 0 if it is missing or not a number), and
    // req.moves for an en passant capture. False with req.error if Psion
    // cannot play from it.
    static bool parse_fen(const std::vector<std::string> &fields,
                          PositionRequest &req) {
        Board &b = req.start.board;
        int f = 0, r = 7, white_kings = 0, black_kings = 0;
        size_t i;
        req.error = "Invalid FEN";
        if (fields.size() < 4 || (fields[1] != "w" && fields[1] != "b")) {
            return false;
        }
        memset(b, '.', sizeof(b));
        for (i = 0; i < fields[0].size(); i++) {
            char c = fields[0][i];
            if (c == '/') {
                if (f != 8 || r == 0) {
                    return false;
                }
                f = 0;
                r--;
            } else if (c >= '1' && c <= '8') {
                f += c - '0';
                if (f > 8) {
                    return false;
                }
            } else if (strchr("PNBRQKpnbrqk", c) && f < 8) {
                if (toupper(c) == 'P' && (r == 0 || r == 7)) {
                    return false;
                }
                white_kings += c == 'K';
                black_kings += c == 'k';
                b[f++][r] = c;
            } else {
                return false;
            }
        }
        req.start.white = fields[1] == "w";
        if (f != 8 || r != 0 || white_kings != 1 || black_kings != 1 ||
            !can_set_up(b, req.start.white)) {
            return false;
        }
        const std::string &castling = fields[2], &ep = fields[3];
        if (castling.empty() ||
            (castling != "-" &&
             castling.find_first_not_of("KQkq") != std::string::npos)) {
            if (castling.find_first_not_of("ABCDEFGHabcdefgh") ==
                std::string::npos) {
                req.error = "Chess960 castling rights are not supported";
            }
            return false;
        }
        // In the order "KQkq", without rights whose king or rook is not
        // on its square (as python-chess does).
        req.start.castling = "";
        for (i = 0; i < 4; i++) {
            char c = "KQkq"[i];
            int rr = i < 2 ? 0 : 7, rf = i % 2 == 0 ? 7 : 0;
            if (castling.find(c) != std::string::npos &&
                b[4][rr] == (i < 2 ? 'K' : 'k') &&
                b[rf][rr] == (i < 2 ? 'R' : 'r')) {
                req.start.castling += c;
            }
        }
        if (req.start.castling.empty()) {
            req.start.castling = "-";
        }
        int halfmoves = 0;
        if (fields.size() > 4 && !fields[4].empty() && fields[4].size() < 6 &&
            fields[4].find_first_not_of("0123456789") == std::string::npos) {
            halfmoves = atoi(fields[4].c_str());
        }
        int fullmove = 0;
        if (fields.size() > 5 && !fields[5].empty() && fields[5].size() < 5 &&
            fields[5].find_first_not_of("0123456789") == std::string::npos) {
            fullmove = atoi(fields[5].c_str());
        }
        if (IsStartPosition(b) && req.start.white &&
            req.start.castling == "KQkq" && ep == "-") {
            req.start = StandardStart();
            req.start.halfmoves = halfmoves;
            return true;
        }
        req.start.halfmoves = halfmoves;
        // Move 1 counts as not known: FENs of positions not from a game
        // (test suites, studies) mostly give "0 1", and a game is at move
        // 1 only at its very start.
        req.start.plies =
            fullmove > 1 ? 2 * (fullmove - 1) + (req.start.white ? 0 : 1) : -1;
        req.start.standard = false;
        if (ep == "-") {
            return true;
        }
        // The pawn that moved two squares, and the squares it passed.
        bool white = req.start.white;
        int ef = ep.size() == 2 ? ep[0] - 'a' : -1;
        int er = ep.size() == 2 ? ep[1] - '1' : -1;
        int dir = white ? -1 : 1; // the direction the pawn moved in
        char pawn = white ? 'p' : 'P', own = white ? 'P' : 'p';
        if (ef < 0 || ef > 7 || er != (white ? 5 : 2) ||
            b[ef][er + dir] != pawn || b[ef][er] != '.' ||
            b[ef][er - dir] != '.') {
            return false;
        }
        if ((ef == 0 || b[ef - 1][er + dir] != own) &&
            (ef == 7 || b[ef + 1][er + dir] != own)) {
            return true; // no pawn can take it: as if not given
        }
        // Set up the position before that pawn move, and play it.
        b[ef][er + dir] = '.';
        b[ef][er - dir] = pawn;
        req.start.white = !white;
        if (req.start.plies > 0) {
            req.start.plies--; // a ply before
        }
        if (!can_set_up(b, !white)) {
            req.error = "This en passant position cannot be set up";
            return false;
        }
        std::string m;
        m += (char)('a' + ef);
        m += (char)('1' + er - dir);
        m += (char)('a' + ef);
        m += (char)('1' + er + dir);
        req.moves.push_back(m);
        return true;
    }

    // Whether moves are legal from start (played out on the rules
    // engine). If not, error says which move is not, and why when the
    // game was already over. If they are, key is the position after them
    // (PositionKey()). The end of the game is the engine's
    // (psion_game_status()).
    static bool check_game(const StartPosition &start,
                           const std::vector<std::string> &moves,
                           std::string &error, std::string *key = NULL) {
        int played = play_out(start, moves, moves.size());
        if (played < 0) {
            error = "Invalid FEN";
            return false;
        }
        if (played < (int)moves.size()) {
            error = "Illegal move " + moves[played];
            play_out(start, moves, played);
            enum psion_game_status over = psion_game_status(rules_engine());
            if (over == PSION_GAME_CHECKMATE) {
                error += " (checkmate)";
            } else if (over == PSION_GAME_STALEMATE) {
                error += " (stalemate)";
            }
            return false;
        }
        if (key) {
            // The board, the side to move and the castling rights; not the
            // en passant square, which a FEN has turned into the double
            // step (ParsePosition()).
            struct psion_setup p;
            psion_game_get_position(rules_engine(), &p);
            *key = std::string(p.piece, sizeof(p.piece)) +
                   (p.white ? 'w' : 'b') + (char)('0' + p.castling);
        }
        return true;
    }

    bool PositionKey(const StartPosition &start,
                     const std::vector<std::string> &moves, std::string &key) {
        std::string error;
        return check_game(start, moves, error, &key);
    }

    bool LegalAfter(const StartPosition &start,
                    const std::vector<std::string> &moves,
                    const std::string &move) {
        std::vector<std::string> all(moves);
        all.push_back(move);
        std::string error;
        return check_game(start, all, error);
    }

    PositionRequest ParsePosition(const std::vector<std::string> &tokens) {
        PositionRequest req;
        size_t i = 2;
        req.supported = false;
        req.start = StandardStart();
        if (tokens.size() > 1 && tokens[1] == "fen") {
            std::vector<std::string> fields;
            for (i = 2; i < tokens.size() && tokens[i] != "moves"; i++) {
                fields.push_back(tokens[i]);
            }
            if (!parse_fen(fields, req)) {
                req.moves.clear();
                return req;
            }
        } else if (tokens.size() < 2 || tokens[1] != "startpos") {
            req.error = "Invalid position command";
            return req;
        }
        if (i < tokens.size() && tokens[i] == "moves") {
            for (i++; i < tokens.size(); i++) {
                if (!IsMoveString(tokens[i])) {
                    req.moves.clear();
                    req.start = StandardStart();
                    req.error = "Invalid move " + tokens[i];
                    return req;
                }
                req.moves.push_back(tokens[i]);
            }
        }
        if (!check_game(req.start, req.moves, req.error)) {
            req.moves.clear();
            req.start = StandardStart();
            return req;
        }
        req.supported = true;
        return req;
    }

    void BoardAfter(const StartPosition &start,
                    const std::vector<std::string> &moves, size_t n,
                    Board board) {
        const char *initial = "RNBQKBNRPPPPPPPP................................"
                              "pppppppprnbqkbnr"; // a1..h1, ..., a8..h8
        int f, r;
        size_t i;
        for (f = 0; f < 8; f++) {
            for (r = 0; r < 8; r++) {
                board[f][r] =
                    start.standard ? initial[r * 8 + f] : start.board[f][r];
            }
        }
        for (i = 0; i < n && i < moves.size(); i++) {
            make_move(board, moves[i]);
        }
    }

} // namespace psion
