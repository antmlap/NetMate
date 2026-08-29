#include "board.hpp"
#include "movegen.hpp"

#include <cstdint>
#include <iostream>
#include <string>

using namespace ce;

static uint64_t perft(Position& pos, int depth) {
    if (depth == 0) return 1;
    MoveList list;
    generate_moves(pos, list);
    if (depth == 1) return static_cast<uint64_t>(list.size());

    uint64_t nodes = 0;
    for (int i = 0; i < list.count; ++i) {
        pos.make_move(list.moves[i]);
        nodes += perft(pos, depth - 1);
        pos.unmake_move();
    }
    return nodes;
}

static bool check(const char* name, const std::string& fen, int depth, uint64_t expected) {
    Position pos;
    pos.set_fen(fen);
    uint64_t got = perft(pos, depth);
    bool ok = got == expected;
    std::cout << (ok ? "OK  " : "FAIL") << " " << name
              << " depth " << depth << ": " << got;
    if (!ok) std::cout << " (expected " << expected << ")";
    std::cout << "  fen=" << pos.get_fen() << "\n";
    return ok;
}

int main() {
    init_zobrist();
    init_bitboards();
    init_attacks();

    bool ok = true;
    // Start position
    ok &= check("start", START_FEN, 1, 20);
    ok &= check("start", START_FEN, 2, 400);
    ok &= check("start", START_FEN, 3, 8902);
    ok &= check("start", START_FEN, 4, 197281);

    // Kiwipete
    const char* kiwi =
        "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";
    ok &= check("kiwipete", kiwi, 1, 48);
    ok &= check("kiwipete", kiwi, 2, 2039);
    ok &= check("kiwipete", kiwi, 3, 97862);

    // En passant position
    const char* ep =
        "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1";
    ok &= check("position3", ep, 1, 14);
    ok &= check("position3", ep, 2, 191);
    ok &= check("position3", ep, 3, 2812);

    // Talkchess (castling / pins)
    const char* talk =
        "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1";
    ok &= check("talkchess", talk, 1, 6);
    ok &= check("talkchess", talk, 2, 264);
    ok &= check("talkchess", talk, 3, 9467);

    std::cout << (ok ? "\nAll perft checks passed.\n" : "\nSome perft checks FAILED.\n");
    return ok ? 0 : 1;
}
