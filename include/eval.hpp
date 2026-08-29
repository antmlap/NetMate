#pragma once

#include "board.hpp"
#include "types.hpp"

namespace ce {

// Returns a white-relative centipawn score (positive = White is better).
// Search must negate for Black to move.
int evaluate(const Position& pos);

}  // namespace ce
