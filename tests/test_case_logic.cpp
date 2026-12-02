#include "train/algset.hpp"
#include "train/case_logic.hpp"

#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <set>

using namespace vcube;

namespace {

AlgSet ollLikeSet() {
  AlgSet set;
  set.id = "test";
  set.spec.free = *parseFree("LL:p");
  CaseGroup g{"Group", std::nullopt, {}};
  g.cases.push_back(
      {"sune", "Sune", stateSolvedBy(parseAlgOrEmpty("R U R' U R U2 R'")), {}});
  g.cases.push_back(
      {"t", "T", stateSolvedBy(parseAlgOrEmpty("R U R' U' R' F R F'")), {}});
  set.groups.push_back(g);
  return set;
}

} // namespace

TEST_CASE("free-piece specs round-trip through text") {
  for (std::string text :
       {"", "LL:p", "LL:p LLC:o", "LLE:p", "ALL:po", "LL:po DFR:po FR:po"}) {
    auto m = parseFree(text);
    REQUIRE(m);
    CHECK(freeToString(*m) == text);
  }
  CHECK_FALSE(parseFree("LL"));
  CHECK_FALSE(parseFree("XX:p"));
  CHECK_FALSE(parseFree("LL:q"));
}

TEST_CASE("a free spec that contradicts itself is widened as drills do") {
  // The last-layer edges trade places, so if UF may be left flipped, any of
  // them may: the edge that ends up in UF can be any of the four.
  bool widened = false;
  auto m = parseFree("LLE:p UF:o", &widened);
  REQUIRE(m);
  CHECK(widened);
  CHECK(freeToString(*m) == "LLE:po");
  // A drill state of that mask passes the check of an alg that solves it.
  Rng rng(7);
  for (int i = 0; i < 50; ++i) {
    CubieCube s = randomState(*m, rng);
    CHECK(withinMask(s, *m));
  }
  parseFree("LL:p", &widened);
  CHECK_FALSE(widened);
}

TEST_CASE("algs are fitted with the AUFs they need") {
  CubieCube tperm =
      stateSolvedBy(parseAlgOrEmpty("R U R' U' R' F R2 U' R' U' R U R' F'"));
  PieceMask none;
  auto fit = fitAlg(
      tperm, parseAlgOrEmpty("R U R' U' R' F R2 U' R' U' R U R' F'"), none);
  REQUIRE(fit);
  CHECK(fit->before == 0);
  CHECK(fit->after == 0);
  // The same case seen after a U2 needs a U2 first.
  CubieCube turned = tperm * uTurn(2);
  fit = fitAlg(turned, parseAlgOrEmpty("R U R' U' R' F R2 U' R' U' R U R' F'"),
               none);
  REQUIRE(fit);
  CHECK(fit->before == 2);
  // Jb solves T's case? No: different case.
  CHECK_FALSE(fitAlg(
      tperm, parseAlgOrEmpty("R U R' F' R U R' U' R' F R2 U' R'"), none));
  // A rotated version of the alg still fits.
  CHECK(fitAlg(tperm,
               parseAlgOrEmpty("y2 L U L' U' L' B L2 U' L' U' L U L' B' y2"),
               none));
  CHECK(fitAlg(
      tperm, parseAlgOrEmpty("y2 L U L' U' L' B L2 U' L' U' L U L' B'"), none));
  CHECK(withAufs("R U R'", {3, 2}) == "(U') R U R' (U2)");
}

TEST_CASE("AUFs are written beside the alg's own U turns") {
  // A fitted AUF is a note of its own: U turns the alg was written with
  // are kept as they are.
  CHECK(withAufs("U (R U' R')", {1, 0}) == "(U) U (R U' R')");
  CHECK(withAufs("(U2) L U2 L'", {3, 0}) == "(U') (U2) L U2 L'");
  CHECK(withAufs("U R U' R'", {1, 0}) == "(U) U R U' R'");
  CHECK(withAufs("(U) R U R'", {3, 0}) == "(U') (U) R U R'");
  CHECK(withAufs("U U2 R", {2, 0}) == "(U2) U U2 R");
  // ...and at the end.
  CHECK(withAufs("R U R' U'", {0, 1}) == "R U R' U' (U)");
  CHECK(withAufs("R U R' (U2)", {0, 3}) == "R U R' (U2) (U')");
  // Without a fitted AUF the alg is left as written.
  CHECK(withAufs("(U2) L U2 L' U", {0, 0}) == "(U2) L U2 L' U");
  CHECK(withAufs("(U2) L U2 L'", {0, 2}) == "(U2) L U2 L' (U2)");
  CHECK(withAufs("U'D R", {1, 0}) == "(U) U'D R");
  CHECK(withAufs("U2", {1, 0}) == "(U) U2");
  CHECK(withAufs("U [R, U] U", {1, 1}) == "(U) U [R, U] U (U)");
}

