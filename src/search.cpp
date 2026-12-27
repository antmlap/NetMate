#include "search.hpp"

#include "book.hpp"
#include "eval.hpp"
#include "movegen.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <sstream>

namespace ce {
namespace {

constexpr int MVV_VAL[6] = {100, 320, 330, 500, 900, 0};
constexpr int LVA_VAL[6] = {1, 3, 3, 5, 9, 0};
constexpr int SEE_FAST[6] = {100, 300, 300, 500, 900, 20000};
constexpr int HISTORY_MAX = 10000;

constexpr int FUTILITY_MARGIN[4] = {0, 120, 220, 350};
constexpr int RFP_MARGIN = 75;
// Keep ply 0–2 fully searched; with NNUE, prune a ply earlier (eval is sharper).
constexpr int SAFE_PRUNE_PLY = 3;

std::int64_t now_ms() {
    using clock = std::chrono::steady_clock;
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               clock::now().time_since_epoch())
        .count();
}

char promo_char(PieceType pt) {
    switch (pt) {
        case QUEEN:  return 'q';
        case ROOK:   return 'r';
        case BISHOP: return 'b';
        case KNIGHT: return 'n';
        default:     return '\0';
    }
}

int lmr_reduction(int depth, int move_count, bool improving) {
    if (depth < 3 || move_count < 3) return 0;
    double r = 0.85 + std::log(double(depth)) * std::log(double(move_count)) / 2.0;
    if (!improving) r += 0.5;
    return std::max(0, std::min(depth - 1, int(r)));
}

bool is_mate_score(int s) {
    return std::abs(s) >= VALUE_MATE - MAX_PLY;
}

Bitboard attacks_from(PieceType pt, Color c, Square s, Bitboard occ) {
    switch (pt) {
        case PAWN:   return pawn_attacks(c, s);
        case KNIGHT: return knight_attacks(s);
        case BISHOP: return bishop_attacks(s, occ);
        case ROOK:   return rook_attacks(s, occ);
        case QUEEN:  return queen_attacks(s, occ);
        case KING:   return king_attacks(s);
        default:     return 0;
    }
}

// True if square is attacked and undefended / under-defended for `us`.
// `pawn_threats`: when true, a non-pawn attacked by an enemy pawn counts as
// hanging even if a friendly pawn "defends" (exf6 gxf6 still drops a piece).
// Use pawn_threats for hang scoring / blunder detection; leave it false for
// prune gates so routine pawn contact does not disable NMP/RFP every node.
bool square_vulnerable(const Position& pos, Square sq, Color us, Bitboard occ,
                       bool pawn_threats = false) {
    const Color them = ~us;
    const Bitboard enemy_atts = pos.attackers_to(sq, occ) & pos.pieces(them);
    if (!enemy_atts) return false;
    const Bitboard our_atts = pos.attackers_to(sq, occ) & pos.pieces(us);
    const int n_enemy = popcount(enemy_atts);
    const int n_our = popcount(our_atts);
    if (n_our == 0 || n_enemy > n_our) return true;

    const PieceType pt = type_of(pos.piece_on(sq));
    if (pt > PAWN) {
        const Bitboard pawn_atts = enemy_atts & pos.pieces(them, PAWN);
        if (pawn_atts) {
            if (pawn_threats) return true;
            const Bitboard pawn_defs = our_atts & pos.pieces(us, PAWN);
            if (!pawn_defs) return true;
        }
    }
    if (pt >= ROOK) {
        const Bitboard cheap =
            enemy_atts & (pos.pieces(them, PAWN) | pos.pieces(them, KNIGHT) |
                          pos.pieces(them, BISHOP));
        if (cheap) return true;
    }
    if (pt == QUEEN) {
        const Bitboard less =
            enemy_atts & (pos.pieces(them, PAWN) | pos.pieces(them, KNIGHT) |
                          pos.pieces(them, BISHOP) | pos.pieces(them, ROOK));
        if (less) return true;
    }
    return false;
}

// True if `us` has attacked material that is undefended or under-defended.
bool has_vulnerable_material(const Position& pos, Color us) {
    const Bitboard occ = pos.pieces();
    Bitboard bb = pos.pieces(us) & ~pos.pieces(us, KING);
    while (bb) {
        const Square sq = poplsb(bb);
        if (square_vulnerable(pos, sq, us, occ, false)) return true;
    }
    return false;
}

// Free / hanging enemy material we can take this move.
[[maybe_unused]] bool has_takable_hangs(const Position& pos, Color us) {
    const Color them = ~us;
    const Bitboard occ = pos.pieces();
    Bitboard bb = pos.pieces(them) & ~pos.pieces(them, KING);
    while (bb) {
        const Square sq = poplsb(bb);
        const Bitboard attackers = pos.attackers_to(sq, occ) & pos.pieces(us);
        if (!attackers) continue;
        const Bitboard defenders = pos.attackers_to(sq, occ) & pos.pieces(them);
        if (!defenders) return true;
        if (popcount(attackers) > popcount(defenders)) return true;
        const PieceType pt = type_of(pos.piece_on(sq));
        if (pt >= ROOK) {
            const Bitboard cheap =
                attackers & (pos.pieces(us, PAWN) | pos.pieces(us, KNIGHT) |
                             pos.pieces(us, BISHOP));
            if (cheap) return true;
        }
    }
    return false;
}

Square recapture_square(const Position& pos) {
    const auto& hist = pos.history();
    if (hist.empty() || hist.back().captured == NO_PIECE) return SQ_NONE;
    return hist.back().move.to;
}

bool is_recapture(const Position& pos, Move m) {
    const Square recap = recapture_square(pos);
    return recap != SQ_NONE && m.to == recap;
}

// Quiet move evacuates our hanging / under-defended piece to a safer square.
bool move_saves_hanging(const Position& pos, Move m, Color us) {
    if (m.is_capture() || m.is_promotion()) return false;
    const Bitboard occ = pos.pieces();
    if (!square_vulnerable(pos, m.from, us, occ, true)) return false;

    const Color them = ~us;
    const PieceType moving = type_of(pos.piece_on(m.from));
    const Bitboard occ_after = (occ ^ square_bb(m.from)) | square_bb(m.to);
    const Bitboard enemy_atts = pos.attackers_to(m.to, occ_after) & pos.pieces(them);
    if (!enemy_atts) return true;
    const Bitboard our_atts = pos.attackers_to(m.to, occ_after) & pos.pieces(us);
    // Still hanging on the landing square — not a real save.
    if (!our_atts) return false;
    if (popcount(enemy_atts) > popcount(our_atts) && moving >= ROOK) return false;
    return true;
}

// Quiet move adds a defender to our attacked / under-defended piece.
bool move_defends_attacked(const Position& pos, Move m, Color us) {
    if (m.is_capture() || m.is_promotion()) return false;
    if (move_saves_hanging(pos, m, us)) return true;
    const Bitboard occ = pos.pieces();
    const PieceType moving = type_of(pos.piece_on(m.from));
    const Bitboard occ_after = (occ ^ square_bb(m.from)) | square_bb(m.to);

    Bitboard bb = pos.pieces(us) & ~pos.pieces(us, KING);
    while (bb) {
        const Square sq = poplsb(bb);
        if (sq == m.from) continue;
        if (!square_vulnerable(pos, sq, us, occ, true)) continue;

        if (m.to == sq) return true;
        if (attacks_from(moving, us, m.to, occ_after) & square_bb(sq)) return true;
        if ((pos.attackers_to(sq, occ) & square_bb(m.from)) && m.from != m.to) {
            if (attacks_from(moving, us, m.to, occ_after) & square_bb(sq)) return true;
        }
    }
    return false;
}

// Centipawn value of our vulnerable (hanging / under-defended) material.
int hanging_material_value(const Position& pos, Color us) {
    const Bitboard occ = pos.pieces();
    int v = 0;
    Bitboard bb = pos.pieces(us) & ~pos.pieces(us, KING);
    while (bb) {
        const Square sq = poplsb(bb);
        if (square_vulnerable(pos, sq, us, occ, true))
            v += MVV_VAL[type_of(pos.piece_on(sq))];
    }
    return v;
}

bool captures_hanging(const Position& pos, Move m, Color us) {
    if (!m.is_capture() || m.is_en_passant()) return false;
    const Color them = ~us;
    const Bitboard occ = pos.pieces();
    const Square to = m.to;
    if (pos.piece_on(to) == NO_PIECE) return false;
    const Bitboard defenders = pos.attackers_to(to, occ) & pos.pieces(them);
    return !defenders;
}

// After a move to `sq`, can the side-to-move legally take it with non-negative SEE?
// Catches "defended" landings where the defender is pinned (Nf6 pinned by Bg5).
bool can_safely_capture_on(Position& pos, Square sq) {
    MoveList caps;
    generate_captures(pos, caps);
    for (int i = 0; i < caps.size(); ++i) {
        if (caps[i].to == sq && see(pos, caps[i]) >= 0) return true;
    }
    return false;
}

// Opp can take our loose minor/major (SEE≥0, no piece defender).
bool opp_takes_loose_piece(Position& pos) {
    MoveList caps;
    generate_captures(pos, caps);
    const Color them = pos.side_to_move();
    const Color we = ~them;
    const Bitboard occ = pos.pieces();
    for (int i = 0; i < caps.size(); ++i) {
        const Move m = caps[i];
        if (m.is_en_passant()) continue;
        const Piece vic = pos.piece_on(m.to);
        if (vic == NO_PIECE || color_of(vic) != we) continue;
        if (type_of(vic) < KNIGHT) continue;
        if (see(pos, m) < 0) continue;
        const Bitboard defs = pos.attackers_to(m.to, occ) & pos.pieces(we);
        const Bitboard piece_defs =
            defs & (pos.pieces(we, KNIGHT) | pos.pieces(we, BISHOP) |
                    pos.pieces(we, ROOK) | pos.pieces(we, QUEEN));
        if (!piece_defs) return true;
    }
    return false;
}

// After playing `m`, does this address hanging material (or is a safe tactical shot)?
bool move_reduces_hang(Position& pos, Move m, Color us, int hang_before) {
    pos.make_move(m);
    const bool check = pos.in_check();
    const int hang_after = hanging_material_value(pos, us);
    pos.unmake_move();
    if (check) return true;
    // Must clear ≥piece-worth (not just a hanging pawn while a knight stays en prise).
    if (hang_after <= hang_before - 200) return true;
    if (move_saves_hanging(pos, m, us)) return true;
    if (move_defends_attacked(pos, m, us)) return true;
    if (m.is_promotion()) return true;
    // Winning captures (≥piece) while hanging are OK; PxP is not a "save".
    if (m.is_capture() && see(pos, m) >= 200) return true;
    return false;
}

// Filter root moves when we already have hanging material ≥ a minor piece.
[[maybe_unused]] void filter_root_hang_moves(Position& pos, MoveList& moves, Color us, int hang_before) {
    // Only force-resolve when a rook+ is hanging (minors attacked by pawns are common
    // and over-filtering those move lists caused match collapse vs Skill 5).
    if (hang_before < 500 || moves.size() <= 1) return;
    MoveList keep;
    for (int i = 0; i < moves.size(); ++i) {
        if (move_reduces_hang(pos, moves[i], us, hang_before)) keep.add(moves[i]);
    }
    if (keep.size() > 0) {
        moves.clear();
        for (int i = 0; i < keep.size(); ++i) moves.add(keep[i]);
    }
}

}  // namespace

