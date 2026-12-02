#include "train/grips.hpp"

#include "train/enum_ids.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace vcube {

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

constexpr std::array<std::string_view, 4> kHandIds = {"right", "left", "both",
                                                      "either"};
constexpr std::array<std::string_view, 6> kFingerIds = {
    "thumb", "index", "middle", "ring", "wrist", "hands"};
constexpr std::array<std::string_view, kGripCount> kGripNames = {
    "far down", "down", "home", "up", "far up"};

std::string_view trim(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
    s.remove_prefix(1);
  }
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) {
    s.remove_suffix(1);
  }
  return s;
}

} // namespace

std::string_view handId(Hand h) {
  return kHandIds[static_cast<std::size_t>(h)];
}

std::optional<Hand> handFromId(std::string_view id) {
  return fromId<Hand>(kHandIds, id);
}

std::string_view fingerId(Finger f) {
  return kFingerIds[static_cast<std::size_t>(f)];
}

std::optional<Finger> fingerFromId(std::string_view id) {
  return fromId<Finger>(kFingerIds, id);
}

std::string_view gripName(int grip) {
  if (grip < kGripMin || grip > kGripMax) {
    return "?";
  }
  return kGripNames[static_cast<std::size_t>(grip - kGripMin)];
}

std::optional<int> gripFromName(std::string_view name) {
  name = trim(name);
  // Numbers too: -2 .. 2, the positive ones with or without a +.
  for (int g = kGripMin; g <= kGripMax; ++g) {
    std::string number = std::to_string(g);
    if (gripName(g) == name || number == name ||
        (g > 0 && "+" + number == name)) {
      return g;
    }
  }
  return std::nullopt;
}

std::string gripMaskText(GripMask m) {
  if ((m & kAnyGrip) == kAnyGrip) {
    return "any";
  }
  std::string out;
  for (int g = kGripMin; g <= kGripMax; ++g) {
    if (m & gripBit(g)) {
      if (!out.empty()) {
        out += ", ";
      }
      out += gripName(g);
    }
  }
  return out;
}

std::optional<GripMask> gripMaskFromText(std::string_view text) {
  text = trim(text);
  if (text.empty() || text == "any") {
    return kAnyGrip;
  }
  GripMask m = 0;
  while (!text.empty()) {
    auto comma = text.find(',');
    std::string_view part = trim(text.substr(0, comma));
    auto g = gripFromName(part);
    if (!g) {
      return std::nullopt;
    }
    m |= gripBit(*g);
    if (comma == std::string_view::npos) {
      break;
    }
    text.remove_prefix(comma + 1);
  }
  return m;
}

std::string trickText(const GripTrick &t) {
  std::string s(handId(t.hand));
  s += ' ';
  s += fingerId(t.finger);
  if (!t.how.empty()) {
    s += ' ';
    s += t.how;
  }
  return s;
}

