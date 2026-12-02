#include "train/ergonomics.hpp"
#include "train/grips.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <string>

using namespace vcube;

namespace {

GripPlan plan(const std::string &alg, const GripChoice &choice = {}) {
  return planGrips(parseAlgOrEmpty(alg), standardGripModel(), choice).plan;
}

// "right index flick" ... for each move.
std::vector<std::string> tricks(const GripPlan &p) {
  GripModel m = standardGripModel();
  std::vector<std::string> out;
  for (const GripStep &s : p.steps) {
    out.push_back(s.trick >= 0
                      ? trickText(m.tricks[static_cast<std::size_t>(s.trick)])
                      : "none");
  }
  return out;
}

} // namespace

TEST_CASE("grip names and masks", "[grips]") {
  CHECK(gripName(0) == "home");
  CHECK(gripName(-2) == "far down");
  CHECK(gripFromName(" up ") == 1);
  CHECK(gripFromName("+2") == 2);
  CHECK_FALSE(gripFromName("sideways"));
  CHECK(gripMaskText(gripBit(0) | gripBit(1)) == "home, up");
  CHECK(gripMaskText(kAnyGrip) == "any");
  CHECK(gripMaskFromText("home, up") == (gripBit(0) | gripBit(1)));
  CHECK(gripMaskFromText("") == kAnyGrip);
  CHECK(gripMaskFromText("-1,0") == (gripBit(-1) | gripBit(0)));
  CHECK_FALSE(gripMaskFromText("home, nowhere"));
  CHECK(handFromId("left") == Hand::Left);
  CHECK(fingerFromId("ring") == Finger::Ring);
}

TEST_CASE("the sexy move and sune need no regrips", "[grips]") {
  GripPlan p = plan("R U R' U'");
  CHECK(p.regrips == 0);
  CHECK(p.start == Grip{0, 0});
  CHECK(tricks(p) ==
        std::vector<std::string>{"right wrist", "right index flick",
                                 "right wrist", "left index flick"});
  CHECK(p.steps[0].after.right == 1);
  CHECK(p.total == Catch::Approx(4.0));

  // U2' is the left index double flick, U2 the right one.
  GripPlan sune = plan("R U R' U R U2' R'");
  CHECK(sune.regrips == 0);
  CHECK(sune.steps[5].trick >= 0);
  CHECK(tricks(sune)[5] == "left index double flick");
  GripPlan right = plan("R U R' U R U2 R'");
  CHECK(right.regrips == 0);
  CHECK(tricks(right)[5] == "right index double flick");
}

TEST_CASE("T perm: F from the top after R', F' with a right push", "[grips]") {
  GripPlan p = plan("R U R' U' R' F R2 U' R' U' R U R' F'");
  auto t = tricks(p);
  CHECK(t[5] == "right index push from the top");
  CHECK(t[6] == "right wrist up");
  // The thumb from home, or the index with the thumb down after a hidden
  // regrip: the same cost.
  CHECK((t[13] == "right thumb push" || t[13] == "right index push"));
  CHECK(p.regrips <= 1);
  CHECK(p.total == Catch::Approx(15.1));
  CHECK(p.untricked == 0);
}

TEST_CASE("R2-heavy algs start with the thumb down or up", "[grips]") {
  // R2 from home would go far up: starting a step off home is cheaper.
  GripPlan p = plan("R2 U R U R' U' R' U' R' U R'");
  CHECK(p.start.right != 0);
  CHECK(std::abs(p.start.right) < 2);
}

TEST_CASE("the standard profile turns F and B from above and below",
          "[grips]") {
  // Thumb up after R: the ring finger flicks F2' from below, both times,
  // with the left ring finger on D' and D while the right thumb is down.
  GripPlan p = plan("U' R2' D' R U' R F2' R' U R F2' R2' D R2");
  CHECK(p.regrips == 0);
  CHECK(p.untricked == 0);
  CHECK(p.start == Grip{1, 0});
  auto t = tricks(p);
  CHECK(t[1] == "right wrist down");
  CHECK(t[2] == "left ring push");
  CHECK(t[6] == "right ring double flick");
  CHECK(t[10] == "right ring double flick");
  CHECK(t[12] == "left ring pull");
  CHECK(t[13] == "right wrist up");

  // B from below with the index (thumb up), from the top with the ring
  // finger (thumb down).
  auto b = tricks(plan("R B2 R' U R' B' R"));
  CHECK(b[1] == "right index double flick");
  CHECK(b[5] == "right ring flick");
  CHECK(tricks(plan("R' B2' R"))[1] == "right ring double flick");

  // No thumb double pushes, no ring pulls on B from home, M with either
  // ring finger.
  bool leftM = false;
  for (const GripTrick &k : standardGripModel().tricks) {
    CHECK_FALSE((k.move.starts_with("F2") && k.finger == Finger::Thumb));
    if (k.move[0] == 'B') {
      CHECK_FALSE((k.from & gripBit(0)));
    }
    if (k.move[0] == 'M') {
      CHECK(k.finger == Finger::Ring);
      leftM = leftM || k.hand == Hand::Left;
    }
  }
  CHECK(leftM);
}

