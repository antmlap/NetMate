#pragma once

#include "board.hpp"
#include "types.hpp"

namespace ce {

// Probe a compact built-in opening book. Returns null_move() if out of book.
Move probe_book(const Position& pos);

}  // namespace ce