TEST_CASE("AUFs are written outside an alg's comments") {
  // After the moves, not after the comment, where it would be part of it.
  CHECK(withAufs("R U R' // sexy", {0, 1}) == "R U R' (U) // sexy");
  CHECK(withAufs("R U R' // sexy", {3, 2}) == "(U') R U R' (U2) // sexy");
  CHECK(withAufs("R U R' // sexy", {0, 0}) == "R U R' // sexy");
  // A comment's words are no moves: the AUF goes before the comment.
  CHECK(withAufs("R U R' // then U", {0, 1}) == "R U R' (U) // then U");
  CHECK(withAufs("R U R' U // then U", {0, 1}) == "R U R' U (U) // then U");
  CHECK(withAufs("U // U first\nR U R'", {1, 0}) == "(U) U // U first\nR U R'");
  // Moves on the lines after a comment are still the alg's.
  CHECK(withAufs("R U // one\nR' U' // two", {0, 2}) ==
        "R U // one\nR' U' (U2) // two");
  CHECK(withAufs("(R U // (in\nR') U2", {0, 1}) == "(R U // (in\nR') U2 (U)");
  CHECK(withAufs("R U R'//sexy", {0, 1}) == "R U R' (U) //sexy");
  for (const std::string alg :
       {"R U R' // sexy", "R U // one\nR' U' // then U", "U R U' R' // U"}) {
    for (int before = 0; before < 4; ++before) {
      for (int after = 0; after < 4; ++after) {
        INFO(alg << " " << before << " " << after);
        Alg expected = parseAlgOrEmpty(aufText(before));
        Alg moves = parseAlgOrEmpty(alg);
        expected.insert(expected.end(), moves.begin(), moves.end());
        Alg last = parseAlgOrEmpty(aufText(after));
        expected.insert(expected.end(), last.begin(), last.end());
        ParseResult shown = parseAlg(withAufs(alg, {before, after}));
        REQUIRE(shown);
        CHECK(simplify(shown.alg) == simplify(expected));
      }
    }
  }
}

TEST_CASE("the written AUFs still solve the case") {
  PieceMask ll = *parseFree("LL:p LLC:o");
  CubieCube s = stateSolvedBy(parseAlgOrEmpty("(U2) L U2 L'"));
  // The same case seen a U turn later.
  CubieCube later = s * uTurn(1);
  std::string alg = "(U2) L U2 L'";
  auto fit = fitAlg(later, parseAlgOrEmpty(alg), ll);
  REQUIRE(fit);
  std::string shown = withAufs(alg, *fit);
  CHECK(shown == "(U') (U2) L U2 L'");
  CHECK(withinMask(testing::after(later, parseAlgOrEmpty(shown)), ll));
}

TEST_CASE("the case an alg solves allows for the alg's cube rotations") {
  PieceMask none;
  for (const char *text : {"R U R' U' R' F R2 U' R' U' R U R' F'",
                           "x R U R' U' R' F R2 U' R' U' R U R' F'",
                           "z' y R U R' U' R' F R2 U' R' U' R U R' F'",
                           "R U R' U' x' R' F R2 U' R' U' R U R' F' x",
                           "x R2 D2 R U R' D2 R U' R x'"}) {
    INFO(text);
    Alg alg = parseAlgOrEmpty(text);
    auto fit = fitAlg(stateSolvedBy(alg), alg, none);
    REQUIRE(fit);
    CHECK(fit->before == 0);
    CHECK(fit->after == 0);
  }
}

TEST_CASE("learn cases come from any side when the set allows AUFs") {
  AlgSet set = ollLikeSet();
  const AlgCase &sune = *set.findCase("sune");
  Rng rng(3);
  std::set<std::string> seen;
  for (int i = 0; i < 200; ++i) {
    CubieCube s = withRandomAufs(set, sune.state, rng);
    CHECK(fitAlg(s, parseAlgOrEmpty("R U R' U R U2 R'"), set.spec.free));
    seen.insert(s.toFacelets().toString());
  }
  CHECK(seen.size() == 16); // 4 U turns before, 4 after
  set.aufBefore = false;
  set.aufAfter = false;
  CHECK(withRandomAufs(set, sune.state, rng) == sune.state);
}

TEST_CASE("pasted algs are matched to their cases") {
  auto plan =
      planPaste(ollLikeSet(),
                readPaste("Sune: R U R' U R U2 R' / y2 L U L' U L U2 L'\n"
                          "1. F R U R' U' F'\n"
                          "(U2) R U R' U' R' F R F'\n"
                          "R U R' U R U2 R'\n"
                          "R U Q\n"),
                NewCases::Skip, 0);
  CHECK(plan.report.added == 3);
  CHECK(plan.report.duplicates == 1);
  CHECK(plan.report.unmatched.size() == 1);
  CHECK(plan.report.invalid.size() == 1);
  CHECK(plan.set.findCase("sune")->algs.size() == 2);
  CHECK(plan.set.findCase("t")->algs.size() == 1);

  plan = planPaste(plan.set, readPaste("Line: F R U R' U' F'\n"),
                   NewCases::Create, 0);
  CHECK(plan.report.created == 1);
  CHECK(plan.set.caseCount() == 3);
  CHECK(plan.set.findCase("Line"));
}

