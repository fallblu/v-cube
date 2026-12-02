#include "train/respell.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <vector>

namespace vcube {

namespace {

using T = MoveType;

// Places, in U R F D L B order (MoveType's face order).
constexpr int U = 0, R = 1, F = 2, D = 3, L = 4, B = 5;
constexpr int opposite(int place) { return (place + 3) % 6; }

// at[p]: the face (as it was at the start) now in place p, as fixedFrame()
// tracks it.
using Frame = std::array<std::int8_t, 6>;
constexpr Frame kHome = {U, R, F, D, L, B};

// A quarter rotation clockwise about the R (x), U (y) or F (z) face,
// `quarters` times (signed).
void rotate(Frame &at, int axis, int quarters) {
  for (int q = 0; q < (quarters % 4 + 4) % 4; ++q) {
    Frame n = at;
    if (axis == 0) { // x: F comes up
      n[U] = at[F];
      n[F] = at[D];
      n[D] = at[B];
      n[B] = at[U];
    } else if (axis == 1) { // y: R comes to the front
      n[F] = at[R];
      n[R] = at[B];
      n[B] = at[L];
      n[L] = at[F];
    } else { // z: L comes up
      n[U] = at[L];
      n[R] = at[U];
      n[D] = at[R];
      n[L] = at[D];
    }
    at = n;
  }
}

// How a move turns the frame it is done in (rotations, wide turns and
// slices; face turns leave it), as fixedFrame() does.
void turnFrame(Frame &at, Move m) {
  const int a = m.amount;
  switch (m.type) {
  case T::X:
  case T::Rw:
    rotate(at, 0, a);
    break;
  case T::Lw:
  case T::M:
    rotate(at, 0, -a);
    break;
  case T::Y:
  case T::Uw:
    rotate(at, 1, a);
    break;
  case T::Dw:
  case T::E:
    rotate(at, 1, -a);
    break;
  case T::Z:
  case T::Fw:
  case T::S:
    rotate(at, 2, a);
    break;
  case T::Bw:
    rotate(at, 2, -a);
    break;
  default:
    break;
  }
}

// A move of `type` written with `turns` signed quarter turns.
Move written(MoveType type, int turns) {
  const bool plain = turns == 1 || turns == -1 || turns == 2;
  return {type, static_cast<std::uint8_t>(((turns % 4) + 4) % 4),
          static_cast<std::int16_t>(plain ? 0 : turns)};
}

int placeOf(const Frame &at, int face) {
  return static_cast<int>(std::ranges::find(at, face) - at.begin());
}

// The face turn, wide turn, slice or rotation that turns, in frame `to`,
// what `m` turns in frame `from`, written with as many quarter turns.
Move rename(Move m, const Frame &from, const Frame &to) {
  const int w = writtenTurns(m);
  auto where = [&](int place) {
    return placeOf(to, from[static_cast<std::size_t>(place)]);
  };
  // A rotation or slice that turns like `place` (x like R, M like L, ...):
  // the one on the axis `place` is now on, turning like `place` now.
  auto axisMove = [&](int place, bool slice) {
    const int q = where(place);
    // x y z turn like R U F; M E S like L D F.
    static constexpr std::array<T, 6> kRotationAt = {T::Y, T::X, T::Z,
                                                     T::Y, T::X, T::Z};
    static constexpr std::array<T, 6> kSliceAt = {T::E, T::M, T::S,
                                                  T::E, T::M, T::S};
    static constexpr std::array<bool, 6> kRotationWay = {true,  true,  true,
                                                         false, false, false};
    static constexpr std::array<bool, 6> kSliceWay = {false, false, true,
                                                      true,  true,  false};
    const auto i = static_cast<std::size_t>(q);
    const bool same = slice ? kSliceWay[i] : kRotationWay[i];
    return written(slice ? kSliceAt[i] : kRotationAt[i], same ? w : -w);
  };
  const auto t = static_cast<int>(m.type);
  if (isFaceTurn(m.type)) {
    return written(static_cast<T>(where(t)), w);
  }
  switch (m.type) {
  case T::Uw:
  case T::Rw:
  case T::Fw:
  case T::Dw:
  case T::Lw:
  case T::Bw:
    return written(static_cast<T>(static_cast<int>(T::Uw) +
                                  where(t - static_cast<int>(T::Uw))),
                   w);
  case T::X:
    return axisMove(R, false);
  case T::Y:
    return axisMove(U, false);
  case T::Z:
    return axisMove(F, false);
  case T::M:
    return axisMove(L, true);
  case T::E:
    return axisMove(D, true);
  case T::S:
    return axisMove(F, true);
  default:
    return m;
  }
}

struct Partial {
  Alg alg;
  Frame frame = kHome; // the respelled alg's frame
  GripCostDp cost;
};

// The partial spellings kept after each move.
constexpr std::size_t kBeam = 64;

constexpr std::array<Move, 9> kRotations = {
    Move{T::X, 1}, Move{T::X, 3}, Move{T::X, 2}, Move{T::Y, 1}, Move{T::Y, 3},
    Move{T::Y, 2}, Move{T::Z, 1}, Move{T::Z, 3}, Move{T::Z, 2},
};

} // namespace

Alg respellForHands(const Alg &alg, const GripModel &model) {
  return respellForHands(alg, model, RespellLimits{});
}

Alg respellForHands(const Alg &alg, const GripModel &model,
                    const RespellLimits &limits) {
  if (alg.empty()) {
    return alg;
  }
  // Rotations are limited where they are offered, not here.
  auto allowed = [&limits](std::initializer_list<Move> moves) {
    return !limits.moves || std::ranges::all_of(moves, [&](Move x) {
      return isRotation(x.type) || limits.moves->contains({x}, false);
    });
  };
  std::vector<Partial> beam{{{}, kHome, GripCostDp(model)}};
  Frame orig = kHome; // the frame `alg` is written in
  for (Move m : alg) {
    std::vector<Partial> next;
    auto push = [&](const Partial &p, std::initializer_list<Move> moves) {
      if (!allowed(moves)) {
        return;
      }
      Partial n = p;
      for (Move x : moves) {
        n.alg.push_back(x);
        n.cost.push(x);
        turnFrame(n.frame, x);
      }
      next.push_back(std::move(n));
    };
    // The face (as it was at the start) a layer turn turns, in `alg`'s
    // frame: a wide turn turns its opposite face and then the frame.
    int face = -1;
    if (isFaceTurn(m.type)) {
      face = orig[static_cast<std::size_t>(m.type)];
    } else if (m.type >= T::Uw && m.type <= T::Bw) {
      face = orig[static_cast<std::size_t>(
          opposite(static_cast<int>(m.type) - static_cast<int>(T::Uw)))];
    }
    const int w = writtenTurns(m);
    for (const Partial &p : beam) {
      if (face < 0) {
        // A slice keeps its turn; a rotation is kept, or left out when
        // rotations may change.
        push(p, {rename(m, orig, p.frame)});
        if (isRotation(m.type) && limits.rotations) {
          push(p, {});
        }
        continue;
      }
      // As written first, then the other of face and wide turn.
      const int q = placeOf(p.frame, face);
      const Move faceTurn = written(static_cast<T>(q), w);
      const Move wideTurn =
          written(static_cast<T>(static_cast<int>(T::Uw) + opposite(q)), w);
      push(p, {isFaceTurn(m.type) ? faceTurn : wideTurn});
      push(p, {isFaceTurn(m.type) ? wideTurn : faceTurn});
      for (Move r : limits.rotations ? std::span<const Move>(kRotations)
                                     : std::span<const Move>()) {
        Frame f = p.frame;
        turnFrame(f, r);
        push(p, {r, written(static_cast<T>(placeOf(f, face)), w)});
      }
    }
    turnFrame(orig, m);
    // Ties keep the earlier choice: as written before the rest.
    std::ranges::stable_sort(next, {},
                             [](const Partial &p) { return p.cost.cost(); });
    if (next.size() > kBeam) {
      next.erase(next.begin() + kBeam, next.end());
    }
    beam = std::move(next);
  }
  if (beam.empty()) {
    return alg; // nothing within the limits
  }
  // Scored the same way as `alg` is, to compare like with like.
  const Alg &best = beam.front().alg;
  if (gripCost(best, model) < gripCost(alg, model) - 1e-9) {
    return best;
  }
  return alg;
}

} // namespace vcube
