#include "tt.hpp"

#include <cstdlib>
#include <cstring>
#include <new>

namespace ce {

namespace {
constexpr int kMaxPly = 128;
}  // namespace

TranspositionTable::TranspositionTable(std::size_t mb) {
    resize(mb);
}

TranspositionTable::~TranspositionTable() {
    std::free(table_);
    table_ = nullptr;
    size_ = 0;
}

void TranspositionTable::resize(std::size_t mb) {
    if (mb == 0) mb = 1;
    const std::size_t bytes = mb * 1024ULL * 1024ULL;
    std::size_t entries = bytes / sizeof(TTEntry);
    std::size_t n = 1;
    while (n * 2 <= entries) n *= 2;

    // calloc: OS can satisfy with lazy zero pages — much faster than vector assign
    // for hundreds of MB / multi-GB hash tables.
    TTEntry* fresh = static_cast<TTEntry*>(std::calloc(n, sizeof(TTEntry)));
    if (!fresh) throw std::bad_alloc();

    std::free(table_);
    table_ = fresh;
    size_ = n;
    age_ = 0;
}

void TranspositionTable::clear() {
    if (!table_ || size_ == 0) return;
    // Prefer generation bump; full wipe only when explicitly requested and small.
    if (size_ * sizeof(TTEntry) <= 64ULL * 1024ULL * 1024ULL) {
        std::memset(table_, 0, size_ * sizeof(TTEntry));
        age_ = 0;
    } else {
        ++age_;
    }
}

void TranspositionTable::new_search() {
    ++age_;
}

int TranspositionTable::score_to_tt(int score, int ply) {
    if (score >= VALUE_MATE - kMaxPly) return score + ply;
    if (score <= -VALUE_MATE + kMaxPly) return score - ply;
    return score;
}

int TranspositionTable::score_from_tt(int score, int ply) {
    if (score >= VALUE_MATE - kMaxPly) return score - ply;
    if (score <= -VALUE_MATE + kMaxPly) return score + ply;
    return score;
}

bool TranspositionTable::probe(std::uint64_t key, int ply, int& score, int& depth,
                               TTFlag& flag, Move& move) const {
    if (!table_ || size_ == 0) return false;
    const TTEntry& e = table_[key & (size_ - 1)];
    if (e.key != key || e.flag == TTFlag::None) return false;

    score = score_from_tt(e.score, ply);
    depth = e.depth;
    flag = e.flag;
    move = e.move;
    return true;
}

void TranspositionTable::store(std::uint64_t key, int ply, int depth, int score,
                               TTFlag flag, Move move) {
    if (!table_ || size_ == 0) return;
    TTEntry& e = table_[key & (size_ - 1)];

    const bool same = (e.key == key);
    if (!same && e.age == age_ && e.depth > depth) return;

    if (!same || depth >= e.depth || flag == TTFlag::Exact) {
        e.key = key;
        e.depth = static_cast<std::int8_t>(depth);
        e.flag = flag;
        e.score = static_cast<std::int16_t>(score_to_tt(score, ply));
        e.age = age_;
        if (!move.is_null() || !same) e.move = move;
    } else if (!move.is_null()) {
        e.move = move;
    }
}

}  // namespace ce
