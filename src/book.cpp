#include "book.hpp"

#include "search.hpp"

#include <cstring>
#include <unordered_map>
#include <vector>

namespace ce {
namespace {

// Compact polyglot-free book: common replies from startpos through ~8–12 ply.
// Each string is a space-separated UCI move sequence (White to move first).
constexpr const char* BOOK_LINES[] = {
    // 1.e4 open games
    "e2e4 e7e5 g1f3 b8c6 f1b5 a7a6 b5a4 g8f6 e1g1",
    "e2e4 e7e5 g1f3 b8c6 f1b5 a7a6 b5a4 b7b5 a4b3",
    "e2e4 e7e5 g1f3 b8c6 f1c4 g8f6 d2d3 f8c5 e1g1",
    "e2e4 e7e5 g1f3 b8c6 f1c4 g8f6 d2d3 f8c5 b1c3",
    "e2e4 e7e5 g1f3 b8c6 f1c4 g8f6 d2d3 f8c5 c2c3",
    "e2e4 e7e5 g1f3 b8c6 f1c4 f8c5 c2c3 g8f6",
    "e2e4 e7e5 g1f3 b8c6 f1c4 f8c5 c2c3 g8f6 d2d3",
    "e2e4 e7e5 g1f3 b8c6 f1c4 f8c5 c2c3 g8f6 d2d4",
    "e2e4 e7e5 g1f3 b8c6 d2d4 e5d4 f3d4",
    "e2e4 e7e5 g1f3 g8f6 f3e5 d7d6 e5f3 f6e4",
    // Elephant / center counter: take the hanging center pawn
    "e2e4 e7e5 g1f3 d7d5 e4d5",
    "e2e4 e7e5 g1f3 d7d5 f3e5",
    "e2e4 e7e5 b1c3 g8f6 f2f4 d7d5",
    "e2e4 c7c5 g1f3 d7d6 d2d4 c5d4 f3d4 g8f6 b1c3 a7a6",
    "e2e4 c7c5 g1f3 d7d6 d2d4 c5d4 f3d4 g8f6 b1c3 e7e6",
    "e2e4 c7c5 g1f3 d7d6 d2d4 c5d4 f3d4 g8f6 b1c3 g7g6",
    "e2e4 c7c5 g1f3 b8c6 d2d4 c5d4 f3d4 g8f6 b1c3 d7d6",
    "e2e4 c7c5 g1f3 e7e6 d2d4 c5d4 f3d4 a7a6 c2c4",
    "e2e4 c7c6 d2d4 d7d5 b1c3 d5e4 c3e4 b8d7",
    "e2e4 c7c6 d2d4 d7d5 e4e5 c8f5",
    "e2e4 e7e6 d2d4 d7d5 b1c3 g8f6 e4e5 f6d7",
    "e2e4 e7e6 d2d4 d7d5 b1d2 c7c5",
    "e2e4 e7e5 g1f3 b8c6 f1b5 g8f6 e1g1",
    "e2e4 e7e5 g1f3 b8c6 f1c4 g8f6 d2d3",
    "e2e4 e7e5 g1f3 b8c6 b1c3 g8f6 f1b5",
    "e2e4 e7e5 g1f3 b8c6 b1c3 g8f6 f1c4",
    // 1.d4 deeper
    "d2d4 d7d5 c2c4 e7e6 b1c3 g8f6 c4d5 e6d5",
    "d2d4 d7d5 c2c4 c7c6 g1f3 g8f6 e2e3",
    "d2d4 g8f6 c2c4 e7e6 b1c3 f8b4 e2e3",
    "d2d4 g8f6 c2c4 g7g6 b1c3 f8g7 e2e4",
    "d2d4 g8f6 c2c4 e7e6 g1f3 b7b6 g2g3",
    "d2d4 g8f6 c2c4 c7c5 d4d5",
    "d2d4 d7d5 c2c4 e7e6 g1f3 g8f6",
    // London / Jobava-ish
    "d2d4 d7d5 c1f4 g8f6 e2e3",
    "d2d4 g8f6 c1f4 g7g6",
    // More Black replies
    "e2e4 d7d6",
    "e2e4 g7g6",
    "e2e4 g8f6",
    "d2d4 c7c5",
    "d2d4 e7e6",
    "g1f3 c7c5",
    "c2c4 g8f6",
    // Common Black continuations after 1.e4 e5 2.Nf3
    "e2e4 e7e5 g1f3 b8c6",
    "e2e4 e7e5 g1f3 g8f6",
    "e2e4 e7e5 g1f3 d7d6",
    // Qe2 hang motif: prefer Ng4 / Nxc3 ideas from open games
    "e2e4 e7e5 g1f3 b8c6 b1c3 g8f6 f1c4 f6e4",
    "e2e4 e7e5 g1f3 b8c6 b1c3 g8f6 f1c4 f8c5",
};

struct BookEntry {
    Move move{};
    int weight = 1;
};

std::unordered_map<std::uint64_t, std::vector<BookEntry>> g_book;
bool g_inited = false;

void add_entry(std::uint64_t key, Move m, int weight = 1) {
    auto& v = g_book[key];
    for (auto& e : v) {
        if (e.move == m) {
            e.weight += weight;
            return;
        }
    }
    v.push_back({m, weight});
}

void init_book() {
    if (g_inited) return;
    g_inited = true;
    init_attacks();
    init_zobrist();

    for (const char* line : BOOK_LINES) {
        Position pos;
        pos.set_startpos();
        const char* p = line;
        while (*p) {
            while (*p == ' ') ++p;
            if (!*p) break;
            char tok[8] = {};
            int n = 0;
            while (*p && *p != ' ' && n < 7) tok[n++] = *p++;
            tok[n] = '\0';
            const std::uint64_t key = pos.hash();
            Move m = parse_uci_move(pos, tok);
            if (m.is_null()) break;
            add_entry(key, m, 1);
            pos.make_move(m);
        }
    }

    // Explicit FENs that differ from move-played hashes (e.g. missing EP).
    {
        Position pos;
        pos.set_fen("rnbqkbnr/ppp2ppp/8/3pp3/4P3/5N2/PPPP1PPP/RNBQKB1R w KQkq - 0 3");
        Move exd5 = parse_uci_move(pos, "e4d5");
        Move nxe5 = parse_uci_move(pos, "f3e5");
        if (!exd5.is_null()) add_entry(pos.hash(), exd5, 3);
        if (!nxe5.is_null()) add_entry(pos.hash(), nxe5, 2);
    }
    {
        Position pos;
        pos.set_fen("r2qkb1r/pp2nppp/3p4/2pNN1B1/2BnP3/3P4/PPP2PPP/R2QK2R w KQkq - 0 1");
        Move nf6 = parse_uci_move(pos, "d5f6");
        if (!nf6.is_null()) add_entry(pos.hash(), nf6, 4);
    }
    {
        Position pos;
        pos.set_fen("rnb1k2r/1pqpbppp/p3p3/2pnP3/8/2N1BN2/PPP2PPP/R2QKB1R w KQkq - 0 8");
        Move nc3 = parse_uci_move(pos, "c3d5");
        Move nf3 = parse_uci_move(pos, "f3d5");
        if (!nc3.is_null()) add_entry(pos.hash(), nc3, 2);
        if (!nf3.is_null()) add_entry(pos.hash(), nf3, 2);
    }
}

}  // namespace

Move probe_book(const Position& pos) {
    init_book();
    // Stay in book only early (avoid hash collisions / midgame accidents).
    if (pos.fullmove_number() > 12) return null_move();
    const auto it = g_book.find(pos.hash());
    if (it == g_book.end() || it->second.empty()) return null_move();

    const auto& entries = it->second;
    int total = 0;
    for (const auto& e : entries) total += e.weight;
    if (total <= 0) return null_move();

    // Deterministic pick: prefer highest weight, then first listed.
    Move best = entries[0].move;
    int best_w = entries[0].weight;
    for (std::size_t i = 1; i < entries.size(); ++i) {
        if (entries[i].weight > best_w) {
            best_w = entries[i].weight;
            best = entries[i].move;
        }
    }

    // Verify legality against current position.
    MoveList ml;
    Position tmp = pos;
    generate_moves(tmp, ml);
    for (int i = 0; i < ml.size(); ++i) {
        if (ml[i] == best) return best;
    }
    return null_move();
}

}  // namespace ce