GripModel standardGripModel() {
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
  // Half turns are directed, as written: R2 is clockwise, R2'
  // counterclockwise. A wrist half turn takes the thumb two steps that way;
  // a finger's double flick, push or pull turns the way its single one does.
  // U layer: flicks and pushes.
  add("U", H::Right, F::Index, "flick", hm | up, 0, 1.0);
  add("U", H::Left, F::Index, "push", hm, 0, 1.0);
  add("U'", H::Left, F::Index, "flick", hm | up, 0, 1.0);
  add("U'", H::Right, F::Index, "push", dn, 0, 1.3);
  add("U'", H::Right, F::Index, "push", hm, 0, 1.7);
  add("U2", H::Right, F::Index, "double flick", hm, 0, 1.5);
  add("U2'", H::Left, F::Index, "double flick", hm, 0, 1.5);
  // R layer: the right wrist. R3 and R3' are three quarters of it, from
  // the thumb as far the other way as the grips go.
  add("R", H::Right, F::Wrist, "", fd | dn | hm | up, 1, 1.0);
  add("R'", H::Right, F::Wrist, "", dn | hm | up | fu, -1, 1.0);
  add("R2", H::Right, F::Wrist, "up", fd | dn | hm, 2, 1.5);
  add("R2'", H::Right, F::Wrist, "down", hm | up | fu, -2, 1.5);
  add("R3", H::Right, F::Wrist, "three quarters", fd | dn, 3, 2.4);
  add("R3'", H::Right, F::Wrist, "three quarters", up | fu, -3, 2.4);
  // L layer: the left wrist (L moves the left thumb down).
  add("L", H::Left, F::Wrist, "", dn | hm | up | fu, -1, 1.3);
  add("L'", H::Left, F::Wrist, "", fd | dn | hm | up, 1, 1.3);
  add("L2", H::Left, F::Wrist, "down", hm | up | fu, -2, 1.9);
  add("L2'", H::Left, F::Wrist, "up", fd | dn | hm, 2, 1.9);
  add("L3", H::Left, F::Wrist, "three quarters", up | fu, -3, 3.0);
  add("L3'", H::Left, F::Wrist, "three quarters", fd | dn, 3, 3.0);
  // D layer: ring fingers, from home. A left ring pull turns D and a right
  // one D', so their doubles are D2 and D2'.
  add("D", H::Left, F::Ring, "pull", hm, 0, 1.0);
  add("D", H::Right, F::Ring, "push", hm, 0, 1.7);
  add("D'", H::Right, F::Ring, "pull", hm, 0, 1.3);
  add("D'", H::Left, F::Ring, "push", hm, 0, 1.3);
  add("D2", H::Left, F::Ring, "double pull", hm, 0, 1.5);
  add("D2'", H::Right, F::Ring, "double pull", hm, 0, 1.5);
  // F layer: the index from the top with the thumb down, the ring finger
  // from below with the thumb up, a thumb from the front at home. The half
  // turns go each finger's natural way: the right index pushes F from the
  // top (F2), the left index pushes F' from the top and the right ring
  // finger flicks F' from below (F2').
  add("F", H::Right, F::Index, "push from the top", dn, 0, 1.0);
  add("F", H::Right, F::Ring, "push", up, 0, 1.3);
  add("F", H::Left, F::Thumb, "push", hm, 0, 1.7);
  add("F", H::Right, F::Index, "reach over the top", hm, 0, 2.2);
  add("F'", H::Right, F::Index, "push", dn, 0, 1.2);
  add("F'", H::Left, F::Index, "push from the top", dn, 0, 1.3);
  add("F'", H::Right, F::Ring, "flick", up, 0, 1.3);
  add("F'", H::Right, F::Thumb, "push", dn, 0, 1.3);
  add("F'", H::Right, F::Thumb, "push", hm, 0, 1.6);
  add("F2", H::Right, F::Index, "double push from the top", dn, 0, 1.5);
  add("F2'", H::Right, F::Ring, "double flick", up, 0, 1.5);
  add("F2'", H::Left, F::Index, "double push from the top", dn, 0, 1.5);
  // B layer: the index from below with the thumb up, the ring finger from
  // the top with the thumb down. The half turns go each finger's natural
  // way: the right index flicks B (B2), the right ring finger and the left
  // index flick B' (B2').
  add("B", H::Right, F::Index, "flick", up, 0, 1.3);
  add("B", H::Right, F::Ring, "push", dn, 0, 1.7);
  add("B", H::Left, F::Index, "push", up, 0, 1.3);
  add("B'", H::Right, F::Ring, "flick", dn, 0, 1.3);
  add("B'", H::Right, F::Index, "push", up, 0, 1.7);
  add("B'", H::Left, F::Index, "flick", up, 0, 1.3);
  add("B2", H::Right, F::Index, "double flick", up, 0, 1.5);
  add("B2'", H::Right, F::Ring, "double flick", dn, 0, 1.5);
  add("B2'", H::Left, F::Index, "double flick", up, 0, 1.5);
  // Wide U, D, F and B turns: as the face, a little heavier.
  for (std::size_t i = 0, n = m.tricks.size(); i < n; ++i) {
    GripTrick t = m.tricks[i];
    if (t.move[0] == 'U' || t.move[0] == 'D' || t.move[0] == 'F' ||
        t.move[0] == 'B') {
      t.move[0] = static_cast<char>(t.move[0] - 'A' + 'a');
      t.cost += 0.2;
      m.tricks.push_back(std::move(t));
    }
  }
  // Wide R and L turns: the wrist, as R and L (the same motion).
  add("r", H::Right, F::Wrist, "", fd | dn | hm | up, 1, 1.0);
  add("r'", H::Right, F::Wrist, "", dn | hm | up | fu, -1, 1.0);
  add("r2", H::Right, F::Wrist, "up", fd | dn | hm, 2, 1.5);
  add("r2'", H::Right, F::Wrist, "down", hm | up | fu, -2, 1.5);
  add("l", H::Left, F::Wrist, "", dn | hm | up | fu, -1, 1.3);
  add("l'", H::Left, F::Wrist, "", fd | dn | hm | up, 1, 1.3);
  add("l2", H::Left, F::Wrist, "down", hm | up | fu, -2, 1.9);
  add("l2'", H::Left, F::Wrist, "up", fd | dn | hm, 2, 1.9);
  // M slice: a ring finger from below, the right one from home or up, the
  // left from home or down. A push turns M', a pull M.
  add("M'", H::Right, F::Ring, "push", hm | up, 0, 1.2);
  add("M", H::Right, F::Ring, "pull", hm | up, 0, 1.3);
  add("M2'", H::Right, F::Ring, "double push", hm | up, 0, 1.8);
  add("M2", H::Right, F::Ring, "double pull", hm | up, 0, 1.9);
  add("M'", H::Left, F::Ring, "push", hm | dn, 0, 1.4);
  add("M", H::Left, F::Ring, "pull", hm | dn, 0, 1.5);
  add("M2'", H::Left, F::Ring, "double push", hm | dn, 0, 2.0);
  add("M2", H::Left, F::Ring, "double pull", hm | dn, 0, 2.1);
  // S slice: the right ring finger pushes S with the thumb down, the left
  // index flicks S'.
  add("S", H::Right, F::Ring, "push", dn, 0, 1.4);
  add("S'", H::Left, F::Index, "flick", hm, 0, 1.3);
  add("S2", H::Right, F::Ring, "double push", dn, 0, 2.0);
  add("S2'", H::Left, F::Index, "double flick", hm, 0, 1.9);
  // E slice: ring finger pulls, as D (left, E) and D' (right, E').
  add("E", H::Left, F::Ring, "pull", hm, 0, 1.5);
  add("E'", H::Right, F::Ring, "pull", hm, 0, 1.6);
  add("E2", H::Left, F::Ring, "double pull", hm, 0, 2.1);
  add("E2'", H::Right, F::Ring, "double pull", hm, 0, 2.1);
  // x rotations with one wrist, as r and l: the other hand lets go and
  // takes the cube again home. Lighter than R: no layer to line up.
  add("x", H::Right, F::Wrist, "", fd | dn | hm | up, 1, 0.6);
  m.tricks.back().reset = true;
  add("x", H::Left, F::Wrist, "", dn | hm | up | fu, -1, 0.8);
  m.tricks.back().reset = true;
  add("x'", H::Right, F::Wrist, "", dn | hm | up | fu, -1, 0.6);
  m.tricks.back().reset = true;
  add("x'", H::Left, F::Wrist, "", fd | dn | hm | up, 1, 0.8);
  m.tricks.back().reset = true;
  add("x2", H::Right, F::Wrist, "up", fd | dn | hm, 2, 0.9);
  m.tricks.back().reset = true;
  add("x2'", H::Right, F::Wrist, "down", hm | up | fu, -2, 0.9);
  m.tricks.back().reset = true;
  // Rotations: both hands let go and take the cube again, home.
  for (const char *r : {"x", "x'", "y", "y'", "z", "z'"}) {
    double c = r[0] == 'y' ? 1.2 : r[0] == 'x' ? 1.8 : 2.2;
    add(r, H::Both, F::Hands, "regrip", kAnyGrip, 0, c);
    m.tricks.back().reset = true;
  }
  for (const char *r : {"x2", "x2'", "y2", "y2'", "z2", "z2'"}) {
    double c = r[0] == 'y' ? 1.8 : r[0] == 'x' ? 2.6 : 3.0;
    add(r, H::Both, F::Hands, "regrip", kAnyGrip, 0, c);
    m.tricks.back().reset = true;
  }
  return m;
}

