#include <stdlib.h>

#include "../engine/psion_engine.h"
#include "nodes.h"

/*
 * Node counter.
 *
 * From psion-uci's nodes.cpp (the same author). There a DOSBox page
 * handler sees Psion's writes; here the engine reports them (struct
 * psion_analysis in engine/psion_engine.h, set by Nodes_Start()), with
 * their values, when Lang's code writes the variables psion-uci watches.
 *
 * Psion searches on its own board, a 0x88 array of words. Every move
 * made in the search lifts the piece from its square by writing 0000
 * there, and taking the move back clears the square it went to, so two
 * writes of 0000 to that board are one node (the engine counts them:
 * psion_board_zero_writes()). (A few other writes of 0000, such as
 * clearing the board at the start of a search, make the count about 0.2%
 * high.)
 *
 * The engine also reports the copy of the principal variation that
 * Psion makes for its analysis display (the score and 8 moves), the ply
 * counter of the search, the iteration counter, and the root window
 * (alpha set to 0 by a fail low, minus beta by a fail high). The root
 * node is ply 1: when the ply counter goes to ply 2, a root move has
 * been made (the move made last, which comes with the ply).
 *
 * For Psion's own time management, the adapter replaces the target and
 * the hard limit that Psion computes at the start of a search (written
 * once each) with its own, and while pondering keeps the time of the
 * search (counted up by the clock) at most a cap.
 */

namespace psion {

    // The target and the hard limit to write instead of Psion's own at
    // the next start of a search, until each has been written.
    static bool target_armed = false, limit_armed = false;
    static unsigned short armed_target = 0, armed_limit = 0;
    static bool search_time_capped = false;
    static unsigned short search_time_cap = 0;
    static unsigned int max_ply = 0, ply = 0;
    static unsigned char iteration = 0;
    static unsigned char completed_iteration = 0; // the one before it
    // For time management: the score of the last line (units, from the
    // bias), the iteration it came in, the drop of the current
    // iteration's first line from the line before it, and whether a fail
    // low has not been followed by a line yet.
    static bool have_line = false, drop_known = false;
    static int line_value = 0, drop = 0;
    static unsigned char line_iteration = 0;
    static bool fail_low_open = false;
    // Whether the current iteration has failed low, resolved or not.
    static bool fail_low_seen = false;
    // The root moves made in the current iteration, each once, and
    // whether its first line has come. A fail low starts them again: all
    // root moves are then searched again, the old best first.
    static const int MAX_ROOT_MOVES = 256;
    static unsigned short root_moves[MAX_ROOT_MOVES];
    static int root_move_count = 0;
    static bool line_seen = false;
    // The root alpha of the window (DS:713A, v - 20 units, with the bias)
    // and the iteration that set it; 0 for -infinity is not kept.
    static unsigned short window_alpha = 0;
    static unsigned char window_iteration = 0;
    // The root beta of the window (v + 20 units, with the bias: DS:704C
    // holds minus it) and the iteration that set it; 0 for +infinity is
    // not kept. Whether a root move has failed high and the search again
    // has not shown a line since.
    static unsigned short window_beta = 0;
    static unsigned char beta_iteration = 0;
    static bool fail_high_open = false;
    // The root move searched last.
    static unsigned short root_move = 0;

    static bool is_mate(int value) {
        return abs(value) / 24 >= 256; // as in MemoryAnalysis()
    }

    static const int PV_QUEUE = 16;
    static MemoryPv pv_queue[PV_QUEUE];
    static int pv_head = 0, pv_size = 0;

    // Adds the entry filled in last to the queue.
    static void push_pv() {
        if (pv_size < PV_QUEUE) {
            pv_size++;
        } else {
            pv_head = (pv_head + 1) % PV_QUEUE; // the oldest is lost
        }
    }

    static void queue_bound(PvKind kind, unsigned short score,
                            unsigned short move) {
        MemoryPv &pv = pv_queue[(pv_head + pv_size) % PV_QUEUE];
        pv.score = score;
        for (int i = 0; i < 8; i++) {
            pv.moves[i] = 0;
        }
        pv.moves[0] = move;
        pv.iteration = iteration;
        pv.max_ply = (unsigned char)max_ply;
        pv.kind = kind;
        push_pv();
    }

    static void queue_pv(uint16_t score, const uint16_t moves[8]) {
        MemoryPv &pv = pv_queue[(pv_head + pv_size) % PV_QUEUE];
        pv.score = score;
        for (int i = 0; i < 8; i++) {
            pv.moves[i] = moves[i];
        }
        pv.iteration = iteration;
        pv.max_ply = (unsigned char)max_ply;
        pv.kind = PV_LINE;
        int value = (int)pv.score - 0x8000;
        if (pv.iteration != line_iteration) {
            // The first line of an iteration: the previous iteration's
            // best move, searched again.
            drop_known = have_line && !is_mate(line_value) && !is_mate(value);
            drop = line_value - value;
            line_iteration = pv.iteration;
        }
        have_line = true;
        line_value = value;
        fail_low_open = false;
        fail_high_open = false;
        line_seen = true;
        push_pv();
    }

