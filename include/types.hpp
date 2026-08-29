#pragma once

#include <cstdint>
#include <string>

namespace ce {

// ---------------------------------------------------------------------------
// Color
// ---------------------------------------------------------------------------
enum Color : int {
    WHITE = 0,
    BLACK = 1,
    COLOR_NB = 2
};

constexpr Color operator~(Color c) { return Color(int(c) ^ 1); }

// ---------------------------------------------------------------------------
// Piece types / pieces
// ---------------------------------------------------------------------------
enum PieceType : int {
    PAWN = 0,
    KNIGHT = 1,
    BISHOP = 2,
    ROOK = 3,
    QUEEN = 4,
    KING = 5,
    PIECE_TYPE_NB = 6,
    NO_PIECE_TYPE = 6
};

enum Piece : int {
    W_PAWN = 0, W_KNIGHT, W_BISHOP, W_ROOK, W_QUEEN, W_KING,
    B_PAWN = 6, B_KNIGHT, B_BISHOP, B_ROOK, B_QUEEN, B_KING,
    PIECE_NB = 12,
    NO_PIECE = 12
};

constexpr Piece make_piece(Color c, PieceType pt) {
    return Piece(int(c) * 6 + int(pt));
}

constexpr PieceType type_of(Piece pc) {
    return PieceType(int(pc) % 6);
}

constexpr Color color_of(Piece pc) {
    return Color(int(pc) / 6);
}

// ---------------------------------------------------------------------------
// Squares, files, ranks
// ---------------------------------------------------------------------------
enum Square : int {
    A1, B1, C1, D1, E1, F1, G1, H1,
    A2, B2, C2, D2, E2, F2, G2, H2,
    A3, B3, C3, D3, E3, F3, G3, H3,
    A4, B4, C4, D4, E4, F4, G4, H4,
    A5, B5, C5, D5, E5, F5, G5, H5,
    A6, B6, C6, D6, E6, F6, G6, H6,
    A7, B7, C7, D7, E7, F7, G7, H7,
    A8, B8, C8, D8, E8, F8, G8, H8,
    SQ_NONE = 64,
    SQUARE_NB = 64
};

enum File : int {
    FILE_A, FILE_B, FILE_C, FILE_D, FILE_E, FILE_F, FILE_G, FILE_H, FILE_NB
};

enum Rank : int {
    RANK_1, RANK_2, RANK_3, RANK_4, RANK_5, RANK_6, RANK_7, RANK_8, RANK_NB
};

constexpr Square make_square(File f, Rank r) {
    return Square(int(r) * 8 + int(f));
}

constexpr File file_of(Square s) { return File(int(s) & 7); }
constexpr Rank rank_of(Square s) { return Rank(int(s) >> 3); }

constexpr bool valid_sq(Square s) { return int(s) >= A1 && int(s) <= H8; }

inline Square square_from_string(const std::string& s) {
    if (s.size() < 2) return SQ_NONE;
    File f = File(s[0] - 'a');
    Rank r = Rank(s[1] - '1');
    if (f < FILE_A || f > FILE_H || r < RANK_1 || r > RANK_8) return SQ_NONE;
    return make_square(f, r);
}

inline std::string square_to_string(Square s) {
    if (!valid_sq(s)) return "-";
    char buf[3] = {char('a' + file_of(s)), char('1' + rank_of(s)), '\0'};
    return buf;
}

// ---------------------------------------------------------------------------
// Directions (square deltas)
// ---------------------------------------------------------------------------
enum Direction : int {
    NORTH = 8,
    SOUTH = -8,
    EAST = 1,
    WEST = -1,
    NORTH_EAST = 9,
    NORTH_WEST = 7,
    SOUTH_EAST = -7,
    SOUTH_WEST = -9
};

constexpr Square operator+(Square s, Direction d) { return Square(int(s) + int(d)); }
constexpr Square operator-(Square s, Direction d) { return Square(int(s) - int(d)); }
constexpr Square& operator+=(Square& s, Direction d) { return s = s + d; }

constexpr Direction pawn_push(Color c) { return c == WHITE ? NORTH : SOUTH; }

// ---------------------------------------------------------------------------
// Castling rights (bitmask)
// ---------------------------------------------------------------------------
enum CastlingRights : uint8_t {
    NO_CASTLING = 0,
    WHITE_OO = 1,
    WHITE_OOO = 2,
    BLACK_OO = 4,
    BLACK_OOO = 8,
    WHITE_CASTLING = WHITE_OO | WHITE_OOO,
    BLACK_CASTLING = BLACK_OO | BLACK_OOO,
    ANY_CASTLING = WHITE_CASTLING | BLACK_CASTLING
};

constexpr CastlingRights operator|(CastlingRights a, CastlingRights b) {
    return CastlingRights(uint8_t(a) | uint8_t(b));
}
constexpr CastlingRights operator&(CastlingRights a, CastlingRights b) {
    return CastlingRights(uint8_t(a) & uint8_t(b));
}
constexpr CastlingRights& operator|=(CastlingRights& a, CastlingRights b) {
    return a = a | b;
}
constexpr CastlingRights& operator&=(CastlingRights& a, CastlingRights b) {
    return a = a & b;
}
constexpr CastlingRights operator~(CastlingRights a) {
    return CastlingRights(~uint8_t(a) & uint8_t(ANY_CASTLING));
}

// ---------------------------------------------------------------------------
// Move flags
// ---------------------------------------------------------------------------
enum MoveFlags : uint8_t {
    MOVE_NONE = 0,
    MOVE_CAPTURE = 1,
    MOVE_DOUBLE_PUSH = 2,
    MOVE_EN_PASSANT = 4,
    MOVE_CASTLING = 8,
    MOVE_PROMOTION = 16
};

struct Move {
    Square from = SQ_NONE;
    Square to = SQ_NONE;
    PieceType promo = NO_PIECE_TYPE;
    uint8_t flags = MOVE_NONE;

    Move() = default;
    Move(Square f, Square t, uint8_t fl = MOVE_NONE, PieceType pr = NO_PIECE_TYPE)
        : from(f), to(t), promo(pr), flags(fl) {}

    bool operator==(const Move& o) const {
        return from == o.from && to == o.to && promo == o.promo && flags == o.flags;
    }
    bool operator!=(const Move& o) const { return !(*this == o); }

    bool is_null() const { return from == SQ_NONE; }
    bool is_capture() const { return flags & (MOVE_CAPTURE | MOVE_EN_PASSANT); }
    bool is_promotion() const { return flags & MOVE_PROMOTION; }
    bool is_castle() const { return flags & MOVE_CASTLING; }
    bool is_en_passant() const { return flags & MOVE_EN_PASSANT; }
};

inline Move null_move() { return Move(); }

// ---------------------------------------------------------------------------
// Search / eval score constants
// ---------------------------------------------------------------------------
constexpr int VALUE_DRAW = 0;
constexpr int VALUE_MATE = 30000;
constexpr int VALUE_MATE_IN_MAX_PLY = VALUE_MATE - 128;
constexpr int VALUE_INFINITE = 32000;
constexpr int VALUE_NONE = 32001;

constexpr int mate_in(int ply) { return VALUE_MATE - ply; }
constexpr int mated_in(int ply) { return -VALUE_MATE + ply; }

constexpr const char* START_FEN =
    "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

}  // namespace ce
