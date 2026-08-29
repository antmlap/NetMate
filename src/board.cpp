#include "board.hpp"
#include "movegen.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <stdexcept>

namespace ce {

// ---------------------------------------------------------------------------
// Zobrist
// ---------------------------------------------------------------------------
namespace {

Zobrist ZOB;
bool zobrist_ready = false;

// SplitMix64 — deterministic, no external RNG needed
uint64_t splitmix64(uint64_t& state) {
    uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

}  // namespace

void init_zobrist() {
    if (zobrist_ready) return;
    uint64_t seed = 0xC0FFEEULL ^ 0xDEADBEEFCAFEBABEULL;
    for (int c = 0; c < COLOR_NB; ++c)
        for (int pt = 0; pt < PIECE_TYPE_NB; ++pt)
            for (int sq = 0; sq < SQUARE_NB; ++sq)
                ZOB.piece[c][pt][sq] = splitmix64(seed);
    ZOB.side = splitmix64(seed);
    for (int i = 0; i < 16; ++i)
        ZOB.castling[i] = splitmix64(seed);
    for (int f = 0; f < FILE_NB; ++f)
        ZOB.enpassant[f] = splitmix64(seed);
    zobrist_ready = true;
}

const Zobrist& zobrist() {
    init_zobrist();
    return ZOB;
}

// ---------------------------------------------------------------------------
// Position
// ---------------------------------------------------------------------------
Position::Position() {
    init_zobrist();
    init_bitboards();
    init_attacks();
    clear();
    set_startpos();
}

void Position::clear() {
    for (int i = 0; i < SQUARE_NB; ++i) board_[i] = NO_PIECE;
    for (int i = 0; i < PIECE_TYPE_NB; ++i) by_type_[i] = 0;
    by_color_[WHITE] = by_color_[BLACK] = 0;
    occupancy_ = 0;
    king_sq_[WHITE] = king_sq_[BLACK] = SQ_NONE;
    side_ = WHITE;
    castling_ = NO_CASTLING;
    ep_square_ = SQ_NONE;
    halfmove_ = 0;
    fullmove_ = 1;
    hash_ = 0;
    history_.clear();
}

void Position::put_piece(Piece pc, Square s) {
    board_[s] = pc;
    Bitboard bb = square_bb(s);
    by_type_[type_of(pc)] |= bb;
    by_color_[color_of(pc)] |= bb;
    occupancy_ |= bb;
    if (type_of(pc) == KING) king_sq_[color_of(pc)] = s;
}

void Position::remove_piece(Piece pc, Square s) {
    board_[s] = NO_PIECE;
    Bitboard bb = square_bb(s);
    by_type_[type_of(pc)] &= ~bb;
    by_color_[color_of(pc)] &= ~bb;
    occupancy_ &= ~bb;
}

void Position::move_piece(Piece pc, Square from, Square to) {
    Bitboard from_to = square_bb(from) | square_bb(to);
    by_type_[type_of(pc)] ^= from_to;
    by_color_[color_of(pc)] ^= from_to;
    occupancy_ ^= from_to;
    board_[to] = pc;
    board_[from] = NO_PIECE;
    if (type_of(pc) == KING) king_sq_[color_of(pc)] = to;
}

uint64_t Position::compute_hash() const {
    const Zobrist& Z = zobrist();
    uint64_t h = 0;
    for (int sq = 0; sq < SQUARE_NB; ++sq) {
        Piece pc = board_[sq];
        if (pc != NO_PIECE)
            h ^= Z.piece[color_of(pc)][type_of(pc)][sq];
    }
    if (side_ == BLACK) h ^= Z.side;
    h ^= Z.castling[castling_];
    if (ep_square_ != SQ_NONE) h ^= Z.enpassant[file_of(ep_square_)];
    return h;
}

void Position::set_fen(const std::string& fen) {
    clear();
    init_zobrist();
    init_bitboards();
    init_attacks();

    std::istringstream ss(fen);
    std::string board, stm, castle, ep;
    int half = 0, full = 1;
    ss >> board >> stm >> castle >> ep >> half >> full;
    if (board.empty())
        throw std::runtime_error("Invalid FEN: empty board field");

    // Piece placement
    Rank r = RANK_8;
    File f = FILE_A;
    for (char ch : board) {
        if (ch == '/') {
            r = Rank(int(r) - 1);
            f = FILE_A;
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(ch))) {
            f = File(int(f) + (ch - '0'));
            continue;
        }
        Color c = std::isupper(static_cast<unsigned char>(ch)) ? WHITE : BLACK;
        PieceType pt;
        switch (std::tolower(static_cast<unsigned char>(ch))) {
            case 'p': pt = PAWN; break;
            case 'n': pt = KNIGHT; break;
            case 'b': pt = BISHOP; break;
            case 'r': pt = ROOK; break;
            case 'q': pt = QUEEN; break;
            case 'k': pt = KING; break;
            default: throw std::runtime_error("Invalid FEN piece");
        }
        if (f > FILE_H || r < RANK_1)
            throw std::runtime_error("Invalid FEN geometry");
        put_piece(make_piece(c, pt), make_square(f, r));
        f = File(int(f) + 1);
    }