    static void note_root_move(unsigned short move) {
        root_move = move;
        for (int i = 0; i < root_move_count; i++) {
            if (root_moves[i] == move) {
                return;
            }
        }
        if (root_move_count < MAX_ROOT_MOVES) {
            root_moves[root_move_count++] = move;
        }
    }

    // The engine's reports (struct psion_analysis), as Lang's code writes
    // the variables.
    static void on_iteration(uint8_t it) {
        if (it != iteration) {
            completed_iteration = iteration;
            drop_known = false;
            fail_low_open = false;
            fail_low_seen = false;
            fail_high_open = false;
            root_move_count = 0;
            line_seen = false;
        }
        iteration = it;
    }

    static void on_window_low(uint16_t alpha) {
        if (alpha == 0) {
            if (!fail_low_open) {
                root_move_count = 0;
                line_seen = false;
                // A fail low of this iteration's window (the first
                // iteration starts with alpha = -infinity).
                if (have_line && window_alpha != 0 &&
                    window_iteration == iteration) {
                    queue_bound(PV_FAIL_LOW, window_alpha, 0);
                }
            }
            fail_low_open = true;
            fail_low_seen = true;
        } else {
            window_alpha = alpha;
            window_iteration = iteration;
        }
    }

    static void on_window_high(uint16_t minus_beta) {
        if (minus_beta != 0) {
            window_beta = (unsigned short)(0x10000 - minus_beta);
            beta_iteration = iteration;
        } else if (!fail_high_open && have_line && window_beta != 0 &&
                   beta_iteration == iteration && root_move != 0) {
            // A fail high of this iteration's window, by the root move
            // searched last (written with the ply counter still 1).
            fail_high_open = true;
            queue_bound(PV_FAIL_HIGH, window_beta, root_move);
        }
    }

    static void on_ply(uint8_t ply2, uint16_t last_move) {
        unsigned int new_ply = ply2 / 2;
        if (new_ply == 2 && ply == 1) {
            note_root_move(last_move);
        }
        ply = new_ply;
        if (ply > max_ply) {
            max_ply = ply;
        }
    }

    static void on_line(uint16_t score, const uint16_t moves[8]) {
        queue_pv(score, moves);
    }

    static uint16_t on_time_target(uint16_t v) {
        if (target_armed) {
            target_armed = false;
            return armed_target;
        }
        return v;
    }

    static uint16_t on_time_limit(uint16_t v) {
        if (limit_armed) {
            limit_armed = false;
            return armed_limit;
        }
        return v;
    }

    static uint16_t on_search_time(uint16_t v) {
        return search_time_capped && v > search_time_cap ? search_time_cap : v;
    }

    static const struct psion_analysis analysis = {
        on_iteration, on_window_low, on_window_high, on_ply, on_line,
        on_time_target, on_time_limit, on_search_time};

    void Nodes_Start() {
        psion_set_analysis(&analysis);
    }

    bool Nodes_TakePv(MemoryPv &pv) {
        if (!pv_size) {
            return false;
        }
        pv = pv_queue[pv_head];
        pv_head = (pv_head + 1) % PV_QUEUE;
        pv_size--;
        return true;
    }

    void Nodes_ClearPv() {
        pv_size = 0;
        max_ply = 0;
        iteration = 0;
        completed_iteration = 0;
        have_line = false;
        drop_known = false;
        line_iteration = 0;
        fail_low_open = false;
        fail_low_seen = false;
        root_move_count = 0;
        line_seen = false;
        window_alpha = 0;
        window_iteration = 0;
        window_beta = 0;
        beta_iteration = 0;
        fail_high_open = false;
        root_move = 0;
    }

    void Nodes_SetSearchTimes(unsigned short target, unsigned short limit) {
        target_armed = limit_armed = true;
        armed_target = target;
        armed_limit = limit;
    }

    void Nodes_ClearSearchTimes() {
        target_armed = limit_armed = false;
    }

    void Nodes_CapSearchTime(unsigned short cap) {
        search_time_capped = true;
        search_time_cap = cap;
    }

    void Nodes_ClearSearchTimeCap() {
        search_time_capped = false;
    }

    bool Nodes_FirstLineDrop(int &d) {
        d = drop;
        return drop_known;
    }

    bool Nodes_FailLowOpen() {
        return fail_low_open;
    }

    bool Nodes_FailLowSeen() {
        return fail_low_seen;
    }

    int Nodes_RootMovesDone() {
        // all but the one being searched; the first is done once its line
        // has come, even if the next one has not been made yet
        int done = root_move_count > 0 ? root_move_count - 1 : 0;
        return line_seen && done < 1 ? 1 : done;
    }

    bool Nodes_BelowWindow(unsigned short &alpha) {
        alpha = window_alpha;
        return window_alpha != 0 && window_iteration == iteration &&
               (fail_low_open ||
                (root_move_count >= 2 && !line_seen && !fail_high_open));
    }

    bool Nodes_HaveLine() {
        return line_seen;
    }

    unsigned char Nodes_Iteration() {
        return iteration;
    }

    unsigned char Nodes_CompletedIteration() {
        return completed_iteration;
    }

    unsigned long long Nodes_Count() {
        return psion_board_zero_writes() / 2;
    }

} // namespace psion