namespace {

// A DP state: both grips and the finger that turned the last move (0:
// none, a wrist or a move no trick turns), for the finger penalty.
constexpr int kSlots = 9; // none, then right and left thumb .. ring

int fingerSlot(const GripTrick &t) {
  if ((t.hand != Hand::Right && t.hand != Hand::Left) ||
      t.finger == Finger::Wrist || t.finger == Finger::Hands) {
    return 0;
  }
  return 1 + (t.hand == Hand::Left ? 4 : 0) + static_cast<int>(t.finger);
}

struct Space {
  static constexpr std::size_t size() {
    return kGripCount * kGripCount * kSlots;
  }
  static std::size_t id(int right, int left, int slot) {
    return static_cast<std::size_t>(
        ((right - kGripMin) * kGripCount + (left - kGripMin)) * kSlots + slot);
  }
  static int right(std::size_t id) {
    return static_cast<int>(id / kSlots / kGripCount) + kGripMin;
  }
  static int left(std::size_t id) {
    return static_cast<int>(id / kSlots % kGripCount) + kGripMin;
  }
  static int slot(std::size_t id) { return static_cast<int>(id % kSlots); }
};

struct Edge {
  std::size_t to = 0;
  int trick = -1;
  int right = 0, left = 0; // grips after any regrip
  double cost = 0.0;
};

class Planner {
public:
  Planner(const Alg &alg, const GripModel &model, const GripChoice &choice)
      : model_(model) {
    for (const Move &m : alg) {
      std::string w = toString(m);
      std::vector<int> cands;
      for (std::size_t t = 0; t < model.tricks.size(); ++t) {
        const GripTrick &k = model.tricks[t];
        if (k.on && k.move == w) {
          cands.push_back(static_cast<int>(t));
        }
      }
      if (cands.empty()) {
        cands.push_back(-1);
      }
      all_.push_back(cands);
    }
    allowed_ = all_;
    for (std::size_t i = 0; i < choice.forced.size() && i < all_.size(); ++i) {
      int f = choice.forced[i];
      if (f >= 0 &&
          std::find(all_[i].begin(), all_[i].end(), f) != all_[i].end()) {
        allowed_[i] = {f};
      }
    }
  }