TEST_CASE("pasted lines may carry comments and copied characters") {
  auto plan =
      planPaste(ollLikeSet(),
                readPaste("Sune: R U R\xE2\x80\x99 U R U2 R' // the usual one\n"
                          "R\xC2\xA0U R' U' R' F R F'  // T / chameleon\n"),
                NewCases::Skip, 0);
  CHECK(plan.report.added == 2);
  CHECK(plan.report.invalid.empty());
  CHECK(plan.report.unmatched.empty());
  CHECK(plan.set.findCase("sune")->algs ==
        std::vector<std::string>{"R U R' U R U2 R'"});
  CHECK(plan.set.findCase("t")->algs ==
        std::vector<std::string>{"R U R' U' R' F R F'"});
}

TEST_CASE("pasted algs are matched with the set's AUF settings") {
  // Without AUFs, an alg only matches the case it solves as it stands.
  AlgSet set;
  set.id = "plain";
  set.aufBefore = false;
  set.aufAfter = false;
  CaseGroup g{"Group", std::nullopt, {}};
  g.cases.push_back(
      {"a", "A", stateSolvedBy(parseAlgOrEmpty("U R U R' U R U2 R'")), {}});
  g.cases.push_back(
      {"b", "B", stateSolvedBy(parseAlgOrEmpty("R U R' U R U2 R'")), {}});
  set.groups.push_back(g);
  auto ref = matchCase(set, parseAlgOrEmpty("R U R' U R U2 R'"));
  REQUIRE(ref);
  CHECK(set.groups[ref->group].cases[ref->index].id == "b");
  auto plan =
      planPaste(set, readPaste("R U R' U R U2 R'\n"), NewCases::Skip, 0);
  CHECK(plan.report.added == 1);
  CHECK(plan.set.findCase("b")->algs.size() == 1);
  CHECK(plan.set.findCase("a")->algs.empty());
}

TEST_CASE("a pasted alg goes to the case its line names") {
  // Two cases that the same alg solves: the line's name decides.
  AlgSet set = ollLikeSet();
  AlgCase copy = set.groups[0].cases[0];
  copy.id = "sune-2";
  copy.name = "Sune 2";
  set.groups[0].cases.push_back(copy);
  auto plan = planPaste(set,
                        readPaste("Sune 2: R U R' U R U2 R'\n"
                                  "R U R' U R U2 R'\n"
                                  "T: R U R' U R U2 R'\n"
                                  "t: F R U R' U' F'\n"),
                        NewCases::Create, 0);
  REQUIRE(plan.results.size() == 4);
  CHECK(plan.results[0].outcome == PasteOutcome::Added);
  CHECK(plan.results[0].caseId == "sune-2");
  // No name and two cases: reported, not filed.
  CHECK(plan.results[1].outcome == PasteOutcome::Ambiguous);
  CHECK(plan.results[1].candidates ==
        std::vector<std::string>{"sune", "sune-2"});
  // Named T but it solves the Sunes: reported, not filed.
  CHECK(plan.results[2].outcome == PasteOutcome::Mismatch);
  CHECK(plan.results[2].candidates.size() == 2);
  // Named t (by id) but solves no case: no stray case is made for it.
  CHECK(plan.results[3].outcome == PasteOutcome::Unmatched);
  CHECK(plan.report.added == 1);
  CHECK(plan.report.ambiguous.size() == 2);
  CHECK(plan.set.caseCount() == 3);
  CHECK(plan.set.findCase("sune")->algs.empty());
  CHECK(plan.set.findCase("sune-2")->algs.size() == 1);
  // A chosen case skips the matching.
  auto items = readPaste("R U R' U R U2 R'\n");
  items[0].caseId = "sune";
  plan = planPaste(set, items, NewCases::Skip, 0);
  CHECK(plan.results[0].outcome == PasteOutcome::Added);
  CHECK(plan.set.findCase("sune")->algs.size() == 1);
}

TEST_CASE("a pasted alg goes to the named case it solves when names repeat") {
  // Groups for different slots may use the same case names.
  AlgSet set = ollLikeSet();
  set.groups[0].cases[1].name = "Sune";
  auto plan = planPaste(set, readPaste("Sune: R U R' U' R' F R F'\n"),
                        NewCases::Skip, 0);
  CHECK(plan.results[0].outcome == PasteOutcome::Added);
  CHECK(plan.results[0].caseId == "t");
}

