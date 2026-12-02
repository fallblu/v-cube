#pragma once

#include "cube/scramble.hpp"
#include "train/algset.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vcube {

// U turns (in quarters, 0..3) to do before and after an alg so that it
// solves a given state.
struct AufFit {
  int before = 0;
  int after = 0;
};

// The U turns an alg may need around it to solve a case: one before it,
// one after it, both or neither.
enum class Aufs : std::uint8_t { None, Before, After, Both };
// The U turns (in quarters) in the order they are tried: none, the quarter
// turns, then the half turn.
inline constexpr std::array<int, 4> kAufOrder = {0, 1, 3, 2};
constexpr bool allowsAufBefore(Aufs a) {
  return a == Aufs::Before || a == Aufs::Both;
}
constexpr bool allowsAufAfter(Aufs a) {
  return a == Aufs::After || a == Aufs::Both;
}
// The U turns a set, a search goal or a lab case allows, from its
// `aufBefore` and `aufAfter`.
template <typename T> constexpr Aufs aufsOf(const T &t) {
  return t.aufBefore ? (t.aufAfter ? Aufs::Both : Aufs::Before)
                     : (t.aufAfter ? Aufs::After : Aufs::None);
}

// Whether `alg` (any notation, rotations allowed) takes `state` to a state
// that is solved except for the pieces `free` allows, allowing a U turn
// before and/or after it. Prefers no AUF, then U, U', U2.
std::optional<AufFit> fitAlg(const CubieCube &state, const Alg &alg,
                             const PieceMask &free, Aufs aufs = Aufs::Both);

// Whether a cube (in standard orientation) has the step done: solved apart
// from `free` pieces, up to U turns before and after.
bool stepSolved(const CubieCube &cube, const PieceMask &free);

// Why a cube (in standard orientation) isn't at a step's end state: the U
// turn that would take it there (in quarters, 1..3; 0 when none would),
// and how many places hold a piece the step leaves wrong.
struct StepMiss {
  int auf = 0;
  int pieces = 0;
};
StepMiss stepMiss(const CubieCube &cube, const PieceMask &free);

// The alg with its AUFs written in, e.g. "(U') R U R' U' (U2)". The AUFs
// are notes of their own, never joined with U turns the alg is written
// with: "U (R U' R')" with a U before it reads "(U) U (R U' R')". A comment
// after the moves stays after the AUF: "R U R' (U) // sexy".
std::string withAufs(const std::string &alg, AufFit fit);

// A step with the U turn before it written in, as aufBeforeText() writes
// it: "(R U R')" a half turn on reads "U2 (R U R')".
std::string withAufBefore(const std::string &alg, int before);
// The U turn before a step as withAufBefore() writes it, with a space
// after it: bare before a step in brackets, as trigger steps are ("U2 "),
// and as "(U2) " otherwise (also before a bracket of U turns only, which
// reads as a written AUF). Empty for none.
std::string aufBeforeText(std::string_view alg, int before);

// A U turn written as a note of its own before an alg, with a space after
// it: "(U2) ", or empty for none.
std::string aufNote(int quarters);

// Text of a U turn by `quarters` ("", "U", "U2", "U'").
std::string aufText(int quarters);

// What a cube leaves unsolved beyond the pieces a step may leave: pieces
// in the wrong place, and pieces in place (or free to move) but twisted or
// flipped. Counts are by layer: [0] U, [1] middle (edges only), [2] D.
struct Unsolved {
  std::array<int, 3> cornersMisplaced{};
  std::array<int, 3> cornersTwisted{};
  std::array<int, 3> edgesMisplaced{};
  std::array<int, 3> edgesFlipped{};

