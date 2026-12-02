#include "app/alglab_common.hpp"
#include "app/ui_state.hpp"

#include "app/app_settings.hpp"
#include "app/colours.hpp"
#include "app/cube_painter.hpp"
#include "io/algset_json.hpp"

#include <QSettings>
#include <QTableWidget>

#include <algorithm>
#include <array>

namespace vcube {

std::optional<ResolvedCase> resolveLabCase(const AlgLibrary &library,
                                           const AlgLabStore &store,
                                           const LabCaseKey &key) {
  ResolvedCase r;
  r.key = key;
  if (key.isLab()) {
    const LabCase *c = store.findCase(key.caseId);
    if (!c) {
      return std::nullopt;
    }
    r.name = qs(c->name);
    r.where = QObject::tr("Lab cases");
    r.state = labCaseState(*c);
    r.free = labCaseFree(*c);
    r.aufBefore = c->aufBefore;
    r.aufAfter = c->aufAfter;
    r.spec.free = r.free;
    // From above when only the last layer is unsolved.
    PieceMask ll;
    ll.lastLayer(Free::PermAndOri, Free::PermAndOri);
    r.spec.view =
        withinMask(r.state, ll) ? DiagramView::TopLayer : DiagramView::Iso3D;
    return r;
  }
  const AlgSet *s = library.find(key.setId);
  const AlgCase *c = s ? s->findCase(key.caseId) : nullptr;
  if (!c) {
    return std::nullopt;
  }
  const CaseGroup &g = *s->groupOf(key.caseId);
  r.name = qs(c->name);
  r.where = qs(s->name) + " / " + qs(g.name);
  r.state = c->state;
  r.spec = s->specFor(g);
  r.free = r.spec.free;
  r.aufBefore = s->aufBefore;
  r.aufAfter = s->aufAfter;
  r.setAlgs = c->algs;
  return r;
}

QPixmap labDiagram(const ResolvedCase &c, const CubieCube &shown,
                   const AppSettings &settings, int size, qreal dpr) {
  CubeLook look;
  look.scheme = settings.scheme;
  look.map = colourMapOf(kWcaHold);
  return cube_painter::diagram(maskedFacelets(shown, c.spec.mask, c.spec.free),
                               c.spec.view, size, look, dpr);
}

FollowedAlg followedAlg(const ResolvedCase &c, const std::string &selected) {
  std::vector<std::string> tries;
  if (!selected.empty()) {
    tries.push_back(selected);
  }
  if (!c.setAlgs.empty()) {
    tries.push_back(labAlgKey(c.setAlgs.front()));
  }
  for (const std::string &alg : tries) {
    if (auto view = algView(c.state, alg, c.free, aufsOf(c))) {
      return {alg, view->state, view};
    }
  }
  return {{}, c.state, std::nullopt};
}

const CandidateFacts &CandidateCache::of(const ResolvedCase &c,
                                         const std::string &alg,
                                         const FollowedAlg &follow) {
  if (c.state != state_ || c.free != free_ || c.aufBefore != aufBefore_ ||
      c.aufAfter != aufAfter_) {
    facts_.clear();
    state_ = c.state;
    free_ = c.free;
    aufBefore_ = c.aufBefore;
    aufAfter_ = c.aufAfter;
    followKey_ = follow.key;
    picture_ = follow.state;
  }
  if (follow.key != followKey_ || follow.state != picture_) {
    followKey_ = follow.key;
    picture_ = follow.state;
    ++followGeneration_;
  }
  auto found = facts_.find(alg);
  if (found == facts_.end()) {
    CandidateFacts f;
    f.key = labAlgKey(alg);
    f.moves = parseAlgOrEmpty(f.key);
    f.counts = moveCounts(f.moves);
    f.rotations = std::any_of(f.moves.begin(), f.moves.end(),
                              [](Move m) { return isRotation(m.type); });
    if (!f.moves.empty()) {
      f.fit = fitAlg(c.state, f.moves, c.free, aufsOf(c));
    }
    found =
        facts_.emplace(alg, Entry{std::move(f), followGeneration_ - 1}).first;
  }
  Entry &e = found->second;
  if (e.generation != followGeneration_) {
    CandidateFacts &f = e.facts;
    e.generation = followGeneration_;
    if (f.fit) {
      // From the picture: none for the alg it follows, the rest as needed.
      auto fromPicture = f.key == follow.key
                             ? std::optional<AufFit>(AufFit{})
                             : fitAlg(follow.state, f.moves, c.free, aufsOf(c));
      f.shown = fromPicture ? qs(withAufs(f.key, *fromPicture)) : qs(f.key);
    } else {
      AlgCheck check = checkAlg(c.state, f.key, c.free, aufsOf(c));
      f.shown = qs(f.key) + "   (" + qs(describeCheck(check)) + ")";
    }
  }
  return e.facts;
}

std::vector<CandidateRow> candidateRows(const ResolvedCase &c,
                                        const AlgLabStore &store,
                                        CandidateCache &cache,
                                        const FollowedAlg &follow) {
  std::vector<CandidateRow> rows;
  std::unordered_map<std::string, std::size_t> listed; // by key
  auto add = [&](const std::string &alg, CandidateSource source, bool inSet) {
    const CandidateFacts &f = cache.of(c, alg, follow);
    auto [at, isNew] = listed.try_emplace(f.key, rows.size());
    if (!isNew) {
      rows[at->second].inSet = rows[at->second].inSet || inSet;
      return;
    }
    rows.push_back({f, source, inSet});
  };
  for (const auto &a : c.setAlgs) {
    add(a, CandidateSource::Set, true);
  }
  for (const auto &cand : store.candidates(c.key)) {
    add(cand.alg, cand.source, false);
  }
  return rows;
}

bool AlgItem::operator<(const QTableWidgetItem &other) const {
  return data(Qt::UserRole).toString() < other.data(Qt::UserRole).toString();
}

SortItem::SortItem(const QString &text, std::optional<double> key)
    : QTableWidgetItem(text) {
  setFlags(flags() & ~Qt::ItemIsEditable);
  setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
  setData(Qt::UserRole + 1, key ? *key : 1e300);
}

bool SortItem::operator<(const QTableWidgetItem &other) const {
  QVariant a = data(Qt::UserRole + 1), b = other.data(Qt::UserRole + 1);
  if (a.isValid() && b.isValid()) {
    return a.toDouble() < b.toDouble();
  }
  return QTableWidgetItem::operator<(other);
}

Alg handSpelling(const Alg &alg, const GripModel &grips,
                 const RespellLimits &limits) {
  return spellFromPlan(respellForHands(alg, grips, limits), grips);
}

const ErgoProfile *labGuideProfile(const AlgLabStore &store,
                                   const QString &chosen) {
  const ErgoProfile *first = nullptr;
  for (const auto &p : store.profiles()) {
    if (!p.grips) {
      continue;
    }
    if (qs(p.name) == chosen) {
      return &p;
    }
    if (!first) {
      first = &p;
    }
  }
  return first;
}

GripModel labRespellGrips(const AlgLabStore &store, const QString &chosen) {
  const ErgoProfile *g = labGuideProfile(store, chosen);
  return g ? *g->grips : standardGripModel();
}

QString scoreProfileName() {
  return saved::lab("scoreProfile").get().toString();
}

void setScoreProfileName(const QString &name) {
  saved::lab("scoreProfile").set(name);
}

QString labTime(std::optional<std::int64_t> ms, int decimals) {
  if (!ms) {
    return QStringLiteral("–");
  }
  if (*ms == kDnfTime) {
    return QStringLiteral("DNF");
  }
  return qs(formatTime(*ms, decimals));
}

void setLabStatCells(QTableWidget *table, int row, int column,
                     const LabStats &st, int decimals, LabStatColumns columns) {
  auto cell = [&](const QString &text, std::optional<double> key) {
    table->setItem(row, column++, new SortItem(text, key));
  };
  auto time = [&](std::optional<std::int64_t> ms) {
    cell(labTime(ms, decimals),
         ms ? std::optional(static_cast<double>(*ms)) : std::nullopt);
  };
  cell(QString::number(st.used), st.used);
  time(st.mean);
  time(st.median);
  time(st.best);
  if (columns.worst) {
    time(st.worst);
  }
  time(st.ao5);
  time(st.ao12);
  cell(st.sd ? QString::number(*st.sd / 1000.0, 'f', decimals) : "–", st.sd);
  bool tried = st.used + st.dnfs > 0;
  cell(tried ? QString::number(st.dnfRate() * 100.0, 'f', 0) : "–",
       tried || columns.dnfOfNone ? std::optional(st.dnfRate()) : std::nullopt);
}

} // namespace vcube