TEST_CASE("pasted algs that differ only in spelling are duplicates") {
  AlgSet set;
  set.id = "spelled";
  CaseGroup g{"Group", std::nullopt, {}};
  g.cases.push_back(
      {"half", "Half", stateSolvedBy(parseAlgOrEmpty("R U2 R'")), {"R U2 R'"}});
  g.cases.push_back(
      {"three", "Three", stateSolvedBy(parseAlgOrEmpty("R' U R")), {"R' U R"}});
  g.cases.push_back(
      {"halves", "Halves", stateSolvedBy(parseAlgOrEmpty("R2 U R2")), {}});
  set.groups.push_back(g);
  auto plan =
      planPaste(set, readPaste("R U2' R'\nR3 U R3'\n"), NewCases::Skip, 0);
  REQUIRE(plan.results.size() == 2);
  CHECK(plan.results[0].outcome == PasteOutcome::Duplicate);
  CHECK(plan.results[0].caseId == "half");
  CHECK(plan.results[1].outcome == PasteOutcome::Duplicate);
  CHECK(plan.results[1].caseId == "three");
  CHECK(plan.report.duplicates == 2);
  CHECK(plan.set.findCase("half")->algs == std::vector<std::string>{"R U2 R'"});

  // The case is found by the turns' effect, whatever their spelling.
  auto plain = matchCase(set, parseAlgOrEmpty("R2 U R2"));
  auto spelled = matchCase(set, parseAlgOrEmpty("R2' U R2"));
  REQUIRE(plain);
  REQUIRE(spelled);
  CHECK(set.groups[plain->group].cases[plain->index].id == "halves");
  CHECK(set.groups[spelled->group].cases[spelled->index].id == "halves");
  auto half = matchCase(set, parseAlgOrEmpty("R U2' R'"));
  REQUIRE(half);
  CHECK(set.groups[half->group].cases[half->index].id == "half");
}

TEST_CASE("pasted spreadsheet rows are name, then algs") {
  auto items = readPaste("Sune\tR U R' U R U2 R'\ty2 L U L' U L U2 L'\n"
                         "\"T\"\t\"R U R' U' R' F R F'\"\n"
                         "R U R' U R U2 R'\t\n");
  REQUIRE(items.size() == 4);
  CHECK(items[0].name == "Sune");
  CHECK(items[0].line == 1);
  CHECK(items[1].alg == "y2 L U L' U L U2 L'");
  CHECK(items[2].name == "T");
  CHECK(items[2].alg == "R U R' U' R' F R F'");
  // A single column is an ordinary line.
  CHECK(items[3].name.empty());
  CHECK(items[3].line == 3);
  CHECK(planPaste(ollLikeSet(), readPaste("Sune\tR U R' U R U2 R'\n"),
                  NewCases::Skip, 0)
            .report.added == 1);
}

TEST_CASE("pasted new cases go to the chosen group") {
  AlgSet set = ollLikeSet();
  set.groups.push_back({"Other", std::nullopt, {}});
  auto plan = planPaste(set,
                        readPaste("Line: F R U R' U' F'\n"
                                  "Line: U F R U R' U' F'\n"),
                        NewCases::Create, 0);
  CHECK(plan.results[0].outcome == PasteOutcome::NewCase);
  CHECK(plan.set.groups[0].cases.size() == 3);
  CHECK(plan.set.groups[1].cases.empty());
  // The second line names the case the first one made.
  CHECK(plan.results[1].caseId == plan.results[0].caseId);
  CHECK(plan.results[1].outcome == PasteOutcome::Added);
}

namespace {

std::vector<std::vector<std::string>> idsOf(const AlgSet &set) {
  std::vector<std::vector<std::string>> out;
  for (const auto &g : set.groups) {
    auto &ids = out.emplace_back();
    for (const auto &c : g.cases) {
      ids.push_back(c.id);
    }
  }
  return out;
}

AlgSet lettersSet() {
  AlgSet set;
  for (const char *name : {"one", "two"}) {
    set.groups.push_back({name, std::nullopt, {}});
  }
  for (const char *id : {"a", "b", "c"}) {
    set.groups[0].cases.push_back({id, id, {}, {}});
  }
  for (const char *id : {"d", "e"}) {
    set.groups[1].cases.push_back({id, id, {}, {}});
  }
  return set;
}

using Ids = std::vector<std::vector<std::string>>;

} // namespace

TEST_CASE("cases move between groups and keep their order") {
  AlgSet set = lettersSet();
  CHECK(moveCases(set, {"c", "a"}, 1, "e"));
  CHECK(idsOf(set) == Ids{{"b"}, {"d", "a", "c", "e"}});
  CHECK(moveCases(set, {"d"}, 0));
  CHECK(idsOf(set) == Ids{{"b", "d"}, {"a", "c", "e"}});
  // Before a case that moves too: before the next one that stays.
  CHECK_FALSE(moveCases(set, {"a", "c"}, 1, "a"));
  CHECK(idsOf(set) == Ids{{"b", "d"}, {"a", "c", "e"}});
  CHECK_FALSE(moveCases(set, {"a"}, 1, "c"));
  CHECK_FALSE(moveCases(set, {"a"}, 5));
}

TEST_CASE("cases shift up and down across groups") {
  AlgSet set = lettersSet();
  CHECK(shiftCases(set, {"b", "c"}, -1));
  CHECK(idsOf(set) == Ids{{"b", "c", "a"}, {"d", "e"}});
  CHECK_FALSE(shiftCases(set, {"b", "c"}, -1)); // already at the top
  CHECK(shiftCases(set, {"d"}, -1));
  CHECK(idsOf(set) == Ids{{"b", "c", "a", "d"}, {"e"}});
  CHECK(shiftCases(set, {"a", "d"}, 1));
  CHECK(idsOf(set) == Ids{{"b", "c"}, {"a", "d", "e"}});
  CHECK(shiftCases(set, {"d", "e"}, 1) == false);
}

