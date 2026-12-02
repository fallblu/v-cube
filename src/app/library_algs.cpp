#include "app/library_page.hpp"
#include "app/library_private.hpp"

namespace vcube {

namespace {

QString drillText(const CaseProgress &p, AttemptMode mode) {
  std::size_t n = p.drillCount(mode);
  if (n == 0) {
    return {};
  }
  QString text =
      counted(static_cast<int>(n), QObject::tr("drill"), QObject::tr("drills"));
  if (auto best = p.best(mode)) {
    text += QObject::tr(", best %1 s")
                .arg(static_cast<double>(*best) / 1000.0, 0, 'f', 2);
  }
  if (auto mean = p.recentMean(mode)) {
    text += QObject::tr(", recent mean %1 s").arg(*mean / 1000.0, 0, 'f', 2);
  }
  return text;
}

} // namespace

const CaseProgress *LibraryPage::progressOf(const std::string &caseId) const {
  const SetProgress &p = library_.progress(editor_.setId);
  auto it = p.find(caseId);
  return it == p.end() ? nullptr : &it->second;
}

QString LibraryPage::historyHtml(const AlgCase &c) const {
  const CaseProgress *found = progressOf(c.id);
  if (!found) {
    return tr("Not learned yet, no drills.");
  }
  const CaseProgress &cp = *found;
  auto row = [](const QString &name, const QString &value) {
    return QString("<tr><td>%1&nbsp;&nbsp;</td><td>%2</td></tr>")
        .arg(name.toHtmlEscaped(), value.toHtmlEscaped());
  };
  auto secs = [this](double ms) {
    return QString::number(ms / 1000.0, 'f', settings_.decimals) + " s";
  };
  QString html = "<p><b>" + tr("Learn") + "</b></p><table>";
  const SrsCard &card = cp.card;
  QString status = statusOf(&cp) == CaseStatus::Learned    ? tr("learned")
                   : statusOf(&cp) == CaseStatus::Learning ? tr("learning")
                                                           : tr("not started");
  if (card.suspended) {
    status += tr(", suspended");
  }
  html += row(tr("Status"), status);
  if (card.due > 0) {
    html += row(tr("Due"), dateTimeText(card.due));
  }
  if (card.reps > 0) {
    html += row(tr("Reviews"), QString::number(card.reps));
    html += row(tr("Misses"), QString::number(card.lapses));
    html +=
        row(tr("Interval"), tr("%1 days").arg(card.intervalDays, 0, 'f', 1));
    html += row(tr("Ease"), QString::number(card.ease, 'f', 2));
  }
  html += "</table>";
  const std::pair<AttemptMode, QString> modes[] = {
      {AttemptMode::VirtualDrill, tr("Drill, virtual cube")},
      {AttemptMode::PhysicalDrill, tr("Drill, physical cube")}};
  for (const auto &[mode, name] : modes) {
    std::size_t n = cp.drillCount(mode);
    if (n == 0) {
      continue;
    }
    html += "<p><b>" + name.toHtmlEscaped() + "</b></p><table>";
    html += row(tr("Attempts"), QString::number(n));
    if (auto best = cp.best(mode)) {
      html += row(tr("Best"), secs(static_cast<double>(*best)));
    }
    if (auto mean = cp.recentMean(mode)) {
      html += row(tr("Recent mean"), secs(*mean));
    }
    html += row(tr("Fail rate, last 10"),
                QString("%1%").arg(std::lround(100.0 * cp.failRate(mode))));
    html += "</table>";
  }
  return html;
}

void LibraryPage::loadCase() {
  AlgCase *c = currentCase();
  caseEmpty_->setVisible(c == nullptr);
  caseContent_->setVisible(c != nullptr);
  loading_ = true;
  caseNameEdit_->setText(c ? qs(c->name) : QString());
  loading_ = false;
  if (!c) {
    caseDiagram_->clear();
    caseSummary_->clear();
    caseGroup_->clear();
    caseAlgCount_->clear();
    caseProgress_->clear();
    caseHistory_->clear();
    QSignalBlocker block(algList_);
    algList_->clear();
    caseBox_->setTitle(tr("Case"));
    updateActions();
    return;
  }
  caseBox_->setTitle(qs(c->name));
  AlgSet *s = set();
  const CaseGroup &group = *s->groupOf(c->id);
  const CaseAnalysis *a = editor_.analysisOf(c->id);
  caseGroup_->setText(qs(group.name) +
                      (group.spec ? tr(" (its own step settings)") : ""));
  int passing = a ? static_cast<int>(a->passing.size()) : 0;
  caseAlgCount_->setText(
      c->algs.empty() ? tr("none yet")
                      : tr("%1, %2 passing").arg(c->algs.size()).arg(passing));
  // What Learn and Drill have recorded for it.
  QStringList progress;
  if (const CaseProgress *cp = progressOf(c->id)) {
    CaseStatus status = statusOf(cp);
    progress << (status == CaseStatus::Learned    ? tr("learned")
                 : status == CaseStatus::Learning ? tr("learning")
                                                  : tr("not learned yet"));
    const std::pair<AttemptMode, QString> modes[] = {
        {AttemptMode::PhysicalDrill, tr("physical cube")},
        {AttemptMode::VirtualDrill, tr("virtual cube")}};
    for (const auto &[mode, name] : modes) {
      QString text = drillText(*cp, mode);
      if (!text.isEmpty()) {
        progress << tr("%1 (%2)").arg(text, name);
      }
    }
  } else {
    progress << tr("not learned yet, no drills");
  }
  caseProgress_->setText(progress.join("; "));
  caseHistory_->setText(historyHtml(*c));
  refreshAlgList();
  updatePicture(*c);
  updateSummary(*c);
  updateActions();
}

void LibraryPage::updateSummary(const AlgCase &c) {
  AlgSet *s = set();
  const CaseAnalysis *a = selectedAnalysis(c);
  caseSummary_->setTextFormat(Qt::PlainText);
  if (a && a->main && s->reduction) {
    // Every step from this case to the end, by the set's main algs.
    Chain chain = solveChain(*s, c.state);
    QStringList steps;
    for (const ChainStep &step : chain.steps) {
      steps << qs(step.alg);
    }
    caseSummary_->setText(
        chain.complete
            ? (steps.size() == 1 ? tr("Finishes the step: %1")
                                 : tr("To the end, a step at a time: %1"))
                  .arg(steps.join("  ·  "))
            : tr("Its steps don't reach the end: %1").arg(steps.join("  ·  ")));
  } else if (a && a->main) {
    // The alg as typed, what the picture already did greyed.
    caseSummary_->setTextFormat(Qt::RichText);
    QTreeWidgetItem *item = algList_->currentItem();
    const bool selectedShown =
        item && a->shownAlg == static_cast<std::size_t>(
                                   algList_->indexOfTopLevelItem(item));
    caseSummary_->setText((selectedShown ? tr("Shown from this alg: %1")
                                         : tr("Shown from the main alg: %1"))
                              .arg(algHtml(*a->shown)));
  } else {
    caseSummary_->setText(c.algs.empty() ? tr("No algs yet.")
                                         : tr("No alg solves this case yet."));
  }
}

void LibraryPage::updatePicture(const AlgCase &c) {
  const AlgSet *s = set();
  const StepSpec &spec = s->specFor(*s->groupOf(c.id));
  const CaseAnalysis *a = selectedAnalysis(c);
  pictureShown_ =
      maskedFacelets(a ? a->display : c.state, spec.mask, spec.free);
  caseDiagram_->setPixmap(cube_painter::diagram(
      pictureShown_, spec.view, diagramSize(), look(), devicePixelRatioF()));
}

void LibraryPage::refreshAlgList() {
  AlgCase *c = currentCase();
  QSignalBlocker block(algList_);
  loading_ = true;
  int row = algList_->currentItem()
                ? algList_->indexOfTopLevelItem(algList_->currentItem())
                : -1;
  algList_->clear();
  if (c) {
    const CaseAnalysis *a = editor_.analysisOf(c->id);
    for (std::size_t i = 0; i < c->algs.size(); ++i) {
      auto *item = new QTreeWidgetItem(algList_, {qs(c->algs[i])});
      // Items can be dragged and edited but not dropped onto (no nesting).
      item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled |
                     Qt::ItemIsEditable | Qt::ItemIsDragEnabled);
      if (!a || i >= a->checks.size()) {
        continue;
      }
      const AlgCheck &check = a->checks[i];
      if (!check.passes()) {
        item->setForeground(0, kFailColour);
      } else if (a->main == i) {
        QFont f = item->font(0);
        f.setBold(true);
        item->setFont(0, f);
      }
    }
    // Each alg's times from Alg Lab, on each cube it was timed on.
    LabCaseKey key{editor_.setId, c->id};
    WarmupOf warm = [this](std::string_view id) { return lab_.warmupOf(id); };
    for (int i = 0; i < algList_->topLevelItemCount(); ++i) {
      std::string alg = labAlgKey(c->algs[static_cast<std::size_t>(i)]);
      QStringList parts;
      for (CubeKind cube : {CubeKind::Physical, CubeKind::Virtual}) {
        LabStats st = labStats(lab_.attempts(), key, alg, cube, {}, 0, warm);
        if (st.mean) {
          parts << tr("%1 mean of %2%3")
                       .arg(qs(formatTime(*st.mean, settings_.decimals)))
                       .arg(st.used)
                       .arg(cube == CubeKind::Virtual ? tr(" (virtual)")
                                                      : QString());
        }
      }
      algList_->topLevelItem(i)->setText(2, parts.join(" · "));
    }
  }
  if (row >= 0 && row < algList_->topLevelItemCount()) {
    algList_->setCurrentItem(algList_->topLevelItem(row));
  }
  loading_ = false;
  refreshChecks();
  updateGrips();
}