Search::Search(TranspositionTable& tt) : tt_(tt) {}

std::string move_to_uci(Move m) {
    if (m.is_null()) return "0000";
    std::string s = square_to_string(m.from) + square_to_string(m.to);
    if (m.is_promotion()) {
        char c = promo_char(m.promo);
        if (c) s.push_back(c);
    }
    return s;
}

Move parse_uci_move(Position& pos, const std::string& token) {
    if (token.size() < 4) return null_move();
    MoveList moves;
    generate_moves(pos, moves);
    for (int i = 0; i < moves.size(); ++i) {
        if (move_to_uci(moves[i]) == token) return moves[i];
    }
    return null_move();
}

int Search::evaluate_stm(const Position& pos) const {
    const int score = evaluate(pos);
    return pos.side_to_move() == WHITE ? score : -score;
}

int Search::mvv_lva(const Position& pos, Move m) const {
    Piece victim = pos.piece_on(m.to);
    if (m.is_en_passant()) victim = make_piece(~pos.side_to_move(), PAWN);
    const Piece attacker = pos.piece_on(m.from);
    if (victim == NO_PIECE) return 0;
    return MVV_VAL[type_of(victim)] * 10 - LVA_VAL[type_of(attacker)];
}

bool Search::gives_check(Position& pos, Move m) const {
    pos.make_move(m);
    const bool check = pos.in_check();
    pos.unmake_move();
    return check;
}

