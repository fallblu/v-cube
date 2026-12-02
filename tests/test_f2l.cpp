#include "train/f2l.hpp"

#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <set>

using namespace vcube;
using namespace vcube::testing;

namespace {

F2LConfig configOf(bool eo) {
  F2LConfig c;
  c.eo = eo;
  return c;
}

AnalysisOptions optionsFor(const F2LConfig &config) {
  AnalysisOptions o;
  o.config = config;
  o.profile = builtinErgoProfiles().front();
  return o;
}

} // namespace

TEST_CASE("pair cases are counted and keyed", "[f2l]") {
  CHECK(pairCases(Edges::Oriented).size() == 83);
  CHECK(pairCases(Edges::Any).size() == 167);
  std::set<std::string> keys;
  for (PairCase c : pairCases(Edges::Any)) {
    CHECK(keys.insert(caseKey(c)).second);
    CHECK(caseFromKey(caseKey(c)) == c);
    CHECK_FALSE(caseName(c).empty());
  }
  CHECK_FALSE(caseFromKey("nonsense"));
  // The basic insert in each slot is one case.
  PairCase fr = pairCaseOf(cubieOf(parseAlgOrEmpty("R U' R'")), Slot::FR);
  CHECK(groupOf(fr) == PairGroup::BothTop);
  CHECK(pairCaseOf(cubieOf(parseAlgOrEmpty("L' U L")), Slot::FL) == fr);
  CHECK(pairCaseOf(cubieOf(parseAlgOrEmpty("R' U R")), Slot::BR) == fr);
  CHECK(pairCaseOf(cubieOf(parseAlgOrEmpty("L U' L'")), Slot::BL) == fr);
  CHECK(pairCaseOf(cubieOf(parseAlgOrEmpty("U2 R U' R' U")), Slot::FR) == fr);
  CHECK(slotSeenFrom(Slot::FL, Slot::BL) == Slot::BR);
  CHECK(slotSeenFrom(Slot::FR, Slot::BR) == Slot::BR);
}

TEST_CASE("F2L is done only with all four slots", "[f2l]") {
  F2LConfig zz; // eo on by default
  CHECK(zz.eo);
  CubieCube c = cubieOf(parseAlgOrEmpty("R U R'")); // one slot out
  CHECK_FALSE(f2lDone(c, zz));
  CHECK(pairsLeft(c, zz) == 1);
  CHECK(f2lDone(CubieCube{}, zz));
  CHECK(f2lGroupId(zz) == "zz");
  CHECK(f2lName(zz) == "ZZ F2L");
  F2LConfig cfop = configOf(false);
  CHECK(f2lGroupId(cfop) == "cfop");
  CHECK(f2lName(cfop) == "CFOP F2L");
  // EO must hold with EO on, and needn't without.
  CubieCube flipped = cubieOf(parseAlgOrEmpty("F R U R' U' F'"));
  CHECK_FALSE(f2lDone(flipped, zz));
  CHECK(f2lDone(flipped, cfop));
}

TEST_CASE("pair solutions solve the pair and keep the rest", "[f2l]") {
  Rng rng(7);
  for (bool eo : {true, false}) {
    F2LConfig config = configOf(eo);
    for (int i = 0; i < 6; ++i) {
      // One to four slots open, the last of them the pair to solve.
      std::vector<Slot> open(kF2LSlots.begin(), kF2LSlots.begin() + 1 + i % 4);
      const Slot target = open.back();
      const CubieCube state = randomF2LState(open, config.edges(), rng);
      REQUIRE(f2lBase(state, config));
      REQUIRE_FALSE(slotSolved(state, target));
      PairSearchOptions o;
      o.moves = config.moves();
      o.maxResults = 300;
      PairSearchResult r = searchPair(state, target, o);
      REQUIRE(r.shortest > 0);
      REQUIRE_FALSE(r.algs.empty());
      std::set<std::string> seen;
      for (const Alg &alg : r.algs) {
        INFO(toString(alg));
        CHECK(static_cast<int>(alg.size()) >= r.shortest);
        CHECK(static_cast<int>(alg.size()) <= r.shortest + o.extra);
        CHECK(seen.insert(toString(alg)).second);
        CubieCube done = after(state, alg);
        CHECK(f2lBase(done, config));
        CHECK(slotSolved(done, target));
        for (Slot s : kF2LSlots) {
          if (slotSolved(state, s)) {
            CHECK(slotSolved(done, s));
          }
        }
        // No slices or rotations, and wide turns only without EO.
        for (Move mv : alg) {
          auto t = static_cast<int>(mv.type);
          CHECK(t < static_cast<int>(MoveType::M));
          if (config.eo) {
            CHECK(isFaceTurn(mv.type));
          }
        }
      }
      CHECK(static_cast<int>(r.algs.front().size()) == r.shortest);
    }
  }
}