  int corners() const;
  int edges() const;
  bool none() const { return corners() == 0 && edges() == 0; }
  friend bool operator==(const Unsolved &, const Unsolved &) = default;
};
Unsolved unsolvedPieces(const CubieCube &cube, const PieceMask &free);
// e.g. "leaves 3 corners unsolved (U layer)", "leaves 2 edges flipped
// (U layer)" or "leaves 1 corner and 2 edges unsolved (U and D layers)".
std::string describeUnsolved(const Unsolved &u);

// The result of checking one alg against its case.
struct AlgCheck {
  std::optional<ParseError> parseError; // the alg can't be read
  bool empty = false;                   // nothing to check
  std::optional<AufFit> fit;            // set when the alg passes
  int moves = 0;                        // HTM, when the alg can be read
  Unsolved unsolved; // for a failing alg: the closest it gets
  // In a reduction set (see reduction.hpp): the alg passes by stopping at
  // this other case of the set instead of finishing the step.
  std::string reducesTo;     // its id, or empty
  std::string reducesToName; // and its name
  // In a case analysis (see CaseAnalysis): the alg passes, but no U turn
  // fits it to the case as shown, so `fit` is to the case as stored and
  // describeCheck() writes no AUF for it.
  bool fitFromStored = false;

  bool passes() const { return fit.has_value(); }
};
// Checks an alg against a case under a step definition, allowing a U turn
// before and/or after it as the set does.
AlgCheck checkAlg(const CubieCube &state, std::string_view alg,
                  const PieceMask &free, Aufs aufs);
// Short visible result: "(U') … (U2), 14 moves" for a pass ("→ Sune, 3
// moves" for a step that stops at another case), otherwise e.g.
// "leaves 3 corners unsolved (U layer)" or "can't read at character 7".
std::string describeCheck(const AlgCheck &check);

// The case as seen from where `alg` starts: the AUF it needs before it and
// its leading y rotations (and leading U turns, when an AUF before is
// allowed) applied to the picture. `prefix` + `rest` == the alg text
// exactly as typed; `prefix` is what the picture already did and is shown
// greyed. The leading part may be bare moves or whole brackets of y and U
// turns with nothing after them ("(U2) ", "(y U) "). When it can't be split
// off as typed text (it sits inside brackets with a repetition or prime,
// such as "(y U)'", or inside a commutator or a conjugate), nothing is
// absorbed except the AUF: prefix is empty and rest is the whole text.
//
// Leading x and z rotations stay in the alg: they tilt the cube to do the
// alg, not to look at the case. `rest` solves `state` with no U turn before
// it.
struct AlgView {
  CubieCube state;
  std::string prefix;
  std::string rest;
};
// nullopt when `alg` doesn't solve `state`.
std::optional<AlgView> algView(const CubieCube &state, const std::string &alg,
                               const PieceMask &free, Aufs aufs);

// Every alg of a case checked under the step definition in force (the
// group's own or the set's) and the set's AUF settings, plus how the case
// is shown. In a reduction set an alg also passes when, done as written
// from the case as stored, it stops at another case of the set.
struct CaseAnalysis {
  // One per alg, in list order. Every passing alg's `fit` is relative to
  // `display`, except a reduction step's, which is done from the case as
  // stored, and an alg that would need a rotation (no U turn) from there,
  // which is marked `fitFromStored`.
  std::vector<AlgCheck> checks;
  std::vector<std::size_t> passing; // indices of passing algs
  std::optional<std::size_t> main;  // the first passing alg
  // The alg the picture follows (the selected alg if it passes, else the
  // main alg) and the case as it starts; set whenever `main` is. A
  // reduction step is shown from the case as stored: prefix empty.
  std::optional<std::size_t> shownAlg;
  std::optional<AlgView> shown;
  CubieCube display; // the state shown: shown->state, or the stored case

  int failing() const {
    return static_cast<int>(checks.size() - passing.size());
  }
};
CaseAnalysis analyzeCase(const AlgSet &set, const CaseGroup &group,
                         const AlgCase &c,
                         std::optional<std::size_t> selected = std::nullopt);

