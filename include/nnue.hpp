#pragma once

#include "board.hpp"

#include <string>

namespace ce {
namespace nnue {

// Chess768 dual-perspective NNUE (768→128)×2→1, SCReLU.
// Weight format / architecture adapted from Tuna (MIT) — nets/ce-chess768.bin.
bool load(const std::string& path);
bool is_loaded();
void clear();

// Side-to-move relative centipawns (positive = STM is better).
int evaluate_stm(const Position& pos);

}  // namespace nnue
}  // namespace ce