TEST_CASE("F R U R' U' F' starts with the thumb down", "[grips]") {
  GripPlan p = plan("F R U R' U' F'");
  CHECK(p.start == Grip{-1, 0});
  CHECK(p.regrips == 0);
  auto t = tricks(p);
  CHECK(t[0] == "right index push from the top");
  CHECK(t[4] == "left index flick");
  CHECK(t[5] == "right index push");
  CHECK(p.steps[5].before.right == -1);
}

TEST_CASE("three R turns one way take one hidden regrip", "[grips]") {
  // Ua: thumb down to start, back down while the left hand pushes U, and
  // the last R2 is turned from home, wherever that leaves the thumb.
  GripPlan p = plan("R U' R U R U R U' R' U' R2");
  CHECK(p.start.right == -1);
  CHECK(p.regrips == 1);
  CHECK(p.steps[3].regripRight);
  CHECK(tricks(p)[3] == "left index push");
  CHECK(p.steps[10].before.right == 0);
  CHECK(std::abs(p.steps[10].after.right) == 2);
  // Mid-alg the same R2 is a strain.
  GripModel m = standardGripModel();
  CHECK(planGrips(parseAlgOrEmpty("R2 U"), m).plan.start.right != 0);
  CHECK(planGrips(parseAlgOrEmpty("R2"), m).plan.total == Catch::Approx(1.5));
}

TEST_CASE("regrips hide behind the other hand's moves", "[grips]") {
  GripModel m = standardGripModel();
  // F after R needs the thumb down (or a thumb or reach trick): the right
  // hand can regrip while the left flicks U'.
  GripPlan p = planGrips(parseAlgOrEmpty("R U' F"), m).plan;
  CHECK(p.total < 1.0 + 1.0 + 1.3 + m.regrip);
}

TEST_CASE("forced tricks and the options for each move", "[grips]") {
  GripModel m = standardGripModel();
  Alg alg = parseAlgOrEmpty("R U R' D R U' R' D'");
  GripResult r = planGrips(alg, m, {}, true);
  REQUIRE(r.options.size() == alg.size());
  // The best option of each move is the plan's own trick and total.
  for (std::size_t i = 0; i < alg.size(); ++i) {
    REQUIRE_FALSE(r.options[i].empty());
    CHECK(r.options[i].front().total == Catch::Approx(r.plan.total));
    CHECK(r.options[i].front().trick == r.plan.steps[i].trick);
  }
  // D can be turned by either hand; forcing the other one costs more and
  // the forced plan's total is that option's.
  REQUIRE(r.options[3].size() >= 2);
  const GripOption &other = r.options[3][1];
  GripChoice c;
  c.forced = {-1, -1, -1, other.trick};
  GripPlan forced = planGrips(alg, m, c).plan;
  CHECK(forced.steps[3].trick == other.trick);
  CHECK(forced.total == Catch::Approx(other.total));
  CHECK(forced.total >= r.plan.total);
}

TEST_CASE("moves with no trick, rotations and turned-off tricks", "[grips]") {
  GripModel m = standardGripModel();
  for (auto &t : m.tricks) {
    if (t.move == "E") {
      t.on = false;
    }
  }
  GripPlan p = planGrips(parseAlgOrEmpty("R E R'"), m).plan;
  CHECK(p.untricked == 1);
  CHECK(p.steps[1].trick == -1);
  CHECK(p.total >= m.otherMove + 2.0);

  // A rotation sets both hands home.
  GripPlan rot = planGrips(parseAlgOrEmpty("R y R"), m).plan;
  CHECK(rot.steps[1].after == Grip{0, 0});

  // With the left flick off, U' goes to the right index push.
  for (auto &t : m.tricks) {
    if (t.move == "U'" && t.hand == Hand::Left) {
      t.on = false;
    }
  }
  GripPlan off = planGrips(parseAlgOrEmpty("U'"), m).plan;
  REQUIRE(off.steps[0].trick >= 0);
  CHECK(m.tricks[static_cast<std::size_t>(off.steps[0].trick)].hand ==
        Hand::Right);

  CHECK(planGrips({}, m).plan.total == 0.0);
  CHECK(gripCost({}, m) == 0.0);
}