void Search::order_moves(Position& pos, MoveList& moves, Move tt_move, int ply,
                         bool qsearch) const {
    const Color us = pos.side_to_move();
    const Square recap_sq = recapture_square(pos);
    const bool any_hang = hanging_material_value(pos, us) >= 200;
    int scores[MAX_MOVES];

    for (int i = 0; i < moves.size(); ++i) {
        const Move m = moves[i];
        int s = 0;
        const bool recap = recap_sq != SQ_NONE && m.to == recap_sq;
        // Recaptures absolutely first — stop the bleed before TT / history.
        if (recap && (m.is_capture() || m.is_promotion())) {
            s = 3'000'000 + mvv_lva(pos, m);
            if (!m.is_promotion() && m.is_capture()) {
                const int see_score = see(pos, m);
                s += see_score;
            }
        } else if (m == tt_move) {
            s = 2'000'000;
        } else if (m.is_capture() || m.is_promotion()) {
            s = 1'000'000 + mvv_lva(pos, m);
            if (captures_hanging(pos, m, us)) s += 250'000;
            if (!m.is_promotion() && m.is_capture()) {
                Piece victim = pos.piece_on(m.to);
                if (m.is_en_passant()) victim = make_piece(~us, PAWN);
                const Piece attacker = pos.piece_on(m.from);
                if (victim != NO_PIECE) {
                    s += capture_history_[us][type_of(attacker)][m.to][type_of(victim)] / 4;
                }
                // Always consult SEE for captures: "undefended" victims can still
                // be bad (e.g. Nxe5 when the knight is recaptured).
                const bool need_see =
                    victim == NO_PIECE ||
                    SEE_FAST[type_of(attacker)] >= SEE_FAST[type_of(victim)];
                if (need_see || !qsearch) {
                    const int see_score = see(pos, m);
                    if (see_score < 0)
                        s = 100'000 + see_score;  // below killers, above quiet trash
                    else
                        s += 50'000 + see_score;
                }
            }
            // Cheap check detection for captures: attacks enemy king from `to`.
            if (!qsearch) {
                const PieceType pt = type_of(pos.piece_on(m.from));
                Bitboard occ = pos.pieces() ^ square_bb(m.from);
                if (m.is_capture() && !m.is_en_passant()) occ ^= square_bb(m.to);
                Bitboard att = 0;
                switch (pt) {
                    case PAWN:   att = pawn_attacks(us, m.to); break;
                    case KNIGHT: att = knight_attacks(m.to); break;
                    case BISHOP: att = bishop_attacks(m.to, occ); break;
                    case ROOK:   att = rook_attacks(m.to, occ); break;
                    case QUEEN:  att = queen_attacks(m.to, occ); break;
                    case KING:   att = king_attacks(m.to); break;
                    default: break;
                }
                if (att & pos.pieces(~us, KING)) s += 400'000;
            }
            if (m.is_promotion()) s += 50'000;
        } else if (m == killers_[ply][0]) {
            s = 900'000;
        } else if (m == killers_[ply][1]) {
            s = 850'000;
        } else {
            s = history_[us][m.from][m.to];
            if (ply > 0) {
                const Move prev = move_stack_[ply - 1];
                if (!prev.is_null() && m == counter_moves_[us][prev.from][prev.to])
                    s += 600'000;
            }
            // In qsearch the only quiets present are checking moves — search first.
            if (qsearch) s += 800'000;
            // Prefer evacuating / defending hanging pieces over history trash.
            if (any_hang && move_defends_attacked(pos, m, us)) s += 700'000;
            const PieceType pt = type_of(pos.piece_on(m.from));
            if (pt == KING) s -= 5000;
            if (pt == KNIGHT) {
                // Classical developing squares ahead of passive Nd2
                if (m.to == C3 || m.to == F3 || m.to == C6 || m.to == F6) s += 180;
                if (m.to == D2 || m.to == E2 || m.to == D7 || m.to == E7) s -= 120;
            }
            if (pt == PAWN) {
                const int df = std::abs(int(file_of(m.from)) - int(file_of(m.to)));
                const int to_r = int(rank_of(m.to));
                if (df == 0 && (file_of(m.to) == FILE_D || file_of(m.to) == FILE_E)) s += 100;
                if (m.to == C3 || m.to == C6) s += 80;
                if ((file_of(m.from) == FILE_A || file_of(m.from) == FILE_H) &&
                    (to_r == 2 || to_r == 5))
                    s -= 150;
            }
            if (m.is_castle()) s += 2500;
        }
        scores[i] = s;
    }

    for (int i = 1; i < moves.size(); ++i) {
        const Move m = moves[i];
        const int sc = scores[i];
        int j = i;
        while (j > 0 && scores[j - 1] < sc) {
            moves[j] = moves[j - 1];
            scores[j] = scores[j - 1];
            --j;
        }
        moves[j] = m;
        scores[j] = sc;
    }
}