QString LibraryPage::caseSummaryText() const { return caseSummary_->text(); }

const CaseAnalysis *LibraryPage::selectedAnalysis(const AlgCase &c) {
  QTreeWidgetItem *item = algList_->currentItem();
  int row = item ? algList_->indexOfTopLevelItem(item) : -1;
  return editor_.analysisOf(
      c.id, row >= 0 ? std::optional<std::size_t>(static_cast<std::size_t>(row))
                     : std::nullopt);
}

void LibraryPage::refreshChecks() {
  const AlgCase *c = currentCase();
  const CaseAnalysis *a = c ? selectedAnalysis(*c) : nullptr;
  for (int i = 0; a && i < algList_->topLevelItemCount(); ++i) {
    const auto row = static_cast<std::size_t>(i);
    QTreeWidgetItem *item = algList_->topLevelItem(i);
    if (row >= a->checks.size()) {
      continue;
    }
    const AlgCheck &check = a->checks[row];
    QString result = qs(describeCheck(check));
    if (check.passes()) {
      bool isMain = a->main == row;
      item->setText(1, (isMain ? tr("✓ main · %1") : tr("✓ %1")).arg(result));
      item->setForeground(1, kPassColour);
    } else {
      item->setText(1, tr("✗ %1").arg(result));
      item->setForeground(1, kFailColour);
    }
    item->setToolTip(1, check.parseError ? qs(check.parseError->message)
                                         : QString());
  }
}

