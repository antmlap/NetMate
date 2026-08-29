#pragma once

#include "bitboard.hpp"
#include "types.hpp"

#include <array>
#include <string>
#include <vector>

namespace ce {

// ---------------------------------------------------------------------------
// Zobrist keys
// ---------------------------------------------------------------------------
struct Zobrist {
    uint64_t piece[COLOR_NB][PIECE_TYPE_NB][SQUARE_NB];
    uint64_t side;
    uint64_t castling[16];
    uint64_t enpassant[FILE_NB];
};

void init_zobrist();
const Zobrist& zobrist();

// ---------------------------------------------------------------------------
// Undo information for unmake_move
// ---------------------------------------------------------------------------
struct UndoInfo {
    Move move;
    Piece captured = NO_PIECE;
    CastlingRights castling = NO_CASTLING;
    Square ep_square = SQ_NONE;
    int halfmove = 0;
    uint64_t hash = 0;
};

// ---------------------------------------------------------------------------
// Position
// ---------------------------------------------------------------------------
class Position {
public:
    Position();

    void set_fen(const std::string& fen);
    std::string get_fen() const;
    void set_startpos() { set_fen(START_FEN); }

    // Make / unmake
    void make_move(Move m);
    void unmake_move();
    void make_null_move();
    void unmake_null_move() { unmake_move(); }

    // Queries
    Color side_to_move() const { return side_; }
    CastlingRights castling_rights() const { return castling_; }
    Square ep_square() const { return ep_square_; }
    int halfmove_clock() const { return halfmove_; }
    int fullmove_number() const { return fullmove_; }
    uint64_t hash() const { return hash_; }

    Bitboard pieces(Color c) const { return by_color_[c]; }
    Bitboard pieces(PieceType pt) const { return by_type_[pt]; }
    Bitboard pieces(Color c, PieceType pt) const { return by_color_[c] & by_type_[pt]; }
    Bitboard pieces() const { return occupancy_; }
    Bitboard empty() const { return ~occupancy_; }

    Piece piece_on(Square s) const { return board_[s]; }
    Square king_square(Color c) const { return king_sq_[c]; }

    bool is_square_attacked(Square s, Color by) const;
    bool in_check() const { return is_square_attacked(king_sq_[side_], ~side_); }
    bool in_check(Color c) const { return is_square_attacked(king_sq_[c], ~c); }

    // True if current hash occurred earlier within the halfmove window (2-fold).
    bool is_repetition() const;
    // 50-move rule or repetition.
    bool is_draw() const;

    // Attack helpers used by movegen
    Bitboard attackers_to(Square s, Bitboard occ) const;
    Bitboard attackers_to(Square s) const { return attackers_to(s, occupancy_); }

    const std::vector<UndoInfo>& history() const { return history_; }

private:
    void clear();
    void put_piece(Piece pc, Square s);
    void remove_piece(Piece pc, Square s);
    void move_piece(Piece pc, Square from, Square to);

    void update_castling_rights(Square from, Square to, Piece moving, Piece captured);
    uint64_t compute_hash() const;

    Piece board_[SQUARE_NB];
    Bitboard by_type_[PIECE_TYPE_NB];
    Bitboard by_color_[COLOR_NB];
    Bitboard occupancy_;
    Square king_sq_[COLOR_NB];

    Color side_;
    CastlingRights castling_;
    Square ep_square_;
    int halfmove_;
    int fullmove_;
    uint64_t hash_;

    std::vector<UndoInfo> history_;
};

}  // namespace ce