void Search::prepare_heuristics() {
    for (int p = 0; p < MAX_PLY; ++p) {
        killers_[p][0] = null_move();
        killers_[p][1] = null_move();
        move_stack_[p] = null_move();
    }
    if (!history_inited_) {
        for (int c = 0; c < COLOR_NB; ++c) {
            for (int f = 0; f < SQUARE_NB; ++f) {
                for (int t = 0; t < SQUARE_NB; ++t) {
                    history_[c][f][t] = 0;
                    counter_moves_[c][f][t] = null_move();
                }
            }
            for (int pt = 0; pt < PIECE_TYPE_NB; ++pt)
                for (int sq = 0; sq < SQUARE_NB; ++sq)
                    for (int cap = 0; cap < PIECE_TYPE_NB; ++cap)
                        capture_history_[c][pt][sq][cap] = 0;
        }
        history_inited_ = true;
    } else {
        for (int c = 0; c < COLOR_NB; ++c) {
            for (int f = 0; f < SQUARE_NB; ++f)
                for (int t = 0; t < SQUARE_NB; ++t) history_[c][f][t] /= 2;
            for (int pt = 0; pt < PIECE_TYPE_NB; ++pt)
                for (int sq = 0; sq < SQUARE_NB; ++sq)
                    for (int cap = 0; cap < PIECE_TYPE_NB; ++cap)
                        capture_history_[c][pt][sq][cap] /= 2;
        }
    }
}

void Search::update_pv(int ply, Move m) {
    pv_[ply][0] = m;
    for (int i = 0; i < pv_len_[ply + 1]; ++i) pv_[ply][i + 1] = pv_[ply + 1][i];
    pv_len_[ply] = pv_len_[ply + 1] + 1;
}

bool Search::time_up() const {
    if (stop_ && stop_->load(std::memory_order_relaxed)) return true;
    if (node_limit_ > 0 && static_cast<std::int64_t>(nodes_) >= node_limit_) return true;
    if (hard_limit_ms_ > 0 && (now_ms() - start_ms_) >= hard_limit_ms_) return true;
    return false;
}

bool Search::soft_expired() const {
    if (soft_limit_ms_ > 0 && (now_ms() - start_ms_) >= soft_limit_ms_) return true;
    return false;
}

void Search::allocate_time(const Position& pos, const SearchLimits& limits) {
    soft_limit_ms_ = 0;
    hard_limit_ms_ = 0;
    node_limit_ = limits.nodes;

    if (limits.infinite) return;

    if (limits.movetime > 0) {
        soft_limit_ms_ = std::max<std::int64_t>(limits.movetime * 98 / 100, limits.movetime - 8);
        hard_limit_ms_ = limits.movetime;
        return;
    }

    const bool white = pos.side_to_move() == WHITE;
    const std::int64_t time_left = white ? limits.wtime : limits.btime;
    const std::int64_t inc = white ? limits.winc : limits.binc;
    if (time_left <= 0 && limits.depth > 0) return;
    if (time_left <= 0) {
        soft_limit_ms_ = 50;
        hard_limit_ms_ = 100;
        return;
    }

    std::int64_t alloc = time_left / 25 + inc * 3 / 4;
    alloc = std::max<std::int64_t>(alloc, 20);
    alloc = std::min(alloc, time_left / 2);
    soft_limit_ms_ = alloc;
    hard_limit_ms_ = std::min(time_left - 30, alloc * 3);
    if (hard_limit_ms_ < soft_limit_ms_) hard_limit_ms_ = soft_limit_ms_;
}

