#include <stdlib.h>

#include "../engine/psion_engine.h"
#include "nodes.h"
#include "psion_io.h"

/*
 * What the engine reports of a search (struct psion_analysis in
 * engine/psion_engine.h, set by Nodes_Start()), kept for the UCI side.
 *
 * The nodes are counted as in psion-uci's nodes.cpp (the same author).
 * Psion searches on its own board, a 0x88 array of words. Every move
 * made in the search lifts the piece from its square by writing 0
 * there, and taking the move back clears the square it went to, so two
 * writes of 0 to that board are one node (the engine counts them:
 * psion_board_zero_writes()). (A few other writes of 0, such as
 * clearing the board at the start of a search, make the count about 0.2%
 * high.)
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
    static unsigned char iteration = 0;
    static unsigned char completed_iteration = 0; // the one before it
    // The window of the iteration (scores with the bias).
    static unsigned short window_low = 0;
    // Whether a line has come in this search.
    static bool have_line = false;
    // In the current iteration, since a fail low from the start again: the
    // root moves begun, and whether a line has come.
    static int root_moves = 0;
    static bool line_seen = false;
    // Whether a fail low, or a fail high, has not been followed by a line
    // yet.
    static bool fail_low_open = false;
    static bool fail_high_open = false;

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
        pv.max_ply = (unsigned char)psion_game_deepest(psion_io_engine);
        pv.kind = kind;
        push_pv();
    }

    static void queue_pv(uint16_t score, const uint16_t *moves) {
        MemoryPv &pv = pv_queue[(pv_head + pv_size) % PV_QUEUE];
        pv.score = score;
        for (int i = 0, end = 0; i < 8; i++) {
            end = end || moves[i] == 0;
            pv.moves[i] = end ? 0 : moves[i];
        }
        pv.iteration = iteration;
        pv.max_ply = (unsigned char)psion_game_deepest(psion_io_engine);
        pv.kind = PV_LINE;
        have_line = true;
        fail_low_open = false;
        fail_high_open = false;
        line_seen = true;
        push_pv();
    }

    // The engine's reports (struct psion_analysis).
    static void on_iteration(uint8_t step, uint16_t low, uint16_t) {
        // Psion repeats its last iteration at level Infinite: one that
        // goes on.
        if (step != iteration) {
            completed_iteration = iteration;
            fail_low_open = false;
            fail_high_open = false;
            root_moves = 0;
            line_seen = false;
        }
        iteration = step;
        window_low = low;
    }

    static void on_root_move() {
        root_moves++;
    }

    // A fail low or high is told only after a line (the first iteration's
    // window is around a guess).
    static void on_fail_low(uint16_t low) {
        fail_low_open = true;
        root_moves = 0;
        line_seen = false;
        if (have_line) {
            queue_bound(PV_FAIL_LOW, low, 0);
        }
    }

    static void on_fail_high(uint16_t high, uint16_t move) {
        if (have_line) {
            fail_high_open = true;
            queue_bound(PV_FAIL_HIGH, high, move);
        }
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
        on_iteration, on_root_move, queue_pv, on_fail_low, on_fail_high,
        on_time_target, on_time_limit, on_search_time};

    void Nodes_Start() {
        psion_set_analysis(psion_io_engine, &analysis);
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
        iteration = 0;
        completed_iteration = 0;
        window_low = 0;
        have_line = false;
        root_moves = 0;
        line_seen = false;
        fail_low_open = false;
        fail_high_open = false;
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

    bool Nodes_BelowWindow(unsigned short &alpha) {
        alpha = window_low;
        return iteration != 0 &&
               (fail_low_open ||
                (root_moves >= 2 && !line_seen && !fail_high_open));
    }

    unsigned char Nodes_Iteration() {
        return iteration;
    }

    unsigned char Nodes_CompletedIteration() {
        return completed_iteration;
    }

    unsigned long long Nodes_Count() {
        return psion_board_zero_writes(psion_io_engine) / 2;
    }

    unsigned long long Nodes_Writes() {
        return psion_board_zero_writes(psion_io_engine);
    }

} // namespace psion