void LibraryPage::selectionChanged() {
  if (loading_) {
    return;
  }
  // The picture, the summary and each alg's check follow the selected alg.
  if (const AlgCase *c = currentCase()) {
    refreshChecks();
    updatePicture(*c);
    updateSummary(*c);
  }
}

void LibraryPage::updateGrips() {
  const ErgoProfile *g = labGuideProfile(lab_, scoreProfileName());
  QTreeWidgetItem *item = algList_->currentItem();
  if (!item) {
    grips_->clear(currentCase() && !currentCase()->algs.empty()
                      ? tr("Select an alg to see how to turn it.")
                      : QString());
    return;
  }
  grips_->setAlg(item->text(0), g ? &*g->grips : nullptr,
                 g ? tr("Can't read this alg.")
                   : tr("No grip profile: make one in Alg Lab (Profile…)."));
}

void LibraryPage::storeAlgEdit(const std::string &setId,
                               const std::string &caseId,
                               const QStringList &texts, int row) {
  if (setId == editor_.setId) {
    storeAlgTexts(tr("Edit alg"), caseId, texts, row);
    return;
  }
  if (!library_.find(setId)) {
    return;
  }
  // Another set is shown by now: store the edit in its own set, then show
  // the chosen one again.
  const std::string shownSet = editor_.setId;
  const std::string shownCase = editor_.caseId;
  editor_.setId = setId;
  editor_.caseId = caseId;
  storeAlgTexts(tr("Edit alg"), caseId, texts, row);
  editor_.setId = shownSet;
  editor_.caseId = shownCase;
  refresh({shownSet, std::nullopt, true, std::nullopt});
}

QStringList LibraryPage::algTexts() const {
  QStringList texts;
  for (int i = 0; i < algList_->topLevelItemCount(); ++i) {
    texts << algList_->topLevelItem(i)->text(0);
  }
  return texts;
}

