#pragma once

#include "io/data_file.hpp"
#include "io/json_values.hpp"
#include "train/practice.hpp"

#include <QJsonObject>
#include <QString>

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace vcube {

// What EO Cross and F2L mode keep (see practice.hpp), one JSON file
// per mode: eocross.json and f2l.json in the data folder (F2L without EO
// has f2l-noeo.json).
//
// {"format": "v-cube.practice", "version": 1,
//  "cards": {"cases": {"URF1-UB0": {"card": {...}, "attempts": [...]}}},
//  "learn": {"whole": [{"timestamp": ..., "moves": 31, "best": 24,
//    "extra": 4.5, "dnf": true, "hint": true}]},
//  "timed": {"virtual/zz-1": [{"timestamp": ..., "ms": 14200, "moves": 31}]},
//  "inspection": {"eocross": [{"timestamp": ..., "inspect": 9300,
//    "moves": 8, "best": 7, "extra": 1, "over": true}]},
//  "choices": {"front/URF1-UB0": ["U R U' R'", "y' U' L' U L"]},
//  "notes": {}}
// "cards" is written as an alg set's progress is; "learn" holds the
// Untimed tab's solves. Of a try, "ms", "moves", "best" and "inspect" are
// left out when 0, "extra" when it isn't known, and "dnf", "hint" and
// "over" when false. "inspection" and "choices" are left out when empty.
// With a `cache`, only the cards and lists of tries that changed since its
// last use are made again.
struct PracticeJsonCache {
  KeyedJsonCache<CaseProgress> cards;
  KeyedJsonCache<std::vector<PracticeTry>> learn, timed, inspection;
};
QJsonObject practiceToJson(const PracticeData &data,
                           PracticeJsonCache *cache = nullptr);
PracticeData practiceFromJson(const QJsonObject &o);

inline constexpr FileField kPracticeFields[] = {{"cards"},
                                                {"learn"},
                                                {"timed"},
                                                {"notes"},
                                                {"inspection", false, false},
                                                {"choices", false, false}};
inline constexpr FileFormat kPracticeFile{"v-cube.practice", 1, false,
                                          "practice file", kPracticeFields};

// A mode's file. Its JSON is kept between saves (see PracticeJsonCache),
// so a save after each attempt makes only what changed again and hands
// that to the background writer, rather than a copy of the whole store.
class PracticeStore : public FileStore {
public:
  static constexpr bool kCachesJson = true;

  explicit PracticeStore(QString path)
      : FileStore(std::move(path), kPracticeFile) {}

  PracticeData data;

protected:
  void reset() override { data = {}; }
  QJsonObject toJson() const override { return practiceToJson(data, &cache_); }
  void fromJson(const QJsonObject &o) override { data = practiceFromJson(o); }

private:
  mutable PracticeJsonCache cache_;
};

// F2L keeps two files, f2l.json (EO on) and f2l-noeo.json (EO off). Moves
// every timed key ending "/cfop" from `eo` into `noEo`, under the same key
// and after the tries already there, and drops the keys ending "/zz-1" or
// "/cfop-1" (F2L - 1 is gone). Idempotent.
void splitF2LByEo(PracticeData &eo, PracticeData &noEo);

// The modes kept other files under the same names before they had
// Learn and Timed tabs ("v-cube.eocross", "v-cube.f2l").
// Such a file at `path` is moved into a "deleted" folder beside it, so
// that the mode starts afresh; what it held is returned (an empty object
// when there was none).
QJsonObject removeOldPracticeFile(const QString &path);

} // namespace vcube
