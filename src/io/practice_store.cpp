#include "io/practice_store.hpp"

#include "io/algset_json.hpp"
#include "io/backup.hpp"
#include "io/json_values.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>
#include <string_view>

namespace vcube {

namespace {

QJsonObject tryToJson(const PracticeTry &t) {
  QJsonObject o = {{"timestamp", static_cast<double>(t.timestamp)}};
  setIf(o, "ms", t.ms != 0, static_cast<double>(t.ms));
  setIf(o, "moves", t.moves != 0, t.moves);
  setIf(o, "best", t.best != 0, t.best);
  setIf(o, "extra", t.extra >= 0.0, t.extra);
  setIf(o, "dnf", t.dnf, true);
  setIf(o, "hint", t.hint, true);
  setIf(o, "inspect", t.inspectMs != 0, static_cast<double>(t.inspectMs));
  setIf(o, "over", t.over, true);
  return o;
}

PracticeTry tryFromJson(const QJsonObject &o) {
  PracticeTry t;
  t.timestamp = jsonInt64(o.value("timestamp"));
  t.ms = jsonInt64(o.value("ms"));
  t.moves = std::max(0, o.value("moves").toInt());
  t.best = std::max(0, o.value("best").toInt());
  t.extra =
      o.contains("extra") ? std::max(0.0, o.value("extra").toDouble()) : -1.0;
  t.dnf = o.value("dnf").toBool();
  t.hint = o.value("hint").toBool();
  t.inspectMs = jsonInt64(o.value("inspect"));
  t.over = o.value("over").toBool();
  return t;
}

QJsonArray tryListToJson(const std::vector<PracticeTry> &list) {
  return jsonArray(list, tryToJson);
}

QJsonObject triesToJson(const PracticeTries &tries,
                        KeyedJsonCache<std::vector<PracticeTry>> *cache) {
  if (cache) {
    return cache->object(tries, tryListToJson);
  }
  QJsonObject out;
  for (const auto &[key, list] : tries) {
    out[qs(key)] = tryListToJson(list);
  }
  return out;
}

} // namespace

QJsonObject practiceToJson(const PracticeData &data, PracticeJsonCache *cache) {
  QJsonObject notes;
  for (const auto &[key, value] : data.notes) {
    notes[qs(key)] = qs(value);
  }
  QJsonObject choices;
  for (const auto &[key, algs] : data.choices) {
    choices[qs(key)] = jsonArray(algs, qs);
  }
  QJsonObject o = {
      {"format", kPracticeFile.format},
      {"version", kPracticeFile.version},
      {"cards", progressToJson(data.cards, cache ? &cache->cards : nullptr)},
      {"learn", triesToJson(data.learn, cache ? &cache->learn : nullptr)},
      {"timed", triesToJson(data.timed, cache ? &cache->timed : nullptr)},
      {"notes", notes}};
  setIf(o, "inspection", !data.inspection.empty(),
        triesToJson(data.inspection, cache ? &cache->inspection : nullptr));
  setIf(o, "choices", !choices.isEmpty(), choices);
  return o;
}

PracticeData practiceFromJson(const QJsonObject &o) {
  PracticeData data;
  data.cards = progressFromJson(o.value("cards").toObject());
  // Each list of tries under `key`, by its group or key, with `add`.
  auto readTries =
      [&](const char *key,
          void (PracticeData::*add)(const std::string &, const PracticeTry &)) {
        const QJsonObject lists = o.value(key).toObject();
        for (auto it = lists.begin(); it != lists.end(); ++it) {
          for (const QJsonValue &v : it.value().toArray()) {
            (data.*add)(ss(it.key()), tryFromJson(v.toObject()));
          }
        }
      };
  readTries("learn", &PracticeData::addLearn);
  readTries("timed", &PracticeData::addTimed);
  readTries("inspection", &PracticeData::addInspection);
  const QJsonObject choices = o.value("choices").toObject();
  for (auto it = choices.begin(); it != choices.end(); ++it) {
    std::vector<std::string> algs;
    for (const QJsonValue &v : it.value().toArray()) {
      if (!v.toString().trimmed().isEmpty()) {
        algs.push_back(ss(v.toString().trimmed()));
      }
    }
    if (!algs.empty()) {
      data.choices[ss(it.key())] = std::move(algs);
    }
  }
  const QJsonObject notes = o.value("notes").toObject();
  for (auto it = notes.begin(); it != notes.end(); ++it) {
    data.notes[ss(it.key())] = ss(it.value().toString());
  }
  return data;
}

void splitF2LByEo(PracticeData &eo, PracticeData &noEo) {
  constexpr std::string_view kMoved = "/cfop";
  const auto ends = [](const std::string &key, std::string_view tail) {
    return std::string_view(key).ends_with(tail);
  };
  for (auto it = eo.timed.begin(); it != eo.timed.end();) {
    if (ends(it->first, "/zz-1") || ends(it->first, "/cfop-1")) {
      it = eo.timed.erase(it);
    } else if (ends(it->first, kMoved)) {
      std::vector<PracticeTry> &into = noEo.timed[it->first];
      // Tries already there (an interrupted split) aren't added again.
      for (const PracticeTry &t : it->second) {
        if (std::ranges::find(into, t) == into.end()) {
          into.push_back(t);
        }
      }
      std::ranges::stable_sort(into, {}, &PracticeTry::timestamp);
      if (into.size() > PracticeData::kPerGroup) {
        into.erase(into.begin(), into.end() - static_cast<std::ptrdiff_t>(
                                                  PracticeData::kPerGroup));
      }
      it = eo.timed.erase(it);
    } else {
      ++it;
    }
  }
}

QJsonObject removeOldPracticeFile(const QString &path) {
  finishBackgroundWrites(path);
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    return {};
  }
  const QJsonObject o = QJsonDocument::fromJson(file.readAll()).object();
  file.close();
  const QString format = o.value("format").toString();
  if (format != "v-cube.eocross" && format != "v-cube.f2l") {
    return {};
  }
  // Kept beside the data rather than removed, so that what the mode held
  // can still be brought back by hand. If it can't be moved it stays, and
  // loading sets it aside as a file of the wrong format.
  moveToDeleted(path, QFileInfo(path).dir().filePath(kDeletedFolder),
                QDateTime::currentDateTime());
  return o;
}

} // namespace vcube