TEST_CASE("a pair's shortest solution is found", "[f2l]") {
  CubieCube c = cubieOf(parseAlgOrEmpty("R U' R'"));
  PairSearchResult r = searchPair(c, Slot::FR);
  CHECK(r.shortest == 3);
  auto has = [&r](const char *text) {
    return std::find(r.algs.begin(), r.algs.end(), parseAlgOrEmpty(text)) !=
           r.algs.end();
  };
  CHECK(has("R U R'"));
  // Nothing to do for a solved slot, and no cross, no search.
  CHECK(searchPair(CubieCube{}, Slot::FR).algs.empty());
  CHECK(searchPair(cubieOf(parseAlgOrEmpty("F")), Slot::FR).algs.empty());
  // Without D and F2/B2 only R, U and L turn.
  PairSearchOptions rul;
  rul.moves.d = false;
  rul.moves.halfFB = false;
  for (const Alg &alg : searchPair(c, Slot::FR, rul).algs) {
    for (Move m : alg) {
      CHECK((m.type == MoveType::R || m.type == MoveType::U ||
             m.type == MoveType::L));
    }
  }
}

TEST_CASE("cards are set up for their side's slots", "[f2l]") {
  Rng rng(5);
  F2LConfig config;
  for (PairCase pc : pairCases(Edges::Oriented)) {
    for (PairSide side : {PairSide::Front, PairSide::Back}) {
      const PairCard card{side, pc};
      INFO(cardKey(card));
      CHECK(cardFromKey(cardKey(card)) == card);
      // The state solutions are chosen for: the side's own slot.
      std::optional<CubieCube> own = cardState(card, Edges::Oriented, rng);
      REQUIRE(own);
      CHECK(pairCardOf(*own, sideSlot(side)) == card);
      CHECK(f2lBase(*own, config));
      // Practised in either of the side's slots, the others solved but
      // for the pieces' own.
      std::optional<PairSetup> setup = cardSetup(card, config, rng);
      REQUIRE(setup);
      CHECK(sideOf(setup->target) == side);
      CHECK(pairCardOf(setup->state, setup->target) == card);
      const std::size_t open = unsolvedSlots(setup->state).size();
      const std::size_t needed =
          1 + (pc.cornerSlot() && *pc.cornerSlot() != Slot::FR ? 1 : 0) +
          (pc.edgeSlot() && *pc.edgeSlot() != Slot::FR &&
                   pc.edgeSlot() != pc.cornerSlot()
               ? 1
               : 0);
      CHECK(open == needed);
    }
  }
}

TEST_CASE("a plainly typed half turn matches in the mirrored slot", "[f2l]") {
  const PairSide side = PairSide::Front;
  const Slot mirrored = sideSlot(side) == Slot::FR ? Slot::FL : Slot::FR;
  const std::vector<Alg> chosen{parseAlgOrEmpty("R U2 R'")};
  // Mirrored, L' U2 L is R U2' R': the same turns as the chosen alg.
  CHECK(matchChosen(parseAlgOrEmpty("L' U2 L"), side, mirrored, chosen) == 0u);
  CHECK(matchChosen(parseAlgOrEmpty("R U2' R'"), side, sideSlot(side),
                    chosen) == 0u);
  CHECK(comparableSolution(parseAlgOrEmpty("M2 U")) ==
        comparableSolution(parseAlgOrEmpty("R2 L2 x2 U")));
}

