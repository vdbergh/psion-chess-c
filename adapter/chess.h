#ifndef PSION_CHESS_H
#define PSION_CHESS_H

#include <string>
#include <vector>

// Chess and UCI logic that does not depend on the engine, so that it can
// be unit tested (see tests/).

namespace psion {

    // board[file][rank], 'a1' is board[0][0]. "PNBRQK" for White, lower
    // case for Black, '.' for empty.
    typedef char Board[8][8];

    // Decodes a square of Psion's board array; '?' for unknown codes.
    // Promoted Black pieces have codes of their own until they move
    // (queen D3, bishop 98, knight E0; a rook gets 8A). While Psion's
    // promotion prompt is up, it cycles the square through 08, 10, 18 and
    // 20 (+80 for Black), and the last of these can stay until the board
    // is redrawn. So 98 is '?' here: it can be either.
    char DecodeSquare(unsigned char v);
    // Decodes a square of Psion's search board (low byte of the word),
    // which has no prompt codes: 98 is a promoted Black bishop.
    char DecodeSearchSquare(unsigned char v);

    bool IsStartPosition(const Board board);

    // Derives the move (UCI notation) by which the side given by white
    // turns before into after.
    bool DeriveMove(const Board before, const Board after, bool white,
                    std::string &move);

    bool IsMoveString(const std::string &m);

    std::vector<std::string> Tokenize(const char *line);

    struct GoParams {
        // All values are clamped to 0 .. INT_MAX: a negative clock (the
        // time used up) counts as 0. depth and nodes, if given, are at
        // least 1 (0 means not given); mate is not 0 if given, and
        // negative for being mated.
        bool wtime_given, btime_given;
        int wtime, btime;
        int winc, binc;
        int movestogo; // 0 if not given
        bool movetime_given;
        int movetime;
        bool infinite; // until "stop"
        bool ponder;   // until "ponderhit" or "stop"
        int depth;     // 0 if not given
        int nodes;     // 0 if not given
        int mate;      // moves, < 0: being mated; 0 if not given
        std::vector<std::string> searchmoves; // empty if not given
    };
    GoParams ParseGo(const std::vector<std::string> &tokens);

    // Time management with a clock (docs/implementation.md), tuned in
    // matches (docs/time-management.md) with the "TM ..." UCI options of
    // --tm-options. Shares in percent, the drop in Psion's units (24 per
    // pawn). The defaults are the tuned values.
    struct TimeParams {
        int moves;              // n: ClockTime() = remaining / n ...
        int moves_sudden_death; // ... n without an increment ...
        int moves_slope;        // ... falling by this / 100 per move ...
        int moves_min;          // ... but not below this (or n itself)
        int increment;          // ... + this share of the increment
        int scale;              // k: ClockTime() * k, from a virtual
                                // clock that has run at 1/k of the real
                                // one (with the clock at the first search
                                // known, without movestogo)
        int target;            // c: target S = c * ClockTime()
        int soft_stop;          // x: no new iteration after x * S
        int drop;               // d: a drop of the first move's score of
                                // at least d units ...
        int drop_extension;     // e_drop: ... extends S by this
        int max;                // m: at most m * ClockTime() ...
        int max_share;          // r: ... and r * the remaining time
        int buffer;             // R: ... and the remaining time - R ms,
                                // also for ClockTime() (0: off; the
                                // "Clock Buffer" option, not a TM one)
        int min_moves;          // N: at the target, an iteration that has
                                // searched its first root move goes on
                                // until it has searched N (0: off)
        int min_moves_window;   // 1: ... and until a move has come back
                                // inside the window (0: off)
        int fail_low_max;       // 1: an iteration that has failed low
                                // goes on until the maximum (0: off)
        int fail_low_cap;       // m_low: ... with m_low instead of m, if
                                // larger (0: m)
        int window_cap;         // m_win: the maximum while no move is
                                // inside the window, if larger than m (0: m)
    };
    TimeParams DefaultTimeParams();

    // How long to think (ms) before pressing MOVE-NOW, allowing overhead
    // ms per move for everything else (the move being detected, the GUI,
    // the network). 0 means no limit in time: until "stop", or until the
    // depth, nodes or mate given are reached. move, base and base_move:
    // as for ClockTime().
    unsigned int ThinkTime(const GoParams &go, bool white,
                           unsigned int overhead,
                           const TimeParams &tp = DefaultTimeParams(),
                           int move = 1, long long base = -1,
                           int base_move = 1);