  std::size_t moves() const { return all_.size(); }
  const Space &space() const { return space_; }
  const std::vector<int> &allowed(std::size_t i) const { return allowed_[i]; }
  const std::vector<int> &all(std::size_t i) const { return all_[i]; }

  // Starting off home costs a little (and a strain is a strain).
  double startCost(std::size_t s) const {
    if (space_.slot(s) != 0) {
      return kInf;
    }
    int r = space_.right(s), l = space_.left(s);
    return model_.start * (std::abs(r) + std::abs(l)) +
           model_.strain *
               ((std::abs(r) == 2 ? 1 : 0) + (std::abs(l) == 2 ? 1 : 0));
  }

  // Every way to turn move `i` with trick `t` from state `s`. Where the
  // hands end up after the last move is no strain: the alg is over.
  template <typename F>
  void edges(std::size_t i, std::size_t s, int t, F &&visit) const {
    const bool last = i + 1 == all_.size();
    const int r0 = space_.right(s), l0 = space_.left(s);
    static const GripTrick kNone{"", Hand::Either, Finger::Hands, "",  kAnyGrip,
                                 0,  false,        0.0,           true};
    const GripTrick &k =
        t >= 0 ? model_.tricks[static_cast<std::size_t>(t)] : kNone;
    const double base = t >= 0 ? k.cost : model_.otherMove;
    const int slot = t >= 0 ? fingerSlot(k) : 0;
    const double same =
        slot != 0 && slot == space_.slot(s) ? model_.sameFinger : 0.0;
    auto regripCost = [&](int from, int to, bool hidden) {
      if (from == to) {
        return 0.0;
      }
      return (hidden ? model_.hiddenRegrip : model_.regrip) +
             model_.regripStep * (std::abs(from - to) - 1);
    };
    for (int r = kGripMin; r <= kGripMax; ++r) {
      if (k.hand == Hand::Right && !(k.from & gripBit(r))) {
        continue;
      }
      if (k.reset && k.hand != Hand::Right && r != r0) {
        continue; // no point regripping before letting go
      }
      double cr = regripCost(r0, r, k.hand == Hand::Left);
      for (int l = kGripMin; l <= kGripMax; ++l) {
        if (k.hand == Hand::Left && !(k.from & gripBit(l))) {
          continue;
        }
        if (k.reset && k.hand != Hand::Left && l != l0) {
          continue;
        }
        double cl = regripCost(l0, l, k.hand == Hand::Right);
        int r1 = r, l1 = l;
        if (k.hand == Hand::Right) {
          r1 += k.turn;
        } else if (k.hand == Hand::Left) {
          l1 += k.turn;
        }
        // A reset: the hands that don't do the trick let go and take the
        // cube again home, hidden while one hand turns it.
        double letGo = 0.0;
        if (k.reset) {
          const bool one = k.hand == Hand::Right || k.hand == Hand::Left;
          if (k.hand != Hand::Right) {
            letGo += one ? regripCost(r1, 0, true) : 0.0;
            r1 = 0;
          }
          if (k.hand != Hand::Left) {
            letGo += one ? regripCost(l1, 0, true) : 0.0;
            l1 = 0;
          }
        }
        if (r1 < kGripMin || r1 > kGripMax || l1 < kGripMin || l1 > kGripMax) {
          continue;
        }
        double strain = last ? 0.0
                             : model_.strain * ((std::abs(r1) == 2 ? 1 : 0) +
                                                (std::abs(l1) == 2 ? 1 : 0));
        visit(Edge{space_.id(r1, l1, slot), t, r, l,
                   base + cr + cl + letGo + strain + same});
      }
    }
  }

private:
  const GripModel &model_;
  Space space_;
  std::vector<std::vector<int>> all_;     // tricks that turn each move
  std::vector<std::vector<int>> allowed_; // with the forced ones
};

struct Back {
  std::size_t from = 0;
  Edge edge;
};

} // namespace