TEST_CASE("a chosen solution is known done in either slot", "[f2l]") {
  Rng rng(9);
  F2LConfig config;
  AnalysisOptions options = optionsFor(config);
  options.keep = 3;
  int checked = 0;
  for (std::size_t i = 0; i < pairCases(Edges::Oriented).size(); i += 9) {
    for (PairSide side : {PairSide::Front, PairSide::Back}) {
      const PairCard card{side, pairCases(Edges::Oriented)[i]};
      INFO(cardKey(card));
      std::optional<CubieCube> own = cardState(card, Edges::Oriented, rng);
      REQUIRE(own);
      PairAnalysis a = analysePair(*own, sideSlot(side), options);
      REQUIRE(a.found());
      const std::vector<Alg> chosen{a.solutions.front().alg};
      for (int n = 0; n < 4; ++n) {
        std::optional<PairSetup> setup = cardSetup(card, config, rng);
        REQUIRE(setup);
        // Done as it solves the state there: mirrored for the side's other
        // slot, from the U turn the state needs.
        std::optional<Alg> here =
            chosenFor(setup->state, setup->target, chosen.front(), config);
        REQUIRE(here);
        CubieCube done = after(setup->state, *here);
        CHECK(slotSolved(done, setup->target));
        CHECK(matchChosen(*here, side, setup->target, chosen) == 0u);
        // A U turn more at the end, or the cube turned first, is the same.
        Alg more = *here;
        more.push_back({MoveType::U, 2});
        CHECK(matchChosen(more, side, setup->target, chosen) == 0u);
        // y2 then the moves as seen after it: the same turns of the cube.
        Alg seen{Move{MoveType::Y, 2}};
        for (Move m : *here) {
          Move t = m;
          switch (m.type) {
          case MoveType::R:
            t.type = MoveType::L;
            break;
          case MoveType::L:
            t.type = MoveType::R;
            break;
          case MoveType::F:
            t.type = MoveType::B;
            break;
          case MoveType::B:
            t.type = MoveType::F;
            break;
          default:
            break;
          }
          seen.push_back(t);
        }
        CHECK(matchChosen(seen, side, setup->target, chosen) == 0u);
        ++checked;
      }
      // Something else isn't.
      const Alg other = parseAlgOrEmpty("D2 R U2 R'");
      if (comparableSolution(other) != comparableSolution(chosen.front())) {
        CHECK_FALSE(matchChosen(other, side, sideSlot(side), chosen));
      }
    }
  }
  CHECK(checked > 0);
}

TEST_CASE("the reference alg is one solution however it is spelled", "[f2l]") {
  AlgSet set = pairSet();
  REQUIRE(set.groups[0].cases[2].id == "FR-3");
  set.groups[0].cases[2].algs = {"R U2' R' U R U' R'"};
  const Alg plain = parseAlgOrEmpty(kFrAlgs[2]);
  AnalysisOptions options = optionsFor(F2LConfig{});
  options.reference = std::make_shared<const AlgSet>(set);
  PairAnalysis a =
      analysePair(after(CubieCube{}, invert(plain)), Slot::FR, options);
  REQUIRE(a.found());
  auto same = [&plain](const RankedSolution &r) {
    return sameTurns(r.alg, plain);
  };
  CHECK(std::count_if(a.solutions.begin(), a.solutions.end(), same) == 1);
  auto marked =
      std::find_if(a.solutions.begin(), a.solutions.end(),
                   [](const RankedSolution &r) { return !r.setCase.empty(); });
  REQUIRE(marked != a.solutions.end());
  CHECK(same(*marked));
}

