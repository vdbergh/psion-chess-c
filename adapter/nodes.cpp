#include <stdlib.h>

#include "../psion_engine/psion_engine.h"
#include "nodes.h"
#include "host.h"

/*
 * What the engine reports of a search (struct psion_callbacks in
 * psion_engine/psion_engine.h, set by Nodes_Start()), kept for the UCI side.
 *
 * The nodes are counted as in psion-uci's nodes.cpp (the same author).
 * Psion searches on its own board, a 0x88 array of words. Every move
 * made in the search lifts the piece from its square by writing 0
 * there, and taking the move back clears the square it went to, so two
 * writes of 0 to that board are one node (the engine counts them:
 * psion_board_zero_writes()). (A few other writes of 0, such as
 * clearing the board at the start of a search, make the count about 0.2%
 * high.)
 */

namespace psion {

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
    // The root move begun last, if not yet taken (Nodes_TakeRootMove()).
    static struct psion_move root_move;
    static bool root_move_new = false;
    // Whether a fail low, or a fail high, has not been followed by a line
    // yet.
    static bool fail_low_open = false;
    static bool fail_high_open = false;

    static const int PV_QUEUE = 16;
    static ReportedLine pv_queue[PV_QUEUE];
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
                            const struct psion_move *move) {
        ReportedLine &pv = pv_queue[(pv_head + pv_size) % PV_QUEUE];
        pv.score = score;
        pv.n = move ? 1 : 0;
        if (move) {
            pv.moves[0] = *move;
        }
        pv.iteration = iteration;
        pv.max_ply = (unsigned char)psion_game_deepest(host_engine);
        pv.kind = kind;
        push_pv();
    }

    static void queue_pv(void *, uint16_t score,
                         const struct psion_move *moves, int n) {
        ReportedLine &pv = pv_queue[(pv_head + pv_size) % PV_QUEUE];
        pv.score = score;
        pv.n = n;
        for (int i = 0; i < n; i++) {
            pv.moves[i] = moves[i];
        }
        pv.iteration = iteration;
        pv.max_ply = (unsigned char)psion_game_deepest(host_engine);
        pv.kind = PV_LINE;
        have_line = true;
        fail_low_open = false;
        fail_high_open = false;
        line_seen = true;
        push_pv();
    }

    // The engine's reports (struct psion_callbacks).
    static void on_iteration(void *, uint8_t step, uint16_t low, uint16_t) {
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

    static void on_root_move(void *, const struct psion_move *move) {
        root_moves++;
        root_move = *move;
        root_move_new = true;
    }

    // A fail low or high is told only after a line (the first iteration's
    // window is around a guess).
    static void on_fail_low(void *, uint16_t low) {
        fail_low_open = true;
        root_moves = 0;
        line_seen = false;
        if (have_line) {
            queue_bound(PV_FAIL_LOW, low, nullptr);
        }
    }

    static void on_fail_high(void *, uint16_t high,
                             const struct psion_move *move) {
        if (have_line) {
            fail_high_open = true;
            queue_bound(PV_FAIL_HIGH, high, move);
        }
    }

    void Nodes_Start() {
        struct psion_callbacks *r = psion_engine_callbacks(host_engine);
        r->iteration = on_iteration;
        r->root_move = on_root_move;
        r->line = queue_pv;
        r->fail_low = on_fail_low;
        r->fail_high = on_fail_high;
    }

    bool Nodes_TakePv(ReportedLine &pv) {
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
        root_move_new = false;
        fail_low_open = false;
        fail_high_open = false;
    }

    bool Nodes_TakeRootMove(struct psion_move &move, int &number) {
        if (!root_move_new) {
            return false;
        }
        root_move_new = false;
        move = root_move;
        number = root_moves;
        return true;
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

    unsigned long long Nodes_Writes() {
        return psion_board_zero_writes(host_engine);
    }

} // namespace psion