int Search::quiescence(Position& pos, int alpha, int beta, int ply) {
    ++nodes_;
    if ((nodes_ & 2047ULL) == 0 && time_up()) {
        aborted_ = true;
        return alpha;
    }
    if (ply >= MAX_PLY - 1) return evaluate_stm(pos);

    if (pos.is_draw()) return 0;

    const bool in_check = pos.in_check();

    if (in_check) {
        MoveList escapes;
        generate_moves(pos, escapes);
        if (escapes.size() == 0) return -VALUE_MATE + ply;
        order_moves(pos, escapes, null_move(), ply, false);
        int best = -VALUE_INFINITE;
        for (int i = 0; i < escapes.size(); ++i) {
            pos.make_move(escapes[i]);
            const int score = -quiescence(pos, -beta, -alpha, ply + 1);
            pos.unmake_move();
            if (time_up()) {
                aborted_ = true;
                return alpha;
            }
            if (score > best) best = score;
            if (score >= beta) return beta;
            if (score > alpha) alpha = score;
        }
        return best;
    }

    const int stand = evaluate_stm(pos);
    if (stand >= beta) return beta;
    if (stand > alpha) alpha = stand;

    Square recap_sq = recapture_square(pos);

    MoveList moves;
    generate_captures(pos, moves);

    // Quiet checks only very near the tip (full-legal scan is expensive).
    if (ply < 4) {
        MoveList all;
        generate_moves(pos, all);
        for (int i = 0; i < all.size(); ++i) {
            const Move m = all[i];
            if (m.is_capture() || m.is_promotion()) continue;
            if (gives_check(pos, m)) moves.add(m);
        }
    }

    order_moves(pos, moves, null_move(), ply, true);

    for (int i = 0; i < moves.size(); ++i) {
        const Move m = moves[i];
        const bool is_recap = recap_sq != SQ_NONE && m.to == recap_sq;
        const bool quiet_check = !m.is_capture() && !m.is_promotion();

        if (!quiet_check && !m.is_promotion()) {
            Piece victim = pos.piece_on(m.to);
            if (m.is_en_passant()) victim = make_piece(~pos.side_to_move(), PAWN);
            const Piece attacker = pos.piece_on(m.from);

            if (!is_recap) {
                // Always SEE equal/losing captures so recapture chains are accurate
                // (NxN / BxB used to skip SEE via strict `>` and over-optimistic MVV).
                int s = 0;
                const bool need_see =
                    victim == NO_PIECE ||
                    SEE_FAST[type_of(attacker)] >= SEE_FAST[type_of(victim)];
                if (need_see) {
                    s = see(pos, m);
                    if (s < -150) {
                        if (!gives_check(pos, m)) continue;
                    }
                } else {
                    s = (victim == NO_PIECE) ? 0 : MVV_VAL[type_of(victim)] -
                                                      LVA_VAL[type_of(attacker)];
                }

                const int optimistic =
                    stand + (victim == NO_PIECE ? 0 : MVV_VAL[type_of(victim)]) + 200;
                if (optimistic < alpha && stand + s < alpha) {
                    if (!gives_check(pos, m)) continue;
                }
            }
        }

        move_stack_[ply] = m;
        pos.make_move(m);
        const int score = -quiescence(pos, -beta, -alpha, ply + 1);
        pos.unmake_move();

        if (time_up()) {
            aborted_ = true;
            return alpha;
        }
        if (score >= beta) return beta;
        if (score > alpha) alpha = score;
    }

    return alpha;
}

