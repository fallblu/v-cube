#pragma once

#include "io/alglab_store.hpp"
#include "io/library.hpp"
#include "train/algset.hpp"
#include "train/case_logic.hpp"
#include "train/move_set.hpp"
#include "train/respell.hpp"

#include <QColor>
#include <QPixmap>
#include <QString>
#include <QTableWidgetItem>

class QTableWidget;

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace vcube {

struct AppSettings;

// A case of Alg Lab with everything the page needs to know about it,
// whether it is a case of an alg set or a lab case.
struct ResolvedCase {
  LabCaseKey key;
  QString name;  // "T" or the lab case's name
  QString where; // "PLL / Edges and corners" or "Lab cases"
  CubieCube state;
  PieceMask free;
  bool aufBefore = true;
  bool aufAfter = true;
  std::vector<std::string> setAlgs; // a set case's own algs
  StepSpec spec;                    // how its diagram is drawn
};

// nullopt for a case that is no longer there.
std::optional<ResolvedCase> resolveLabCase(const AlgLibrary &library,
                                           const AlgLabStore &store,
                                           const LabCaseKey &key);

// The case's diagram, as its set draws it (a lab case from above when only
// the last layer is unsolved, else in 3D), of the state `shown` (the case
// itself, or as an alg sees it).
QPixmap labDiagram(const ResolvedCase &c, const CubieCube &shown,
                   const AppSettings &settings, int size, qreal dpr);

// The alg the picture follows: the case as it looks from where the alg
// starts. An alg without a key (a case with no alg that solves it) leaves
// the case as it is.
struct FollowedAlg {
  std::string key;             // labAlgKey() form, or empty
  CubieCube state;             // the picture's state
  std::optional<AlgView> view; // the alg as typed, with what the picture did
};
// Follows `selected` (a labAlgKey() form) when it solves the case, else
// the case's main alg when that does, else neither.
FollowedAlg followedAlg(const ResolvedCase &c, const std::string &selected);

// What a candidate's row shows that only its moves and its case decide.
struct CandidateFacts {
  std::string key; // labAlgKey() form
  Alg moves;       // empty when it can't be read
  MoveCounts counts;
  bool rotations = false;
  std::optional<AufFit> fit; // when it solves the case
  // The alg as the picture sees it: as typed for the alg the picture
  // follows, else with the AUFs it needs from there ("(U2) R U R'"), or why
  // it fails.
  QString shown;
};

// The facts of the algs of one case, kept from one fill of the table to
// the next: fitting an alg to its case is most of the work of a row. They
// are of the case last asked about, and forgotten once another case, or
// that case changed, is asked about.
class CandidateCache {
public:
  // `alg` as it is written in the set or kept as a candidate.
  // `follow`: the alg the picture follows (see followedAlg()).
  const CandidateFacts &of(const ResolvedCase &c, const std::string &alg,
                           const FollowedAlg &follow);

private:
  CubieCube state_;
  CubieCube picture_;
  std::string followKey_;
  PieceMask free_;
  bool aufBefore_ = true;
  bool aufAfter_ = true;
  // What the picture followed when each alg's `shown` was worked out; the
  // rest of its facts depend on the case alone.
  unsigned followGeneration_ = 0;
  struct Entry {
    CandidateFacts facts;
    unsigned generation = 0;
  };
  std::unordered_map<std::string, Entry> facts_;
};

// One candidate as the page lists it.
struct CandidateRow : CandidateFacts {
  CandidateSource source = CandidateSource::Typed;
  bool inSet = false; // the case's set has it
};

// The set's algs, then the kept candidates the set doesn't have.
std::vector<CandidateRow> candidateRows(const ResolvedCase &c,
                                        const AlgLabStore &store,
                                        CandidateCache &cache,
                                        const FollowedAlg &follow);

// The alg cell of a row: sorts by the alg (its Qt::UserRole), not by the
// text shown, which changes with the alg the picture follows.
class AlgItem : public QTableWidgetItem {
public:
  using QTableWidgetItem::QTableWidgetItem;
  bool operator<(const QTableWidgetItem &other) const override;
};

// A table cell that sorts by a number (missing values last) rather than
// its text.
class SortItem : public QTableWidgetItem {
public:
  SortItem(const QString &text, std::optional<double> key);
  bool operator<(const QTableWidgetItem &other) const override;
};

// The alg as generated algs are spelled for the hands: in the frame whose
// fingertricks cost least (respellForHands), with each half turn then
// directed as that plan turns it (spellFromPlan). It solves what `alg`
// solves; an alg someone typed is only ever offered this, never rewritten.
// `limits` keeps it to a move set, as the generator's algs are kept.
Alg handSpelling(const Alg &alg, const GripModel &grips,
                 const RespellLimits &limits = {});

// The grip profile that shows fingertricks: `chosen` (a profile's name)
// when it is a grip profile, else the first grip profile; null if there
// is none.
const ErgoProfile *labGuideProfile(const AlgLabStore &store,
                                   const QString &chosen);
// The grips algs are respelled for (handSpelling), everywhere: those of
// labGuideProfile(), so a respelling matches the fingertricks shown, or
// the standard grips without a grip profile.
GripModel labRespellGrips(const AlgLabStore &store, const QString &chosen);

// The name of the profile chosen in Alg Lab for its Score column (any
// profile, grip or not), and saving a new choice.
QString scoreProfileName();
void setScoreProfileName(const QString &name);

// Seconds with the app's decimals, "DNF" or "–".
QString labTime(std::optional<std::int64_t> ms, int decimals);

// The statistics cells of a row of times, from `column` on: n, mean,
// median, best, worst (with `worst`), ao5, ao12, SD and DNF %. A row
// without tries sorts last by DNF %, or with `dnfOfNone` as its rate.
struct LabStatColumns {
  bool worst = false;
  bool dnfOfNone = false;
};
void setLabStatCells(QTableWidget *table, int row, int column,
                     const LabStats &st, int decimals,
                     LabStatColumns columns = {});

} // namespace vcube