GripResult planGrips(const Alg &alg, const GripModel &model,
                     const GripChoice &choice, bool withOptions) {
  GripResult out;
  Planner pl(alg, model, choice);
  const std::size_t n = pl.moves();
  const std::size_t S = Space::size();

  // Forward: the cheapest way to each state before each move.
  std::vector<std::vector<double>> fwd(n + 1, std::vector<double>(S, kInf));
  std::vector<std::vector<Back>> back(n + 1, std::vector<Back>(S));
  for (std::size_t s = 0; s < S; ++s) {
    fwd[0][s] = pl.startCost(s);
  }
  for (std::size_t i = 0; i < n; ++i) {
    for (std::size_t s = 0; s < S; ++s) {
      double c0 = fwd[i][s];
      if (c0 == kInf) {
        continue;
      }
      for (int t : pl.allowed(i)) {
        pl.edges(i, s, t, [&](const Edge &e) {
          double c = c0 + e.cost;
          if (c < fwd[i + 1][e.to]) {
            fwd[i + 1][e.to] = c;
            back[i + 1][e.to] = {s, e};
          }
        });
      }
    }
  }
  std::size_t best = 0;
  for (std::size_t s = 1; s < S; ++s) {
    if (fwd[n][s] < fwd[n][best]) {
      best = s;
    }
  }

  // The plan, from the back.
  GripPlan &plan = out.plan;
  plan.total = fwd[n][best];
  plan.steps.resize(n);
  std::size_t s = best;
  for (std::size_t i = n; i-- > 0;) {
    const Back &b = back[i + 1][s];
    GripStep &st = plan.steps[i];
    st.move = alg[i];
    st.trick = b.edge.trick;
    int r0 = pl.space().right(b.from), l0 = pl.space().left(b.from);
    st.before = {b.edge.right, b.edge.left};
    st.after = {pl.space().right(s), pl.space().left(s)};
    st.regripRight = b.edge.right != r0;
    st.regripLeft = b.edge.left != l0;
    st.cost = b.edge.cost;
    s = b.from;
  }
  plan.start = {pl.space().right(s), pl.space().left(s)};
  for (const GripStep &st : plan.steps) {
    if (st.trick >= 0) {
      plan.tricks += model.tricks[static_cast<std::size_t>(st.trick)].cost;
    } else {
      plan.tricks += model.otherMove;
      ++plan.untricked;
    }
    plan.regrips += (st.regripRight ? 1 : 0) + (st.regripLeft ? 1 : 0);
  }
  plan.extras = plan.total - plan.tricks;
  if (n == 0) {
    plan.total = plan.extras = 0.0;
  }

  if (!withOptions) {
    return out;
  }
  // Backward: the cheapest way to finish from each state before each move.
  std::vector<std::vector<double>> bwd(n + 1, std::vector<double>(S, kInf));
  std::fill(bwd[n].begin(), bwd[n].end(), 0.0);
  for (std::size_t i = n; i-- > 0;) {
    for (std::size_t s0 = 0; s0 < S; ++s0) {
      double c = kInf;
      for (int t : pl.allowed(i)) {
        pl.edges(i, s0, t, [&](const Edge &e) {
          c = std::min(c, e.cost + bwd[i + 1][e.to]);
        });
      }
      bwd[i][s0] = c;
    }
  }
  out.options.resize(n);
  for (std::size_t i = 0; i < n; ++i) {
    for (int t : pl.all(i)) {
      double c = kInf;
      for (std::size_t s0 = 0; s0 < S; ++s0) {
        if (fwd[i][s0] == kInf) {
          continue;
        }
        pl.edges(i, s0, t, [&](const Edge &e) {
          c = std::min(c, fwd[i][s0] + e.cost + bwd[i + 1][e.to]);
        });
      }
      if (c < kInf) {
        out.options[i].push_back({t, c});
      }
    }
    auto &opts = out.options[i];
    std::stable_sort(opts.begin(), opts.end(),
                     [](const GripOption &a, const GripOption &b) {
                       return a.total < b.total;
                     });
    // Entries of one trick from different grips: the cheapest only.
    std::vector<GripOption> kept;
    for (const GripOption &o : opts) {
      bool seen = std::any_of(kept.begin(), kept.end(), [&](const auto &k) {
        return k.trick >= 0 && o.trick >= 0 &&
               trickText(model.tricks[static_cast<std::size_t>(k.trick)]) ==
                   trickText(model.tricks[static_cast<std::size_t>(o.trick)]);
      });
      if (!seen) {
        kept.push_back(o);
      }
    }
    opts = std::move(kept);
  }
  return out;
}