int Search::alphabeta(Position& pos, int depth, int alpha, int beta, int ply, bool cut_node) {
    pv_len_[ply] = 0;
    ++nodes_;

    if ((nodes_ & 2047ULL) == 0 && time_up()) {
        aborted_ = true;
        return alpha;
    }
    if (ply >= MAX_PLY - 1) return evaluate_stm(pos);

    const bool root = (ply == 0);
    const bool in_check = pos.in_check();

    // Single check extension — broader extensions starve short TC of depth.
    if (in_check && depth <= 2 && ply < 24) ++depth;

    alpha = std::max(alpha, -VALUE_MATE + ply);
    beta = std::min(beta, VALUE_MATE - ply - 1);
    if (alpha >= beta) return alpha;

    if (!root && pos.is_draw()) return 0;

    if (depth <= 0) return quiescence(pos, alpha, beta, ply);

    const std::uint64_t key = pos.hash();
    int tt_score = 0, tt_depth = -1;
    TTFlag tt_flag = TTFlag::None;
    Move tt_move = null_move();
    const bool tt_hit = tt_.probe(key, ply, tt_score, tt_depth, tt_flag, tt_move);

    if (!root && tt_hit && tt_depth >= depth) {
        if (tt_flag == TTFlag::Exact) return tt_score;
        if (tt_flag == TTFlag::Lower && tt_score >= beta) return tt_score;
        if (tt_flag == TTFlag::Upper && tt_score <= alpha) return tt_score;
    }

    const int static_eval = in_check ? 0 : evaluate_stm(pos);
    eval_stack_[ply] = static_eval;
    const bool improving = !in_check && ply >= 2 && static_eval > eval_stack_[ply - 2];
    const bool pend_vuln = !in_check && has_vulnerable_material(pos, pos.side_to_move());

    if (!root && ply >= SAFE_PRUNE_PLY && !in_check && !pend_vuln && depth <= 2 &&
        static_eval + 180 * depth <= alpha) {
        const int r = quiescence(pos, alpha, beta, ply);
        if (r <= alpha) return r;
    }

    // Reverse futility — skip when vulnerable material needs a real defense
    if (!root && ply >= SAFE_PRUNE_PLY && !in_check && !pend_vuln && depth <= 3 &&
        static_eval - RFP_MARGIN * depth - (improving ? 0 : 50) >= beta &&
        static_eval < VALUE_MATE - MAX_PLY) {
        return static_eval;
    }

    // Null-move — never when we have vulnerable pieces (opponent would just take)
    if (!root && ply >= SAFE_PRUNE_PLY && !in_check && !pend_vuln && depth >= 4 &&
        static_eval >= beta) {
        const Color nm_us = pos.side_to_move();
        const Bitboard npm = pos.pieces(nm_us, KNIGHT) | pos.pieces(nm_us, BISHOP) |
                             pos.pieces(nm_us, ROOK) | pos.pieces(nm_us, QUEEN);
        if (npm) {
            const int R = 4 + depth / 4;
            pos.make_null_move();
            const int score = -alphabeta(pos, depth - 1 - R, -beta, -beta + 1, ply + 1, true);
            pos.unmake_null_move();
            if (time_up()) {
                aborted_ = true;
                return alpha;
            }
            if (score >= beta) return is_mate_score(score) ? beta : score;
        }
    }

    (void)cut_node;

    MoveList moves;
    generate_moves(pos, moves);

    if (moves.size() == 0) {
        if (in_check) return -VALUE_MATE + ply;
        return 0;
    }

    // Internal iterative deepening (CPW) — seed TT move when hash is cold.
    if (!root && depth >= 6 && tt_move.is_null() && !in_check && moves.size() > 4) {
        alphabeta(pos, depth - 3, alpha, beta, ply, cut_node);
        if (time_up()) {
            aborted_ = true;
            return alpha;
        }
        tt_.probe(key, ply, tt_score, tt_depth, tt_flag, tt_move);
    }

    order_moves(pos, moves, tt_move, ply, false);

    const Color us = pos.side_to_move();
    // Root hang list-filter disabled (over-pruned vs Skill5). Soft penalties below.

    int best = -VALUE_INFINITE;
    Move best_move = null_move();
    TTFlag best_flag = TTFlag::Upper;
    int legal = 0;

    for (int i = 0; i < moves.size(); ++i) {
        const Move m = moves[i];
        const bool capture = m.is_capture();
        const bool quiet = !capture && !m.is_promotion();
        const PieceType moving = type_of(pos.piece_on(m.from));
        const int history_bonus = quiet ? history_[us][m.from][m.to] : 0;
        const bool recap = is_recapture(pos, m);
        const bool defends = quiet && move_defends_attacked(pos, m, us);

        // SEE at the move source position (before make).
        int see_score = 0;
        bool see_known = false;
        int victim_val = 0;
        PieceType captured_pt = NO_PIECE_TYPE;
        if (capture && !m.is_promotion()) {
            see_score = see(pos, m);
            see_known = true;
            Piece victim = pos.piece_on(m.to);
            if (m.is_en_passant()) victim = make_piece(~us, PAWN);
            if (victim != NO_PIECE) {
                captured_pt = type_of(victim);
                victim_val = MVV_VAL[captured_pt];
            }
        } else if (capture) {
            Piece victim = pos.piece_on(m.to);
            if (victim != NO_PIECE) {
                captured_pt = type_of(victim);
                victim_val = MVV_VAL[captured_pt];
            }
        }

        const int hang_before = hanging_material_value(pos, us);

        // Skip clearly losing captures near the leaves (keep checks / recaptures).
        if (!root && see_known && see_score < -100 && !recap && depth <= 3 &&
            ply >= SAFE_PRUNE_PLY && !in_check) {
            continue;
        }

        if (root && legal >= 8 && soft_expired() && depth > 10) break;

        move_stack_[ply] = m;
        pos.make_move(m);
        ++legal;
        const bool check_move = pos.in_check();

        // Detect NEW hanging material / en-prise landings (not "ignore hang").
        bool leaves_hang = false;
        bool lands_en_prise = false;
        if (!check_move) {
            const Bitboard occ2 = pos.pieces();
            const Color opp = pos.side_to_move();
            const Color we = ~opp;
            const Bitboard atts = pos.attackers_to(m.to, occ2) & pos.pieces(opp);
            if (atts) {
                const Bitboard defs = pos.attackers_to(m.to, occ2) & pos.pieces(we);
                if (!defs || (popcount(atts) > popcount(defs) && moving >= ROOK)) {
                    leaves_hang = true;
                    if (!defs) lands_en_prise = true;
                }
                if (moving > PAWN && (atts & pos.pieces(opp, PAWN))) {
                    leaves_hang = true;
                    lands_en_prise = true;
                }
            }
            const int hang_after = hanging_material_value(pos, we);
            if (quiet && hang_after >= hang_before + 200) leaves_hang = true;
            if (capture && hang_after >= hang_before + 200) leaves_hang = true;
            if (capture && !lands_en_prise && ply <= 1 &&
                victim_val < MVV_VAL[moving] && can_safely_capture_on(pos, m.to)) {
                leaves_hang = true;
                lands_en_prise = true;
            }
        }

        // Hard-skip only clear suicides (new hang / landing en prise cheaply).
        if (!check_move && leaves_hang) {
            const bool bad_capture =
                capture && ((see_known && see_score < 0) ||
                            (lands_en_prise && victim_val < MVV_VAL[moving]));
            if (quiet || bad_capture) {
                if (!(legal <= 1 && i + 1 >= moves.size())) {
                    pos.unmake_move();
                    --legal;
                    continue;
                }
            }
        }

        // Root soft penalties only (hard list-filters collapsed Skill5 to 0–8%).
        int hang_penalty = 0;
        if (root && !check_move && quiet) {
            const int hang_after = hanging_material_value(pos, ~pos.side_to_move());
            // Ignore-hang (Qe2 pattern): require a real save, not a cosmetic pawn fix.
            if (hang_before >= 200 && hang_after > hang_before - 200) hang_penalty = 280;
            if (opp_takes_loose_piece(pos) &&
                (hang_before >= 200 || hang_after >= hang_before + 100))
                hang_penalty = std::max(hang_penalty, 300);
        }

        const bool no_quiet_prune =
            recap || defends || check_move || leaves_hang || pend_vuln;

        if (!root && ply >= SAFE_PRUNE_PLY && !in_check && quiet && !no_quiet_prune &&
            depth <= 3 && static_eval + FUTILITY_MARGIN[depth] <= alpha &&
            best > -VALUE_MATE + MAX_PLY) {
            pos.unmake_move();
            --legal;
            continue;
        }

        // Extra-safe late-move quiet prune: never drop moves that defend / stop hangs.
        if (!root && ply >= SAFE_PRUNE_PLY && !in_check && !no_quiet_prune && quiet &&
            depth <= 4 &&
            legal >= (improving ? 5 + depth * 4 : 4 + depth * 3) &&
            best > -VALUE_MATE + MAX_PLY) {
            pos.unmake_move();
            continue;
        }

        int new_depth = depth - 1;
        // Modest extensions only — heavy check extensions cut effective depth @400ms.
        if (check_move && !in_check && depth <= 2 && ply < 16) new_depth += 1;
        if (defends && pend_vuln && depth <= 5 && ply < 18) new_depth += 1;
        if (recap && depth <= 3 && ply < 12) new_depth += 1;

        int score;
        if (legal == 1) {
            score = -alphabeta(pos, new_depth, -beta, -alpha, ply + 1, false);
        } else {
            int reduction = 0;
            if (!in_check && !no_quiet_prune && !pend_vuln && quiet && depth >= 3 &&
                legal >= 3 && ply >= SAFE_PRUNE_PLY) {
                reduction = lmr_reduction(depth, legal, improving);
                if (moving == KING) reduction += 1;
                if (tt_hit && tt_flag == TTFlag::Lower) reduction += 1;
                if (history_bonus > 2000) reduction = std::max(0, reduction - 1);
                if (improving && legal <= 4) reduction = std::max(0, reduction - 1);
                if (!cut_node) reduction = std::max(0, reduction - 1);
            } else if (see_known && see_score < 0 && depth >= 3 && legal >= 2 &&
                       !pend_vuln) {
                reduction = 1 + (see_score < -200 ? 1 : 0);
            }

            score = -alphabeta(pos, new_depth - reduction, -alpha - 1, -alpha, ply + 1, true);
            if (reduction && score > alpha) {
                score = -alphabeta(pos, new_depth, -alpha - 1, -alpha, ply + 1, true);
            }
            if (score > alpha && score < beta) {
                score = -alphabeta(pos, new_depth, -beta, -alpha, ply + 1, false);
            }
        }

        pos.unmake_move();
        if (time_up()) {
            aborted_ = true;
            return alpha;
        }

        if (hang_penalty) score -= hang_penalty;

        if (score > best) {
            best = score;
            best_move = m;
            if (score > alpha) {
                alpha = score;
                best_flag = TTFlag::Exact;
                update_pv(ply, m);
                if (score >= beta) {
                    best_flag = TTFlag::Lower;
                    if (quiet && moving != KING) {
                        if (killers_[ply][0] != m) {
                            killers_[ply][1] = killers_[ply][0];
                            killers_[ply][0] = m;
                        }
                        if (ply > 0) {
                            const Move prev = move_stack_[ply - 1];
                            if (!prev.is_null())
                                counter_moves_[us][prev.from][prev.to] = m;
                        }
                        int& h = history_[us][m.from][m.to];
                        h += depth * depth + (improving ? depth : 0);
                        if (h > HISTORY_MAX) h = HISTORY_MAX;
                    } else if ((capture || m.is_promotion()) &&
                               captured_pt != NO_PIECE_TYPE) {
                        // Victim must be captured before make_move (square is ours now).
                        int& ch = capture_history_[us][moving][m.to][captured_pt];
                        ch += depth * depth;
                        if (ch > HISTORY_MAX) ch = HISTORY_MAX;
                    }
                    break;
                }
            }
        } else if (quiet && moving != KING && legal > 1) {
            int& h = history_[us][m.from][m.to];
            h -= depth * depth / 2;
            if (h < -HISTORY_MAX) h = -HISTORY_MAX;
        }
    }

    if (!aborted_) tt_.store(key, ply, depth, best, best_flag, best_move);
    return best;
}

