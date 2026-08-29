#include "movegen.hpp"

#include "bitboard.hpp"

#include <algorithm>

namespace ce {

namespace {

Bitboard KnightAttacks[SQUARE_NB];
Bitboard KingAttacks[SQUARE_NB];
Bitboard PawnAttacks[COLOR_NB][SQUARE_NB];

// Classical ray tables: RayAttacks[dir][sq] = squares from sq along dir (exclusive of sq).
// Directions: 0=N, 1=S, 2=E, 3=W, 4=NE, 5=NW, 6=SE, 7=SW
Bitboard RayAttacks[8][SQUARE_NB];
bool attacks_ready = false;

constexpr Direction RAY_DIRS[8] = {
    NORTH, SOUTH, EAST, WEST,
    NORTH_EAST, NORTH_WEST, SOUTH_EAST, SOUTH_WEST
};

// Directions toward higher bit indices use LSB for nearest blocker;
// toward lower bits use MSB.
constexpr bool RAY_USE_LSB[8] = {
    true,  // N
    false, // S
    true,  // E
    false, // W
    true,  // NE
    true,  // NW
    false, // SE
    false  // SW
};

inline bool edge_block(Direction d, File f, Rank r) {
    if ((d == EAST || d == NORTH_EAST || d == SOUTH_EAST) && f == FILE_H) return true;
    if ((d == WEST || d == NORTH_WEST || d == SOUTH_WEST) && f == FILE_A) return true;
    if ((d == NORTH || d == NORTH_EAST || d == NORTH_WEST) && r == RANK_8) return true;
    if ((d == SOUTH || d == SOUTH_EAST || d == SOUTH_WEST) && r == RANK_1) return true;
    return false;
}

inline Bitboard ray_attacks_dir(int dir, Square s, Bitboard occ) {
    Bitboard attacks = RayAttacks[dir][s];
    Bitboard blockers = attacks & occ;
    if (blockers) {
        const Square blocker = RAY_USE_LSB[dir] ? lsb(blockers) : msb(blockers);
        attacks ^= RayAttacks[dir][blocker];
    }
    return attacks;
}

}  // namespace

void init_attacks() {
    if (attacks_ready) return;
    attacks_ready = true;
    init_bitboards();

    const int knight_df[8] = {1, 2, 2, 1, -1, -2, -2, -1};
    const int knight_dr[8] = {2, 1, -1, -2, -2, -1, 1, 2};
    const int king_df[8] = {1, 1, 1, 0, -1, -1, -1, 0};
    const int king_dr[8] = {1, 0, -1, -1, -1, 0, 1, 1};

    for (int sq = 0; sq < SQUARE_NB; ++sq) {
        File f = file_of(Square(sq));
        Rank r = rank_of(Square(sq));
        KnightAttacks[sq] = 0;
        KingAttacks[sq] = 0;

        for (int i = 0; i < 8; ++i) {
            int nf = int(f) + knight_df[i];
            int nr = int(r) + knight_dr[i];
            if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8)
                set_bit(KnightAttacks[sq], make_square(File(nf), Rank(nr)));

            int kf = int(f) + king_df[i];
            int kr = int(r) + king_dr[i];
            if (kf >= 0 && kf < 8 && kr >= 0 && kr < 8)
                set_bit(KingAttacks[sq], make_square(File(kf), Rank(kr)));
        }

        Bitboard b = square_bb(Square(sq));
        PawnAttacks[WHITE][sq] = shift_nw(b) | shift_ne(b);
        PawnAttacks[BLACK][sq] = shift_sw(b) | shift_se(b);

        for (int d = 0; d < 8; ++d) {
            Bitboard ray = 0;
            Square s = Square(sq);
            for (;;) {
                if (edge_block(RAY_DIRS[d], file_of(s), rank_of(s))) break;
                s = s + RAY_DIRS[d];
                if (!valid_sq(s)) break;
                set_bit(ray, s);
            }
            RayAttacks[d][sq] = ray;
        }
    }
}

