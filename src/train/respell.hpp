#pragma once

#include "cube/move.hpp"
#include "train/grips.hpp"
#include "train/move_set.hpp"

namespace vcube {

// The spelling of `alg` with the cheapest grip plan that turns the cube
// the same way up to a whole-cube rotation: each layer turn may be turned
// as written, as its opposite wide turn (R <-> l, U <-> d, F <-> b and
// back, which turns the frame), or after a rotation (x, x', x2, y, y',
// y2, z, z', z2). Returns `alg` when nothing is cheaper.
Alg respellForHands(const Alg &alg, const GripModel &model);

// What a respelling may use, for algs that have to stay within a move
// set: the moves of `moves` only (when set; a wide turn only if it has
// it), and without `rotations` none added or taken out, so that every
// move count stays the original's.
struct RespellLimits {
  const MoveSet *moves = nullptr;
  bool rotations = true;
};
// As above within `limits`; `alg` when nothing within them is cheaper.
Alg respellForHands(const Alg &alg, const GripModel &model,
                    const RespellLimits &limits);

} // namespace vcube
