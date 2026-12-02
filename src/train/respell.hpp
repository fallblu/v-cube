#pragma once

#include "cube/move.hpp"
#include "train/grips.hpp"

namespace vcube {

// The spelling of `alg` with the cheapest grip plan that turns the cube
// the same way up to a whole-cube rotation: each layer turn may be turned
// as written, as its opposite wide turn (R <-> l, U <-> d, F <-> b and
// back, which turns the frame), or after a rotation (x, x', x2, y, y',
// y2, z, z', z2). Returns `alg` when nothing is cheaper.
Alg respellForHands(const Alg &alg, const GripModel &model);

} // namespace vcube