Bitboard pawn_attacks(Color c, Square s) { return PawnAttacks[c][s]; }
Bitboard knight_attacks(Square s) { return KnightAttacks[s]; }
Bitboard king_attacks(Square s) { return KingAttacks[s]; }

Bitboard bishop_attacks(Square s, Bitboard occ) {
    return ray_attacks_dir(4, s, occ) | ray_attacks_dir(5, s, occ) |
           ray_attacks_dir(6, s, occ) | ray_attacks_dir(7, s, occ);
}

Bitboard rook_attacks(Square s, Bitboard occ) {
    return ray_attacks_dir(0, s, occ) | ray_attacks_dir(1, s, occ) |
           ray_attacks_dir(2, s, occ) | ray_attacks_dir(3, s, occ);
}

Bitboard queen_attacks(Square s, Bitboard occ) {
    return bishop_attacks(s, occ) | rook_attacks(s, occ);
}

// ---------------------------------------------------------------------------
// Pseudo-legal generation + legality filter
// ---------------------------------------------------------------------------
namespace {

void add_promotions(MoveList& list, Square from, Square to, uint8_t base_flags) {
    static const PieceType promos[] = {QUEEN, ROOK, BISHOP, KNIGHT};
    for (PieceType pt : promos) {
        list.add(Move(from, to, base_flags | MOVE_PROMOTION, pt));
    }
}

void gen_pawn_moves(const Position& pos, MoveList& list, bool captures_only) {
    Color us = pos.side_to_move();
    Color them = ~us;
    Bitboard pawns = pos.pieces(us, PAWN);
    Bitboard occ = pos.pieces();
    Bitboard enemies = pos.pieces(them);
    Direction push = pawn_push(us);
    Rank promo_rank = us == WHITE ? RANK_8 : RANK_1;
    Rank start_rank = us == WHITE ? RANK_2 : RANK_7;
    Rank ep_rank = us == WHITE ? RANK_5 : RANK_4;

    Bitboard single = us == WHITE ? shift_n(pawns) : shift_s(pawns);
    single &= ~occ;

    Bitboard doubles = 0;
    if (!captures_only) {
        Bitboard on_start = pawns & rank_bb(start_rank);
        Bitboard mid = us == WHITE ? shift_n(on_start) : shift_s(on_start);
        mid &= ~occ;
        doubles = us == WHITE ? shift_n(mid) : shift_s(mid);
        doubles &= ~occ;
    }

    // Quiet singles + promotions
    Bitboard quiet = single;
    while (quiet) {
        Square to = poplsb(quiet);
        Square from = to - push;
        if (rank_of(to) == promo_rank) {
            add_promotions(list, from, to, MOVE_NONE);
        } else if (!captures_only) {
            list.add(Move(from, to));
        }
    }

    // Double pushes
    while (doubles) {
        Square to = poplsb(doubles);
        Square from = to - push - push;
        list.add(Move(from, to, MOVE_DOUBLE_PUSH));
    }

    // Captures
    Bitboard capt_left = us == WHITE ? shift_nw(pawns) : shift_sw(pawns);
    Bitboard capt_right = us == WHITE ? shift_ne(pawns) : shift_se(pawns);
    capt_left &= enemies;
    capt_right &= enemies;

    auto emit_caps = [&](Bitboard caps, Direction from_delta) {
        while (caps) {
            Square to = poplsb(caps);
            Square from = to - from_delta;
            if (rank_of(to) == promo_rank)
                add_promotions(list, from, to, MOVE_CAPTURE);
            else
                list.add(Move(from, to, MOVE_CAPTURE));
        }
    };

    emit_caps(capt_left, us == WHITE ? NORTH_WEST : SOUTH_WEST);
    emit_caps(capt_right, us == WHITE ? NORTH_EAST : SOUTH_EAST);

    // En passant
    Square ep = pos.ep_square();
    if (ep != SQ_NONE) {
        Bitboard ep_attackers = pawn_attacks(them, ep) & pawns;
        // Only pawns on ep_rank can EP (safety)
        ep_attackers &= rank_bb(ep_rank);
        while (ep_attackers) {
            Square from = poplsb(ep_attackers);
            list.add(Move(from, ep, MOVE_EN_PASSANT | MOVE_CAPTURE));
        }
    }
}

void gen_piece_moves(const Position& pos, MoveList& list, PieceType pt,
                     Bitboard (*attacks_fn)(Square, Bitboard), bool captures_only) {
    Color us = pos.side_to_move();
    Bitboard pieces = pos.pieces(us, pt);
    Bitboard occ = pos.pieces();
    Bitboard targets = captures_only ? pos.pieces(~us) : ~pos.pieces(us);

    while (pieces) {
        Square from = poplsb(pieces);
        Bitboard attacks = attacks_fn(from, occ) & targets;
        while (attacks) {
            Square to = poplsb(attacks);
            uint8_t flags = pos.piece_on(to) != NO_PIECE ? MOVE_CAPTURE : MOVE_NONE;
            if (captures_only && !(flags & MOVE_CAPTURE)) continue;
            list.add(Move(from, to, flags));
        }
    }
}

void gen_knight_moves(const Position& pos, MoveList& list, bool captures_only) {
    Color us = pos.side_to_move();
    Bitboard pieces = pos.pieces(us, KNIGHT);
    Bitboard targets = captures_only ? pos.pieces(~us) : ~pos.pieces(us);

    while (pieces) {
        Square from = poplsb(pieces);
        Bitboard attacks = knight_attacks(from) & targets;
        while (attacks) {
            Square to = poplsb(attacks);
            uint8_t flags = pos.piece_on(to) != NO_PIECE ? MOVE_CAPTURE : MOVE_NONE;
            list.add(Move(from, to, flags));
        }
    }
}

void gen_king_moves(const Position& pos, MoveList& list, bool captures_only) {
    Color us = pos.side_to_move();
    Square from = pos.king_square(us);
    if (from == SQ_NONE) return;

    Bitboard targets = captures_only ? pos.pieces(~us) : ~pos.pieces(us);
    Bitboard attacks = king_attacks(from) & targets;
    while (attacks) {
        Square to = poplsb(attacks);
        uint8_t flags = pos.piece_on(to) != NO_PIECE ? MOVE_CAPTURE : MOVE_NONE;
        list.add(Move(from, to, flags));
    }

    if (captures_only) return;
    if (pos.in_check()) return;  // cannot castle out of check

    CastlingRights cr = pos.castling_rights();
    Bitboard occ = pos.pieces();

    auto path_clear = [&](Square a, Square b) {
        return (between_bb(a, b) & occ) == 0;
    };

    if (us == WHITE) {
        if ((cr & WHITE_OO) && path_clear(E1, H1) &&
            !pos.is_square_attacked(F1, BLACK) &&
            !pos.is_square_attacked(G1, BLACK)) {
            list.add(Move(E1, G1, MOVE_CASTLING));
        }
        if ((cr & WHITE_OOO) && path_clear(E1, A1) &&
            !pos.is_square_attacked(D1, BLACK) &&
            !pos.is_square_attacked(C1, BLACK)) {
            list.add(Move(E1, C1, MOVE_CASTLING));
        }
    } else {
        if ((cr & BLACK_OO) && path_clear(E8, H8) &&
            !pos.is_square_attacked(F8, WHITE) &&
            !pos.is_square_attacked(G8, WHITE)) {
            list.add(Move(E8, G8, MOVE_CASTLING));
        }
        if ((cr & BLACK_OOO) && path_clear(E8, A8) &&
            !pos.is_square_attacked(D8, WHITE) &&
            !pos.is_square_attacked(C8, WHITE)) {
            list.add(Move(E8, C8, MOVE_CASTLING));
        }
    }
}

bool is_legal(Position& pos, Move m) {
    Color us = pos.side_to_move();
    const PieceType pt = type_of(pos.piece_on(m.from));
    const Square ksq = pos.king_square(us);

    // Fast accept: not in check, non-king, non-EP, and cannot be pinned
    // (not on a ray with the king — knights never pinned by geometry of line_bb).
    if (pt != KING && !m.is_en_passant() && !m.is_castle() && !pos.in_check()) {
        if (!line_bb(ksq, m.from)) return true;
        // On a ray with king: only illegal if pinned and leaving the ray.
        if ((between_bb(ksq, m.from) & pos.pieces()) != 0) return true;  // blocked → not pinned
        // Possibly pinned — fall through to make/unmake
    }

    pos.make_move(m);
    const bool ok = !pos.in_check(us);
    pos.unmake_move();
    return ok;
}

void generate_all(Position& pos, MoveList& list, bool captures_only) {
    init_attacks();
    MoveList raw;
    gen_pawn_moves(pos, raw, captures_only);
    gen_knight_moves(pos, raw, captures_only);
    gen_piece_moves(pos, raw, BISHOP, bishop_attacks, captures_only);
    gen_piece_moves(pos, raw, ROOK, rook_attacks, captures_only);
    gen_piece_moves(pos, raw, QUEEN, queen_attacks, captures_only);
    gen_king_moves(pos, raw, captures_only);

    list.clear();
    for (int i = 0; i < raw.count; ++i) {
        if (is_legal(pos, raw.moves[i]))
            list.add(raw.moves[i]);
    }
}

}  // namespace

