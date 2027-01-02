#ifndef NODES_H
#define NODES_H

#include "../psion_engine/psion_engine.h"

namespace psion {

    // Psion's own node count, for --strict: the writes of 0 to the search
    // board, two per node, as the engine counts them
    // (psion_board_zero_writes()). The count only grows, so a search takes
    // the difference (halved: the nodes).
    unsigned long long Nodes_Writes();

    // Gives the engine the analysis's handlers (psion_set_reports()):
    // once, after the engine has been started.
    void Nodes_Start();

    // Psion's principal variation, each time the search finds a new best
    // move at the root: the score (bias 8000, 24 per pawn, for the side to
    // move) and its moves (up to PSION_LINE_MAX; high byte the from square, low byte the to
    // square, as offsets on the search board; 0 ends the line). Each line
    // is queued, with the iteration's step and the deepest ply searched
    // so far; Nodes_TakePv() returns the oldest one not yet taken. The
    // root fail lows and fail highs of the window (after a line) are
    // queued among them:
    // - PV_FAIL_LOW: no root move got above the window's lower end, the
    //   score: an upper bound for the iteration. No moves.
    // - PV_FAIL_HIGH: the root move in moves[0] (the only one) reached the
    //   window's upper end, the score: a lower bound for it. Psion plays
    //   it should the search end before its search again shows its line.
    enum PvKind { PV_LINE, PV_FAIL_LOW, PV_FAIL_HIGH };
    struct ReportedLine {
        unsigned short score;
        struct psion_move moves[PSION_LINE_MAX];
        int n;
        unsigned char iteration;
        unsigned char max_ply;
        PvKind kind;
    };
    bool Nodes_TakePv(ReportedLine &pv);
    // At the start of a search: forgets what was reported of the last one.
    void Nodes_ClearPv();
    // The iteration's step as Psion last wrote it since
    // Nodes_ClearPv(); 0 before that.
    unsigned char Nodes_Iteration();
    // The value of the iteration counter before its last change since
    // Nodes_ClearPv(): the last iteration Psion completed (0 before the
    // first one is complete). Psion repeats its last iteration (1B) at
    // level Infinite without a change, so that one never counts here.
    unsigned char Nodes_CompletedIteration();

    // The root move Psion began last, with its number in the iteration
    // (from 1, again after a fail low), if it has not been taken since.
    bool Nodes_TakeRootMove(struct psion_move &move, int &number);

    // Whether the move Psion would play has come back below the current
    // iteration's window: its first move (the previous best) was searched
    // without a line (and no root move failed high since), or the root
    // failed low and the search again has not shown one yet. Then alpha is
    // the window's lower end (with the bias 8000), an upper bound of that
    // move's score.
    bool Nodes_BelowWindow(unsigned short &alpha);

} // namespace psion

#endif
