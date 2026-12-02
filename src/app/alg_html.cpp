#include "app/alg_html.hpp"

#include "app/colours.hpp"
#include "app/ui_text.hpp"
#include "io/algset_json.hpp"
#include "train/case_logic.hpp"
#include "train/enum_ids.hpp"

#include <QApplication>
#include <QObject>
#include <QPalette>
#include <QStringList>

#include <array>

namespace vcube {

namespace {

constexpr char kTrContext[] = "vcube::LearnPage";
constexpr auto tr = trIn<kTrContext>;

} // namespace

QString algHtml(const AlgView &v) {
  QString html = qs(v.prefix).toHtmlEscaped();
  if (!html.isEmpty()) {
    html = "<span style='color:" +
           QApplication::palette().color(QPalette::PlaceholderText).name() +
           "'>" + html + "</span>";
  }
  return html + qs(v.rest).toHtmlEscaped();
}

QString algHtml(const ViewAlg &alg) {
  return qs(alg.auf).toHtmlEscaped() +
         algHtml(AlgView{{}, alg.prefix, alg.text});
}

QString movesHtml(const Alg &moves, std::optional<std::size_t> mark) {
  struct Done {
    Move move;
    bool marked;
  };
  std::vector<Done> merged;
  for (std::size_t i = 0; i < moves.size(); ++i) {
    Move m = moves[i];
    bool marked = mark == i;
    // Two quarter turns the same way are shown as the half turn they make,
    // written that way: R' R' as R2'.
    if (!merged.empty() && !marked && !merged.back().marked &&
        merged.back().move == m && quarterTurns(m) == 1) {
      int half = 2 * writtenTurns(m);
      merged.back().move = {m.type, 2,
                            static_cast<std::int16_t>(half == 2 ? 0 : half)};
    } else {
      merged.push_back({m, marked});
    }
  }
  QStringList parts;
  for (const Done &d : merged) {
    QString text = qs(toString(d.move)).toHtmlEscaped();
    parts << (d.marked ? "<b style='color:" + statusColour(Status::Bad).name() +
                             "'><u>" + text + "</u></b>"
                       : text);
  }
  return parts.join(' ');
}

namespace {

QString caseHeaderHtml(const std::string &name, const std::string &group) {
  return "<p style='font-size:large'><b>" + qs(name).toHtmlEscaped() + "</b> " +
         mutedHtml("· " + qs(group).toHtmlEscaped()) + "</p>";
}

// " → Sune" after a step that stops at that case.
QString reachedHtml(const AlgSet &set, const std::string &caseId) {
  const AlgCase *next = set.findCase(caseId);
  return next ? " " + mutedHtml("→ " + qs(next->name).toHtmlEscaped())
              : QString();
}

} // namespace

QString viewAlgsHtml(const AlgSet &set, const CaseView &view,
                     const CubieCube &state, Mirror world) {
  const AlgCase *c = set.findCase(view.caseId);
  const CaseGroup *g = set.groupOf(view.caseId);
  if (!c || !g) {
    return {};
  }
  QString html = caseHeaderHtml(c->name, g->name);
  std::vector<ViewAlg> algs =
      algsFor(set, *g, *c, analyzeCase(set, *g, *c), view, state, world);
  if (algs.empty()) {
    return html + "<p style='color:" + roleColour(Role::Muted).name() + "'>" +
           QObject::tr("No alg solves this case yet. Add one in the Library.")
               .toHtmlEscaped() +
           "</p>";
  }
  bool first = true;
  for (const ViewAlg &alg : algs) {
    QString line = algHtml(alg);
    line = first ? "<b>" + line + "</b>" : mutedHtml(line);
    html += "<p>" + line + reachedHtml(set, alg.reducesTo) + "</p>";
    first = false;
  }
  return html;
}

QString chainHtml(const AlgSet &set, const CubieCube &state, Mirror world) {
  Chain chain = solveChain(set, state, world);
  if (chain.steps.empty()) {
    return {};
  }
  if (chain.steps.size() == 1) {
    return viewAlgsHtml(set, chain.steps.front().view, state, world);
  }
  const std::string &firstId = chain.steps.front().view.caseId;
  const AlgCase *c = set.findCase(firstId);
  const CaseGroup *g = set.groupOf(firstId);
  if (!c || !g) {
    return {};
  }
  QStringList lines;
  for (std::size_t i = 0; i < chain.steps.size(); ++i) {
    QString line = "<b>" + qs(chain.steps[i].alg).toHtmlEscaped() + "</b>";
    if (i + 1 < chain.steps.size()) {
      line += reachedHtml(set, chain.steps[i + 1].view.caseId);
    }
    lines << line;
  }
  QString html =
      caseHeaderHtml(c->name, g->name) + "<p>" + lines.join("<br>") + "</p>";
  if (!chain.complete) {
    html += "<p style='color:" + roleColour(Role::Muted).name() + "'>" +
            QObject::tr("The set's algs don't reach the end from there.")
                .toHtmlEscaped() +
            "</p>";
  }
  return html;
}

QString caseAlgsHtml(const AlgSet &set, const std::string &caseId,
                     const CubieCube &state) {
  // The scramble may show the case in one of the set's mirror worlds. The
  // case it was made for comes first: other cases of the set can look the
  // same from the cube (up to the pieces the step leaves free), and the
  // first of those in the set isn't the one the scramble sets up.
  std::optional<WorldView> seen;
  const AlgCase *c = set.findCase(caseId);
  const CaseGroup *g = set.groupOf(caseId);
  if (c && g) {
    for (Mirror world : set.worlds()) {
      if (auto view = viewOfCase(set, *g, *c, state, world)) {
        seen = WorldView{world, *view};
        break;
      }
    }
  }
  if (!seen) {
    seen = worldOf(set, state);
  }
  if (!seen) {
    seen = WorldView{Mirror{}, CaseView{caseId, false, 0}};
  }
  return set.reduction ? chainHtml(set, state, seen->world)
                       : viewAlgsHtml(set, seen->view, state, seen->world);
}

// By Grade, which counts from 1.
const char *gradeName(Grade g) {
  return idOf(std::array{"", "Again", "Hard", "Good", "Easy"}, g, "");
}

QString gradeColour(Grade g) {
  return roleColour(
             idOf(std::array{Role::GradeNone, Role::GradeAgain, Role::GradeHard,
                             Role::GradeGood, Role::GradeEasy},
                  g, Role::GradeNone))
      .name();
}

QString linksHtml(const AlgSet &set, const std::vector<LearnLink> &links,
                  const std::function<QString(const LearnLink &)> &note) {
  const AlgSet *s = &set;
  if (links.empty()) {
    return {};
  }
  auto nameOf = [s](const std::string &id) {
    const AlgCase *c = s->findCase(id);
    return c ? qs(c->name).toHtmlEscaped() : QString();
  };
  const QString good = coloured(kPassColour, "✓");
  const QString bad = coloured(statusColour(Status::Bad), "✗");
  const std::string &firstId = links.front().view.caseId;
  const AlgCase *first = s->findCase(firstId);
  const CaseGroup *group = s->groupOf(firstId);
  QString html =
      caseHeaderHtml(first ? first->name : "", group ? group->name : "");
  for (const LearnLink &link : links) {
    if (!link.over) {
      continue;
    }
    QString line = (link.grade == Grade::Again ? bad : good) + " ";
    if (&link != &links.front()) {
      line += mutedHtml(nameOf(link.view.caseId) + ":") + " ";
    }
    if (link.algs.empty()) {
      line += mutedHtml(tr("no alg"));
    } else {
      const ViewAlg &alg = link.algs.front();
      line += "<b>" + algHtml(alg) + "</b>";
      if (!alg.reducesTo.empty()) {
        line += " " + mutedHtml("→ " + nameOf(alg.reducesTo));
      }
    }
    QStringList notes;
    if (link.gaveUp) {
      notes << tr("gave up");
    } else if (!link.setStep) {
      QString to = link.solved ? tr("done") : nameOf(link.reached);
      notes << tr("you: %1 → %2 (%3)")
                   .arg(movesHtml(link.moves, std::nullopt), to,
                        link.closer ? tr("closer") : tr("not closer"));
    }
    if (QString n = note(link); !n.isEmpty()) {
      notes << n;
    }
    if (!notes.isEmpty()) {
      line += "<br>" + mutedHtml(notes.join(" · "));
    }
    html += "<p>" + line + "</p>";
  }
  return html;
}

} // namespace vcube
