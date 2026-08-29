#pragma once

#include "board.hpp"
#include "types.hpp"

#include <vector>

namespace ce {

constexpr int MAX_MOVES = 256;

struct MoveList {
    Move moves[MAX_MOVES];
    int count = 0;

    void clear() { count = 0; }
    void add(Move m) {
        if (count < MAX_MOVES) moves[count++] = m;
    }
    Move* begin() { return moves; }
    Move* end() { return moves + count; }
    const Move* begin() const { return moves; }
    const Move* end() const { return moves + count; }
    int size() const { return count; }
    bool empty() const { return count == 0; }
    Move& operator[](int i) { return moves[i]; }
    const Move& operator[](int i) const { return moves[i]; }
};

// Precomputed attack tables + ray attack helpers
void init_attacks();

Bitboard pawn_attacks(Color c, Square s);
Bitboard knight_attacks(Square s);
Bitboard king_attacks(Square s);
Bitboard bishop_attacks(Square s, Bitboard occ);
Bitboard rook_attacks(Square s, Bitboard occ);
Bitboard queen_attacks(Square s, Bitboard occ);

// Generate all legal moves for the side to move
void generate_moves(Position& pos, MoveList& list);

// Generate legal captures (+ queen promotions as captures for quiescence)
void generate_captures(Position& pos, MoveList& list);

// Static exchange evaluation in centipawns (positive = winning capture for side to move).
int see(const Position& pos, Move m);

}  // namespace ce
