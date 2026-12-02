#include "app/alglab_page.hpp"
#include "app/alglab_private.hpp"
#include "app/page_parts.hpp"
#include "app/ui_text.hpp"

namespace vcube {

namespace {

QString sourceText(const CandidateRow &r) {
  if (r.inSet) {
    return QObject::tr("set");
  }
  switch (r.source) {
  case CandidateSource::Generated:
    return QObject::tr("generated");
  case CandidateSource::Pasted:
    return QObject::tr("pasted");
  case CandidateSource::Typed:
    return QObject::tr("typed");
  case CandidateSource::Set:
    return QObject::tr("was in set");
  }
  return {};
}

} // namespace

void AlgLabPage::fillTable(bool resize) {
  QString selected;
  if (auto *it = table_->currentItem()) {
    selected = table_->item(it->row(), ColAlg)->data(Qt::UserRole).toString();
  }
  // The guidance follows the selection once the table is filled again.
  QSignalBlocker blockSelection(table_);
  struct UpdateAfter {
    AlgLabPage *page;
    ~UpdateAfter() {
      page->refreshFollow();
      page->updateGrips();
    }
  } updateAfter{this};
  table_->setSortingEnabled(false);
  table_->setRowCount(0);
  tableCase_.reset();
  tableRows_ = 0;
  if (!case_) {
    for (int c = ColCount; c < ColumnCount; ++c) {
      table_->setColumnHidden(c, true);
    }
    return;
  }
  follow_ = followFor(selected.toStdString());
  const std::vector<CandidateRow> rows =
      candidateRows(*case_, store_, candidateCache_, follow_);
  TableFill fill;
  addTableRows(rows, 0, fill, &selected);
  tableCase_ = case_->key;
  tableRows_ = rows.size();
  table_->setSortingEnabled(true);
  if (resize) {
    for (int c = ColHtm; c < ColumnCount; ++c) {
      table_->resizeColumnToContents(c);
    }
  }
  // The eight time columns only once there are times to show.
  for (int c = ColCount; c < ColumnCount; ++c) {
    table_->setColumnHidden(c, !fill.anyTimes);
  }
  if (fill.hidden > 0 && !job_) {
    genStatus_->setText(plural(fill.hidden, tr("%n alg hidden by the filters."),
                               tr("%n algs hidden by the filters.")));
  }
}

void AlgLabPage::appendToTable() {
  if (!case_ || tableCase_ != case_->key) {
    fillTable(false);
    return;
  }
  const std::vector<CandidateRow> rows =
      candidateRows(*case_, store_, candidateCache_, follow_);
  if (rows.size() < tableRows_) {
    fillTable(false); // something went: not only added
    return;
  }
  if (rows.size() == tableRows_) {
    return;
  }
  // The rows there stay, with the selection.
  QSignalBlocker blockSelection(table_);
  table_->setSortingEnabled(false);
  TableFill fill;
  fill.shown = table_->rowCount();
  addTableRows(rows, tableRows_, fill, nullptr);
  tableRows_ = rows.size();
  table_->setSortingEnabled(true);
  if (fill.anyTimes) {
    for (int c = ColCount; c < ColumnCount; ++c) {
      table_->setColumnHidden(c, false);
    }
  }
}

void AlgLabPage::addTableRows(const std::vector<CandidateRow> &rows,
                              std::size_t from, TableFill &fill,
                              const QString *selected) {
  const std::string mainAlg = case_->setAlgs.empty()
                                  ? std::string()
                                  : labAlgKey(case_->setAlgs.front());
  const LabAttemptGroups attempts(store_.attempts(), case_->key);
  const ErgoProfile &prof = profile();
  CubeKind cube =
      statsCube_->currentIndex() == 1 ? CubeKind::Virtual : CubeKind::Physical;
  LabWindow window;
  if (statsWindow_->currentIndex() == 1) {
    window.kind = LabWindow::Kind::Session;
    window.session = store_.current().id;
  } else if (statsWindow_->currentIndex() == 2) {
    window.kind = LabWindow::Kind::Recent;
    window.recent = 50;
  }
  WarmupOf warm = [this](std::string_view id) { return store_.warmupOf(id); };
  const int trim = store_.current().trimPercent;
  const int d = settings_.decimals;
  // All the rows at once, the ones filtered out cut off after.
  table_->setRowCount(fill.shown + static_cast<int>(rows.size() - from));
  for (std::size_t i = from; i < rows.size(); ++i) {
    const CandidateRow &r = rows[i];
    const Alg &alg = r.moves;
    const MoveCounts &mc = r.counts;
    if ((filterOn_ && !filterSet_.contains(alg)) ||
        (noRotations_->isChecked() && r.rotations) ||
        (maxHtm_->value() > 0 && mc.htm > maxHtm_->value())) {
      ++fill.hidden;
      continue;
    }
    int row = fill.shown++;
    auto *algItem = new AlgItem(r.shown);
    algItem->setFlags(algItem->flags() & ~Qt::ItemIsEditable);
    algItem->setData(Qt::UserRole, qs(r.key));
    if (!r.fit) {
      algItem->setForeground(palette().color(QPalette::PlaceholderText));
    }
    if (r.inSet && !case_->setAlgs.empty() && mainAlg == r.key) {
      QFont f = algItem->font();
      f.setBold(true);
      algItem->setFont(f);
    }
    table_->setItem(row, ColAlg, algItem);
    auto num = [&](int col, const QString &text, std::optional<double> k) {
      table_->setItem(row, col, new SortItem(text, k));
    };
    num(ColHtm, QString::number(mc.htm), mc.htm);
    num(ColStm, QString::number(mc.stm), mc.stm);
    num(ColQtm, QString::number(mc.qtm), mc.qtm);
    num(ColEtm, QString::number(mc.etm), mc.etm);
    auto cached = scoreCache_.find(r.key);
    if (cached == scoreCache_.end()) {
      cached = scoreCache_.emplace(r.key, ergoTotal(alg, prof)).first;
    }
    double score = cached->second;
    num(ColScore, QString::number(score, 'f', 1), score);
    auto *src = new QTableWidgetItem(sourceText(r));
    src->setFlags(src->flags() & ~Qt::ItemIsEditable);
    table_->setItem(row, ColSource, src);
    LabStats st = labStats(attempts.of(case_->key, r.key), case_->key, r.key,
                           cube, window, trim, warm);
    fill.anyTimes = fill.anyTimes || st.used + st.dnfs > 0;
    setLabStatCells(table_, row, ColCount, st, d);
    if (selected && qs(r.key) == *selected) {
      table_->selectRow(row);
    }
  }
  table_->setRowCount(fill.shown);
}

std::string AlgLabPage::currentAlg() const {
  QTableWidgetItem *it = table_->currentItem();
  if (!it || !it->isSelected() || !table_->item(it->row(), ColAlg)) {
    return {};
  }
  return table_->item(it->row(), ColAlg)
      ->data(Qt::UserRole)
      .toString()
      .toStdString();
}

FollowedAlg AlgLabPage::followFor(const std::string &selected) const {
  return followedAlg(*case_, selected);
}

void AlgLabPage::selectionChanged() {
  refreshFollow();
  updateGrips();
}

void AlgLabPage::refreshFollow() {
  if (!case_) {
    diagram_->clear();
    pictureShown_ = {};
    return;
  }
  FollowedAlg now = followFor(currentAlg());
  const bool changed = now.key != follow_.key || now.state != follow_.state;
  follow_ = std::move(now);
  pictureShown_ =
      maskedFacelets(follow_.state, case_->spec.mask, case_->spec.free);
  diagram_->setPixmap(labDiagram(*case_, follow_.state, settings_,
                                 diagram_->width(), devicePixelRatioF()));
  if (!changed) {
    return;
  }
  // Each alg as the picture now sees it. Rows stay in their order, which
  // the cells sort by the alg and not by this text.
  QSignalBlocker blockSelection(table_);
  for (int row = 0; row < table_->rowCount(); ++row) {
    QTableWidgetItem *item = table_->item(row, ColAlg);
    if (!item) {
      continue;
    }
    const std::string key = item->data(Qt::UserRole).toString().toStdString();
    item->setText(candidateCache_.of(*case_, key, follow_).shown);
  }
}

void AlgLabPage::updateGrips() {
  const ErgoProfile *g = labGuideProfile(store_, profileBox_->currentText());
  QTableWidgetItem *it = table_->currentItem();
  if (!it || !table_->item(it->row(), ColAlg) || !it->isSelected()) {
    grips_->clear(case_ ? tr("Select an alg to see how to turn it.")
                        : QString());
    return;
  }
  QString alg = table_->item(it->row(), ColAlg)->data(Qt::UserRole).toString();
  grips_->setAlg(alg, g ? &*g->grips : nullptr,
                 tr("No grip profile: make one with Profile… > New grip "
                    "profile, or restore the built-in profiles."));
}

std::vector<std::string> AlgLabPage::selectedAlgs() const {
  std::vector<std::string> out;
  for (const auto &index : table_->selectionModel()->selectedRows(ColAlg)) {
    out.push_back(index.data(Qt::UserRole).toString().toStdString());
  }
  return out;
}

void AlgLabPage::addTyped() {
  if (!case_) {
    return;
  }
  std::string text = cleanAlgText(addEdit_->text().toStdString());
  if (text.empty()) {
    return;
  }
  auto parsed = parseAlg(text);
  if (!parsed) {
    emit message(tr("Can't read that alg at character %1.")
                     .arg(parsed.error->position + 1));
    return;
  }
  std::string k = labAlgKey(text);
  if (!fitAlg(case_->state, parsed.alg, case_->free, aufsOf(*case_))) {
    AlgCheck check = checkAlg(case_->state, k, case_->free, aufsOf(*case_));
    emit message(tr("That alg doesn't solve the case: it %1. Added anyway, "
                    "greyed out.")
                     .arg(qs(describeCheck(check))));
  }
  store_.addCandidate(case_->key, {k, CandidateSource::Typed, unixNow()});
  saveStore();
  addEdit_->clear();
  fillTable();
}

void AlgLabPage::pasteCandidates() {
  if (!case_) {
    return;
  }
  bool ok = false;
  QString text = QInputDialog::getMultiLineText(
      this, tr("Paste algs"),
      tr("One alg per line (\"name: alg / alg\" lines and // comments are "
         "fine). Algs that don't solve the case are left out."),
      QApplication::clipboard()->text(), &ok);
  if (!ok) {
    return;
  }
  int added = 0, failed = 0, have = 0;
  for (const PasteItem &p : readPaste(text.toStdString())) {
    auto parsed = parseAlg(p.alg);
    if (!parsed || parsed.alg.empty() ||
        !fitAlg(case_->state, parsed.alg, case_->free, aufsOf(*case_))) {
      ++failed;
      continue;
    }
    if (store_.addCandidate(case_->key, {labAlgKey(p.alg),
                                         CandidateSource::Pasted, unixNow()})) {
      ++added;
    } else {
      ++have;
    }
  }
  saveStore();
  fillTable();
  emit message(tr("Added %1; %2 didn't solve the case, %3 there already.")
                   .arg(counted(added, tr("alg"), tr("algs")))
                   .arg(failed)
                   .arg(plural(have, tr("%n was"), tr("%n were"))));
}

void AlgLabPage::addToSet(SetAlg how) {
  const bool makeMain = how == SetAlg::MakeMain;
  if (!case_) {
    return;
  }
  if (case_->key.isLab()) {
    emit message(tr("A lab case isn't in a set."));
    return;
  }
  auto algs = selectedAlgs();
  if (algs.empty() || (makeMain && algs.size() != 1)) {
    emit message(makeMain ? tr("Select one alg to make it the main alg.")
                          : tr("Select the algs to add to the set."));
    return;
  }
  AlgSet *set = library_.find(case_->key.setId);
  AlgCase *c = set ? set->findCase(case_->key.caseId) : nullptr;
  if (!c) {
    return;
  }
  std::vector<std::string> newAlgs = c->algs;
  int added = 0, replaced = 0;
  for (const std::string &a : algs) {
    // By effect: "R U2' R'" is "R U2 R'", which the set has already.
    auto it =
        std::find_if(newAlgs.begin(), newAlgs.end(), [&](const std::string &x) {
          return hasAlg(std::vector<std::string>{x}, a);
        });
    if (makeMain) {
      std::string text = it != newAlgs.end() ? *it : a;
      if (it != newAlgs.end()) {
        newAlgs.erase(it);
      }
      newAlgs.insert(newAlgs.begin(), text);
      ++added;
    } else if (it == newAlgs.end()) {
      newAlgs.push_back(a);
      ++added;
    } else if (labAlgKey(*it) != labAlgKey(a) &&
               askReplaceAlg(this, tr("Add to set"), qs(*it), qs(a))) {
      // Spelled otherwise: replaced in place, if the user says so.
      *it = a;
      ++replaced;
    }
  }
  if ((added == 0 && replaced == 0) || newAlgs == c->algs) {
    emit message(tr("The set has those algs already."));
    return;
  }
  QString what = makeMain     ? tr("Make main alg")
                 : added == 0 ? tr("Replace algs")
                              : tr("Add algs");
  if (!algEditor_(qs(set->id), qs(c->id), newAlgs, what)) {
    emit message(tr("Could not save the set."));
    return;
  }
  ++setEdits_;
  emit message(makeMain     ? tr("Made it the main alg of %1.").arg(case_->name)
               : added == 0 ? plural(replaced, tr("Replaced %n alg of %1."),
                                     tr("Replaced %n algs of %1."))
                                  .arg(case_->name)
                            : plural(added, tr("Added %n alg to %1."),
                                     tr("Added %n algs to %1."))
                                  .arg(case_->name));
  showCase(case_->key);
}

void AlgLabPage::addToSession() {
  if (!case_) {
    return;
  }
  std::vector<LabEntry> entries;
  for (const std::string &a : selectedAlgs()) {
    auto parsed = parseAlg(a);
    if (parsed &&
        fitAlg(case_->state, parsed.alg, case_->free, aufsOf(*case_))) {
      entries.push_back({case_->key, a});
    }
  }
  if (entries.empty()) {
    emit message(tr("Select algs that solve the case to add them."));
    return;
  }
  int added = test_->addEntries(entries);
  emit message(tr("Added %1 to the session %2 (Test tab).")
                   .arg(counted(added, tr("alg"), tr("algs")))
                   .arg(test_->sessionName()));
}

void AlgLabPage::removeCandidates() {
  if (!case_) {
    return;
  }
  int removed = 0, inSet = 0;
  for (const std::string &a : selectedAlgs()) {
    if (store_.removeCandidate(case_->key, a)) {
      ++removed;
    } else {
      ++inSet;
    }
  }
  if (removed) {
    saveStore();
    fillTable();
  }
  if (inSet) {
    emit message(tr("Algs in the set are removed in Library."));
  }
}

void AlgLabPage::respellCandidates() {
  if (!case_) {
    return;
  }
  // Each respelling is a new candidate beside the alg it came from, which
  // stays as it is.
  const GripModel grips = labRespellGrips(store_, profileBox_->currentText());
  int added = 0, same = 0, have = 0;
  QString last;
  for (const std::string &a : selectedAlgs()) {
    auto parsed = parseAlg(a);
    std::string text =
        parsed ? toString(handSpelling(parsed.alg, grips)) : std::string();
    if (text.empty() || text == a) {
      ++same;
    } else if (store_.addCandidate(
                   case_->key, {text, CandidateSource::Generated, unixNow()})) {
      ++added;
      last = qs(text);
    } else {
      ++have;
    }
  }
  if (added) {
    saveStore();
    fillTable();
  }
  if (added == 1 && same + have == 0) {
    emit message(tr("Added %1, respelled for the hands.").arg(last));
  } else {
    emit message(tr("Added %1 respelled for the hands; %2 already spelled "
                    "best, %3 there already.")
                     .arg(counted(added, tr("alg"), tr("algs")))
                     .arg(same)
                     .arg(have));
  }
}

void AlgLabPage::clearTimes() {
  auto algs = selectedAlgs();
  if (!case_ || algs.empty()) {
    return;
  }
  if (QMessageBox::question(
          this, tr("Clear times"),
          plural(static_cast<int>(algs.size()),
                 tr("Forget every time of the selected alg, on both cubes "
                    "and in every session?"),
                 tr("Forget every time of the %n selected algs, on both "
                    "cubes and in every session?"))) != QMessageBox::Yes) {
    return;
  }
  for (const std::string &a : algs) {
    store_.clearAttempts(case_->key, a);
  }
  saveStore();
  fillTable();
  test_->refresh();
}

void AlgLabPage::tableMenu(const QPoint &at) {
  if (!table_->itemAt(at)) {
    return;
  }
  QMenu menu(this);
  fillModeMenu(menu);
  menu.exec(table_->viewport()->mapToGlobal(at));
}

void AlgLabPage::fillModeMenu(QMenu &menu) {
  if (selectedAlgs().empty()) {
    menu.addAction(tr("Select an alg in the Search tab"))->setEnabled(false);
    return;
  }
  menu.addAction(tr("Add to session"), this, &AlgLabPage::addToSession);
  if (case_ && !case_->key.isLab()) {
    menu.addAction(tr("Add to set"), this, [this] { addToSet(SetAlg::Add); });
    menu.addAction(tr("Make main alg"), this,
                   [this] { addToSet(SetAlg::MakeMain); });
  }
  menu.addAction(tr("Copy"), this, [this] {
    QStringList lines;
    for (const auto &a : selectedAlgs()) {
      lines << qs(a);
    }
    QApplication::clipboard()->setText(lines.join("\n"));
  });
  menu.addAction(tr("Respell for hands"), this, &AlgLabPage::respellCandidates);
  menu.addSeparator();
  menu.addAction(tr("Remove"), this, &AlgLabPage::removeCandidates);
  menu.addAction(tr("Clear times…"), this, &AlgLabPage::clearTimes);
}

} // namespace vcube
