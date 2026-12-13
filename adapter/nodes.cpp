#include <stdlib.h>

#include "../engine/psion_engine.h"
#include "nodes.h"

/*
 * Node counter.
 *
 * From psion-uci's nodes.cpp (the same author). There a DOSBox page
 * handler sees Psion's writes; here the machine model's write watch
 * (psion_watch(), compiled into the engine with -DPSION_WATCH) reports
 * the engine's writes to DS:5A67..7161 after they are done.
 *
 * Psion searches on its own board, a 0x88 array of words at DS:5B00. Every
 * move made in the search lifts the piece from its square by writing 0000
 * there, and taking the move back clears the square it went to, so two
 * writes of 0000 to that board are one node. (A few other writes of 0000,
 * such as clearing the board at the start of a search, make the count
 * about 0.2% high.)
 *
 * The same handler watches the copy of the principal variation that
 * Psion makes for its analysis display (score at DS:7150, moves at
 * 7152..7161), the ply counter of the search (DS:7076), the root alpha
 * (DS:713A, set to 0 by a fail low), and the copies of its board to the
 * game board (DS:28AC). The root node is ply 1: when the ply counter goes
 * to ply 2, a root move has been made, and DS:5A6E holds it.
 *
 * For Psion's own time management, it also replaces the target and the
 * hard limit that Psion computes at the start of a search (DS:5A78 and
 * 5A7A, written once each) with the adapter's, and while pondering keeps
 * the time of the search (DS:5A7C, counted up by the clock) at most a cap.
 */

namespace psion {

    static const unsigned int BOARD_OFFSET = 0x5B00;
    static const unsigned int BOARD_SIZE = 0x100;

    static const unsigned int PV_OFFSET = 0x7150;
    static const unsigned int PV_LAST = PV_OFFSET + 2 + 7 * 2; // last move
    static const unsigned int ITERATION_OFFSET = 0x5A67;
    static const unsigned int PLY_OFFSET = 0x7076; // ply * 2
    static const unsigned int ALPHA_OFFSET = 0x713A; // root alpha
    static const unsigned int BETA_OFFSET = 0x704C;  // minus root beta
    static const unsigned int MOVE_OFFSET = 0x5A6E;  // move made last
    static const unsigned int TARGET_OFFSET = 0x5A78; // Psion's seconds
    static const unsigned int LIMIT_OFFSET = 0x5A7A;  // ... both words
    static const unsigned int SEARCH_TIME_OFFSET = 0x5A7C; // ... a word

    static const unsigned int board_lo = BOARD_OFFSET;
    static const unsigned int board_hi = BOARD_OFFSET + BOARD_SIZE;
    static const unsigned int pv_base = PV_OFFSET, pv_last = PV_LAST;
    static const unsigned int iteration_addr = ITERATION_OFFSET;
    static const unsigned int ply_addr = PLY_OFFSET;
    static const unsigned int alpha_addr = ALPHA_OFFSET;
    static const unsigned int move_addr = MOVE_OFFSET;
    static const unsigned int beta_addr = BETA_OFFSET;
    static const unsigned int target_addr = TARGET_OFFSET;
    static const unsigned int limit_addr = LIMIT_OFFSET;
    // The target and the hard limit to write instead of Psion's own at
    // the next start of a search, until each has been written.
    static bool target_armed = false, limit_armed = false;
    static unsigned short armed_target = 0, armed_limit = 0;
    static const unsigned int search_time_addr = SEARCH_TIME_OFFSET;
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

    static unsigned char host_readb(unsigned int a) {
        return psion_mem[a & 0xFFFF];
    }
    static unsigned short host_readw(unsigned int a) {
        return psion_rw((uint16_t)a);
    }
    static void host_writew(unsigned int a, unsigned short v) {
        psion_mem[a & 0xFFFF] = (uint8_t)v;
        psion_mem[(a + 1) & 0xFFFF] = (uint8_t)(v >> 8);
    }

