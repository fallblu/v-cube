#include "train/case_logic.hpp"
#include "train/grips.hpp"
#include "train/move_set.hpp"
#include "train/respell.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>

using namespace vcube;

TEST_CASE("respelling keeps an alg that is already cheap", "[respell]") {
  GripModel m = standardGripModel();
  Alg alg = parseAlgOrEmpty("R U R' U'");
  CHECK(respellForHands(alg, m) == alg);
  CHECK(respellForHands({}, m).empty());
}

TEST_CASE("respelling is never costlier and solves the same", "[respell]") {
  GripModel m = standardGripModel();
  const char *algs[] = {
      "L' U R U' L U R' U'",
      "F R U R' U' F'",
      "x R2 F R F' R U2 r' U r U2 x'",
      "R U R' U R U2 R'",
      "R U2 R' U' R U' R'",
      "F R U R' U' R U R' U' F'",
      "R U R' U' R' F R F'",
      "r U R' U' r' F R F'",
      "R2 D R' U2 R D' R' U2 R'",
      "R U2 R2 U' R2 U' R2 U2 R",
      "F R' F' r U R U' r'",
      "R' U' R U' R' U2 R",
      "M2 U M2 U2 M2 U M2",
      "R U' R U R U R U' R' U' R2",
      "R2 U R U R' U' R' U' R' U R'",
      "x R' U R' D2 R U' R' D2 R2 x'",
      "R U R' U' R' F R2 U' R' U' R U R' F'",
      "R' U R' U' y R' F' R2 U' R' U R' F R F",
      "F R U' R' U' R U R' F' R U R' U' R' F R F'",
      "R' U L' U2 R U' R' U2 R L",
  };
  for (const char *text : algs) {
    CAPTURE(text);
    Alg alg = parseAlgOrEmpty(text);
    REQUIRE_FALSE(alg.empty());
    Alg out = respellForHands(alg, m);
    CAPTURE(toString(out));
    CHECK(gripCost(out, m) <= gripCost(alg, m));
    CHECK(htmCount(out) == htmCount(alg));
    auto fit = fitAlg(stateSolvedBy(alg), out, PieceMask{}, Aufs::None);
    REQUIRE(fit);
    CHECK(fit->before == 0);
    CHECK(fit->after == 0);
  }
}

TEST_CASE("respelling renames slices, rotations and wide turns", "[respell]") {
  GripModel m = standardGripModel();
  for (const char *text :
       {"M' U M U2 M' U M", "y' R' U' F' R U R' U' R' F R2 U' R' U' R U R' U R",
        "r U R' U R U2 r'", "R U R' y R' F R U' R' F' R",
        "S R U R' U' R' F R f'", "z D' R2 D R2 U R' D' R U' R U R' D R U' z'",
        "l' U' L U R U' r' F"}) {
    CAPTURE(text);
    Alg alg = parseAlgOrEmpty(text);
    REQUIRE_FALSE(alg.empty());
    Alg out = respellForHands(alg, m);
    CAPTURE(toString(out));
    CHECK(gripCost(out, m) <= gripCost(alg, m));
    auto fit = fitAlg(stateSolvedBy(alg), out, PieceMask{}, Aufs::None);
    REQUIRE(fit);
    CHECK(fit->before == 0);
    CHECK(fit->after == 0);
  }
}

TEST_CASE("respelling makes a costly alg cheaper", "[respell]") {
  GripModel m = standardGripModel();
  Alg alg = parseAlgOrEmpty("x R2 F R F' R U2 r' U r U2 x'");
  Alg out = respellForHands(alg, m);
  CHECK(gripCost(out, m) < gripCost(alg, m));
}

TEST_CASE("respelling within a move set keeps to it and its counts",
          "[respell]") {
  GripModel m = standardGripModel();
  const MoveSet ru = *MoveSet::parse("R, U");
  const RespellLimits limits{&ru, false};
  for (const char *text :
       {"R U R' U R U2 R'", "R U2 R2 U' R2 U' R2 U2 R",
        "R2 U R U R' U' R' U' R' U R'", "R U' R U R U R U' R' U' R2",
        "R' U' R U' R' U2 R"}) {
    CAPTURE(text);
    Alg alg = parseAlgOrEmpty(text);
    Alg out = respellForHands(alg, m, limits);
    CAPTURE(toString(out));
    CHECK(ru.contains(out, false));
    CHECK(moveCounts(out).htm == moveCounts(alg).htm);
    CHECK(moveCounts(out).etm == moveCounts(alg).etm);
    CHECK(gripCost(out, m) <= gripCost(alg, m));
    auto fit = fitAlg(stateSolvedBy(alg), out, PieceMask{}, Aufs::None);
    REQUIRE(fit);
    CHECK(fit->before == 0);
    CHECK(fit->after == 0);
  }
  // Unlimited, some leave <R, U> and the A perm loses its rotations.
  CHECK_FALSE(ru.contains(
      respellForHands(parseAlgOrEmpty("R U2 R2 U' R2 U' R2 U2 R"), m), false));
  Alg aPerm = parseAlgOrEmpty("x R' U R' D2 R U' R' D2 R2 x'");
  CHECK(respellForHands(aPerm, m) != aPerm);
  const MoveSet faces = MoveSet::allFaces();
  Alg kept = respellForHands(aPerm, m, {&faces, false});
  CHECK(std::ranges::count_if(kept,
                              [](Move x) { return isRotation(x.type); }) == 2);
  CHECK(faces.contains(kept, true));
  CHECK(moveCounts(kept).etm == moveCounts(aPerm).etm);
}