TEST_CASE("groups are reordered") {
  AlgSet set = lettersSet();
  CHECK(moveGroup(set, 1, 0));
  CHECK(set.groups[0].name == "two");
  CHECK_FALSE(moveGroup(set, 0, 0));
  CHECK_FALSE(moveGroup(set, 0, 2));
}

TEST_CASE("masked facelets hide what the step ignores") {
  CubieCube s = stateSolvedBy(parseAlgOrEmpty("R U R' U R U2 R'"));
  DiagramMask oll{StickerMode::Orientation, StickerMode::Orientation,
                  StickerMode::Full};
  FaceletCube f = maskedFacelets(s, oll);
  int grey = 0, top = 0;
  for (int i = 0; i < kFaceletCount; ++i) {
    grey += f[i] == kMaskedColour;
    top += f[i] == 0;
  }
  CHECK(top == 9);
  CHECK(grey == 12); // the 12 LL side stickers that are not U-coloured
}

TEST_CASE("masks by piece keep F2L pieces in the top layer coloured") {
  // The case R U' R' solves has the FR pair in the top layer, and an LL
  // corner and edge in the FR slot.
  CubieCube s = stateSolvedBy(parseAlgOrEmpty("R U' R'"));
  DiagramMask byPosition{StickerMode::Hidden, StickerMode::Hidden,
                         StickerMode::Full};
  DiagramMask byPiece = byPosition;
  byPiece.byPiece = true;
  auto colouredAt = [](const FaceletCube &f, std::size_t pos, bool corner) {
    int n = 0;
    if (corner) {
      for (auto i : kCornerFacelets[pos]) {
        n += f[i] != kMaskedColour;
      }
    } else {
      for (auto i : kEdgeFacelets[pos]) {
        n += f[i] != kMaskedColour;
      }
    }
    return n;
  };
  std::size_t cornerAt = 0, edgeAt = 0;
  for (std::size_t i = 0; i < kCorners; ++i) {
    cornerAt = s.cp[i] == DFR ? i : cornerAt;
  }
  for (std::size_t i = 0; i < kEdges; ++i) {
    edgeAt = s.ep[i] == FR ? i : edgeAt;
  }
  REQUIRE(cornerAt < 4);
  REQUIRE(edgeAt < 4);
  FaceletCube pos = maskedFacelets(s, byPosition);
  CHECK(colouredAt(pos, cornerAt, true) == 0);
  CHECK(colouredAt(pos, DFR, true) == 3); // an LL corner, by position
  FaceletCube piece = maskedFacelets(s, byPiece);
  CHECK(colouredAt(piece, cornerAt, true) == 3);
  CHECK(colouredAt(piece, edgeAt, false) == 2);
  CHECK(colouredAt(piece, DFR, true) == 0);
  CHECK(colouredAt(piece, FR, false) == 0);
  // F2L pieces the step leaves free are drawn like LL pieces.
  PieceMask free = *parseFree("LL:p LLC:o DRB:po BR:p");
  FaceletCube freeBr = maskedFacelets(CubieCube{}, byPiece, free);
  CHECK(colouredAt(freeBr, DRB, true) == 0);
  CHECK(colouredAt(freeBr, BR, false) == 0);
  CHECK(colouredAt(freeBr, DFR, true) == 3);
}

TEST_CASE("what an alg leaves unsolved is counted and described by layer") {
  PieceMask none;
  PieceMask oll = *parseFree("LL:p");
  // The Sune case under OLL: three twisted corners, all in the U layer.
  CubieCube sune = stateSolvedBy(parseAlgOrEmpty("R U R' U R U2 R'"));
  Unsolved u = unsolvedPieces(sune, oll);
  CHECK(u.cornersTwisted[0] == 3);
  CHECK(u.corners() == 3);
  CHECK(u.edges() == 0);
  CHECK(describeUnsolved(u) == "leaves 3 corners twisted (U layer)");
  // The T perm with everything to solve: two corners and two edges swapped.
  CubieCube tperm =
      stateSolvedBy(parseAlgOrEmpty("R U R' U' R' F R2 U' R' U' R U R' F'"));
  u = unsolvedPieces(tperm, none);
  CHECK(u.cornersMisplaced[0] == 2);
  CHECK(u.edgesMisplaced[0] == 2);
  CHECK(describeUnsolved(u) ==
        "leaves 2 corners and 2 edges unsolved (U layer)");
  // ... but nothing under a step that leaves the LL permutation free.
  CHECK(unsolvedPieces(tperm, oll).none());
  CHECK(describeUnsolved(unsolvedPieces(tperm, oll)) == "solves the step");
  // Pieces in other layers.
  CubieCube sexy = stateSolvedBy(parseAlgOrEmpty("R U R' U'"));
  u = unsolvedPieces(sexy, none);
  CHECK(u.cornersMisplaced[2] + u.cornersTwisted[2] > 0);
  CHECK(u.edgesMisplaced[1] + u.edgesFlipped[1] > 0);
  Unsolved made;
  made.cornersMisplaced[0] = 1;
  made.edgesMisplaced[2] = 2;
  CHECK(describeUnsolved(made) ==
        "leaves 1 corner and 2 edges unsolved (U and D layers)");
  made.edgesFlipped[1] = 1;
  CHECK(describeUnsolved(made) ==
        "leaves 1 corner and 3 edges unsolved (U, middle and D layers)");
  Unsolved flips;
  flips.edgesFlipped[0] = 2;
  CHECK(describeUnsolved(flips) == "leaves 2 edges flipped (U layer)");
}