    static bool is_mate(int value) {
        return abs(value) / 24 >= 256; // as in MemoryAnalysis()
    }
    static unsigned long long zero_writes = 0;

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
        pv.iteration = host_readb(iteration_addr);
        pv.max_ply = (unsigned char)max_ply;
        pv.kind = kind;
        push_pv();
    }

    static void queue_pv() {
        MemoryPv &pv = pv_queue[(pv_head + pv_size) % PV_QUEUE];
        pv.score = host_readw(pv_base);
        for (int i = 0; i < 8; i++) {
            pv.moves[i] = host_readw(pv_base + 2 + 2 * i);
        }
        pv.iteration = host_readb(iteration_addr);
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

    // Called after a write of size bytes at addr.
    static inline void count(unsigned int addr, unsigned int val,
                             unsigned int size) {
        if (val == 0 && addr >= board_lo && addr < board_hi) {
            zero_writes++;
        }
        if (addr <= pv_last + 1 && addr + size > pv_last + 1) {
            queue_pv();
        }
        if (addr <= iteration_addr && addr + size > iteration_addr) {
            unsigned char it = host_readb(iteration_addr);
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
        if (addr <= alpha_addr + 1 && addr + size > alpha_addr) {
            unsigned short alpha = host_readw(alpha_addr);
            if (alpha == 0) {
                if (!fail_low_open) {
                    root_move_count = 0;
                    line_seen = false;
                    // A fail low of this iteration's window (the first
                    // iteration starts with alpha = -infinity).
                    if (have_line && window_alpha != 0 &&
                        window_iteration ==
                            host_readb(iteration_addr)) {
                        queue_bound(PV_FAIL_LOW, window_alpha, 0);
                    }
                }
                fail_low_open = true;
                fail_low_seen = true;
            } else {
                window_alpha = alpha;
                window_iteration = host_readb(iteration_addr);
            }
        }
        if (addr <= beta_addr + 1 && addr + size > beta_addr) {
            unsigned short minus_beta = host_readw(beta_addr);
            unsigned char it = host_readb(iteration_addr);
            if (minus_beta != 0) {
                window_beta = (unsigned short)(0x10000 - minus_beta);
                beta_iteration = it;
            } else if (!fail_high_open && have_line && window_beta != 0 &&
                       beta_iteration == it && root_move != 0) {
                // A fail high of this iteration's window, by the root move
                // searched last (written with the ply counter still 1).
                fail_high_open = true;
                queue_bound(PV_FAIL_HIGH, window_beta, root_move);
            }
        }
        if (addr <= ply_addr && addr + size > ply_addr) {
            unsigned int new_ply = host_readb(ply_addr) / 2;
            if (new_ply == 2 && ply == 1) {
                note_root_move(host_readw(move_addr));
            }
            ply = new_ply;
            if (ply > max_ply) {
                max_ply = ply;
            }
        }
        if (target_armed && addr == target_addr && size == 2) {
            host_writew(target_addr, armed_target);
            target_armed = false;
        }
        if (limit_armed && addr == limit_addr && size == 2) {
            host_writew(limit_addr, armed_limit);
            limit_armed = false;
        }
        if (search_time_capped && addr == search_time_addr && size == 2 &&
            host_readw(search_time_addr) > search_time_cap) {
            host_writew(search_time_addr, search_time_cap);
        }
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
        return zero_writes / 2;
    }

} // namespace psion

// Called by the engine (machine model) after each write to 5A67..7161.
extern "C" void psion_watch(uint16_t a, unsigned size) {
    unsigned int val = size == 2 ? psion_rw(a) : psion_mem[a];
    psion::count(a, val, size);
}

// For the check of the hand-written routines (make handcheck), which runs
// a routine twice from the same state: the part of the watch's state that
// changes memory (the target and the hard limit still to be written).
namespace {
    bool saved_target_armed, saved_limit_armed;
}

extern "C" void psion_watch_save(void) {
    saved_target_armed = psion::target_armed;
    saved_limit_armed = psion::limit_armed;
}

extern "C" void psion_watch_restore(void) {
    psion::target_armed = saved_target_armed;
    psion::limit_armed = saved_limit_armed;
}