    // The time for the move with a clock, in ms, before the overhead is
    // taken off: remaining/n + 3/4 increment (n and the share from tp,
    // n falling with move, the number of the move to be played), at most
    // 3/4 of the remaining time, and at most the remaining time less
    // tp.buffer (but not below 0). -1 without a clock, with movetime or
    // infinite. With the scale k, the remaining time is that of a virtual
    // clock which has run at 1/k of the real one since it showed base ms
    // (< 0: not known) at move number base_move:
    // (remaining + (k - 1) * (base + moves since * increment)) / k.
    long long ClockTime(const GoParams &go, bool white,
                        const TimeParams &tp = DefaultTimeParams(),
                        int move = 1, long long base = -1,
                        int base_move = 1);

    // The think time (as from ThinkTime()) for percent of the target S,
    // capped at the maximum, both from allocated = ClockTime() and the
    // remaining time.
    unsigned int ScaledThinkTime(long long allocated, long long remaining,
                                 unsigned int overhead, const TimeParams &tp,
                                 int percent);

    // The maximum H (as from ThinkTime()): the cap of ScaledThinkTime().
    unsigned int MaxThinkTime(long long allocated, long long remaining,
                              unsigned int overhead, const TimeParams &tp);
    // The maximum for an iteration that has failed low: H with m_low
    // instead of m, if larger.
    unsigned int FailLowMaxTime(long long allocated, long long remaining,
                                unsigned int overhead, const TimeParams &tp);
    // The maximum while no move is inside the window: H with m_win instead
    // of m, if larger.
    unsigned int WindowMaxTime(long long allocated, long long remaining,
                               unsigned int overhead, const TimeParams &tp);

    // The extension of S in percent (100: none): e_drop if the first
    // line of the current iteration came back at least d units below
    // the last of the previous one (drop_known: both lines are there
    // and neither is a mate).
    int ExtensionPercent(const TimeParams &tp, bool drop_known, int drop);

    // Psion thinks until it has completed its first iteration (depth 3,
    // about 5 ms), also when the time for the move was used up before it
    // could start (e.g. setting up the position), or for at least this
    // long, should that iteration take longer.
    const unsigned int MIN_THINK_MS = 50;
    // At most this much of the time still needed after "go" to set up the
    // position comes out of the time for the move: entering a move takes
    // 20 ms, castling or en passant 40 ms, a promotion 50 to 60 ms; a
    // longer setup (a FEN, a replay) would leave hardly any time to think.
    const unsigned int MAX_SETUP_MS = 30;

    // When to press MOVE-NOW, in ms from "go" (or "ponderhit"), with
    // think_ms from ThinkTime() and Psion thinking from setup_ms on:
    // setup + max(think - min(setup, MAX_SETUP_MS), 0). Not before Psion's
    // first iteration is complete (see MIN_THINK_MS).
    unsigned int MoveNowTime(unsigned int think_ms, unsigned int setup_ms);

    // UCI_Elo: the strength on the CCRL Blitz scale (2'+1"), from
    // MIN_ELO to MAX_ELO, and the fixed speed (cycles per ms) that gives
    // it.
    const int MIN_ELO = 1150;
    const int MAX_ELO = 1650;
    const int DEFAULT_ELO = 1400;
    unsigned int EloCycles(int elo);

    // "setoption name NAME [value VALUE]": name and value may contain
    // spaces. False if there is no name.
    bool ParseSetOption(const std::vector<std::string> &tokens,
                        std::string &name, std::string &value);

    // Case-insensitive, as UCI option names are.
    bool SameOptionName(const std::string &a, const std::string &b);

    // The position a game starts from: the start position, or one set up
    // in Psion's set-up mode.
    struct StartPosition {
        bool standard;
        Board board;          // if not standard
        bool white;           // to move
        std::string castling; // if not standard: "KQkq", a part, or "-"
        int halfmoves;        // the FEN's halfmove clock (0 if none)
        int plies;            // the game's plies before it, from the FEN's
                              // move number (-1 if none or 1; 0 if
                              // standard)
    };
    StartPosition StandardStart();
    bool SameStart(const StartPosition &a, const StartPosition &b);

    struct PositionRequest {
        bool supported;
        StartPosition start;
        std::vector<std::string> moves; // from start
        std::string error;              // why it is not supported
    };
    // A FEN position with an en passant capture is set up before the
    // double pawn move, which is then the first of moves.
    PositionRequest ParsePosition(const std::vector<std::string> &tokens);

    // "CHECKMATE" or "STALEMATE" if the game is over by the rules after
    // moves from start, else "" (also if a move is illegal).
    std::string GameOver(const StartPosition &start,
                         const std::vector<std::string> &moves);

