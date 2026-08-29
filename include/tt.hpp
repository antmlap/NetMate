#pragma once

#include "types.hpp"

#include <cstdint>

namespace ce {

enum class TTFlag : std::uint8_t {
    None = 0,
    Exact = 1,
    Lower = 2,
    Upper = 3
};

struct TTEntry {
    std::uint64_t key = 0;
    Move move{};
    std::int16_t score = 0;
    std::int8_t depth = -1;
    TTFlag flag = TTFlag::None;
    std::uint8_t age = 0;
};

class TranspositionTable {
public:
    explicit TranspositionTable(std::size_t mb = 512);
    ~TranspositionTable();

    TranspositionTable(const TranspositionTable&) = delete;
    TranspositionTable& operator=(const TranspositionTable&) = delete;

    void resize(std::size_t mb);
    void clear();
    void new_search();

    bool probe(std::uint64_t key, int ply, int& score, int& depth, TTFlag& flag, Move& move) const;
    void store(std::uint64_t key, int ply, int depth, int score, TTFlag flag, Move move);

    std::size_t size_entries() const { return size_; }

private:
    static int score_to_tt(int score, int ply);
    static int score_from_tt(int score, int ply);

    TTEntry* table_ = nullptr;
    std::size_t size_ = 0;
    std::uint8_t age_ = 0;
};

}  // namespace ce