Move Search::think(Position& pos, const SearchLimits& limits) {
    nodes_ = 0;
    aborted_ = false;
    info_ = SearchInfo{};
    prepare_heuristics();
    tt_.new_search();
    start_ms_ = now_ms();
    allocate_time(pos, limits);

    if (limits.use_book) {
        Move book = probe_book(pos);
        if (!book.is_null()) {
            info_.depth = 0;
            info_.score = 15;
            info_.pv = {book};
            std::cout << "info depth 0 score cp 15 pv " << move_to_uci(book) << std::endl;
            return book;
        }
    }

    MoveList root_moves;
    generate_moves(pos, root_moves);
    if (root_moves.size() == 0) return null_move();

    // Abort-fallback list (no hard hang filter — search handles anti-blunder).
    order_moves(pos, root_moves, null_move(), 0, false);

    // Prefer a non-losing capture / quiet as the abort fallback (not raw MVV).
    Move best = root_moves[0];
    for (int i = 0; i < root_moves.size(); ++i) {
        const Move m = root_moves[i];
        if (m.is_capture() && !m.is_promotion()) {
            if (see(pos, m) < 0) continue;
        }
        // Prefer castling / developing quiets over hanging landings.
        if (!m.is_capture() && !m.is_promotion()) {
            pos.make_move(m);
            const bool chk = pos.in_check();
            bool hang = false;
            if (!chk) {
                const Bitboard occ2 = pos.pieces();
                const Color opp = pos.side_to_move();
                const Bitboard atts = pos.attackers_to(m.to, occ2) & pos.pieces(opp);
                if (atts) {
                    const Bitboard defs = pos.attackers_to(m.to, occ2) & pos.pieces(~opp);
                    hang = !defs;
                }
            }
            pos.unmake_move();
            if (hang) continue;
        }
        best = m;
        break;
    }
    int best_score = -VALUE_INFINITE;
    bool have_completed_depth = false;

    const int max_depth =
        limits.depth > 0 ? std::min(limits.depth, MAX_ID_DEPTH) : MAX_ID_DEPTH;
    int alpha = -VALUE_INFINITE;
    int beta = VALUE_INFINITE;
    constexpr int ASP = 50;

    for (int depth = 1; depth <= max_depth; ++depth) {
        if (depth > 1 && soft_expired()) break;

        root_depth_ = depth;
        pv_len_[0] = 0;
        aborted_ = false;

        int window = ASP;
        if (depth >= 5 && have_completed_depth && !is_mate_score(best_score)) {
            alpha = best_score - window;
            beta = best_score + window;
        } else {
            alpha = -VALUE_INFINITE;
            beta = VALUE_INFINITE;
        }

        int score = 0;
        bool iter_aborted = false;
        while (true) {
            score = alphabeta(pos, depth, alpha, beta, 0, false);
            if (aborted_ || time_up()) {
                iter_aborted = true;
                aborted_ = true;
                break;
            }

            if (score <= alpha) {
                alpha = std::max(-VALUE_INFINITE, alpha - window);
                window = std::min(window * 2, 800);
            } else if (score >= beta) {
                beta = std::min(VALUE_INFINITE, beta + window);
                window = std::min(window * 2, 800);
            } else {
                break;
            }
            if (window >= 800 || is_mate_score(score)) {
                alpha = -VALUE_INFINITE;
                beta = VALUE_INFINITE;
            }
        }

        if (iter_aborted) {
            if (have_completed_depth) break;
            if (best_score <= -VALUE_INFINITE + 10 || is_mate_score(best_score))
                best_score = 0;
            break;
        }

        if (pv_len_[0] > 0) {
            best = pv_[0][0];
            best_score = score;
            have_completed_depth = true;
        } else if (!have_completed_depth) {
            best_score = score;
            have_completed_depth = true;
        }

        info_.depth = depth;
        info_.nodes = nodes_;
        info_.time_ms = now_ms() - start_ms_;
        info_.score = best_score;
        info_.mate = false;
        info_.pv.clear();
        for (int i = 0; i < pv_len_[0]; ++i) info_.pv.push_back(pv_[0][i]);

        std::ostringstream oss;
        oss << "info depth " << depth << " score ";
        if (best_score >= VALUE_MATE - MAX_PLY) {
            const int mate_plies = VALUE_MATE - best_score;
            info_.mate = true;
            info_.mate_in = (mate_plies + 1) / 2;
            oss << "mate " << info_.mate_in;
        } else if (best_score <= -VALUE_MATE + MAX_PLY) {
            const int mate_plies = VALUE_MATE + best_score;
            info_.mate = true;
            info_.mate_in = -((mate_plies + 1) / 2);
            oss << "mate " << info_.mate_in;
        } else {
            oss << "cp " << best_score;
        }
        oss << " nodes " << nodes_ << " time " << info_.time_ms;
        if (info_.time_ms > 0)
            oss << " nps " << (nodes_ * 1000ULL / static_cast<std::uint64_t>(info_.time_ms));
        oss << " pv";
        for (Move m : info_.pv) oss << ' ' << move_to_uci(m);
        std::cout << oss.str() << std::endl;

        if (limits.depth > 0 && depth >= limits.depth) break;
        if (soft_expired() && depth >= 4) break;
        if (is_mate_score(best_score) && depth >= 8) break;
    }

    return best;
}

}  // namespace ce