double gripCost(const Alg &alg, const GripModel &model) {
  Planner pl(alg, model, {});
  const std::size_t S = Space::size();
  std::vector<double> cur(S), next(S);
  for (std::size_t s = 0; s < S; ++s) {
    cur[s] = pl.startCost(s);
  }
  for (std::size_t i = 0; i < pl.moves(); ++i) {
    std::fill(next.begin(), next.end(), kInf);
    for (std::size_t s = 0; s < S; ++s) {
      if (cur[s] == kInf) {
        continue;
      }
      for (int t : pl.allowed(i)) {
        pl.edges(i, s, t, [&](const Edge &e) {
          next[e.to] = std::min(next[e.to], cur[s] + e.cost);
        });
      }
    }
    cur.swap(next);
  }
  if (pl.moves() == 0) {
    return 0.0;
  }
  return *std::min_element(cur.begin(), cur.end());
}

GripCostDp::GripCostDp(const GripModel &model)
    : model_(&model), best_(Space::size()) {
  Planner pl({}, model, {});
  for (std::size_t s = 0; s < Space::size(); ++s) {
    best_[s] = pl.startCost(s);
  }
}

void GripCostDp::push(Move m) {
  // A planner for the move alone turns it as the last move, without the
  // strain of where it ends; the strain of the move before, no longer
  // last, is added first.
  Planner pl({m}, *model_, {});
  std::vector<double> next(Space::size(), kInf);
  for (std::size_t s = 0; s < Space::size(); ++s) {
    if (best_[s] == kInf) {
      continue;
    }
    double c0 = best_[s];
    if (!empty_) {
      c0 += model_->strain * ((std::abs(Space::right(s)) == 2 ? 1 : 0) +
                              (std::abs(Space::left(s)) == 2 ? 1 : 0));
    }
    for (int t : pl.allowed(0)) {
      pl.edges(0, s, t, [&](const Edge &e) {
        next[e.to] = std::min(next[e.to], c0 + e.cost);
      });
    }
  }
  best_.swap(next);
  cost_ = *std::min_element(best_.begin(), best_.end());
  empty_ = false;
}

