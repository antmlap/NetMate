#pragma once

#include "board.hpp"
#include "movegen.hpp"
#include "tt.hpp"
#include "types.hpp"

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace ce {

constexpr int MAX_PLY = 128;
constexpr int MAX_ID_DEPTH = 64;

struct SearchLimits {
    int depth = 0;
    std::int64_t movetime = 0;
    std::int64_t wtime = 0;
    std::int64_t btime = 0;
    std::int64_t winc = 0;
    std::int64_t binc = 0;
    std::int64_t nodes = 0;
    bool infinite = false;
    bool use_book = true;
};

struct SearchInfo {
    int depth = 0;
    int score = 0;
    bool mate = false;
    int mate_in = 0;
    std::uint64_t nodes = 0;
    std::int64_t time_ms = 0;
    std::vector<Move> pv;
};

class Search {
public:
    explicit Search(TranspositionTable& tt);

    void set_stop(std::atomic<bool>* stop_flag) { stop_ = stop_flag; }

    Move think(Position& pos, const SearchLimits& limits);

    const SearchInfo& info() const { return info_; }
    std::uint64_t nodes() const { return nodes_; }

private:
    int alphabeta(Position& pos, int depth, int alpha, int beta, int ply, bool cut_node);
    int quiescence(Position& pos, int alpha, int beta, int ply);
    int evaluate_stm(const Position& pos) const;

    void order_moves(Position& pos, MoveList& moves, Move tt_move, int ply, bool qsearch) const;
    int mvv_lva(const Position& pos, Move m) const;
    bool gives_check(Position& pos, Move m) const;

    bool time_up() const;
    bool soft_expired() const;
    void allocate_time(const Position& pos, const SearchLimits& limits);
    void update_pv(int ply, Move m);
    void prepare_heuristics();

    TranspositionTable& tt_;
    std::atomic<bool>* stop_ = nullptr;

    std::uint64_t nodes_ = 0;
    std::int64_t start_ms_ = 0;
    std::int64_t soft_limit_ms_ = 0;
    std::int64_t hard_limit_ms_ = 0;
    std::int64_t node_limit_ = 0;

    SearchInfo info_;
    Move pv_[MAX_PLY + 1][MAX_PLY + 1]{};
    int pv_len_[MAX_PLY + 1]{};

    Move killers_[MAX_PLY][2]{};
    int history_[COLOR_NB][SQUARE_NB][SQUARE_NB]{};
    Move counter_moves_[COLOR_NB][SQUARE_NB][SQUARE_NB]{};
    int capture_history_[COLOR_NB][PIECE_TYPE_NB][SQUARE_NB][PIECE_TYPE_NB]{};
    Move move_stack_[MAX_PLY]{};
    bool history_inited_ = false;

    int eval_stack_[MAX_PLY + 1]{};
    int root_depth_ = 0;
    bool aborted_ = false;
};

std::string move_to_uci(Move m);
Move parse_uci_move(Position& pos, const std::string& token);

}  // namespace ce