void LibraryPage::storeAlgTexts(const QString &text, const std::string &caseId,
                                const QStringList &texts,
                                std::optional<int> edited) {
  AlgSet *s = editor_.set();
  AlgCase *c = s && !caseId.empty() ? s->findCase(caseId) : nullptr;
  if (!c) {
    return;
  }
  std::vector<std::string> algs;
  std::optional<std::size_t> editedIndex;
  for (int i = 0; i < texts.size(); ++i) {
    std::string alg = cleanAlgText(ss(texts[i]));
    if (alg.empty()) {
      continue;
    }
    if (hasAlg(algs, alg)) {
      emit message(tr("%1 already has \"%2\"").arg(qs(c->name), qs(alg)));
      refreshAlgList(); // back to what it was
      return;
    }
    if (edited == i) {
      editedIndex = algs.size();
    }
    algs.push_back(alg);
  }
  if (algs == c->algs) {
    refreshAlgList(); // e.g. only spaces were tidied
    return;
  }
  auto pending = editor_.begin();
  c->algs = std::move(algs);
  editor_.commit(text, *pending, std::vector<std::string>{caseId});
  // The edited alg as stored, which may have been tidied up.
  if (editedIndex && caseId == editor_.caseId) {
    warnIfFailing(*editedIndex);
  }
}

void LibraryPage::warnIfFailing(std::size_t index) {
  const AlgCase *c = currentCase();
  const CaseAnalysis *a = c ? editor_.analysisOf(c->id) : nullptr;
  if (!a || index >= a->checks.size() || index >= c->algs.size() ||
      a->checks[index].passes()) {
    return;
  }
  emit message(
      tr("Kept \"%1\", but it doesn't pass: %2")
          .arg(qs(c->algs[index]), qs(describeCheck(a->checks[index]))));
}

void LibraryPage::showAlgMenu(const QPoint &pos) {
  // An edit the click ended is stored first: storing rebuilds the list,
  // and may drop a row, which mustn't happen under the open menu.
  QCoreApplication::sendPostedEvents(this, QEvent::MetaCall);
  QTreeWidgetItem *item = algList_->itemAt(pos);
  if (!item) {
    return;
  }
  int row = algList_->indexOfTopLevelItem(item);
  algList_->setCurrentItem(item);
  QMenu menu(this);
  menu.addAction(tr("Make main alg"), this, [this, row] { makeMain(row); })
      ->setEnabled(row > 0);
  menu.addAction(tr("Edit"), QKeySequence(Qt::Key_F2), this, [this, row] {
    // By its row: the item may have been replaced since.
    if (QTreeWidgetItem *shown = algList_->topLevelItem(row)) {
      algList_->editItem(shown, 0);
    }
  });
  menu.addAction(tr("Move up"), QKeySequence(Qt::ALT | Qt::Key_Up), this,
                 [this, row] { moveAlg(row, -1); })
      ->setEnabled(row > 0);
  menu.addAction(tr("Move down"), QKeySequence(Qt::ALT | Qt::Key_Down), this,
                 [this, row] { moveAlg(row, 1); })
      ->setEnabled(row + 1 < algList_->topLevelItemCount());
  menu.addAction(tr("Open in Alg Lab"), this, [this] {
    if (currentCase()) {
      emit algLabRequested(qs(editor_.setId), qs(currentCase()->id));
    }
  });
  menu.addAction(tr("Respell for hands"), this,
                 [this, row] { respellAlg(row); });
  menu.addSeparator();
  menu.addAction(tr("Remove"), QKeySequence(QKeySequence::Delete), this,
                 [this, row] { removeAlg(row); });
  menu.exec(algList_->viewport()->mapToGlobal(pos));
}

void LibraryPage::respellAlg(int row) {
  const AlgCase *c = currentCase();
  if (!c || row < 0 || static_cast<std::size_t>(row) >= c->algs.size()) {
    return;
  }
  // Only proposed: the respelling goes in the new-alg field, to add or not.
  const std::string &typed = c->algs[static_cast<std::size_t>(row)];
  auto parsed = parseAlg(typed);
  if (!parsed || parsed.alg.empty()) {
    emit message(tr("Can't read \"%1\".").arg(qs(typed)));
    return;
  }
  const GripModel grips = labRespellGrips(lab_, scoreProfileName());
  std::string text = toString(handSpelling(parsed.alg, grips));
  // Empty for an alg of rotations only: nothing to turn, nothing to offer.
  if (text.empty() || text == labAlgKey(typed)) {
    emit message(
        tr("\"%1\" is already spelled best for the hands.").arg(qs(typed)));
    return;
  }
  // Over whatever the field held, as an edit that Ctrl+Z takes back.
  newAlgEdit_->selectAll();
  newAlgEdit_->insert(qs(text));
  newAlgEdit_->setFocus();
  emit message(tr("Respelled for the hands: press Enter to add it."));
}

