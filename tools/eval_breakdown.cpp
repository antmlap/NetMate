// One-off eval component breakdown (not linked into ce binary).
#include "board.hpp"
#include "eval.hpp"

#include <iostream>

using namespace ce;

// Mirror eval.cpp threat_terms with per-term accounting.
static void threat_breakdown(const Position& pos, Color us, int& mg, int& eg,
                             int& pawn_hit, int& hang_full, int& hang_under) {
    const Color them = ~us;
    const Bitboard our_pawn_atts = pawn_attacks_bb(us, pos.pieces(us, PAWN));
    const Bitboard occ = pos.pieces();
    const bool stm = pos.side_to_move() == us;

    Bitboard hit = our_pawn_atts & (pos.pieces(them, KNIGHT) | pos.pieces(them, BISHOP) |
                                    pos.pieces(them, ROOK) | pos.pieces(them, QUEEN));
    while (hit) {
        const Square sq = poplsb(hit);
        switch (type_of(pos.piece_on(sq))) {
            case KNIGHT: case BISHOP: pawn_hit += 45; break;
            case ROOK: pawn_hit += 70; break;
            case QUEEN: pawn_hit += 100; break;
            default: break;
        }
    }
    mg += pawn_hit;

    constexpr int HANG_MG[6] = {130, 400, 410, 620, 1150, 0};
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
        const bool cheap_beats_queen = pt == QUEEN &&
            (enemy_atts & (pos.pieces(them, PAWN) | pos.pieces(them, KNIGHT) |
                           pos.pieces(them, BISHOP) | pos.pieces(them, ROOK)));

        if (n_our == 0 || pawn_beats || cheap_beats_rook || cheap_beats_queen) {
            int bmg = HANG_MG[pt];
            if (!stm) {
                if (pawn_beats) bmg += 30;
            } else {
                bmg = pt >= ROOK ? 70 : (pt == PAWN ? 25 : 45);
            }
            hang_full += bmg;
            mg -= bmg;
        } else if (n_enemy > n_our) {
            const int scale = stm ? 15 : 35;
            const int v = HANG_MG[pt] * scale / 100;
            hang_under += v;
            mg -= v;
        }
    }
}

int main() {
    const char* fen =
        "rnb1k2r/1pqpbppp/p3p3/2pnP3/8/2N1BN2/PPP2PPP/R2QKB1R w KQkq - 0 8";
    Position pos;
    pos.set_fen(fen);
    std::cout << "fen: " << fen << "\n";
    std::cout << "total evaluate() = " << evaluate(pos) << "\n\n";

    int wph = 0, whf = 0, whu = 0, bph = 0, bhf = 0, bhu = 0;
    int wmg = 0, weg = 0, bmg = 0, beg = 0;
    int wph2 = wmg, weg2 = weg;
    threat_breakdown(pos, WHITE, wmg, weg, wph, whf, whu);
    threat_breakdown(pos, BLACK, bmg, beg, bph, bhf, bhu);

    std::cout << "WHITE threats: pawn_hit=" << wph << " hang_full=" << whf
              << " hang_under=" << whu << " net_mg=" << wmg << "\n";
    std::cout << "BLACK threats: pawn_hit=" << bph << " hang_full=" << bhf
              << " hang_under=" << bhu << " net_mg=" << bmg << "\n";
    std::cout << "threat mg diff (W-B) = " << (wmg - bmg) << " (before tempo)\n";
    return 0;
}