TEST_CASE("alg checks respect the step and the set's AUF settings") {
  PieceMask none;
  PieceMask oll = *parseFree("LL:p");
  const std::string t = "R U R' U' R' F R2 U' R' U' R U R' F'";
  CubieCube tperm = stateSolvedBy(parseAlgOrEmpty(t));
  AlgCheck c = checkAlg(tperm, t, none, Aufs::Both);
  CHECK(c.passes());
  CHECK(describeCheck(c) == "14 moves");
  // PLL algs needing a U turn before and after still pass.
  CubieCube turned = uTurn(1) * tperm * uTurn(3);
  c = checkAlg(turned, t, none, Aufs::Both);
  REQUIRE(c.passes());
  CHECK(describeCheck(c) == "(U) … (U'), 14 moves");
  // ... unless the set doesn't turn U around the case.
  c = checkAlg(turned, t, none, Aufs::After);
  CHECK_FALSE(c.passes());
  CHECK(describeCheck(c).starts_with("leaves "));
  c = checkAlg(turned, t, none, Aufs::Before);
  CHECK_FALSE(c.passes());
  // OLL algs pass whatever permutation they leave in the last layer.
  CubieCube sune = stateSolvedBy(parseAlgOrEmpty("R U R' U R U2 R'"));
  CubieCube sunePermuted = sune * tperm;
  REQUIRE(unsolvedPieces(sunePermuted * sune.inverse(), oll).none());
  CHECK(checkAlg(sunePermuted, "R U R' U R U2 R'", oll, Aufs::Both).passes());
  CHECK(
      checkAlg(sunePermuted, "y' R' U2 R U R' U R", oll, Aufs::Both).passes());
  // Failing algs say what is left.
  c = checkAlg(sune, "R U R' U' R' F R F'", oll, Aufs::Both);
  CHECK_FALSE(c.passes());
  CHECK(describeCheck(c) == describeUnsolved(c.unsolved));
  CHECK(c.unsolved.corners() + c.unsolved.edges() > 0);
  c = checkAlg(sune, "R U Q", oll, Aufs::Both);
  CHECK(describeCheck(c) == "can't read at character 5");
  CHECK(describeCheck(checkAlg(sune, "  ", oll, Aufs::Both)) == "empty");
}

namespace {

// The alg written as `prefix + base` for a case that it solves exactly;
// checks the view of the case takes the prefix off the typed text.
void checkDisplay(const std::string &prefix, const std::string &base,
                  const PieceMask &free) {
  INFO(prefix << " | " << base);
  std::string alg = prefix.empty() ? base : prefix + " " + base;
  CubieCube canonical = stateSolvedBy(parseAlgOrEmpty(alg));
  auto d = algView(canonical, alg, free, Aufs::Both);
  REQUIRE(d);
  CHECK(d->rest == base);
  CHECK(d->prefix + d->rest == alg);
  // The alg without its prefix solves the case as shown, with no U turn
  // before (or after) it.
  auto fit = fitAlg(d->state, parseAlgOrEmpty(base), free, Aufs::None);
  CHECK(fit);
  if (free.isEmpty()) {
    CHECK(d->state == stateSolvedBy(parseAlgOrEmpty(base)));
  }
}

} // namespace