TEST_CASE("a pair is known solved with the U turn it needs", "[f2l]") {
  F2LConfig config;
  const Alg insert = parseAlgOrEmpty("R U R'");
  const CubieCube state = cubieOf(parseAlgOrEmpty("R U' R'"));
  CHECK(solvesPairWithAuf(state, Slot::FR, insert, config) == 0);
  // U turns the alg starts with are left out: the one found replaces them.
  CHECK(solvesPairWithAuf(state, Slot::FR, parseAlgOrEmpty("U R U R'"),
                          config) == 0);
  CHECK(solvesPairWithAuf(state, Slot::FR, parseAlgOrEmpty("U2 R U R'"),
                          config) == 0);
  // The pair a U turn away needs a U' first, written or not.
  const CubieCube turned = cubieOf(parseAlgOrEmpty("R U' R' U"));
  CHECK(solvesPairWithAuf(turned, Slot::FR, insert, config) == 3);
  CHECK(solvesPairWithAuf(turned, Slot::FR, parseAlgOrEmpty("U2 R U R'"),
                          config) == 3);
  // An alg that doesn't solve the pair, and no alg at all.
  CHECK_FALSE(
      solvesPairWithAuf(state, Slot::FR, parseAlgOrEmpty("F R F'"), config));
  CHECK_FALSE(solvesPairWithAuf(state, Slot::FR, Alg{}, config));
}

TEST_CASE("solutions compare without their AUF", "[f2l]") {
  auto same = [](const char *a, const char *b) {
    return comparableSolution(parseAlgOrEmpty(a)) ==
           comparableSolution(parseAlgOrEmpty(b));
  };
  CHECK(same("U R U' R'", "R U' R'"));
  CHECK(same("R U' R' U2", "R U' R'"));
  // A U turn beside a D turn, on either side of it, is still the AUF.
  CHECK(same("D U R U' R' D'", "D R U' R' D'"));
  CHECK(same("U D R U' R' D'", "D R U' R' D'"));
  CHECK(same("D R U' R' D' U", "D R U' R' D'"));
  CHECK(same("D R U' R' U D'", "D R U' R' D'"));
  CHECK(same("U' D U2 R U R'", "D R U R'"));
  CHECK_FALSE(same("D R U' R' D'", "R U' R'"));
  CHECK_FALSE(same("D2 R U' R'", "R U' R'"));
}

TEST_CASE("the flat view's blind spots", "[f2l]") {
  CHECK(flatStickers(true, URF) == 3);
  CHECK(flatStickers(true, ULB) == 2);
  CHECK(flatStickers(true, DFR) == 2);
  CHECK(flatStickers(true, DBL) == 0);
  CHECK(flatStickers(false, UB) == 1);
  CHECK(flatStickers(false, UR) == 2);
  CHECK(flatStickers(false, FR) == 2);
  CHECK(flatStickers(false, BL) == 0);
  // The back-left pair in its slot can't be seen; the front-right one can.
  CHECK(hiddenCost(CubieCube{}, Slot::BL) == 2 * kHidden);
  CHECK(hiddenCost(CubieCube{}, Slot::FR) == 0.0);
}

TEST_CASE("pairs are ranked by the cheapest way on", "[f2l]") {
  Rng rng(3);
  for (bool eo : {true, false}) {
    F2LConfig config = configOf(eo);
    AnalysisOptions options = optionsFor(config);
    for (int i = 0; i < 3; ++i) {
      CubieCube state = randomFullState(config, rng);
      REQUIRE(pairsLeft(state, config) >= 3);
      REQUIRE(unsolvedSlots(state).size() == 4);
      std::vector<PairRank> ranks = rankPairs(state, options);
      REQUIRE(ranks.size() == unsolvedSlots(state).size());
      for (std::size_t k = 0; k < ranks.size(); ++k) {
        const PairRank &r = ranks[k];
        if (k > 0) {
          CHECK(ranks[k - 1].total <= r.total);
        }
        REQUIRE(r.pair.best());
        CHECK(r.order.front() == r.pair.slot);
        CHECK(r.total ==
              r.pair.best()->cost + r.rest + hiddenCost(state, r.pair.slot));
        // Solutions are cheapest first and solve the pair.
        for (std::size_t s = 0; s < r.pair.solutions.size(); ++s) {
          const RankedSolution &sol = r.pair.solutions[s];
          CHECK(slotSolved(after(state, sol.alg), r.pair.slot));
          if (s > 0) {
            CHECK(r.pair.solutions[s - 1].cost <= sol.cost);
          }
          CHECK(sol.htm <= r.pair.shortest + options.extra);
        }
      }
    }
  }
}