std::string gripPlanText(const GripPlan &plan, const GripModel &model) {
  auto grips = [](Grip g) {
    return "right thumb " + std::string(gripName(g.right)) + ", left thumb " +
           std::string(gripName(g.left));
  };
  std::string out = "Start: " + grips(plan.start) + "\n";
  for (const GripStep &st : plan.steps) {
    const GripTrick *t = st.trick >= 0
                             ? &model.tricks[static_cast<std::size_t>(st.trick)]
                             : nullptr;
    auto regrip = [&](const char *hand, int to, Hand mover) {
      out += "  regrip the ";
      out += hand;
      out += " hand to ";
      out += gripName(to);
      if (t && t->hand == mover) {
        out += " (while the other hand turns)";
      }
      out += "\n";
    };
    if (st.regripRight) {
      regrip("right", st.before.right, Hand::Left);
    }
    if (st.regripLeft) {
      regrip("left", st.before.left, Hand::Right);
    }
    std::string m = toString(st.move);
    out += m;
    out += std::string(m.size() < 4 ? 4 - m.size() : 1, ' ');
    if (t) {
      out += trickText(*t);
      if (t->hand == Hand::Right && st.after.right != st.before.right) {
        out += " (right thumb ";
        out += gripName(st.after.right);
        out += ")";
      } else if (t->hand == Hand::Left && st.after.left != st.before.left) {
        out += " (left thumb ";
        out += gripName(st.after.left);
        out += ")";
      }
    } else {
      out += "no trick for this move";
    }
    out += "\n";
  }
  return out;
}

Alg spellFromPlan(const Alg &alg, const GripModel &model) {
  // Each half turn is tried both ways with the rest as they stand, keeping
  // the spelling of the cheaper whole plan (the current one on a tie), until
  // a pass changes nothing: the spellings interact through the grips.
  Alg out = alg;
  auto halfTurn = [](Move m) { return m.amount == 2; };
  if (std::ranges::none_of(out, halfTurn)) {
    return out;
  }
  double best = gripCost(out, model);
  for (int pass = 0; pass < 4; ++pass) {
    bool changed = false;
    for (Move &m : out) {
      if (!halfTurn(m)) {
        continue;
      }
      Move other = m;
      other.written = writtenTurns(m) > 0 ? -2 : 0; // 0 is the plain R2
      Move was = m;
      m = other;
      double cost = gripCost(out, model);
      if (cost < best - 1e-9) {
        best = cost;
        changed = true;
      } else {
        m = was;
      }
    }
    if (!changed) {
      break;
    }
  }
  return out;
}

} // namespace vcube