TEST_CASE("cases are shown from the angle their alg starts from") {
  PieceMask none;
  PieceMask oll = *parseFree("LL:p");
  const std::string t = "R U R' U' R' F R2 U' R' U' R U R' F'";
  const std::string jb = "R U R' F' R U R' U' R' F R2 U' R'";
  const std::string sune = "R U R' U R U2 R'";
  const std::string t45 = "F R U R' U' F'";
  for (const char *prefix :
       {"", "y", "y'", "y2", "U", "U'", "U2", "y U", "(U2) y'", "U y2"}) {
    checkDisplay(prefix, t, none);
    checkDisplay(prefix, jb, none);
    checkDisplay(prefix, sune, oll);
    checkDisplay(prefix, t45, oll);
  }
  // Without a prefix the stored case is kept as it is.
  CubieCube tperm = stateSolvedBy(parseAlgOrEmpty(t));
  auto d = algView(tperm, t, none, Aufs::Both);
  REQUIRE(d);
  CHECK(d->state == tperm);
  CHECK(d->prefix.empty());
  CHECK(d->rest == t);
  // A case stored at another angle is turned so the alg needs no U first.
  CubieCube turned = tperm * uTurn(2);
  d = algView(turned, t, none, Aufs::Both);
  REQUIRE(d);
  CHECK(d->rest == t);
  CHECK(fitAlg(d->state, parseAlgOrEmpty(t), none, Aufs::After));
  // Leading U turns are part of the alg when the set doesn't turn U first.
  CubieCube uSetup = stateSolvedBy(parseAlgOrEmpty("U " + t));
  d = algView(uSetup, "U " + t, none, Aufs::After);
  REQUIRE(d);
  CHECK(d->prefix.empty());
  CHECK(d->rest == "U " + t);
  CHECK(d->state == uSetup);
  // Algs that don't solve the case give no view.
  CHECK_FALSE(algView(tperm, sune, none, Aufs::Both));
  // Tilting rotations stay in the alg: the case is still shown with its
  // last layer on top, turned only by the leading y.
  for (const char *prefix : {"", "y", "y2 U"}) {
    std::string alg =
        std::string(prefix) + (*prefix ? " " : "") + "x R' U R' D2 R U' x'";
    INFO(alg);
    CubieCube s = stateSolvedBy(parseAlgOrEmpty(alg));
    d = algView(s, alg, oll, Aufs::Both);
    REQUIRE(d);
    CHECK(d->rest == "x R' U R' D2 R U' x'");
  }
  // Notation is kept as written.
  d = algView(stateSolvedBy(parseAlgOrEmpty("y (R U R' U')3")),
              "y (R U R' U')3", none, Aufs::Both);
  REQUIRE(d);
  CHECK(d->prefix == "y ");
  CHECK(d->rest == "(R U R' U')3");
}

TEST_CASE("an alg's view needs no AUF before it") {
  PieceMask none;
  const std::string t = "R U R' U' R' F R2 U' R' U' R U R' F'";
  CubieCube tperm = stateSolvedBy(parseAlgOrEmpty(t));
  for (int auf : kAufOrder) {
    INFO(auf);
    CubieCube stored = tperm * uTurn(auf);
    auto fit = fitAlg(stored, parseAlgOrEmpty(t), none, Aufs::Both);
    REQUIRE(fit);
    CHECK(fit->before == (4 - auf) % 4);
    auto view = algView(stored, t, none, Aufs::Both);
    REQUIRE(view);
    CHECK(view->prefix.empty());
    CHECK(view->rest == t);
    CHECK(fitAlg(view->state, parseAlgOrEmpty(t), none, Aufs::Both)->before ==
          0);
  }
}

TEST_CASE("an alg's leading y is greyed, not taken off the typed text") {
  PieceMask none;
  const std::string alg = "y' R U R' U'";
  auto view =
      algView(stateSolvedBy(parseAlgOrEmpty(alg)), alg, none, Aufs::Both);
  REQUIRE(view);
  CHECK(view->prefix == "y' ");
  CHECK(view->rest == "R U R' U'");
  CHECK(fitAlg(view->state, parseAlgOrEmpty(view->rest), none, Aufs::Both)
            ->before == 0);
}

TEST_CASE("a leading part inside a commutator or a primed bracket stays") {
  PieceMask none;
  for (const std::string alg :
       {"[y: R U R']", "(y U)' R U R'", "(y U)2 R U R'"}) {
    INFO(alg);
    // Stored a U turn on from where the alg starts.
    CubieCube stored = stateSolvedBy(parseAlgOrEmpty(alg)) * uTurn(1);
    auto fit = fitAlg(stored, parseAlgOrEmpty(alg), none, Aufs::Both);
    REQUIRE(fit);
    REQUIRE(fit->before != 0);
    auto view = algView(stored, alg, none, Aufs::Both);
    REQUIRE(view);
    CHECK(view->prefix.empty());
    CHECK(view->rest == alg);
    // Only the AUF is done to the case.
    CHECK(view->state == stored * uTurn(fit->before));
  }
}

TEST_CASE("leading moves are greyed before brackets and as AUF groups") {
  PieceMask none;
  struct Split {
    std::string prefix, rest;
  };
  for (const Split &s :
       {Split{"y ", "[R: U R' U']"}, Split{"U2 ", "[R, U]"},
        Split{"(y U) ", "R U R'"}, Split{"(U2) y' ", "R U R'"},
        Split{"(U) ", "R U R' U R U2 R'"}, Split{"y // look\n", "R U R'"}}) {
    std::string alg = s.prefix + s.rest;
    INFO(alg);
    auto view =
        algView(stateSolvedBy(parseAlgOrEmpty(alg)), alg, none, Aufs::Both);
    REQUIRE(view);
    CHECK(view->prefix == s.prefix);
    CHECK(view->rest == s.rest);
    CHECK(fitAlg(view->state, parseAlgOrEmpty(view->rest), none, Aufs::Both)
              ->before == 0);
  }
}

