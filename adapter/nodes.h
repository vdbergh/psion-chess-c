#ifndef NODES_H
#define NODES_H

namespace psion {

    // Counts the nodes of Psion's search by watching the board it searches
    // on (see psion-uci's docs/search-internals.md), as psion-uci does: the
    // writes of 0 to it, two per node. The count only grows, so a search
    // takes the difference. (From psion-uci's nodes.cpp; here the engine
    // counts them: psion_board_zero_writes().)
    unsigned long long Nodes_Count();
    // The writes of 0000 behind Nodes_Count().
    unsigned long long Nodes_Writes();

    // Gives the engine the analysis's handlers (psion_set_analysis()):
    // once, after the engine has been started.
    void Nodes_Start();

    // Psion's principal variation, as 043E copies it for the analysis
    // display: the score (bias 8000, 24 per pawn, for the side to move)
    // and up to 8 moves (high byte the from square, low byte the to
    // square, as offsets on the search board; 0 ends the line). Each copy
    // is queued when its last word is written, with the iteration counter
    // (5A67) and the deepest ply searched since Nodes_ClearPv(), from the
    // ply counter (7076); Nodes_TakePv() returns the oldest one not yet
    // taken. The root fail lows and fail highs of the window (after a
    // line) are queued among them, which Psion does not show:
    // - PV_FAIL_LOW: no root move reached the window's lower end (DS:713A,
    //   then set to 0), the score: an upper bound for the iteration. No
    //   moves.
    // - PV_FAIL_HIGH: the root move in moves[0] (the only one) reached the
    //   window's upper end (minus DS:704C, then set to 0), the score: a
    //   lower bound for it. Psion plays it should the search end before
    //   its search again shows its line.
    enum PvKind { PV_LINE, PV_FAIL_LOW, PV_FAIL_HIGH };
    struct MemoryPv {
        unsigned short score;
        unsigned short moves[8];
        unsigned char iteration;
        unsigned char max_ply;
        PvKind kind;
    };
    bool Nodes_TakePv(MemoryPv &pv);
    // At the start of a search: forgets the lines queued, the deepest ply
    // and the iteration counter.
    void Nodes_ClearPv();
    // The iteration counter (5A67) as Psion last wrote it since
    // Nodes_ClearPv(); 0 before that.
    unsigned char Nodes_Iteration();
    // The value of the iteration counter before its last change since
    // Nodes_ClearPv(): the last iteration Psion completed (0 before the
    // first one is complete). Psion repeats its last iteration (1B) at
    // level Infinite without a change, so that one never counts here.
    unsigned char Nodes_CompletedIteration();

    // Whether the move Psion would play has come back below the current
    // iteration's window: its first move (the previous best) was searched
    // without a line (and no root move failed high since), or the root
    // failed low and the search again has not shown one yet. Then alpha is the window's lower end (DS:713A,
    // with the bias 8000), an upper bound of that move's score.
    bool Nodes_BelowWindow(unsigned short &alpha);

    // For Psion's own time management: at the start of the next search,
    // replace the target and the hard limit Psion computes (DS:5A78 and
    // 5A7A, in its seconds) with these. Nodes_ClearSearchTimes() leaves
    // Psion's own values.
    void Nodes_SetSearchTimes(unsigned short target, unsigned short limit);
    void Nodes_ClearSearchTimes();
    // While pondering: keep the time of the search (DS:5A7C, in Psion's
    // seconds) at most cap, until Nodes_ClearSearchTimeCap().
    void Nodes_CapSearchTime(unsigned short cap);
    void Nodes_ClearSearchTimeCap();

} // namespace psion

#endif