TEST_CASE("x is a right wrist turn, not a regrip of both hands", "[grips]") {
  // R2' after x: the thumb goes up and back down. (Written R2, the half
  // turn is clockwise and the thumb has to start lower.)
  GripPlan p = plan("x R2' F R F' R U2 r' U r U2 x'");
  CHECK(tricks(p)[0] == "right wrist");
  CHECK(p.steps[0].before.right == 0);
  CHECK(p.steps[0].after.right == 1);
  CHECK_FALSE(p.steps[0].regripRight);
}

TEST_CASE("two-hand regrips still send both hands home", "[grips]") {
  GripModel m = standardGripModel();
  int both = -1; // index of the "both hands regrip" y trick
  for (std::size_t i = 0; i < m.tricks.size(); ++i)
    if (m.tricks[i].move == "y" && m.tricks[i].hand == Hand::Both)
      both = int(i);
  REQUIRE(both >= 0);
  GripPlan p =
      planGrips(parseAlgOrEmpty("R y R"), m, GripChoice{{-1, both}}).plan;
  CHECK(p.steps[1].after == Grip{0, 0});
}

TEST_CASE("gripCost matches the plan and grip profiles score with it",
          "[grips]") {
  GripModel m = standardGripModel();
  for (const char *a :
       {"R U R' U'", "R2 D' R U2 R' D R U2 R", "F R U R' U' F'",
        "R U2 R2 F R F' U2 R' F R F'", "r U R' U' r' F R F'", "M' U M U2"}) {
    Alg alg = parseAlgOrEmpty(a);
    CHECK(gripCost(alg, m) == Catch::Approx(planGrips(alg, m).plan.total));
    GripCostDp dp(m);
    CHECK(dp.cost() == 0.0);
    for (std::size_t i = 0; i < alg.size(); ++i) {
      dp.push(alg[i]);
      CHECK(dp.cost() == Catch::Approx(gripCost(slice(alg, 0, i + 1), m)));
    }
  }
  const ErgoProfile &g = builtinErgoProfiles().front();
  REQUIRE(g.grips);
  CHECK(g.name == kGripProfileName);
  Alg sexy = parseAlgOrEmpty("R U R' U'");
  CHECK(ergoTotal(sexy, g) == Catch::Approx(ergoScore(sexy, g).total));
  CHECK(ergoScore(parseAlgOrEmpty("R U R' U'"), g).total <
        ergoScore(parseAlgOrEmpty("B U B' U'"), g).total);
}

TEST_CASE("the plan as text", "[grips]") {
  GripModel m = standardGripModel();
  std::string text = gripPlanText(plan("R U R' U'"), m);
  CHECK(text.rfind("Start: right thumb home, left thumb home\n", 0) == 0);
  CHECK(text.find("R   right wrist (right thumb up)\n") != std::string::npos);
  CHECK(text.find("U   right index flick\n") != std::string::npos);
}

TEST_CASE("F' has a right index push with the thumb down", "[grips]") {
  GripModel m = standardGripModel();
  GripResult r =
      planGrips(parseAlgOrEmpty("r' D' F r U' r' F' D r2 U r' U' r' F r F'"), m,
                {}, true);
  REQUIRE(r.options.size() > 6);
  bool push = false;
  for (const GripOption &o : r.options[6]) {
    push = push || (o.trick >= 0 &&
                    trickText(m.tricks[static_cast<std::size_t>(o.trick)]) ==
                        "right index push");
  }
  CHECK(push);
}

TEST_CASE("half turns are turned the way they are written", "[grips]") {
  GripModel m = standardGripModel();
  auto trick = [&](const GripPlan &p, std::size_t i) -> const GripTrick & {
    REQUIRE(p.steps[i].trick >= 0);
    return m.tricks[static_cast<std::size_t>(p.steps[i].trick)];
  };
  CHECK(trick(plan("R2"), 0).turn == 2);
  CHECK(trick(plan("R2'"), 0).turn == -2);
  CHECK(trick(plan("R U R' U R U2' R'"), 5).hand == Hand::Left);
  CHECK(trick(plan("R3"), 0).move == "R3");
  CHECK(trick(plan("R3'"), 0).move == "R3'");
  // R3 is three quarters of the wrist, from the thumb down or far down.
  GripPlan r3 = plan("R3");
  CHECK(r3.steps[0].before.right < 0);
  CHECK(r3.steps[0].after.right == r3.steps[0].before.right + 3);
}

