#include "train/ergonomics.hpp"

#include <array>

namespace vcube {

namespace {

// Costs of a layer's turns: clockwise, counter-clockwise, half.
struct Turns {
  const char *layer;
  double cw, ccw, half;
};

ErgoProfile makeProfile(std::string name, const std::vector<Turns> &table,
                        double other, double axis,
                        std::vector<ErgoRule> rules) {
  ErgoProfile p;
  p.name = std::move(name);
  for (const auto &t : table) {
    std::string l = t.layer;
    p.moves[l] = t.cw;
    p.moves[l + "'"] = t.ccw;
    p.moves[l + "2"] = t.half;
  }
  p.otherMove = other;
  p.axisChange = axis;
  p.rules = std::move(rules);
  return p;
}

// The two-handed catalogue as it shipped before the half turns were
// directed and the slice, wide and x-wrist tricks were added.
GripModel previousStandardGripModel() {
  constexpr GripMask fd = gripBit(-2), dn = gripBit(-1), hm = gripBit(0),
                     up = gripBit(1), fu = gripBit(2);
  using H = Hand;
  using F = Finger;
  GripModel m;
  auto add = [&](const char *move, H hand, F finger, const char *how,
                 GripMask from, int turn, double cost) {
    GripTrick t;
    t.move = move;
    t.hand = hand;
    t.finger = finger;
    t.how = how;
    t.from = from;
    t.turn = turn;
    t.cost = cost;
    m.tricks.push_back(std::move(t));
  };
  // U layer: flicks and pushes.
  add("U", H::Right, F::Index, "flick", hm | up, 0, 1.0);
  add("U", H::Left, F::Index, "push", hm, 0, 1.0);
  add("U'", H::Left, F::Index, "flick", hm | up, 0, 1.0);
  add("U'", H::Right, F::Index, "push", dn, 0, 1.3);
  add("U'", H::Right, F::Index, "push", hm, 0, 1.7);
  add("U2", H::Right, F::Index, "double flick", hm, 0, 1.5);
  add("U2", H::Left, F::Index, "double flick", hm, 0, 1.5);
  // R layer: the right wrist.
  add("R", H::Right, F::Wrist, "", fd | dn | hm | up, 1, 1.0);
  add("R'", H::Right, F::Wrist, "", dn | hm | up | fu, -1, 1.0);
  add("R2", H::Right, F::Wrist, "up", fd | dn | hm, 2, 1.5);
  add("R2", H::Right, F::Wrist, "down", hm | up | fu, -2, 1.5);
  // L layer: the left wrist (L moves the left thumb down).
  add("L", H::Left, F::Wrist, "", dn | hm | up | fu, -1, 1.3);
  add("L'", H::Left, F::Wrist, "", fd | dn | hm | up, 1, 1.3);
  add("L2", H::Left, F::Wrist, "down", hm | up | fu, -2, 1.9);
  add("L2", H::Left, F::Wrist, "up", fd | dn | hm, 2, 1.9);
  // D layer: ring fingers, from home.
  add("D", H::Left, F::Ring, "pull", hm, 0, 1.0);
  add("D", H::Right, F::Ring, "push", hm, 0, 1.7);
  add("D'", H::Right, F::Ring, "pull", hm, 0, 1.3);
  add("D'", H::Left, F::Ring, "push", hm, 0, 1.3);
  add("D2", H::Right, F::Ring, "double pull", hm, 0, 1.5);
  // F layer: the index from the top with the thumb down, the ring finger
  // from below with the thumb up, a thumb from the front at home.
  add("F", H::Right, F::Index, "push from the top", dn, 0, 1.0);
  add("F", H::Right, F::Ring, "push", up, 0, 1.3);
  add("F", H::Left, F::Thumb, "push", hm, 0, 1.7);
  add("F", H::Right, F::Index, "reach over the top", hm, 0, 2.2);
  add("F'", H::Left, F::Index, "push from the top", dn, 0, 1.3);
  add("F'", H::Right, F::Ring, "flick", up, 0, 1.3);
  add("F'", H::Right, F::Thumb, "push", dn, 0, 1.3);
  add("F'", H::Right, F::Thumb, "push", hm, 0, 1.6);
  add("F2", H::Right, F::Ring, "double flick", up, 0, 1.5);
  add("F2", H::Right, F::Index, "double push from the top", dn, 0, 1.5);
  add("F2", H::Left, F::Index, "double push from the top", dn, 0, 1.5);
  // B layer: the index from below with the thumb up, the ring finger from
  // the top with the thumb down.
  add("B", H::Right, F::Index, "flick", up, 0, 1.3);
  add("B", H::Right, F::Ring, "push", dn, 0, 1.7);
  add("B", H::Left, F::Index, "push", up, 0, 1.3);
  add("B'", H::Right, F::Ring, "flick", dn, 0, 1.3);
  add("B'", H::Right, F::Index, "push", up, 0, 1.7);
  add("B'", H::Left, F::Index, "flick", up, 0, 1.3);
  add("B2", H::Right, F::Index, "double flick", up, 0, 1.5);
  add("B2", H::Right, F::Ring, "double flick", dn, 0, 1.5);
  add("B2", H::Left, F::Index, "double flick", up, 0, 1.5);
  // Wide R and L turns: the wrist, as R and L.
  add("r", H::Right, F::Wrist, "", fd | dn | hm | up, 1, 1.2);
  add("r'", H::Right, F::Wrist, "", dn | hm | up | fu, -1, 1.2);
  add("r2", H::Right, F::Wrist, "up", fd | dn | hm, 2, 1.8);
  add("r2", H::Right, F::Wrist, "down", hm | up | fu, -2, 1.8);
  add("l", H::Left, F::Wrist, "", dn | hm | up | fu, -1, 1.6);
  add("l'", H::Left, F::Wrist, "", fd | dn | hm | up, 1, 1.6);
  add("l2", H::Left, F::Wrist, "", hm | up | fu, -2, 2.3);
  // M slice: the right ring finger.
  add("M'", H::Right, F::Ring, "push", hm, 0, 1.4);
  add("M", H::Right, F::Ring, "pull", hm, 0, 1.6);
  add("M2", H::Right, F::Ring, "double push", hm, 0, 2.0);
  // Rotations: both hands let go and take the cube again, home.
  for (const char *r : {"x", "x'", "y", "y'", "z", "z'"}) {
    double c = r[0] == 'y' ? 1.5 : r[0] == 'x' ? 1.8 : 2.2;
    add(r, H::Both, F::Hands, "regrip", kAnyGrip, 0, c);
    m.tricks.back().reset = true;
  }
  for (const char *r : {"x2", "y2", "z2"}) {
    double c = r[0] == 'y' ? 2.2 : r[0] == 'x' ? 2.6 : 3.0;
    add(r, H::Both, F::Hands, "regrip", kAnyGrip, 0, c);
    m.tricks.back().reset = true;
  }

  return m;
}

} // namespace

const std::vector<ErgoProfile> &builtinErgoProfiles() {
  static const std::vector<ErgoProfile> profiles = {
      [] {
        ErgoProfile p;
        p.name = std::string(kGripProfileName);
        p.grips = standardGripModel();
        p.otherMove = p.grips->otherMove;
        return p;
      }(),
      makeProfile("Right-handed 2H",
                  {
                      {"U", 1.0, 1.1, 1.6},
                      {"R", 1.0, 1.0, 1.5},
                      {"F", 1.5, 1.6, 2.3},
                      {"D", 1.7, 1.8, 2.5},
                      {"L", 1.4, 1.4, 2.0},
                      {"B", 2.6, 2.6, 3.4},
                      {"u", 2.2, 2.2, 3.0},
                      {"r", 1.2, 1.2, 1.8},
                      {"f", 2.0, 2.0, 2.8},
                      {"d", 2.4, 2.4, 3.2},
                      {"l", 1.6, 1.6, 2.3},
                      {"b", 3.0, 3.0, 3.8},
                      {"M", 1.6, 1.4, 2.0},
                      {"E", 2.6, 2.6, 3.4},
                      {"S", 2.6, 2.6, 3.4},
                      {"x", 1.8, 1.8, 2.6},
                      {"y", 1.5, 1.5, 2.2},
                      {"z", 2.2, 2.2, 3.0},
                  },
                  2.5, 0.15,
                  {
                      // After R2 or R the right hand is off its home grip.
                      {"R2", "F*", 0.6},
                      {"R2", "B*", 0.6},
                      {"R", "F*", 0.4},
                      {"R2", "D*", 0.3},
                      // F after B or the other way needs both hands moved.
                      {"F*", "B*", 0.8},
                      {"B*", "F*", 0.8},
                      // L after R2 / R2 after L: a regrip of the left hand.
                      {"L2", "R*", 0.3},
                      {"R2", "L*", 0.3},
                  }),
      makeProfile("One-handed (right)",
                  {
                      {"U", 1.0, 1.0, 1.8},
                      {"R", 1.0, 1.0, 1.6},
                      {"F", 2.0, 2.2, 3.4},
                      {"D", 1.8, 1.8, 3.0},
                      {"L", 4.0, 4.0, 5.5},
                      {"B", 3.5, 3.5, 5.0},
                      {"u", 3.5, 3.5, 5.0},
                      {"r", 1.6, 1.6, 2.6},
                      {"f", 3.0, 3.0, 4.2},
                      {"d", 3.5, 3.5, 5.0},
                      {"l", 4.0, 4.0, 5.5},
                      {"b", 4.5, 4.5, 6.0},
                      {"M", 3.0, 3.0, 4.5},
                      {"E", 4.0, 4.0, 5.5},
                      {"S", 4.0, 4.0, 5.5},
                      {"x", 1.6, 1.6, 2.6},
                      {"y", 1.2, 1.2, 2.0},
                      {"z", 1.8, 1.8, 3.0},
                  },
                  3.5, 0.3,
                  {
                      {"R2", "F*", 0.8},
                      {"F*", "R2", 0.5},
                  }),
  };
  return profiles;
}

const std::vector<ErgoProfile> &previousBuiltinErgoProfiles() {
  // The two move profiles as they were on main, as literals.
  static const std::vector<ErgoProfile> profiles = {
      [] {
        ErgoProfile p;
        p.name = std::string(kGripProfileName);
        p.grips = previousStandardGripModel();
        p.otherMove = p.grips->otherMove;
        return p;
      }(),
      makeProfile("Right-handed 2H",
                  {
                      {"U", 1.0, 1.1, 1.6},
                      {"R", 1.0, 1.0, 1.5},
                      {"F", 1.5, 1.6, 2.3},
                      {"D", 1.7, 1.8, 2.5},
                      {"L", 1.4, 1.4, 2.0},
                      {"B", 2.6, 2.6, 3.4},
                      {"u", 2.2, 2.2, 3.0},
                      {"r", 1.2, 1.2, 1.8},
                      {"f", 2.0, 2.0, 2.8},
                      {"d", 2.4, 2.4, 3.2},
                      {"l", 1.6, 1.6, 2.3},
                      {"b", 3.0, 3.0, 3.8},
                      {"M", 1.6, 1.4, 2.0},
                      {"E", 2.6, 2.6, 3.4},
                      {"S", 2.6, 2.6, 3.4},
                      {"x", 1.8, 1.8, 2.6},
                      {"y", 1.5, 1.5, 2.2},
                      {"z", 2.2, 2.2, 3.0},
                  },
                  2.5, 0.15,
                  {
                      // After R2 or R the right hand is off its home grip.
                      {"R2", "F*", 0.6},
                      {"R2", "B*", 0.6},
                      {"R", "F*", 0.4},
                      {"R2", "D*", 0.3},
                      // F after B or the other way needs both hands moved.
                      {"F*", "B*", 0.8},
                      {"B*", "F*", 0.8},
                      // L after R2 / R2 after L: a regrip of the left hand.
                      {"L2", "R*", 0.3},
                      {"R2", "L*", 0.3},
                  }),
      makeProfile("One-handed (right)",
                  {
                      {"U", 1.0, 1.0, 1.8},
                      {"R", 1.0, 1.0, 1.6},
                      {"F", 2.0, 2.2, 3.4},
                      {"D", 1.8, 1.8, 3.0},
                      {"L", 4.0, 4.0, 5.5},
                      {"B", 3.5, 3.5, 5.0},
                      {"u", 3.5, 3.5, 5.0},
                      {"r", 1.6, 1.6, 2.6},
                      {"f", 3.0, 3.0, 4.2},
                      {"d", 3.5, 3.5, 5.0},
                      {"l", 4.0, 4.0, 5.5},
                      {"b", 4.5, 4.5, 6.0},
                      {"M", 3.0, 3.0, 4.5},
                      {"E", 4.0, 4.0, 5.5},
                      {"S", 4.0, 4.0, 5.5},
                      {"x", 1.6, 1.6, 2.6},
                      {"y", 1.2, 1.2, 2.0},
                      {"z", 1.8, 1.8, 3.0},
                  },
                  3.5, 0.3,
                  {
                      {"R2", "F*", 0.8},
                      {"F*", "R2", 0.5},
                  }),
  };
  return profiles;
}

bool upgradeBuiltinProfiles(std::vector<ErgoProfile> &saved) {
  const auto &before = previousBuiltinErgoProfiles();
  const auto &now = builtinErgoProfiles();
  bool kept = false;
  for (ErgoProfile &p : saved) {
    for (std::size_t i = 0; i < before.size(); ++i) {
      if (p.name != before[i].name) {
        continue;
      }
      if (p == before[i]) {
        p = now[i];
      } else if (p != now[i]) {
        kept = true;
      }
      break;
    }
  }
  return kept;
}

bool ergoMatches(std::string_view pattern, Move m) {
  if (pattern == "*") {
    return true;
  }
  if (pattern.size() >= 2 && pattern.back() == '*') {
    return moveTypeName(m.type) == pattern.substr(0, pattern.size() - 1);
  }
  // The profile's moves are written plainly (R, R', R2): R3 matches R'.
  return pattern == toString(plainSpelling(m));
}

ErgoScore ergoScore(const Alg &alg, const ErgoProfile &profile) {
  ErgoScore s;
  if (profile.grips) {
    GripPlan plan = planGrips(alg, *profile.grips).plan;
    s.total = plan.total;
    s.moves = plan.tricks;
    s.transitions = plan.extras;
    return s;
  }
  int lastAxis = -1;
  const Move *prev = nullptr;
  for (const Move &m : alg) {
    auto it = profile.moves.find(toString(plainSpelling(m)));
    s.moves += it == profile.moves.end() ? profile.otherMove : it->second;
    if (!isRotation(m.type)) {
      int axis = moveAxis(m.type);
      if (lastAxis >= 0 && axis != lastAxis) {
        s.transitions += profile.axisChange;
      }
      lastAxis = axis;
    }
    if (prev) {
      for (const auto &r : profile.rules) {
        if (ergoMatches(r.first, *prev) && ergoMatches(r.second, m)) {
          s.transitions += r.cost;
        }
      }
    }
    prev = &m;
  }
  s.total = s.moves + s.transitions;
  return s;
}

double ergoTotal(const Alg &alg, const ErgoProfile &profile) {
  if (profile.grips) {
    return gripCost(alg, *profile.grips);
  }
  return ergoScore(alg, profile).total;
}

const std::vector<std::string> &ergoMoveTokens() {
  static const std::vector<std::string> tokens = [] {
    std::vector<std::string> out;
    for (const char *l : {"U", "R", "F", "D", "L", "B", "u", "r", "f", "d", "l",
                          "b", "M", "E", "S", "x", "y", "z"}) {
      std::string s = l;
      out.push_back(s);
      out.push_back(s + "'");
      out.push_back(s + "2");
    }
    return out;
  }();
  return tokens;
}

} // namespace vcube
