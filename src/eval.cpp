#include "eval.hpp"

#include "bitboard.hpp"
#include "movegen.hpp"
#include "nnue.hpp"

#include <algorithm>

namespace ce {
namespace {

// PeSTO (CPW / public-domain PST tables) as the static eval backbone.
// Positional extras (dev / king safety / space) are optional — they inflated
// static scores vs Stockfish. Hang terms stay eval-side when opp-to-move only;
// search.cpp handles move pruning / soft root penalties (no double-count).
constexpr bool USE_MINIMAL_POS_EVAL = false;

constexpr int PHASE_MG = 24;
constexpr int PIECE_PHASE[6] = {0, 1, 1, 2, 4, 0};

// PeSTO material (mg / eg)
constexpr int MAT_MG[6] = {82, 337, 365, 477, 1025, 0};
constexpr int MAT_EG[6] = {94, 281, 297, 512, 936, 0};

// PeSTO piece-square tables (White's perspective, A1 = index 0 / bottom-left).
// Source: PeSTO / CPW classical values.
constexpr int PST_MG[6][64] = {
    // Pawn
    {
          0,   0,   0,   0,   0,   0,   0,   0,
         98, 134,  61,  95,  68, 126,  34, -11,
         -6,   7,  26,  31,  65,  56,  25, -20,
        -14,  13,   6,  21,  23,  12,  17, -23,
        -27,  -2,  -5,  12,  17,   6,  10, -25,
        -26,  -4,  -4, -10,   3,   3,  33, -12,
        -35,  -1, -20, -23, -15,  24,  38, -22,
          0,   0,   0,   0,   0,   0,   0,   0
    },
    // Knight
    {
        -167, -89, -34, -49,  61, -97, -15, -107,
         -73, -41,  72,  36,  23,  62,   7,  -17,
         -47,  60,  37,  65,  84, 129,  73,   44,
          -9,  17,  19,  53,  37,  69,  18,   22,
         -13,   4,  16,  13,  28,  19,  21,   -8,
         -23,  -9,  12,  10,  19,  17,  25,  -16,
         -29, -53, -12,  -3,  -1,  18, -14,  -19,
        -105, -21, -58, -33, -17, -28, -19,  -23
    },
    // Bishop
    {
        -29,   4, -82, -37, -25, -42,   7,  -8,
        -26,  16, -18, -13,  30,  59,  18, -47,
        -16,  37,  43,  40,  35,  50,  37,  -2,
         -4,   5,  19,  50,  37,  37,   7,  -2,
         -6,  13,  13,  26,  34,  12,  10,   4,
          0,  15,  15,  15,  14,  27,  18,  10,
          4,  15,  16,   0,   7,  21,  33,   1,
        -33,  -3, -14, -21, -13, -12, -39, -21
    },
    // Rook
    {
         32,  42,  32,  51,  63,   9,  31,  43,
         27,  32,  58,  62,  80,  67,  26,  44,
         -5,  19,  26,  36,  17,  45,  61,  16,
        -24, -11,   7,  26,  24,  35,  -8, -20,
        -36, -26, -12,  -1,   9,  -7,   6, -23,
        -45, -25, -16, -17,   3,   0,  -5, -33,
        -44, -16, -20,  -9,  -1,  11,  -6, -71,
        -19, -13,   1,  17,  16,   7, -37, -26
    },
    // Queen
    {
        -28,   0,  29,  12,  59,  44,  43,  45,
        -24, -39,  -5,   1, -16,  57,  28,  54,
        -13, -17,   7,   8,  29,  56,  47,  57,
        -27, -27, -16, -16,  -1,  17,  -2,   1,
         -9, -26,  -9, -10,  -2,  -4,   3,  -3,
        -14,   2, -11,  -2,  -5,   2,  14,   5,
        -35,  -8,  11,   2,   8,  15,  -3,   1,
         -1, -18,  -9,  10, -15, -25, -31, -50
    },
    // King
    {
        -65,  23,  16, -15, -56, -34,   2,  13,
         29,  -1, -20,  -7,  -8,  -4, -38, -29,
         -9,  24,   2, -16, -20,   6,  22, -22,
        -17, -20, -12, -27, -30, -25, -14, -36,
        -49,  -1, -27, -39, -46, -44, -33, -51,
        -14, -14, -22, -46, -44, -30, -15, -27,
          1,   7,  -8, -64, -43, -16,   9,   8,
        -15,  36,  12, -54,   8, -28,  24,  14
    }
};

constexpr int PST_EG[6][64] = {
    // Pawn
    {
          0,   0,   0,   0,   0,   0,   0,   0,
        178, 173, 158, 134, 147, 132, 165, 187,
         94, 100,  85,  67,  56,  53,  82,  84,
         32,  24,  13,   5,  -2,   4,  17,  17,
         13,   9,  -3,  -7,  -7,  -8,   3,  -1,
          4,   7,  -6,   1,   0,  -5,  -1,  -8,
         13,   8,   8,  10,  13,   0,   2,  -7,
          0,   0,   0,   0,   0,   0,   0,   0
    },
    // Knight
    {
        -58, -38, -13, -28, -31, -27, -63, -99,
        -25,  -8, -25,  -2,  -9, -25, -24, -52,
        -24, -20,  10,   9,  -1,  -9, -19, -41,
        -17,   3,  22,  22,  22,  11,   8, -18,
        -18,  -6,  16,  25,  16,  17,   4, -18,
        -23,  -3,  -1,  15,  10,  -3, -20, -22,
        -42, -20, -10,  -5,  -2, -20, -23, -44,
        -29, -51, -23, -15, -22, -18, -50, -64
    },
    // Bishop
    {
        -14, -21, -11,  -8,  -7,  -9, -17, -24,
         -8,  -4,   7, -12,  -3, -13,  -4, -14,
          2,  -8,   0,  -1,  -2,   6,   0,   4,
         -3,   9,  12,   9,  14,  10,   3,   2,
         -6,   3,  13,  19,   7,  10,  -3,  -9,
        -12,  -3,   8,  10,  13,   3,  -7, -15,
        -14, -18,  -7,  -1,   4,  -9, -15, -27,
        -23,  -9, -23,  -5,  -9, -16,  -5, -17
    },
    // Rook
    {
         13,  10,  18,  15,  12,  12,   8,   5,
         11,  13,  13,  11,  -3,   3,   8,   3,
          7,   7,   7,   5,   4,  -3,  -5,  -3,
          4,   3,  13,   1,   2,   1,  -1,   2,
          3,   5,   8,   4,  -5,  -6,  -8, -11,
         -4,   0,  -5,  -1,  -7, -12,  -8, -16,
         -6,  -6,   0,   2,  -9,  -9, -11,  -3,
         -9,   2,   3,  -1,  -5, -13,   4, -20
    },
    // Queen
    {
         -9,  22,  22,  27,  27,  19,  10,  20,
        -17,  20,  32,  41,  58,  25,  30,   0,
        -20,   6,   9,  49,  47,  35,  19,   9,
          3,  22,  24,  45,  57,  40,  57,  36,
        -18,  28,  19,  47,  31,  34,  39,  23,
        -16, -27,  15,   6,   9,  17,  10,   5,
        -22, -23, -30, -16, -16, -23, -36, -32,
        -33, -28, -22, -43,  -5, -32, -20, -41
    },
    // King
    {
        -74, -35, -18, -18, -11,  15,   4, -17,
        -12,  17,  14,  17,  17,  38,  23,  11,
         10,  17,  23,  15,  20,  45,  44,  13,
         -8,  22,  24,  27,  26,  33,  26,   3,
        -18,  -4,  21,  24,  27,  23,   9, -11,
        -19,  -3,  11,  21,  23,  16,   7,  -9,
        -27, -11,   4,  13,  14,   4,  -5, -17,
        -53, -34, -21, -11, -28, -14, -24, -43
    }
};

constexpr int PASSED_MG[8] = {0, 5, 10, 20, 35, 60, 100, 0};
constexpr int PASSED_EG[8] = {0, 15, 30, 50, 80, 130, 210, 0};

constexpr int ISOLATED_MG = -8;
constexpr int ISOLATED_EG = -16;
constexpr int DOUBLED_MG = -8;
constexpr int DOUBLED_EG = -16;
constexpr int BACKWARD_MG = -6;
constexpr int BACKWARD_EG = -10;
constexpr int BISHOP_PAIR_MG = 28;
constexpr int BISHOP_PAIR_EG = 45;

constexpr int ROOK_OPEN_MG = 20;
constexpr int ROOK_OPEN_EG = 12;
constexpr int ROOK_SEMI_MG = 10;
constexpr int ROOK_SEMI_EG = 6;
constexpr int ROOK_7TH_MG = 25;
constexpr int ROOK_7TH_EG = 40;
constexpr int ROOK_BEHIND_PASSER_MG = 12;
constexpr int ROOK_BEHIND_PASSER_EG = 28;

constexpr int CASTLING_OO = 16;
constexpr int CASTLING_OOO = 10;
constexpr int TEMPO_MG = 12;

// Tiered mobility (CPW-style; values scaled for NetMate).
constexpr int KNIGHT_MOB_MG[9] = {-30, -20, -10, -2, 4, 10, 16, 20, 24};
constexpr int KNIGHT_MOB_EG[9] = {-25, -15, -8, -2, 3, 8, 12, 15, 18};
constexpr int BISHOP_MOB_MG[14] = {-20, -10, -5, 0, 4, 8, 11, 13, 15, 17, 19, 22, 25, 30};
constexpr int BISHOP_MOB_EG[14] = {-18, -8, -4, 0, 3, 6, 8, 10, 11, 12, 14, 16, 18, 22};
constexpr int ROOK_MOB_MG[15] = {-25, -12, -5, 2, 6, 9, 12, 14, 16, 18, 19, 21, 22, 24, 30};
constexpr int ROOK_MOB_EG[15] = {-20, -10, -4, 2, 5, 7, 9, 11, 12, 13, 14, 15, 16, 17, 22};
constexpr int QUEEN_MOB_MG[28] = {
    -20, -10, -5, -2, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23
};
constexpr int QUEEN_MOB_EG[28] = {
    -18, -9, -4, -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23
};

inline void mob_bonus(const int* mg_tbl, const int* eg_tbl, int mob, int max_idx, int& mg,
                      int& eg) {
    const int i = std::min(mob, max_idx);
    mg += mg_tbl[i];
    eg += eg_tbl[i];
}

// Center squares for space / control
constexpr Bitboard CENTER4 = square_bb(D4) | square_bb(E4) | square_bb(D5) | square_bb(E5);
constexpr Bitboard CENTER16 =
    CENTER4 | square_bb(C3) | square_bb(D3) | square_bb(E3) | square_bb(F3) |
    square_bb(C4) | square_bb(F4) | square_bb(C5) | square_bb(F5) |
    square_bb(C6) | square_bb(D6) | square_bb(E6) | square_bb(F6);

inline int chebyshev(Square a, Square b) {
    return std::max(std::abs(int(file_of(a)) - int(file_of(b))),
                    std::abs(int(rank_of(a)) - int(rank_of(b))));
}

inline int manhattan(Square a, Square b) {
    return std::abs(int(file_of(a)) - int(file_of(b))) +
           std::abs(int(rank_of(a)) - int(rank_of(b)));
}

inline Square flip_sq(Square s) { return Square(int(s) ^ 56); }

inline int taper(int mg, int eg, int phase) {
    return (mg * phase + eg * (PHASE_MG - phase)) / PHASE_MG;
}

inline Bitboard adjacent_files(File f) {
    Bitboard bb = 0;
    if (f > FILE_A) bb |= file_bb(File(int(f) - 1));
    if (f < FILE_H) bb |= file_bb(File(int(f) + 1));
    return bb;
}

inline bool is_passed(Square sq, Color us, Bitboard their_pawns) {
    const File f = file_of(sq);
    const Rank r = rank_of(sq);
    Bitboard front = 0;
    if (us == WHITE) {
        for (int rr = int(r) + 1; rr <= RANK_8; ++rr) front |= rank_bb(Rank(rr));
    } else {
        for (int rr = int(r) - 1; rr >= RANK_1; --rr) front |= rank_bb(Rank(rr));
    }
    return ((file_bb(f) | adjacent_files(f)) & front & their_pawns) == 0;
}

inline bool pawn_supported(Square sq, Color us, Bitboard our_pawns) {
    const Bitboard defenders = (us == WHITE)
        ? (shift_sw(square_bb(sq)) | shift_se(square_bb(sq)))
        : (shift_nw(square_bb(sq)) | shift_ne(square_bb(sq)));
    return (defenders & our_pawns) != 0;
}

inline int king_edge_dist(Square ks) {
    const int f = int(file_of(ks));
    const int r = int(rank_of(ks));
    const int df = std::min(f, 7 - f);
    const int dr = std::min(r, 7 - r);
    return df + dr;  // 0 = corner, 7 = center
}

inline int pawn_shield_penalty(const Position& pos, Color us) {
    const Square ks = pos.king_square(us);
    const int kf = int(file_of(ks));
    const int kr = int(rank_of(ks));
    const Bitboard our_pawns = pos.pieces(us, PAWN);
    int penalty = 0;

    // Only relevant when king is on back ranks (castled / uncastled)
    if (us == WHITE && kr > 1) return 0;
    if (us == BLACK && kr < 6) return 0;

    for (int df = -1; df <= 1; ++df) {
        const int f = kf + df;
        if (f < 0 || f > 7) continue;
        const int shield_rank = (us == WHITE) ? kr + 1 : kr - 1;
        if (shield_rank < 0 || shield_rank > 7) {
            penalty += 22;
            continue;
        }
        const Square shield = make_square(File(f), Rank(shield_rank));
        if (!test_bit(our_pawns, shield)) {
            penalty += 18;
            const int r2 = (us == WHITE) ? shield_rank + 1 : shield_rank - 1;
            if (r2 >= 0 && r2 <= 7) {
                const Square s2 = make_square(File(f), Rank(r2));
                if (!test_bit(our_pawns, s2)) penalty += 12;
            }
        }
    }
    // Open files near king
    for (int df = -1; df <= 1; ++df) {
        const int f = kf + df;
        if (f < 0 || f > 7) continue;
        if ((our_pawns & file_bb(File(f))) == 0) penalty += 10;
    }
    return penalty;
}

// Tropism + attack-unit king safety (cheap: no sliding attack generation).
inline int king_safety_penalty(const Position& pos, Color us) {
    const Color them = ~us;
    const Square ks = pos.king_square(us);
    const Bitboard ring = king_attacks(ks);
    int units = 0;
    int tropism = 0;

    auto add_piece = [&](Bitboard bb, int unit_w, int trop_w) {
        while (bb) {
            const Square s = poplsb(bb);
            const int d = chebyshev(s, ks);
            if (d <= 2) {
                units += unit_w;
                if (d <= 1) units += 1;
            }
            tropism += std::max(0, 5 - d) * trop_w;
        }
    };
    add_piece(pos.pieces(them, KNIGHT), 2, 3);
    add_piece(pos.pieces(them, BISHOP), 2, 2);
    add_piece(pos.pieces(them, ROOK), 3, 4);
    add_piece(pos.pieces(them, QUEEN), 5, 5);
    units += popcount(pos.pieces(them, PAWN) & ring);

    if (units <= 1) return tropism / 3;

    // Cap so king safety cannot swamp a hanging piece / exchange.
    static constexpr int WEIGHT[16] = {
        0, 0, 8, 18, 32, 48, 68, 90, 115, 140, 165, 190, 210, 230, 245, 260
    };
    return std::min(120, WEIGHT[std::min(units, 15)] + tropism / 4);
}

inline int mobility_count(Bitboard attacks, Bitboard own) {
    return popcount(attacks & ~own);
}

// Hanging / under-defended material (centipawns). Large enough to dominate
// quiet development bonuses so search prefers saving / taking hanging pieces.
constexpr int HANG_MG[6] = {130, 400, 410, 620, 1150, 0};
constexpr int HANG_EG[6] = {150, 360, 370, 650, 980, 0};

inline void threat_terms(const Position& pos, Color us, int& mg, int& eg) {
    const Color them = ~us;
    const Bitboard our_pawn_atts = pawn_attacks_bb(us, pos.pieces(us, PAWN));
    const Bitboard occ = pos.pieces();
    const bool stm = pos.side_to_move() == us;

    // Our pawns attacking their pieces (safe one-sided term; both colors are scored).
    Bitboard hit = our_pawn_atts & (pos.pieces(them, KNIGHT) | pos.pieces(them, BISHOP) |
                                    pos.pieces(them, ROOK) | pos.pieces(them, QUEEN));
    while (hit) {
        const Square sq = poplsb(hit);
        switch (type_of(pos.piece_on(sq))) {
            case KNIGHT: case BISHOP: mg += 28; eg += 18; break;
            case ROOK: mg += 45; eg += 32; break;
            case QUEEN: mg += 60; eg += 42; break;
            default: break;
        }
    }

    // Do NOT also add "enemy hanging we can take" here — that double-counts with the
    // opponent's own-hanging terms below and makes "NxB, piece still on board" look
    // like we are ahead before the recapture. Qsearch / MVV captures realize takes.

    // Our hanging material. Full cost only when opponent to move (they can take now).
    // When we are to move: small urgency only (qsearch cannot play quiet saves).
    Bitboard ours = pos.pieces(us) & ~pos.pieces(us, KING);
    while (ours) {
        const Square sq = poplsb(ours);
        const PieceType pt = type_of(pos.piece_on(sq));
        const Bitboard enemy_atts = pos.attackers_to(sq, occ) & pos.pieces(them);
        if (!enemy_atts) continue;
        const Bitboard our_defs = pos.attackers_to(sq, occ) & pos.pieces(us);
        const int n_enemy = popcount(enemy_atts);
        const int n_our = popcount(our_defs);

        const bool pawn_beats = pt > PAWN && (enemy_atts & pos.pieces(them, PAWN)) &&
                                !(our_defs & pos.pieces(us, PAWN));
        const bool cheap_beats_rook =
            pt >= ROOK &&
            (enemy_atts & (pos.pieces(them, PAWN) | pos.pieces(them, KNIGHT) |
                           pos.pieces(them, BISHOP)));
        const bool cheap_beats_queen =
            pt == QUEEN &&
            (enemy_atts & (pos.pieces(them, PAWN) | pos.pieces(them, KNIGHT) |
                           pos.pieces(them, BISHOP) | pos.pieces(them, ROOK)));

        if (n_our == 0 || pawn_beats || cheap_beats_rook || cheap_beats_queen) {
            int bmg;
            int beg;
            if (!stm) {
                // Opp to move: material still counts this piece, so hang ≈ piece
                // value (not 1.25x) — otherwise "I took B, your N hangs" looks like
                // we are up a full piece before recapturing.
                bmg = HANG_MG[pt];
                beg = HANG_EG[pt];
                if (pawn_beats) {
                    bmg += 30;
                    beg += 15;
                }
            } else {
                bmg = pt >= ROOK ? 70 : (pt == PAWN ? 25 : 45);
                beg = pt >= ROOK ? 50 : (pt == PAWN ? 20 : 35);
            }
            if (pt == PAWN && (square_bb(sq) & CENTER4)) {
                bmg += stm ? 15 : 40;
                beg += 10;
            }
            mg -= bmg;
            eg -= beg;
        } else if (n_enemy > n_our + 1) {
            // Two+ extra attackers: meaningful pressure (not routine 2v1 on a pawn-defended minor).
            const int scale = stm ? 8 : 18;
            mg -= HANG_MG[pt] * scale / 100;
            eg -= HANG_EG[pt] * scale / 100;
        } else if (n_enemy > n_our) {
            // Single extra attacker (Q+N vs pawn): small nudge only — was 35% and
            // inflated equal positions by ~140cp (Nd5 2v1 with ...e6).
            const int scale = stm ? 4 : 8;
            mg -= HANG_MG[pt] * scale / 100;
            eg -= HANG_EG[pt] * scale / 100;
        }
    }
}

inline int space_score(const Position& pos, Color us) {
    // Safe pawn advances / occupation of center — discourage aimless wing shuffles.
    const Bitboard our_pawns = pos.pieces(us, PAWN);
    const Bitboard their_pawns = pos.pieces(~us, PAWN);
    Bitboard zone = CENTER16;
    if (us == WHITE) zone &= (Rank2BB | Rank3BB | Rank4BB | Rank5BB);
    else zone &= (Rank7BB | Rank6BB | Rank5BB | Rank4BB);

    int score = 0;
    score += popcount(our_pawns & CENTER4) * 5;
    score += popcount(our_pawns & zone) * 2;
    const Bitboard minors = pos.pieces(us, KNIGHT) | pos.pieces(us, BISHOP);
    score += popcount(minors & CENTER4) * 3;
    score += popcount(minors & CENTER16) * 1;
    score -= popcount(their_pawns & CENTER4) * 3;
    return score;
}

void eval_side(const Position& pos, Color us, int& mg, int& eg, int& phase,
               Bitboard& our_passers) {
    const Color them = ~us;
    const Bitboard own = pos.pieces(us);
    const Bitboard occ = pos.pieces();
    const Bitboard our_pawns = pos.pieces(us, PAWN);
    const Bitboard their_pawns = pos.pieces(them, PAWN);
    our_passers = 0;

    for (int pti = PAWN; pti <= KING; ++pti) {
        const PieceType pt = PieceType(pti);
        Bitboard bb = pos.pieces(us, pt);
        const int count = popcount(bb);
        if (pt != KING && pt != PAWN) phase += PIECE_PHASE[pti] * count;

        if (pt == BISHOP && count >= 2) {
            mg += BISHOP_PAIR_MG;
            eg += BISHOP_PAIR_EG;
        }

        while (bb) {
            const Square sq = poplsb(bb);
            const Square pst_sq = (us == WHITE) ? sq : flip_sq(sq);

            mg += MAT_MG[pti] + PST_MG[pti][pst_sq];
            eg += MAT_EG[pti] + PST_EG[pti][pst_sq];

            if (pt == PAWN) {
                const File f = file_of(sq);
                if (popcount(our_pawns & file_bb(f)) > 1) {
                    mg += DOUBLED_MG;
                    eg += DOUBLED_EG;
                }
                if ((our_pawns & adjacent_files(f)) == 0) {
                    mg += ISOLATED_MG;
                    eg += ISOLATED_EG;
                }
                // Backward: no friendly pawn behind on adjacent files that can catch up
                {
                    Bitboard behind_support = 0;
                    if (us == WHITE) {
                        for (int rr = int(rank_of(sq)) - 1; rr >= 0; --rr)
                            behind_support |= rank_bb(Rank(rr));
                    } else {
                        for (int rr = int(rank_of(sq)) + 1; rr <= 7; ++rr)
                            behind_support |= rank_bb(Rank(rr));
                    }
                    if ((our_pawns & adjacent_files(f) & behind_support) == 0 &&
                        !pawn_supported(sq, us, our_pawns)) {
                        // Also stop-square attacked by enemy pawn
                        const Square stop = (us == WHITE) ? Square(int(sq) + 8) : Square(int(sq) - 8);
                        if (valid_sq(stop) && (pawn_attacks(us, stop) & their_pawns)) {
                            mg += BACKWARD_MG;
                            eg += BACKWARD_EG;
                        }
                    }
                }
                if (is_passed(sq, us, their_pawns)) {
                    our_passers |= square_bb(sq);
                    const int rr = (us == WHITE) ? int(rank_of(sq)) : (7 - int(rank_of(sq)));
                    int pm = PASSED_MG[rr];
                    int pe = PASSED_EG[rr];
                    if (pawn_supported(sq, us, our_pawns)) {
                        pm += 10;
                        pe += 20;
                    }
                    const Square our_k = pos.king_square(us);
                    const Square their_k = pos.king_square(them);
                    pe += (5 - std::min(5, chebyshev(our_k, sq))) * 10;
                    pe -= (5 - std::min(5, chebyshev(their_k, sq))) * 12;
                    // Free path on file
                    Bitboard ahead = 0;
                    if (us == WHITE) {
                        for (int r = int(rank_of(sq)) + 1; r <= 7; ++r)
                            ahead |= square_bb(make_square(f, Rank(r)));
                    } else {
                        for (int r = int(rank_of(sq)) - 1; r >= 0; --r)
                            ahead |= square_bb(make_square(f, Rank(r)));
                    }
                    if ((ahead & occ) == 0) {
                        pm += 6;
                        pe += 16 + rr * 5;
                    }
                    mg += pm;
                    eg += pe;
                }
            } else if (pt == KNIGHT) {
                const int mob = mobility_count(knight_attacks(sq), own);
                mob_bonus(KNIGHT_MOB_MG, KNIGHT_MOB_EG, mob, 8, mg, eg);
                const Rank r = rank_of(sq);
                const bool on_enemy = (us == WHITE) ? (r >= RANK_5) : (r <= RANK_4);
                if (on_enemy && pawn_supported(sq, us, our_pawns)) {
                    Bitboard can_attack = (us == WHITE)
                        ? (shift_se(square_bb(sq)) | shift_sw(square_bb(sq)))
                        : (shift_ne(square_bb(sq)) | shift_nw(square_bb(sq)));
                    if ((can_attack & their_pawns) == 0) {
                        mg += 22;
                        eg += 16;
                    }
                }
            } else if (pt == BISHOP) {
                const int mob = mobility_count(bishop_attacks(sq, occ), own);
                mob_bonus(BISHOP_MOB_MG, BISHOP_MOB_EG, mob, 13, mg, eg);
            } else if (pt == ROOK) {
                const int mob = mobility_count(rook_attacks(sq, occ), own);
                mob_bonus(ROOK_MOB_MG, ROOK_MOB_EG, mob, 14, mg, eg);

                const File f = file_of(sq);
                const Bitboard file = file_bb(f);
                const bool our_on_file = (our_pawns & file) != 0;
                const bool their_on_file = (their_pawns & file) != 0;
                if (!our_on_file && !their_on_file) {
                    mg += ROOK_OPEN_MG;
                    eg += ROOK_OPEN_EG;
                } else if (!our_on_file && their_on_file) {
                    mg += ROOK_SEMI_MG;
                    eg += ROOK_SEMI_EG;
                }
                const Rank rr = rank_of(sq);
                if ((us == WHITE && rr == RANK_7) || (us == BLACK && rr == RANK_2)) {
                    mg += ROOK_7TH_MG;
                    eg += ROOK_7TH_EG;
                    if (pos.pieces(them, KING) &
                        ((us == WHITE) ? Rank8BB : Rank1BB)) {
                        mg += 10;
                        eg += 16;
                    }
                }
            } else if (pt == QUEEN) {
                const int mob = mobility_count(queen_attacks(sq, occ), own);
                mob_bonus(QUEEN_MOB_MG, QUEEN_MOB_EG, mob, 27, mg, eg);
            }
        }
    }

    // Rook behind our passed pawns
    Bitboard pass = our_passers;
    while (pass) {
        const Square ps = poplsb(pass);
        const File f = file_of(ps);
        Bitboard rooks = pos.pieces(us, ROOK) & file_bb(f);
        while (rooks) {
            const Square rs = poplsb(rooks);
            const bool behind = (us == WHITE) ? (rank_of(rs) < rank_of(ps))
                                              : (rank_of(rs) > rank_of(ps));
            if (behind) {
                mg += ROOK_BEHIND_PASSER_MG;
                eg += ROOK_BEHIND_PASSER_EG;
            }
        }
    }

    if (!USE_MINIMAL_POS_EVAL) {
        const CastlingRights cr = pos.castling_rights();
        if (us == WHITE) {
            if (cr & WHITE_OO) mg += CASTLING_OO;
            if (cr & WHITE_OOO) mg += CASTLING_OOO;
        } else {
            if (cr & BLACK_OO) mg += CASTLING_OO;
            if (cr & BLACK_OOO) mg += CASTLING_OOO;
        }

        const int shield = pawn_shield_penalty(pos, us);
        const int safety = king_safety_penalty(pos, us);
        mg -= shield + safety;
        eg -= shield / 5;

        mg += space_score(pos, us);

        if (phase >= 18) {
            if (us == WHITE) {
                if (pos.piece_on(B1) == W_KNIGHT) mg -= 12;
                if (pos.piece_on(G1) == W_KNIGHT) mg -= 12;
                if (pos.piece_on(C1) == W_BISHOP) mg -= 8;
                if (pos.piece_on(F1) == W_BISHOP) mg -= 8;
                Bitboard qbb = pos.pieces(WHITE, QUEEN);
                if (qbb) {
                    const Square qs = lsb(qbb);
                    // Don't punish attacking queens (Scholar / battery) — PeSTO PST enough.
                    if (rank_of(qs) >= RANK_4 &&
                        !(queen_attacks(qs, occ) & pos.pieces(BLACK, KING)))
                        mg -= 14;
                }
                const Square ks = pos.king_square(WHITE);
                if (ks == G1 || ks == C1) mg += 28;
                else if (ks == E1) mg -= 10;
                else if (rank_of(ks) >= RANK_2 && file_of(ks) >= FILE_D &&
                         file_of(ks) <= FILE_E)
                    mg -= 20;
                if (pos.piece_on(C3) == W_KNIGHT) mg += 8;
                if (pos.piece_on(F3) == W_KNIGHT) mg += 5;
                if (pos.piece_on(D2) == W_KNIGHT) mg -= 10;
                if (pos.piece_on(E2) == W_KNIGHT) mg -= 8;
                if (pos.piece_on(C3) == W_PAWN) mg += 5;
            } else {
                if (pos.piece_on(B8) == B_KNIGHT) mg -= 12;
                if (pos.piece_on(G8) == B_KNIGHT) mg -= 12;
                if (pos.piece_on(C8) == B_BISHOP) mg -= 8;
                if (pos.piece_on(F8) == B_BISHOP) mg -= 8;
                Bitboard qbb = pos.pieces(BLACK, QUEEN);
                if (qbb) {
                    const Square qs = lsb(qbb);
                    if (rank_of(qs) <= RANK_5 &&
                        !(queen_attacks(qs, occ) & pos.pieces(WHITE, KING)))
                        mg -= 14;
                }
                const Square ks = pos.king_square(BLACK);
                if (ks == G8 || ks == C8) mg += 28;
                else if (ks == E8) mg -= 10;
                else if (rank_of(ks) <= RANK_7 && file_of(ks) >= FILE_D &&
                         file_of(ks) <= FILE_E)
                    mg -= 20;
                if (pos.piece_on(C6) == B_KNIGHT) mg += 8;
                if (pos.piece_on(F6) == B_KNIGHT) mg += 5;
                if (pos.piece_on(D7) == B_KNIGHT) mg -= 10;
                if (pos.piece_on(E7) == B_KNIGHT) mg -= 8;
                if (pos.piece_on(C6) == B_PAWN) mg += 5;
            }
        }
    }
}

int non_pawn_material(const Position& pos, Color c) {
    return popcount(pos.pieces(c, KNIGHT)) * MAT_EG[KNIGHT] +
           popcount(pos.pieces(c, BISHOP)) * MAT_EG[BISHOP] +
           popcount(pos.pieces(c, ROOK)) * MAT_EG[ROOK] +
           popcount(pos.pieces(c, QUEEN)) * MAT_EG[QUEEN];
}

int mop_up(const Position& pos, Color strong, Color weak) {
    // Drive weak king to edge; approach with our king.
    const Square wk = pos.king_square(weak);
    const Square sk = pos.king_square(strong);
    int score = 0;
    score += (7 - king_edge_dist(wk)) * 18;
    score += (14 - manhattan(sk, wk)) * 8;
    return score;
}

int scale_endgame(const Position& pos, int eg_score) {
    // eg_score is white-relative.
    const int w_npm = non_pawn_material(pos, WHITE);
    const int b_npm = non_pawn_material(pos, BLACK);
    const int w_pawns = popcount(pos.pieces(WHITE, PAWN));
    const int b_pawns = popcount(pos.pieces(BLACK, PAWN));

    // Mop-up: piece(s) vs lone king
    if (b_npm == 0 && b_pawns == 0 && w_npm > 0) {
        return eg_score + mop_up(pos, WHITE, BLACK) + 50;
    }
    if (w_npm == 0 && w_pawns == 0 && b_npm > 0) {
        return eg_score - mop_up(pos, BLACK, WHITE) - 50;
    }

    // KPK-ish: only kings + exactly one pawn → drawish scaling when defending king is well placed
    if (w_npm == 0 && b_npm == 0) {
        if (w_pawns + b_pawns == 1) {
            const Color strong = w_pawns ? WHITE : BLACK;
            const Color weak = ~strong;
            const Square pawn = lsb(pos.pieces(strong, PAWN));
            const Square wk = pos.king_square(weak);
            const Square sk = pos.king_square(strong);
            const int promo_rank = (strong == WHITE) ? 7 : 0;
            const Square promo = make_square(file_of(pawn), Rank(promo_rank));
            // If defending king is in front of pawn and close to promotion path, scale down
            const bool block = (file_of(wk) == file_of(pawn)) &&
                               ((strong == WHITE) ? rank_of(wk) > rank_of(pawn)
                                                  : rank_of(wk) < rank_of(pawn));
            const int dist_promo = chebyshev(wk, promo);
            if (block && dist_promo <= 2 && chebyshev(sk, pawn) >= chebyshev(wk, pawn)) {
                return eg_score / 4;
            }
            // Rook pawn often drawish if king can reach corner
            if (file_of(pawn) == FILE_A || file_of(pawn) == FILE_H) {
                const Square corner = (file_of(pawn) == FILE_A)
                    ? ((strong == WHITE) ? A8 : A1)
                    : ((strong == WHITE) ? H8 : H1);
                if (chebyshev(wk, corner) <= 1) return eg_score / 5;
            }
        }
        if (w_pawns + b_pawns == 0) return 0;  // KK
    }

    // Opposite bishops: drawish with few pawns
    if (popcount(pos.pieces(WHITE, BISHOP)) == 1 && popcount(pos.pieces(BLACK, BISHOP)) == 1 &&
        w_npm == MAT_EG[BISHOP] && b_npm == MAT_EG[BISHOP]) {
        const Square wb = lsb(pos.pieces(WHITE, BISHOP));
        const Square bb = lsb(pos.pieces(BLACK, BISHOP));
        const bool opp = ((int(file_of(wb)) + int(rank_of(wb))) & 1) !=
                         ((int(file_of(bb)) + int(rank_of(bb))) & 1);
        if (opp && w_pawns + b_pawns <= 3) return eg_score / 2;
    }

    return eg_score;
}

}  // namespace

int evaluate(const Position& pos) {
    // Prefer NNUE when a network is loaded (Tuna Chess768 MIT weights).
    if (nnue::is_loaded()) {
        const int stm = nnue::evaluate_stm(pos);
        // Pure NNUE — hang overlay at every leaf was too expensive (NPS collapse)
        // and search already hard-skips suicidal hangs.
        return pos.side_to_move() == WHITE ? stm : -stm;
    }

    int w_mg = 0, w_eg = 0, b_mg = 0, b_eg = 0;
    int phase = 0;
    Bitboard w_pass = 0, b_pass = 0;

    eval_side(pos, WHITE, w_mg, w_eg, phase, w_pass);
    eval_side(pos, BLACK, b_mg, b_eg, phase, b_pass);

    threat_terms(pos, WHITE, w_mg, w_eg);
    threat_terms(pos, BLACK, b_mg, b_eg);

    if (pos.side_to_move() == WHITE) w_mg += TEMPO_MG;
    else b_mg += TEMPO_MG;

    phase = std::min(phase, PHASE_MG);
    int mg = w_mg - b_mg;
    int eg = w_eg - b_eg;
    eg = scale_endgame(pos, eg);

    int score = taper(mg, eg, phase);

    // Side-to-move relative? No — white-relative as documented.
    return score;
}

}  // namespace ce
