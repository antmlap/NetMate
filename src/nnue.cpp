#include "nnue.hpp"

#include "bitboard.hpp"

#include <algorithm>
#include <fstream>

namespace ce {
namespace nnue {
namespace {

constexpr int INPUT_SIZE = 768;
constexpr int HIDDEN_SIZE = 128;
constexpr int16_t QA = 255;
constexpr int16_t QB = 64;
constexpr int SCALE = 400;

struct Network {
    alignas(64) int16_t l0_weights[INPUT_SIZE * HIDDEN_SIZE]{};
    alignas(64) int16_t l0_bias[HIDDEN_SIZE]{};
    alignas(64) int16_t l1_weights[2 * HIDDEN_SIZE]{};
    int16_t l1_bias = 0;
    bool loaded = false;
};

Network g_net;

inline int32_t screlu(int32_t x) {
    const int32_t clipped = std::max(int32_t(0), std::min(x, int32_t(QA)));
    return clipped * clipped;
}

inline void add_feature(int32_t* white_h, int32_t* black_h, int piece_type, int sq) {
    const int white_feature = piece_type * 64 + sq;
    const int flipped_sq = sq ^ 56;
    const int flipped_piece = (piece_type < 6) ? (piece_type + 6) : (piece_type - 6);
    const int black_feature = flipped_piece * 64 + flipped_sq;
    const int16_t* wrow = g_net.l0_weights + white_feature * HIDDEN_SIZE;
    const int16_t* brow = g_net.l0_weights + black_feature * HIDDEN_SIZE;
    for (int i = 0; i < HIDDEN_SIZE; ++i) {
        white_h[i] += wrow[i];
        black_h[i] += brow[i];
    }
}

}  // namespace

bool load(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        g_net.loaded = false;
        return false;
    }

    file.read(reinterpret_cast<char*>(g_net.l0_weights),
              INPUT_SIZE * HIDDEN_SIZE * sizeof(int16_t));
    file.read(reinterpret_cast<char*>(g_net.l0_bias), HIDDEN_SIZE * sizeof(int16_t));
    file.read(reinterpret_cast<char*>(g_net.l1_weights), 2 * HIDDEN_SIZE * sizeof(int16_t));
    file.read(reinterpret_cast<char*>(&g_net.l1_bias), sizeof(int16_t));

    if (!file) {
        g_net.loaded = false;
        return false;
    }

    g_net.loaded = true;
    return true;
}

bool is_loaded() { return g_net.loaded; }

void clear() { g_net = Network{}; }

int evaluate_stm(const Position& pos) {
    if (!g_net.loaded) return 0;

    alignas(64) int32_t white_hidden[HIDDEN_SIZE];
    alignas(64) int32_t black_hidden[HIDDEN_SIZE];
    for (int i = 0; i < HIDDEN_SIZE; ++i) {
        white_hidden[i] = g_net.l0_bias[i];
        black_hidden[i] = g_net.l0_bias[i];
    }

    // Bitboard piece walk — fewer iterations than scanning 64 squares.
    for (int c = 0; c < COLOR_NB; ++c) {
        for (int pt = PAWN; pt <= KING; ++pt) {
            Bitboard bb = pos.pieces(Color(c), PieceType(pt));
            const int piece_type = c * 6 + pt;
            while (bb) {
                const int sq = int(poplsb(bb));
                add_feature(white_hidden, black_hidden, piece_type, sq);
            }
        }
    }

    alignas(64) int32_t white_act[HIDDEN_SIZE];
    alignas(64) int32_t black_act[HIDDEN_SIZE];
    for (int i = 0; i < HIDDEN_SIZE; ++i) {
        white_act[i] = screlu(white_hidden[i]);
        black_act[i] = screlu(black_hidden[i]);
    }

    int32_t output = g_net.l1_bias;
    const int32_t* stm_act = (pos.side_to_move() == WHITE) ? white_act : black_act;
    const int32_t* ntm_act = (pos.side_to_move() == WHITE) ? black_act : white_act;
    for (int i = 0; i < HIDDEN_SIZE; ++i)
        output += stm_act[i] * g_net.l1_weights[i];
    for (int i = 0; i < HIDDEN_SIZE; ++i)
        output += ntm_act[i] * g_net.l1_weights[HIDDEN_SIZE + i];

    return (output * SCALE) / (QA * QA * QB);
}

}  // namespace nnue
}  // namespace ce