    // As GameOver, or "REPETITION" (the position the third time),
    // "FIFTY" (50 moves by each side without a capture or a pawn move,
    // counted from start) or "MATERIAL" (neither side can mate: kings
    // only, or with one minor piece, or bishops on one colour): draws a
    // GUI ends the game with.
    std::string GameEnd(const StartPosition &start,
                        const std::vector<std::string> &moves);

    // The position after moves from start (the board, the side to move and
    // the castling rights, not the en passant file) as a string to
    // compare; false if a move is not legal.
    bool PositionKey(const StartPosition &start,
                     const std::vector<std::string> &moves, std::string &key);

    // Whether move is legal after moves from start (all legal).
    bool LegalAfter(const StartPosition &start,
                    const std::vector<std::string> &moves,
                    const std::string &move);

    // The keys that set up start in Psion's set-up mode, once it is in
    // that mode in a new game: 'e' (empty board), '0' (empty the square),
    // the cursor keys 'U', 'D', 'L', 'R', a piece letter ("kqrbnp") to
    // place a piece of the colour being set up, 'c' to change that colour.
    // colour_white: the colour at the start, with the cursor on a2 (White)
    // or a7. A king or rook that is not typed keeps its castling rights.
    std::string SetupKeys(const StartPosition &start, bool colour_white);

    // A line of Psion's analysis: its score, from the side to move's point
    // of view, and principal variation.
    struct Analysis {
        bool mate;
        int score; // centipawns, or moves to mate (< 0: being mated)
        std::vector<std::string> pv; // UCI notation
        // For each move of pv, the piece a promotion would be to, from
        // the bits 11h of the engine's from-square: q, r, b or n.
        std::string promotions;
        int depth;    // nominal depth of the iteration, in plies
        int seldepth; // deepest ply searched so far
    };
    // The line from Psion's memory (see Nodes_TakePv()): score with bias
    // 8000 and 24 per pawn, moves as from and to squares on the search
    // board, ending at a 0. The score is not rounded to tenths
    // of a pawn as on Psion's analysis display. A mate score gives the
    // moves to the mate. False if there is no move.
    bool MemoryAnalysis(unsigned short score, const unsigned short *moves,
                        Analysis &a);
    // A score from Psion's memory (bias 8000, 24 per pawn) in centipawns,
    // or false if it is a mate score.
    bool ScoreCentipawns(unsigned short score, int &cp);

    // The depth reported for an iteration, from its step (Psion's iteration
    // counter): its nominal depth h (the ply at which it stops unless it
    // extends) for the variant d = 1, and h - 1 for d = 3, which searches
    // h - 2 plies at full width and two more selectively (closer to what
    // it costs). That is (counter + 1) / 2: 2 for 03, 3 for 05, ..., 14
    // for 1B. See docs/search-internals.md, "Iterative deepening".
    int IterationDepth(unsigned char counter);
    // Whether "go depth" depth is reached once Psion has completed the
    // iteration completed (Nodes_CompletedIteration(), 0 for none): one
    // of at least that depth.
    bool DepthReached(int depth, unsigned char completed);

    // Plays pv on board (white to move) to check it. False if a move is
    // not by a piece of the side to move, captures one of its own pieces,
    // is not the way the piece moves, or leaves the own king in check.
    // A promotion without its piece gets the one in promotions (the
    // Analysis's), or with none given, as psion-uci had to (Psion does not
    // show the piece), the first of q, n, r, b with which the rest of the
    // line is possible.
    bool CheckPv(const Board board, bool white, std::vector<std::string> &pv,
                 const std::string *promotions = 0);

    // Replaces the first move of pv (checked with CheckPv), a promotion, by
    // move: the same promotion to the piece Psion played. The later
    // promotions are guessed again. False (and pv unchanged) if the whole
    // line is no longer possible then.
    bool CorrectPromotion(const Board board, bool white,
                          std::vector<std::string> &pv,
                          const std::string &move);

    enum SyncAction {
        SYNC_DONE,      // game equals target
        SYNC_SEND_MOVE, // enter target[game.size()]
        SYNC_TAKEBACK,  // take back the last move
        SYNC_NEW_GAME   // start a new game, then replay the target
    };
    // The next step to get from the game Psion has played to the target.
    SyncAction PlanSync(const std::vector<std::string> &game,
                        const std::vector<std::string> &target);
    // The number of moves the two have in common at the start.
    size_t CommonMoves(const std::vector<std::string> &game,
                       const std::vector<std::string> &target);

    // The board after the first n of moves from start.
    void BoardAfter(const StartPosition &start,
                    const std::vector<std::string> &moves, size_t n,
                    Board board);

} // namespace psion

#endif