void LibraryPage::addAlg() {
  AlgCase *c = currentCase();
  std::string text = cleanAlgText(ss(newAlgEdit_->text()));
  if (!c || text.empty()) {
    return;
  }
  if (hasAlg(c->algs, text)) {
    // The same turns spelled otherwise (as Respell for hands may give):
    // replaced in place if the user says so, as one undoable edit.
    auto same = std::ranges::find_if(c->algs, [&](const std::string &a) {
      return hasAlg(std::vector<std::string>{a}, text);
    });
    if (same == c->algs.end() || labAlgKey(*same) == labAlgKey(text)) {
      emit message(tr("%1 already has \"%2\"").arg(qs(c->name), qs(text)));
      return;
    }
    const auto row = static_cast<int>(same - c->algs.begin());
    if (!askReplaceAlg(this, tr("Replace alg"), qs(*same), qs(text))) {
      return;
    }
    QStringList texts;
    for (const std::string &a : c->algs) {
      texts << qs(a);
    }
    texts[row] = qs(text);
    newAlgEdit_->clear();
    storeAlgTexts(tr("Replace alg"), editor_.caseId, texts, row);
    return;
  }
  // Failing algs are kept, with a warning: the check shows what's wrong.
  auto pending = editor_.begin();
  c->algs.push_back(text);
  std::size_t index = c->algs.size() - 1;
  newAlgEdit_->clear();
  if (editor_.commit(tr("Add alg"), *pending,
                     std::vector<std::string>{editor_.caseId})) {
    warnIfFailing(index);
  }
}

void LibraryPage::removeAlg(int row) {
  AlgCase *c = currentCase();
  if (!c || row < 0 || row >= static_cast<int>(c->algs.size())) {
    return;
  }
  auto pending = editor_.begin();
  std::string alg = c->algs[static_cast<std::size_t>(row)];
  c->algs.erase(c->algs.begin() + row);
  if (editor_.commit(tr("Remove alg"), *pending,
                     std::vector<std::string>{editor_.caseId})) {
    emit message(tr("Removed \"%1\"; %2 brings it back")
                     .arg(qs(alg), undoAction_->shortcut().toString(
                                       QKeySequence::NativeText)));
  }
}

void LibraryPage::moveAlg(int row, int direction) {
  AlgCase *c = currentCase();
  int to = row + direction;
  if (!c || row < 0 || to < 0 || row >= static_cast<int>(c->algs.size()) ||
      to >= static_cast<int>(c->algs.size())) {
    return;
  }
  auto pending = editor_.begin();
  std::swap(c->algs[static_cast<std::size_t>(row)],
            c->algs[static_cast<std::size_t>(to)]);
  if (editor_.commit(tr("Reorder algs"), *pending,
                     std::vector<std::string>{editor_.caseId})) {
    algList_->setCurrentItem(algList_->topLevelItem(to));
  }
}

void LibraryPage::makeMain(int row) {
  AlgCase *c = currentCase();
  if (!c || row <= 0 || row >= static_cast<int>(c->algs.size())) {
    return;
  }
  const CaseAnalysis *a = editor_.analysisOf(c->id);
  if (a && static_cast<std::size_t>(row) < a->checks.size() &&
      !a->checks[static_cast<std::size_t>(row)].passes()) {
    auto answer = QMessageBox::question(
        this, tr("Make main alg"),
        tr("This alg doesn't pass the check (%1). It moves to the top of the "
           "list but only becomes the main alg once it passes. Move it "
           "anyway?")
            .arg(qs(describeCheck(a->checks[static_cast<std::size_t>(row)]))));
    if (answer != QMessageBox::Yes) {
      return;
    }
  }
  auto pending = editor_.begin();
  std::string alg = c->algs[static_cast<std::size_t>(row)];
  c->algs.erase(c->algs.begin() + row);
  c->algs.insert(c->algs.begin(), alg);
  if (editor_.commit(tr("Make main alg"), *pending,
                     std::vector<std::string>{editor_.caseId})) {
    algList_->setCurrentItem(algList_->topLevelItem(0));
  }
}

} // namespace vcube