    side_ = (stm == "b" || stm == "B") ? BLACK : WHITE;

    castling_ = NO_CASTLING;
    if (castle != "-" && !castle.empty()) {
        for (char ch : castle) {
            switch (ch) {
                case 'K': castling_ |= WHITE_OO; break;
                case 'Q': castling_ |= WHITE_OOO; break;
                case 'k': castling_ |= BLACK_OO; break;
                case 'q': castling_ |= BLACK_OOO; break;
                default: break;
            }
        }
    }

    ep_square_ = (ep == "-" || ep.empty()) ? SQ_NONE : square_from_string(ep);
    halfmove_ = half;
    fullmove_ = full > 0 ? full : 1;
    hash_ = compute_hash();
}

std::string Position::get_fen() const {
    std::ostringstream oss;
    for (int r = 7; r >= 0; --r) {
        int empty = 0;
        for (int f = 0; f < 8; ++f) {
            Piece pc = board_[make_square(File(f), Rank(r))];
            if (pc == NO_PIECE) {
                ++empty;
            } else {
                if (empty) { oss << empty; empty = 0; }
                static const char chars[] = "PNBRQKpnbrqk";
                oss << chars[pc];
            }
        }
        if (empty) oss << empty;
        if (r > 0) oss << '/';
    }

    oss << ' ' << (side_ == WHITE ? 'w' : 'b') << ' ';

    if (castling_ == NO_CASTLING) {
        oss << '-';
    } else {
        if (castling_ & WHITE_OO) oss << 'K';
        if (castling_ & WHITE_OOO) oss << 'Q';
        if (castling_ & BLACK_OO) oss << 'k';
        if (castling_ & BLACK_OOO) oss << 'q';
    }

    oss << ' ' << (ep_square_ == SQ_NONE ? "-" : square_to_string(ep_square_));
    oss << ' ' << halfmove_ << ' ' << fullmove_;
    return oss.str();
}

// ---------------------------------------------------------------------------
// Attacks
// ---------------------------------------------------------------------------
Bitboard Position::attackers_to(Square s, Bitboard occ) const {
    Bitboard attackers = 0;
    attackers |= pawn_attacks(BLACK, s) & pieces(WHITE, PAWN);
    attackers |= pawn_attacks(WHITE, s) & pieces(BLACK, PAWN);
    attackers |= knight_attacks(s) & pieces(KNIGHT);
    attackers |= king_attacks(s) & pieces(KING);
    attackers |= bishop_attacks(s, occ) & (pieces(BISHOP) | pieces(QUEEN));
    attackers |= rook_attacks(s, occ) & (pieces(ROOK) | pieces(QUEEN));
    return attackers;
}

bool Position::is_square_attacked(Square s, Color by) const {
    Bitboard occ = occupancy_;
    if (pawn_attacks(~by, s) & pieces(by, PAWN)) return true;
    if (knight_attacks(s) & pieces(by, KNIGHT)) return true;
    if (king_attacks(s) & pieces(by, KING)) return true;
    if (bishop_attacks(s, occ) & (pieces(by, BISHOP) | pieces(by, QUEEN))) return true;
    if (rook_attacks(s, occ) & (pieces(by, ROOK) | pieces(by, QUEEN))) return true;
    return false;
}

bool Position::is_repetition() const {
    // history_[i].hash is the position hash before move i was played.
    // Walk back at most halfmove_ plies (irreversible resets the clock).
    const int limit = std::min(halfmove_, static_cast<int>(history_.size()));
    for (int i = 1; i <= limit; ++i) {
        if (history_[history_.size() - i].hash == hash_) return true;
    }
    return false;
}

bool Position::is_draw() const {
    return halfmove_ >= 100 || is_repetition();
}

// ---------------------------------------------------------------------------
// Castling rights update helpers
// ---------------------------------------------------------------------------
namespace {

constexpr CastlingRights castle_mask_for_square(Square s) {
    // Clear rights associated with rook/king squares
    switch (s) {
        case A1: return WHITE_OOO;
        case E1: return WHITE_CASTLING;
        case H1: return WHITE_OO;
        case A8: return BLACK_OOO;
        case E8: return BLACK_CASTLING;
        case H8: return BLACK_OO;
        default: return NO_CASTLING;
    }
}

}  // namespace

void Position::update_castling_rights(Square from, Square to, Piece /*moving*/, Piece /*captured*/) {
    CastlingRights old = castling_;
    castling_ = CastlingRights(uint8_t(castling_) & ~uint8_t(castle_mask_for_square(from)));
    castling_ = CastlingRights(uint8_t(castling_) & ~uint8_t(castle_mask_for_square(to)));
    if (castling_ != old) {
        const Zobrist& Z = zobrist();
        hash_ ^= Z.castling[old];
        hash_ ^= Z.castling[castling_];
    }
}

// ---------------------------------------------------------------------------
// Make / Unmake
// ---------------------------------------------------------------------------
void Position::make_move(Move m) {
    const Zobrist& Z = zobrist();
    UndoInfo u;
    u.move = m;
    u.captured = NO_PIECE;
    u.castling = castling_;
    u.ep_square = ep_square_;
    u.halfmove = halfmove_;
    u.hash = hash_;

    Color us = side_;
    Color them = ~us;
    Square from = m.from;
    Square to = m.to;
    Piece pc = board_[from];
    PieceType pt = type_of(pc);

    // Clear old EP from hash
    if (ep_square_ != SQ_NONE) {
        hash_ ^= Z.enpassant[file_of(ep_square_)];
        ep_square_ = SQ_NONE;
    }

    ++halfmove_;
    if (pt == PAWN || (m.flags & (MOVE_CAPTURE | MOVE_EN_PASSANT)))
        halfmove_ = 0;

    // Handle special moves first for capture / rook movement
    if (m.flags & MOVE_CASTLING) {
        // King already moves via move_piece below; move rook
        Square rook_from, rook_to;
        if (to == G1) { rook_from = H1; rook_to = F1; }
        else if (to == C1) { rook_from = A1; rook_to = D1; }
        else if (to == G8) { rook_from = H8; rook_to = F8; }
        else { rook_from = A8; rook_to = D8; }  // C8

        Piece rook = board_[rook_from];
        hash_ ^= Z.piece[us][ROOK][rook_from];
        hash_ ^= Z.piece[us][ROOK][rook_to];
        move_piece(rook, rook_from, rook_to);
    } else if (m.flags & MOVE_EN_PASSANT) {
        Square cap_sq = to + (us == WHITE ? SOUTH : NORTH);
        u.captured = board_[cap_sq];
        hash_ ^= Z.piece[them][PAWN][cap_sq];
        remove_piece(u.captured, cap_sq);
    } else if (board_[to] != NO_PIECE) {
        u.captured = board_[to];
        hash_ ^= Z.piece[color_of(u.captured)][type_of(u.captured)][to];
        remove_piece(u.captured, to);
        // Capturing a rook may remove castling rights — handled below
    }

    // Move the piece
    hash_ ^= Z.piece[us][pt][from];
    move_piece(pc, from, to);

    // Promotion
    if (m.flags & MOVE_PROMOTION) {
        remove_piece(pc, to);  // remove pawn
        Piece promoted = make_piece(us, m.promo);
        put_piece(promoted, to);
        // hash: remove pawn key at `to` (we XOR'd from; need XOR to for pawn then replace)
        // Currently hash has XOR from removed; we haven't XOR'd to yet.
        // We XOR promotion piece at `to` instead of pawn.
        hash_ ^= Z.piece[us][m.promo][to];
    } else {
        hash_ ^= Z.piece[us][pt][to];
    }

    // Double pawn push → set EP square
    if (m.flags & MOVE_DOUBLE_PUSH) {
        ep_square_ = from + pawn_push(us);
        hash_ ^= Z.enpassant[file_of(ep_square_)];
    }

    update_castling_rights(from, to, pc, u.captured);

    // Side to move
    side_ = them;
    hash_ ^= Z.side;

    if (us == BLACK) ++fullmove_;

    history_.push_back(u);
}

void Position::unmake_move() {
    if (history_.empty()) return;
    UndoInfo u = history_.back();
    history_.pop_back();

    Move m = u.move;
    Color them = side_;       // side that just moved is the opposite
    Color us = ~them;         // side that made the move

    side_ = us;
    castling_ = u.castling;
    ep_square_ = u.ep_square;
    halfmove_ = u.halfmove;
    hash_ = u.hash;

    if (m.is_null()) return;

    if (us == BLACK) --fullmove_;

    Square from = m.from;
    Square to = m.to;

    if (m.flags & MOVE_CASTLING) {
        // Undo king, then rook
        Piece king = board_[to];
        move_piece(king, to, from);

        Square rook_from, rook_to;
        if (to == G1) { rook_to = F1; rook_from = H1; }
        else if (to == C1) { rook_to = D1; rook_from = A1; }
        else if (to == G8) { rook_to = F8; rook_from = H8; }
        else { rook_to = D8; rook_from = A8; }

        Piece rook = board_[rook_to];
        move_piece(rook, rook_to, rook_from);
        return;
    }

    if (m.flags & MOVE_PROMOTION) {
        // Remove promoted piece, restore pawn
        Piece promoted = board_[to];
        remove_piece(promoted, to);
        put_piece(make_piece(us, PAWN), from);
    } else {
        Piece pc = board_[to];
        move_piece(pc, to, from);
    }

    if (m.flags & MOVE_EN_PASSANT) {
        Square cap_sq = to + (us == WHITE ? SOUTH : NORTH);
        put_piece(u.captured, cap_sq);
    } else if (u.captured != NO_PIECE) {
        put_piece(u.captured, to);
    }
}

void Position::make_null_move() {
    const Zobrist& Z = zobrist();
    UndoInfo u;
    u.move = null_move();
    u.captured = NO_PIECE;
    u.castling = castling_;
    u.ep_square = ep_square_;
    u.halfmove = halfmove_;
    u.hash = hash_;

    if (ep_square_ != SQ_NONE) {
        hash_ ^= Z.enpassant[file_of(ep_square_)];
        ep_square_ = SQ_NONE;
    }

    ++halfmove_;
    side_ = ~side_;
    hash_ ^= Z.side;

    history_.push_back(u);
}

}  // namespace ce