TEST_CASE("an alg no U turn fits to the case as shown writes no AUF") {
  // The case is shown turned by the main alg's y; the other alg, written
  // without it, would need a rotation from there.
  const std::string main = "y R U R' U'";
  const std::string other = "y R U R' U' y'";
  AlgSet set;
  set.id = "f2l";
  CaseGroup g{"Cases", std::nullopt, {}};
  // Stored a U turn on, so that the alg needs one from the stored case.
  g.cases.push_back(
      {"c", "C", stateSolvedBy(parseAlgOrEmpty(main)) * uTurn(1), {}});
  set.groups.push_back(g);
  AlgCase &c = set.groups[0].cases[0];
  c.algs = {main, other};
  CaseAnalysis a = analyzeCase(set, set.groups[0], c);
  REQUIRE(a.passing.size() == 2);
  CHECK_FALSE(a.checks[0].fitFromStored);
  REQUIRE_FALSE(
      fitAlg(a.display, parseAlgOrEmpty(other), set.spec.free, aufsOf(set)));
  CHECK(a.checks[1].passes());
  CHECK(a.checks[1].fitFromStored);
  CHECK(a.checks[1].fit->before != 0);
  CHECK(describeCheck(a.checks[1]) == "4 moves");
}

TEST_CASE("case analysis picks the first passing alg as the main alg") {
  AlgSet set = ollLikeSet();
  AlgCase &sune = set.groups[0].cases[0];
  sune.algs = {"R U R' U' R' F R F'", "R U Q", "y R U R' U R U2 R'",
               "R U R' U R U2 R'"};
  CaseAnalysis a = analyzeCase(set, set.groups[0], sune);
  REQUIRE(a.checks.size() == 4);
  CHECK_FALSE(a.checks[0].passes());
  CHECK(a.checks[1].parseError);
  CHECK(a.passing == std::vector<std::size_t>{2, 3});
  CHECK(a.main == 2u);
  CHECK(a.shownAlg == 2u);
  CHECK(a.failing() == 2);
  REQUIRE(a.shown);
  CHECK(a.shown->prefix == "y ");
  CHECK(a.shown->rest == "R U R' U R U2 R'");
  CHECK(a.shown->state == a.display);
  CHECK(fitAlg(a.display, parseAlgOrEmpty(a.shown->rest), set.spec.free,
               Aufs::After));
  // No passing alg: the stored case, no main alg.
  sune.algs = {"R U Q"};
  a = analyzeCase(set, set.groups[0], sune);
  CHECK_FALSE(a.main);
  CHECK_FALSE(a.shown);
  CHECK_FALSE(a.shownAlg);
  CHECK(a.display == sune.state);
}

TEST_CASE("the case is shown as the selected alg starts") {
  // A Ua perm stored for one alg, and another alg that starts from a
  // different side of it.
  const std::string ua = "R U' R U R U R U' R' U' R2";
  const std::string other = "R U R' U R' U' R2 U' R' U R' U R";
  AlgSet set;
  set.id = "pll";
  CaseGroup g{"Cases", std::nullopt, {}};
  g.cases.push_back({"ua", "Ua", stateSolvedBy(parseAlgOrEmpty(ua)), {}});
  set.groups.push_back(g);
  AlgCase &c = set.groups[0].cases[0];
  c.algs = {ua, other};
  CaseAnalysis first = analyzeCase(set, set.groups[0], c, 0);
  REQUIRE(first.passing.size() == 2);
  REQUIRE(first.checks[1].fit);
  const int between = first.checks[1].fit->before;
  REQUIRE(between != 0);
  CHECK(first.checks[0].fit->before == 0);
  CaseAnalysis second = analyzeCase(set, set.groups[0], c, 1);
  CHECK(second.shownAlg == 1u);
  CHECK(second.main == 0u);
  REQUIRE(second.checks[1].fit);
  REQUIRE(second.checks[0].fit);
  CHECK(second.checks[1].fit->before == 0);
  CHECK(describeCheck(second.checks[1]) == "13 moves");
  CHECK(second.checks[0].fit->before == (4 - between) % 4);
  CHECK(second.display != first.display);
  // Nothing selected, or an alg that fails: the main alg.
  CHECK(analyzeCase(set, set.groups[0], c).display == first.display);
  c.algs.push_back("R U Q");
  CHECK(analyzeCase(set, set.groups[0], c, 2).shownAlg == 0u);
}

TEST_CASE("a step not done says whether a U turn is missing") {
  PieceMask none;
  CubieCube c;
  c.apply(parseAlgOrEmpty("R U R' U'"));
  StepMiss miss = stepMiss(c, none);
  CHECK(miss.auf == 0);
  CHECK(miss.pieces > 0);
  // Off by an AUF: a U turn away from done.
  CubieCube u;
  u.apply(parseAlgOrEmpty("U'"));
  miss = stepMiss(u, none);
  CHECK(miss.auf == 1);
  CHECK(miss.pieces == 8);
  CubieCube u2;
  u2.apply(parseAlgOrEmpty("U2"));
  CHECK(stepMiss(u2, none).auf == 2);
  // The pieces the step leaves free don't count.
  CHECK(stepMiss(u, PieceMask{}.lastLayer(Free::PermAndOri, Free::PermAndOri))
            .pieces == 0);
}