TEST_CASE("every slice and wide move has a trick", "[grips]") {
  for (const char *a :
       {"M",   "M'",  "M2",  "M2'", "S",   "S'",  "S2",  "S2'", "E",
        "E'",  "E2",  "E2'", "u",   "u'",  "u2",  "u2'", "d",   "d'",
        "d2",  "d2'", "f",   "f'",  "f2",  "f2'", "b",   "b'",  "b2",
        "b2'", "l",   "l'",  "l2",  "l2'", "r2'", "L2'", "U2'", "D2'",
        "F2'", "B2'", "x2'", "y2'", "z2'", "L3",  "L3'"}) {
    INFO(a);
    CHECK(plan(a).untricked == 0);
  }
}

TEST_CASE("the user's algs have a trick for every move", "[grips]") {
  for (const char *a :
       {"R2 U R U R' U' R3 U' R' U R'", "R U R' U R' U' R2 U' R' U R' U R",
        "x R2 F R F' R U2 r' U r U2 x'",
        "r' D' F r U' r' F' D r2 U r' U' r' F r F'"}) {
    INFO(a);
    CHECK(plan(a).untricked == 0);
  }
}

TEST_CASE("a plan shows which way a half turn goes", "[grips]") {
  GripModel m = standardGripModel();
  std::string text = gripPlanText(plan("R2'"), m);
  CHECK(text.find("R2'") != std::string::npos);
  CHECK(text.find("down") != std::string::npos);
  std::string up = gripPlanText(plan("R2"), m);
  CHECK(up.find("up") != std::string::npos);
  CHECK(up.find("down") == std::string::npos);
}

TEST_CASE("half turns are spelled from their plan", "[grips]") {
  GripModel m = standardGripModel();
  Alg in = parseAlgOrEmpty("R U R' U R U2 R'");
  Alg out = spellFromPlan(in, m);
  CHECK(sameTurns(out, in));
  Alg other = in;
  other[5] = parseAlgOrEmpty("U2'")[0];
  CHECK(gripCost(other, m) < gripCost(in, m));
  // The cheaper spelling is chosen: a left index double flick here.
  CHECK(toString(out) == "R U R' U R U2' R'");
  // Other moves are unchanged, and an alg with no half turn is returned as is.
  CHECK(spellFromPlan(parseAlgOrEmpty("R U R' U'"), m) ==
        parseAlgOrEmpty("R U R' U'"));
  // A half turn written the expensive way is respelled.
  GripModel only = m;
  for (GripTrick &t : only.tricks) {
    t.on = t.move != "R2";
  }
  CHECK(toString(spellFromPlan(parseAlgOrEmpty("R2 U"), only)) == "R2' U");
}

TEST_CASE("rotations, wide moves and slices aren't punished", "[grips]") {
  GripModel m = standardGripModel();
  // A rotation and wide moves cost no more than the same turns without
  // them, in the fixed frame, written with the half turn the hands turn
  // (R2' after the x takes the thumb back down).
  Alg rotated = parseAlgOrEmpty("x R2' F R F' R U2 r' U r U2 x'");
  Alg fixed = fixedFrame(rotated);
  INFO(toString(fixed));
  CHECK(gripCost(rotated, m) <= gripCost(fixed, m));
  // M U Sune is within a quarter of R U Sune.
  double slices = gripCost(parseAlgOrEmpty("M' U M U2 M' U M"), m);
  double faces = gripCost(parseAlgOrEmpty("R U R' U R U2 R'"), m);
  CHECK(slices <= faces * 1.25);
  CHECK(slices >= faces * 0.75);
}

// Written R2 (clockwise, strict notation), the half turn after the x takes
// the thumb from up past far up: the plan starts it far down and regrips
// once, which no fair cost of x makes up for (ruling R9). Kept as a known
// failure: if it starts passing, this tag fails and should go.
TEST_CASE("x R2 F R ... as written costs more than its fixed frame",
          "[grips][!shouldfail]") {
  GripModel m = standardGripModel();
  Alg rotated = parseAlgOrEmpty("x R2 F R F' R U2 r' U r U2 x'");
  CHECK(gripCost(rotated, m) <= gripCost(fixedFrame(rotated), m));
}