void generate_moves(Position& pos, MoveList& list) {
    generate_all(pos, list, false);
}

void generate_captures(Position& pos, MoveList& list) {
    generate_all(pos, list, true);
}

namespace {

constexpr int SEE_VAL[6] = {100, 300, 300, 500, 900, 20000};

PieceType min_attacker(const Position& pos, Bitboard my_att, Bitboard& from_bb) {
    for (int pt = PAWN; pt <= KING; ++pt) {
        Bitboard bb = my_att & pos.pieces(PieceType(pt));
        if (bb) {
            from_bb = bb & -bb;
            return PieceType(pt);
        }
    }
    from_bb = 0;
    return NO_PIECE_TYPE;
}

}  // namespace

int see(const Position& pos, Move m) {
    if (m.is_castle()) return 0;

    const Square from = m.from;
    const Square to = m.to;
    Color stm = pos.side_to_move();

    int gain[32];
    int d = 0;

    Piece captured = pos.piece_on(to);
    if (m.is_en_passant()) captured = make_piece(~stm, PAWN);

    gain[0] = (captured == NO_PIECE) ? 0 : SEE_VAL[type_of(captured)];

    PieceType attacker = type_of(pos.piece_on(from));
    if (m.is_promotion()) {
        gain[0] += SEE_VAL[m.promo] - SEE_VAL[PAWN];
        attacker = m.promo;
    }

    Bitboard occ = pos.pieces() ^ square_bb(from);
    if (m.is_en_passant()) {
        const Square cap_sq = to + (stm == WHITE ? SOUTH : NORTH);
        occ ^= square_bb(cap_sq);
    } else if (captured != NO_PIECE) {
        // Remove victim so x-rays through the capture square are discovered.
        occ ^= square_bb(to);
    }

    Bitboard attackers = pos.attackers_to(to, occ);
    stm = ~stm;

    while (true) {
        Bitboard my_att = attackers & pos.pieces(stm) & occ;
        if (!my_att) break;

        Bitboard from_bb = 0;
        PieceType pt = min_attacker(pos, my_att, from_bb);
        if (!from_bb) break;

        ++d;
        gain[d] = SEE_VAL[attacker] - gain[d - 1];
        if (std::max(-gain[d - 1], gain[d]) < 0) break;

        occ ^= from_bb;
        attacker = pt;

        // X-ray discoveries through the vacated square
        attackers |= bishop_attacks(to, occ) & (pos.pieces(BISHOP) | pos.pieces(QUEEN));
        attackers |= rook_attacks(to, occ) & (pos.pieces(ROOK) | pos.pieces(QUEEN));
        attackers &= occ;
        stm = ~stm;
        if (d >= 31) break;
    }

    while (--d >= 0)
        gain[d] = -std::max(-gain[d], gain[d + 1]);

    return gain[0];
}

}  // namespace ce