TEST_CASE("a solve is split into its pairs", "[f2l]") {
  F2LConfig config = configOf(true);
  // The rotation is followed: after y the front-right slot is solved as
  // the front-left one would be.
  Alg moves = parseAlgOrEmpty("L' U' L U y F U F'");
  CubieCube base = cubieOf(parseAlgOrEmpty("R U' R' U' L' U L"));
  std::vector<F2LSegment> segs = f2lSegments(base, moves, config);
  REQUIRE(segs.size() == 2);
  CHECK(segs[0].begin == 0);
  CHECK(segs[0].end == 3);
  CHECK(segs[0].solved == std::vector<Slot>{Slot::FL});
  CHECK(segs[0].before == base);
  CHECK(segs[1].begin == 3);
  CHECK(segs[1].end == moves.size());
  CHECK(segs[1].solved == std::vector<Slot>{Slot::FR});
}

TEST_CASE("f2l tries are graded against the cheapest", "[f2l]") {
  CHECK(costOver(0.0) == CostOver::Same);
  CHECK(costOver(kSameCost / 2) == CostOver::Same);
  CHECK(costOver(kSameCost) == CostOver::Over);
  CHECK(costOver(kFarOver) == CostOver::Far);
  // Far over is for each pair that was left.
  CHECK(costOver(kFarOver, 3) == CostOver::Over);
  CHECK(costOver(kFarOver * 3, 3) == CostOver::Far);
  CHECK(costOver(kFarOver, 0) == CostOver::Far);

  WholeJudgement whole = judgeWhole(10.02, 10.0, 4);
  CHECK(whole.good);
  CHECK_FALSE(whole.far);
  whole = judgeWhole(12.0, 10.0, 4);
  CHECK_FALSE(whole.good);
  CHECK_FALSE(whole.far);
  CHECK(whole.extra == 2.0);
  whole = judgeWhole(18.0, 10.0, 4);
  CHECK(whole.far);
  // Cheaper than the cheapest found is as good, never under it.
  whole = judgeWhole(9.0, 10.0, 4);
  CHECK(whole.good);
  CHECK(whole.extra == 0.0);

  // A pair: one of the chosen solutions, one as cheap, a dearer one.
  const F2LConfig config;
  const AnalysisOptions options = optionsFor(config);
  const PairSide side = PairSide::Front;
  const Slot slot = sideSlot(side);
  const Alg mine = parseAlgOrEmpty("R U' R'");
  const Alg dear = parseAlgOrEmpty("R U2 R' U' R U R'");
  const std::vector<Alg> chosen{mine, dear};
  PairJudgement j =
      judgePair(parseAlgOrEmpty("U R U' R'"), side, slot, chosen, options);
  CHECK(j.match == 0u);
  CHECK(j.good);
  CHECK(j.extra == 0.0);
  CHECK(j.cheapest == chosenCost(mine, options));
  j = judgePair(dear, side, slot, chosen, options);
  CHECK(j.match == 1u);
  CHECK(j.good); // one of yours, though dearer
  CHECK(j.extra > kSameCost);
  j = judgePair(dear, side, slot, {mine}, options);
  CHECK_FALSE(j.match);
  CHECK_FALSE(j.good);
  CHECK(j.extra == j.cost - j.cheapest);
  CHECK(j.asChosen == comparableSolution(dear));
}