// One alg of a case checked as analyzeCase() checks it, whether or not the
// case has it yet.
AlgCheck checkCaseAlg(const AlgSet &set, const CaseGroup &group,
                      const AlgCase &c, std::string_view alg);

// Whether `algs` already holds `alg`: the same turns by effect (R U2' R' is
// R U2 R', R3 is R'), or, for text that can't be read, the same text.
bool hasAlg(const std::vector<std::string> &algs, std::string_view alg);

struct CaseRef {
  std::size_t group = 0;
  std::size_t index = 0;
};

// The case of `set` that `alg` solves, if any, with the U turns before and
// after it that the set allows.
std::optional<CaseRef> matchCase(const AlgSet &set, const Alg &alg);

// The case with the random U turns before and after it that the set asks
// for, so that it is seen from any side, as Learn and Drill set it up.
CubieCube withRandomAufs(const AlgSet &set, const CubieCube &state, Rng &rng);

// The cube state an alg solves (its inverse applied to a solved cube).
CubieCube stateSolvedBy(const Alg &alg);

// One alg of pasted text, as read from its line.
struct PasteItem {
  int line = 0;       // 1-based line of the text
  std::string name;   // the line's case name, or empty
  std::string alg;    // as cleanAlgText() gives it
  std::string caseId; // a case chosen for it, which skips the matching
};

// Reads pasted text, one case per line. A line may start with "name:" (or
// be tab-separated "name<TAB>alg<TAB>alg...", as copied from a
// spreadsheet), may hold several algs separated by "/" (as Alg-Trainer
// does), may be numbered ("12." or "3)") and may end with a "//" comment.
std::vector<PasteItem> readPaste(const std::string &text);

enum class PasteOutcome : std::uint8_t {
  Added,     // goes into `caseId`
  Duplicate, // `caseId` already has it
  NewCase,   // makes the new case `caseId`
  Unmatched, // solves no case (and no case is made)
  Mismatch,  // the line names a case the alg doesn't solve, but it solves
             // `candidates`
  Ambiguous, // solves several cases (`candidates`) and the line names none
  Invalid,   // can't be read
};

struct PasteResult {
  PasteOutcome outcome = PasteOutcome::Unmatched;
  std::string caseId;                  // where it goes
  std::vector<std::string> candidates; // the cases it solves
  std::string reason;                  // e.g. "solves Sune and Antisune"
  bool filed() const {
    return outcome == PasteOutcome::Added || outcome == PasteOutcome::NewCase;
  }
};

// Result of importing pasted text into a set.
struct ImportReport {
  int added = 0;                      // algs added to existing cases
  int duplicates = 0;                 // algs the case already had
  int created = 0;                    // new cases created (when allowed)
  std::vector<std::string> unmatched; // algs that matched no case
  std::vector<std::string> ambiguous; // algs that matched several cases, or
                                      // another case than the one named
  std::vector<std::string> invalid;   // algs that failed to parse
};

// What pasting `items` into `set` does: one result per item, and the set
// with the filed algs added.
struct PastePlan {
  AlgSet set;
  std::vector<PasteResult> results;
  ImportReport report;
};

// Files each alg under a case. An alg goes to its chosen case if it has
// one; otherwise to the case the line names (by name or id, ignoring case)
// when it solves it, as analyzeCase() checks; otherwise to the one case it
// solves (any AUF the set allows, any rotations). An alg that solves
// another case than the one named, or several cases when none is named,
// isn't filed but reported. An alg that solves no case makes a new case in
// group `newCaseGroup` (named from the line, or numbered) with
// NewCases::Create, except in a set solved a step at a time, where a step
// alg doesn't tell its case. Later lines see the cases earlier lines made.
enum class NewCases : std::uint8_t { Create, Skip };
PastePlan planPaste(const AlgSet &set, const std::vector<PasteItem> &items,
                    NewCases newCases, std::size_t newCaseGroup);

} // namespace vcube
