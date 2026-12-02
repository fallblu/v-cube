// The app's pages driven through the main window on the offscreen platform:
// keys go in as QTest events and what was saved is read back from the data
// folder. The settings and data folders are temporary ones, set before the
// QApplication exists, so the user's own data is never read or written.
#include "app/alg_html.hpp"
#include "app/alglab_dialogs.hpp"
#include "app/alglab_page.hpp"
#include "app/app_settings.hpp"
#include "app/case_filter.hpp"
#include "app/colours.hpp"
#include "app/command_palette.hpp"
#include "app/cube_painter.hpp"
#include "app/cube_view.hpp"
#include "app/drill_page.hpp"
#include "app/eo_cross_check.hpp"
#include "app/eo_cross_page.hpp"
#include "app/f2l_page.hpp"
#include "app/grip_view.hpp"
#include "app/help_panel.hpp"
#include "app/help_text.hpp"
#include "app/keymap.hpp"
#include "app/learn_page.hpp"
#include "app/library_page.hpp"
#include "app/main_window.hpp"
#include "app/mode_table.hpp"
#include "app/move_count_page.hpp"
#include "app/page_parts.hpp"
#include "app/paste_dialog.hpp"
#include "app/practice_html.hpp"
#include "app/practice_keys.hpp"
#include "app/quiz_practice.hpp"
#include "app/review_dialog.hpp"
#include "app/session_panel.hpp"
#include "app/settings_dialog.hpp"
#include "app/single_instance.hpp"
#include "app/text_style.hpp"
#include "app/timed_driver.hpp"
#include "app/timer_page.hpp"
#include "app/today_page.hpp"
#include "app/train_keys.hpp"
#include "app/ui_state.hpp"
#include "app/ui_text.hpp"
#include "app/untimed_page.hpp"
#include "app/widgets.hpp"
#include "cube/solver.hpp"
#include "io/alglab_store.hpp"
#include "io/algset_json.hpp"
#include "io/app_data.hpp"
#include "io/data_file.hpp"
#include "io/library.hpp"
#include "io/move_counts.hpp"
#include "io/practice_store.hpp"
#include "io/sessions.hpp"
#include "train/step_solver.hpp"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QEnterEvent>
#include <QFile>
#include <QInputDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProxyStyle>
#include <QPushButton>
#include <QScopeGuard>
#include <QScrollBar>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyle>
#include <QTabBar>
#include <QTabWidget>
#include <QTableView>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>
#include <QThreadPool>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>

using namespace vcube;

namespace {

const char *const kTPerm = "R U R' U' R' F R2 U' R' U' R U R' F'";

// The temporary folders, made before anything reads a path.
QTemporaryDir *tempRoot = nullptr;

[[maybe_unused]] QString tempPath(const QString &name) {
  return QDir(tempRoot->path()).filePath(name);
}

// The offscreen platform prints this for every window that is shown, tens
// of times a run, which buries a real failure.
QtMessageHandler testMessageHandler = nullptr;

void dropNoise(QtMsgType type, const QMessageLogContext &context,
               const QString &message) {
  if (message.contains(
          QLatin1String("does not support propagateSizeHints()"))) {
    return;
  }
  if (testMessageHandler) {
    testMessageHandler(type, context, message);
  }
}

bool isUnderTemp(const QString &path) {
  if (path.isEmpty()) {
    return false;
  }
  QString root = QDir::cleanPath(QDir(tempRoot->path()).absolutePath());
  return QDir::cleanPath(QFileInfo(path).absoluteFilePath())
      .startsWith(root + "/");
}

// The cube as it is shown, with its stickers named by the centre they
// match: face turns of this cube are the turns of the cube as it is held.
std::optional<CubieCube> heldCube(const FaceletCube &shown) {
  FaceletCube f = shown;
  std::array<std::uint8_t, 6> faceOfColour{};
  for (int face = 0; face < 6; ++face) {
    faceOfColour[shown[face * 9 + 4]] = static_cast<std::uint8_t>(face);
  }
  for (int i = 0; i < kFaceletCount; ++i) {
    f[i] = faceOfColour[shown[i]];
  }
  return CubieCube::fromFacelets(f);
}

// Moves that solve the cube shown.
std::optional<Alg> solutionFor(const FaceletCube &shown) {
  std::optional<CubieCube> c = heldCube(shown);
  if (!c) {
    return std::nullopt;
  }
  return TwoPhaseSolver::solve(*c);
}

Alg uTurns(int n) {
  if (n % 4 == 0) {
    return {};
  }
  return {Move{MoveType::U, static_cast<std::uint8_t>(n % 4)}};
}

// `alg` with the U turns before and after it that solve the cube shown.
std::optional<Alg> withAufs(const FaceletCube &shown, const Alg &alg) {
  for (int before = 0; before < 4; ++before) {
    for (int after = 0; after < 4; ++after) {
      Alg moves = uTurns(before);
      moves.insert(moves.end(), alg.begin(), alg.end());
      Alg post = uTurns(after);
      moves.insert(moves.end(), post.begin(), post.end());
      FaceletCube f = shown;
      f.apply(moves);
      if (f.isSolved()) {
        return moves;
      }
    }
  }
  return std::nullopt;
}

ModePage *shownPage(QMainWindow &w) {
  for (QStackedWidget *s : w.findChildren<QStackedWidget *>()) {
    if (auto *page = qobject_cast<ModePage *>(s->currentWidget())) {
      return page;
    }
  }
  return nullptr;
}

// The page's main cube: the largest one shown.
CubeView *mainCube(QWidget *page) {
  CubeView *best = nullptr;
  for (CubeView *v : page->findChildren<CubeView *>()) {
    if (v->isVisible() &&
        (!best || v->width() * v->height() > best->width() * best->height())) {
      best = v;
    }
  }
  return best;
}

// The page's main cube once it shows a scramble or a case (not solved).
CubeView *waitForCase(QWidget *page) {
  CubeView *view = nullptr;
  bool shown = QTest::qWaitFor(
      [&] {
        view = mainCube(page);
        if (!view) {
          return false;
        }
        view->finishAnimations();
        return !view->displayedState().isSolved();
      },
      10000);
  return shown ? view : nullptr;
}

// The last child of `parent` of type W that `pred` holds for, or null.
template <typename W, typename Pred>
W *lastChild(const QObject *parent, Pred pred) {
  W *found = nullptr;
  for (W *w : parent->findChildren<W *>()) {
    if (pred(w)) {
      found = w;
    }
  }
  return found;
}

// The keys a list of hints names.
QStringList keyNames(const QList<KeyHint> &hints) {
  QStringList names;
  for (const KeyHint &h : hints) {
    names << h.key;
  }
  return names;
}

// The rows under the headings of a practice page's list.
int caseRows(const QTreeWidget *tree) {
  int n = 0;
  for (int g = 0; g < tree->topLevelItemCount(); ++g) {
    n += tree->topLevelItem(g)->childCount();
  }
  return n;
}

// Writes a file, making its folder if needed; false if it can't be opened.
bool writeFile(const QString &path, const QByteArray &text) {
  QFile f(path);
  if (QDir().mkpath(QFileInfo(path).absolutePath()) &&
      f.open(QIODevice::WriteOnly)) {
    f.write(text);
    return true;
  }
  return false;
}

// Alg Lab's table of candidate algs.
QTableWidget *candidateTable(const QWidget *lab) {
  return lastChild<QTableWidget>(lab, [](QTableWidget *t) {
    return t->columnCount() > 10 && t->horizontalHeaderItem(1) &&
           t->horizontalHeaderItem(1)->text() == "HTM";
  });
}

// Removes the candidates `algs` from Alg Lab's table (the set's algs stay).
void removeCandidates(const QWidget *lab,
                      const std::vector<std::string> &algs) {
  QTableWidget *candidates = candidateTable(lab);
  auto *remove = lastChild<QPushButton>(
      lab, [](QPushButton *b) { return b->text() == "Remove"; });
  if (!candidates || !remove) {
    return;
  }
  candidates->clearSelection();
  for (int r = 0; r < candidates->rowCount(); ++r) {
    for (const std::string &alg : algs) {
      if (candidates->item(r, 0)->data(Qt::UserRole).toString() ==
          qs(labAlgKey(alg))) {
        candidates->selectionModel()->select(candidates->model()->index(r, 0),
                                             QItemSelectionModel::Select |
                                                 QItemSelectionModel::Rows);
      }
    }
  }
  remove->click();
}

// Closes every modal dialog or message box that comes up while it lives,
// keeping what each said, so that none can block the test.
class ModalWatcher : public QObject {
public:
  explicit ModalWatcher(std::function<void(QWidget *)> onModal = {})
      : onModal_(std::move(onModal)) {
    connect(&timer_, &QTimer::timeout, this, [this] {
      if (QWidget *m = QApplication::activeModalWidget()) {
        seen.append(m->metaObject()->className());
        if (auto *box = qobject_cast<QMessageBox *>(m)) {
          texts.append(box->text());
        }
        if (onModal_) {
          onModal_(m);
        }
        m->close();
      }
    });
    timer_.start(20);
  }

  QStringList seen;
  QStringList texts;

private:
  QTimer timer_;
  std::function<void(QWidget *)> onModal_;
};

} // namespace

// A key (and what is held with it) pressed on the window, then the phase
// the practice page is in.
#define KEY_TO(page, to, ...)                                                  \
  do {                                                                         \
    QTest::keyClick(window_.get(), __VA_ARGS__);                               \
    QCOMPARE((page)->phase(), Phase::to);                                      \
  } while (false)

// `var`, the page of type `Type`, switched to with its mode's shortcut.
#define OPEN_PAGE(var, Type, mode)                                             \
  auto *var = page<Type>();                                                    \
  QVERIFY(switchTo(AppMode::mode, var))

// That `text` contains `part`, saying what the text is if not.
#define VERIFY_CONTAINS(text, part)                                            \
  QVERIFY2((text).contains(part), qPrintable(text))

class GuiTest : public QObject {
  Q_OBJECT

  AppSettings settings_;
  QString dataDir_;
  std::unique_ptr<SingleInstance> instance_;
  std::unique_ptr<MainWindow> window_;

  using Phase = PracticePage::Phase;
  using Tab = PracticePage::Tab;

  template <typename Page> Page *page() {
    auto *p = window_->findChild<Page *>();
    if (!p) {
      qFatal("page not found");
    }
    return p;
  }

  // Switches mode with its shortcut, as the user does.
  bool switchTo(AppMode::Id mode, ModePage *expected) {
    QTest::keySequence(window_.get(), AppMode::shortcut(mode));
    return QTest::qWaitFor([&] { return shownPage(*window_) == expected; },
                           5000);
  }

  // Types the moves with the default (cstimer) turning keys.
  void typeMoves(const Alg &moves) {
    for (Move m : moves) {
      Move quarter = m;
      int times = 1;
      if (m.amount == 2) {
        quarter.amount = 1;
        times = 2;
      }
      quarter.written = 0;
      const KeyBinding *binding = nullptr;
      for (const KeyBinding &b : settings_.keymap.bindings) {
        if (b.move == quarter) {
          binding = &b;
        }
      }
      QVERIFY2(binding, qPrintable(qs(toString(Alg{m}))));
      for (int i = 0; i < times; ++i) {
        QTest::keyClick(window_.get(), static_cast<Qt::Key>(binding->key),
                        binding->shift ? Qt::ShiftModifier : Qt::NoModifier);
      }
    }
  }

  // Space held past the hold time and let go, on the window or `target`.
  void holdSpace(QWidget *target = nullptr) {
    target = target ? target : window_.get();
    QTest::keyPress(target, Qt::Key_Space);
    QTest::qWait(settings_.holdMs + 150);
    QTest::keyRelease(target, Qt::Key_Space);
  }

  // Space held and let go until the page is busy (again, if the first
  // scramble wasn't ready yet).
  bool holdSpaceUntilBusy(const ModePage *page, QWidget *target = nullptr) {
    return QTest::qWaitFor(
        [&] {
          holdSpace(target);
          return page->isBusy();
        },
        10000);
  }

  SetProgress savedProgress(const std::string &setId) {
    finishBackgroundWrites();
    AlgLibrary lib(QDir(dataDir_).filePath("algsets"), ":/algsets");
    lib.load();
    return lib.progress(setId);
  }

  std::vector<std::string> savedAlgs(const std::string &setId,
                                     const std::string &caseId) {
    finishBackgroundWrites();
    AlgLibrary lib(QDir(dataDir_).filePath("algsets"), ":/algsets");
    lib.load();
    AlgSet *set = lib.find(setId);
    const AlgCase *c = set ? set->findCase(caseId) : nullptr;
    return c ? c->algs : std::vector<std::string>{};
  }

private slots:
  void initTestCase();
  void oddSettingsAreSetRight();
  void modesSwitch();
  void modesAfterTsleRemoval();
  void layoutFitsHalfAScreen();
  void sidePanelHidesInANarrowWindow();
  void keyChipsAreClickable();
  void scrambleFeedDropsAScrambleOfTheOldCases();
  void timedPhysicalSolve();
  void backspaceAfterDeletingTheSession();
  void untimedVirtualSolve();
  void learnStartsACase();
  void quizAsksAmongLookAlikes();
  void drillArmsAndStopsItself();
  void libraryAddsAnAlgAndUndoes();
  void libraryPictureFollowsSelection();
  void pastedAlgGoesToTheNamesakeChosen();
  void aPasteOfTooManyAlgsIsTurnedDown();
  void algLabTimesEachAlg();
  void algLabPictureFollowsSelection();
  void algLabSetKeepsOneOfEachEffect();
  void respellForHandsOnlyProposes();
  void librarySpellingOnlyDuplicateCanReplace();
  void fingertrickGuidance();
  void profileCostsAreReadInTheLocale();
  void algMenuAfterAnEditOnItsWay();
  void f2lLearnAndTimed();
  void f2lEoToggleSwitchesStore();
  void f2lEoFromOldSetting();
  void f2lTimedListShowsBothStores();
  void algLabMoveSetFromOldSetting();
  void algLabEditedProfilesNoteWhenShown();
  void todayShowsEachF2LStore();
  void eoCrossLearnAndTimed();
  void practiceModesComeBackAsLeft();
  void eoCrossPhysicalUntimed();
  void f2lPhysicalUntimed();
  void practiceResultsAreWorded();
  void doneMovesAreShownAsTurned();
  void practiceKeysFollowThePhase();
  void themeColoursAreReadable();
  void pagesTakeTheKeyboard();
  // After those that look at Alg Lab's times: it clears some.
  void algLabDeleteAfterTimesWereCleared();
  void keysAreReadTheSameForEveryPage();
  void commandListGroupsAndRemembers();
  void commandListRunsTheRowClickedOnce();
  void menusFilledAgainLeaveNothingBehind();
  void settingsDialogOpensAndCloses();
  void interfaceTextSizeScalesTheText();
  void tipsShowInTheStatusBar();
  void trendChartNamesWhatItCharts();
  void trendChartHoverKeepsThePlot();
  void helpPanelShowsTheKeys();
  void floatingHelpPanelPassesKeysOn();
  void aDayStartsAfterAMissingMidnight();
  void daysAreFoundAsTheClockGivesThem();
  void spaceHoldEndsWhenTheWindowIsLeft();
  void aLockFromAnotherHostCanBeTakenOver();
  void keysDocMatchesTheKeyTable();
  void theSameKeyTwiceArrivesTwice();
  void undoneDeletionKeepsProgressUnderANewId();
  void messagesShowNamesAsWritten();
  void timedDriverDoesWhatTheFlowAsks();
  void mouseOnlyControlsHaveAKey();
  void reviewButtonsHaveKeys();
  void saveWarningCanBeDismissedFromTheMenu();
  void timerSaysItsResult();
  void bareAltReachesTheMenuBar();
  void keymapIsSavedAndReadBack();
  void sliceKeysAreDefaultAndAddedToSavedKeymaps();
  void srsStepsAreWrittenAndRead();
  void caseFilterHidesWhatDoesntMatch();
  void optimalCountsUseTheChosenHolds();
  void timerTableAndStatsFollowEachSolve();
  void splitsArriveInTheirRows();
  void attemptTableAndStatsFollowEachAttempt();
  void keptScramblesAddTheirRows();
  void algLabFilterKeepsTheCaseShown();
  void algLabSearchAddsRowsAsItFindsThem();
  void algLabStopKeepsAlgsWaitingToBeRespelled();
  void algLabLengthLimitAppliesDuringASearch();
  void untimedSpaceHoldRunsOnThePageClock();
  void timedDriverLeavesAndLosesTheKeyboard();
  void onlyTheShownPageIsActive();
  // Last: a second window takes over the process's write reporter.
  void aSetNameKeepsItsPercentSigns();
  void startupProblemsShowInOneWindow();
  void settingsFileProblemsAreReported();
  void cleanupTestCase();
};

void GuiTest::initTestCase() {
  // After QTest's own handler is in place (qExec installs it), so that the
  // rest still goes to the test log.
  testMessageHandler = qInstallMessageHandler(dropNoise);
  // Everything the app could read or write is in the temporary folder.
  QVERIFY(tempRoot && tempRoot->isValid());
  QVERIFY(isUnderTemp(QSettings().fileName()));
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
  QVERIFY(isUnderTemp(
      QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)));
  QVERIFY(isUnderTemp(
      QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)));
  QVERIFY(isUnderTemp(
      QStandardPaths::writableLocation(QStandardPaths::CacheLocation)));
  dataDir_ = QDir(QStandardPaths::writableLocation(
                      QStandardPaths::GenericDataLocation))
                 .filePath("v-cube");
#else
  // Elsewhere the standard folders don't follow XDG_*: the data folder is
  // given directly.
  dataDir_ = tempPath("data/v-cube");
#endif
  QVERIFY(isUnderTemp(dataDir_));
  QVERIFY(QDir().mkpath(dataDir_));
  QVERIFY(QDir(dataDir_).isEmpty());

  // The single-instance lock lives in the (temporary) data folder.
  instance_ = std::make_unique<SingleInstance>(dataDir_);
  QVERIFY(instance_->claim() == SingleInstance::Claim::First);

  // T perm has an alg, done without a walkthrough; the timer's session is
  // for a physical cube.
  {
    AlgLibrary lib(QDir(dataDir_).filePath("algsets"), ":/algsets");
    lib.load();
    QCOMPARE(lib.errors(), QStringList{});
    AlgSet *pll = lib.find("pll");
    QVERIFY(pll);
    QVERIFY(pll->findCase("T"));
    pll->findCase("T")->algs = {kTPerm};
    pll->guided = false;
    QVERIFY(lib.save(*pll));
    SessionStore sessions(QDir(dataDir_).filePath("sessions.json"));
    QVERIFY(sessions.load());
    sessions.sessions().front().cube = CubeKind::Physical;
    QVERIFY(sessions.save());
  }

  // What an older version or an edit by hand could have left in the
  // settings (see oddSettingsAreSetRight()).
  {
    QSettings q;
    q.setValue("learn/set", "pll");
    q.setValue("trainer/sets/pll/top", 9);
    q.setValue("srs/lapseFactor", "nan");
    q.setValue("srs/easyDays", "nan");
    q.setValue("alglab/statsWindow", 99);
    q.setValue("alglab/lengthMode", -3);
    q.setValue("f2l/leave", QStringList{"FR", "FL"}); // before the EO flag
  }

  TwoPhaseSolver::warmUp(); // so that scrambles come quickly
  settings_ = AppSettings::load();
  applyTheme(*qApp, settings_.darkTheme);
  {
    ModalWatcher watcher;
    window_ = std::make_unique<MainWindow>(settings_, dataDir_);
    QCOMPARE(watcher.texts, QStringList{});
  }
  window_->show();
  // Wide enough for the side panels, which a narrow window hides (the
  // offscreen screen is small).
  window_->resize(1280, 800);
  window_->activateWindow();
  QVERIFY(QTest::qWaitForWindowExposed(window_.get()));
  QVERIFY(shownPage(*window_));
}

// Values out of range in the settings file fall back to the defaults.
void GuiTest::oddSettingsAreSetRight() {
  // A top colour that isn't one, from before the holds were kept as text.
  QVERIFY(settings_.neutrality.main == kWcaHold);
  QVERIFY(settings_.neutrality.holds == std::vector<Hold>{kWcaHold});
  // "nan" is a number to QVariant.
  QCOMPARE(settings_.srs.lapseFactor, SrsConfig().lapseFactor);
  QCOMPARE(settings_.srs.easyDays, SrsConfig().easyDays);
  // A drop-down position that isn't there doesn't leave the box blank.
  int boxes = 0;
  for (QComboBox *box : page<AlgLabPage>()->findChildren<QComboBox *>()) {
    if (box->itemText(0) == "All time" || box->itemText(0) == "Shortest +") {
      QCOMPARE(box->currentIndex(), 0);
      ++boxes;
    }
  }
  QCOMPARE(boxes, 2);
  // A setting nothing reads any more is gone.
  QVERIFY(!QSettings().contains("f2l/leave"));
}

void GuiTest::modesSwitch() {
  const std::array<ModePage *, AppMode::Count> pages = {
      page<LearnPage>(),   page<DrillPage>(),   page<LibraryPage>(),
      page<TimerPage>(),   page<UntimedPage>(), page<MoveCountPage>(),
      page<EoCrossPage>(), page<AlgLabPage>(),  page<F2LPage>(),
      page<TodayPage>()};
  for (AppMode::Id m : AppMode::sidebarOrder()) {
    QVERIFY2(switchTo(m, pages[static_cast<std::size_t>(m)]),
             qPrintable(AppMode::label(m)));
    QVERIFY(pages[static_cast<std::size_t>(m)]->isVisible());
  }
  // And back to the first, from the last.
  QVERIFY(switchTo(AppMode::Learn, pages[AppMode::Learn]));

  // Practice is EO Cross, F2L, at the end of the sidebar.
  const auto &order = AppMode::sidebarOrder();
  QCOMPARE(order[order.size() - 2], AppMode::EoCross);
  QCOMPARE(order[order.size() - 1], AppMode::F2L);
  QCOMPARE(AppMode::sidebarHeader(AppMode::EoCross), QString("PRACTICE"));
  QCOMPARE(AppMode::shortcut(AppMode::EoCross),
           QKeySequence(Qt::CTRL | Qt::Key_8));
  // A window last left in the old Inspection mode opens in EO Cross.
  QCOMPARE(AppMode::fromSettingsId("inspection"),
           std::optional<AppMode::Id>(AppMode::EoCross));
}

void GuiTest::modesAfterTsleRemoval() {
  QCOMPARE(AppMode::Count, 10);
  for (AppMode::Id m : AppMode::all()) {
    QVERIFY(AppMode::label(m) != QString("TSLE"));
    QVERIFY(AppMode::settingsId(m) != QString("tsle"));
  }
  // Ctrl+9 is the last mode of the sidebar.
  const AppMode::Id last = AppMode::sidebarOrder().back();
  QCOMPARE(AppMode::shortcut(last), QKeySequence(Qt::CTRL | Qt::Key_9));
  QTest::keySequence(window_.get(), AppMode::shortcut(AppMode::Learn));
  QTRY_VERIFY(shownPage(*window_) == page<LearnPage>());
  QTest::keySequence(window_.get(), QKeySequence(Qt::CTRL | Qt::Key_9));
  QTRY_VERIFY(shownPage(*window_) == page<F2LPage>());
  // Ctrl+- selects nothing.
  ModePage *before = shownPage(*window_);
  QTest::keySequence(window_.get(), QKeySequence(Qt::CTRL | Qt::Key_Minus));
  QTest::qWait(20);
  QVERIFY(shownPage(*window_) == before);
}

void GuiTest::layoutFitsHalfAScreen() {
  // Every mode fits a window of half a 1080p screen, and switching to it
  // doesn't resize the window.
  const QSize before = window_->size();
  window_->resize(950, 650);
  QTRY_COMPARE(window_->size(), QSize(950, 650));
  for (AppMode::Id m : AppMode::sidebarOrder()) {
    QTest::keySequence(window_.get(), AppMode::shortcut(m));
    QTest::qWait(20);
    QApplication::processEvents();
    const QSize min = window_->minimumSizeHint();
    QVERIFY2(min.width() <= 950 && min.height() <= 650,
             qPrintable(QString("%1: %2x%3")
                            .arg(AppMode::label(m))
                            .arg(min.width())
                            .arg(min.height())));
    QVERIFY2(window_->size() == QSize(950, 650), qPrintable(AppMode::label(m)));
    // Buttons and drop-downs are a comfortable target.
    ModePage *shown = shownPage(*window_);
    for (QWidget *w : shown->findChildren<QWidget *>()) {
      if ((qobject_cast<QPushButton *>(w) || qobject_cast<QComboBox *>(w)) &&
          w->isVisible()) {
        QVERIFY2(w->height() >= 28, qPrintable(AppMode::label(m) + ": " +
                                               w->metaObject()->className()));
      }
    }
  }
  window_->resize(before);
  QVERIFY(switchTo(AppMode::Learn, page<LearnPage>()));
}

void GuiTest::sidePanelHidesInANarrowWindow() {
  OPEN_PAGE(timer, TimerPage, Timed);
  const QSize before = window_->size();
  QWidget *panel = timer->sidePanel();
  QVERIFY(panel);
  QVERIFY(!timer->sideHidden());
  window_->resize(1600, 900);
  QTRY_VERIFY(panel->isVisible());
  // Narrow: the panel gives the stage its room, without being turned off.
  window_->resize(800, 600);
  QTRY_VERIFY(!panel->isVisible());
  QVERIFY(!timer->sideHidden());
  // F9 brings it back while narrow; wide again, it stays.
  QTest::keyClick(window_.get(), Qt::Key_F9);
  QTRY_VERIFY(panel->isVisible());
  QTest::keyClick(window_.get(), Qt::Key_F9);
  QTRY_VERIFY(!panel->isVisible());
  QVERIFY(!timer->sideHidden());
  window_->resize(1600, 900);
  QTRY_VERIFY(panel->isVisible());
  // Hidden by hand, it stays hidden however wide.
  QTest::keyClick(window_.get(), Qt::Key_F9);
  QTRY_VERIFY(!panel->isVisible());
  QVERIFY(timer->sideHidden());
  QTest::keyClick(window_.get(), Qt::Key_F9);
  QTRY_VERIFY(panel->isVisible());
  QVERIFY(!timer->sideHidden());
  window_->resize(before);
}

void GuiTest::keyChipsAreClickable() {
  // In a widget never shown, so that the main window keeps the keyboard.
  QWidget host;
  auto *strip = new KeyStrip(&host);
  int clicked = 0;
  strip->setKeys({{"Delete", "delete it", [&clicked] { ++clicked; }},
                  {"Esc", "try it again"}});
  QVERIFY(!strip->isHidden());
  // Only a key with an action is a link.
  QVERIFY(strip->text().contains("chip:0"));
  QVERIFY(!strip->text().contains("chip:1"));
  emit strip->linkActivated("chip:1");
  emit strip->linkActivated("chip:0");
  QTRY_COMPARE(clicked, 1);
  strip->setKeys({});
  QVERIFY(strip->isHidden());
}

void GuiTest::algLabTimesEachAlg() {
  OPEN_PAGE(lab, AlgLabPage, AlgLab);
  lab->selectCase("pll", "T");
  QTabWidget *tabs = lab->findChild<QTabWidget *>();
  QVERIFY(tabs);
  tabs->setCurrentIndex(0);
  QTableWidget *candidates = candidateTable(lab);
  QVERIFY(candidates);
  // The set's alg is a candidate.
  QCOMPARE(candidates->rowCount(), 1);
  QCOMPARE(candidates->item(0, 0)->data(Qt::UserRole).toString(),
           qs(labAlgKey(kTPerm)));

  // Another T perm, typed in.
  const std::string other = "R2 F2 U R2 U2 F' U F' R2 F U' F' U F2";
  auto *add = lastChild<QLineEdit>(lab, [](QLineEdit *e) {
    return e->placeholderText().startsWith("Type an alg");
  });
  QVERIFY(add);
  add->setText(qs(other));
  QMetaObject::invokeMethod(add, "returnPressed");
  QCOMPARE(candidates->rowCount(), 2);

  // Both into the session, then timed on a physical cube.
  candidates->selectAll();
  auto *toSession = lastChild<QPushButton>(
      lab, [](QPushButton *b) { return b->text() == "Add to session"; });
  QVERIFY(toSession);
  toSession->click();
  tabs->setCurrentIndex(1);
  // No warm-up reps, so that every time counts.
  for (QSpinBox *box : lab->findChildren<QSpinBox *>()) {
    if (box->prefix().startsWith("warm-up")) {
      box->setValue(0);
    }
  }
  QTest::keyClick(window_.get(), Qt::Key_Space); // starts the session
  holdSpace();
  QVERIFY(lab->isBusy());
  QTest::qWait(350);
  QTest::keyClick(window_.get(), Qt::Key_A);
  QVERIFY(!lab->isBusy());
  finishBackgroundWrites();
  {
    AlgLabStore saved(QDir(dataDir_).filePath("alglab.json"));
    QVERIFY(saved.load());
    QCOMPARE(saved.current().entries.size(), std::size_t{2});
    QCOMPARE(saved.attempts().size(), std::size_t{1});
    QVERIFY(saved.attempts()[0].cube == CubeKind::Physical);
    QVERIFY(saved.attempts()[0].timeMs >= 300);
    QVERIFY(!saved.attempts()[0].scramble.empty());
  }

  // The virtual cube: the next alg is set up on it, done with that alg.
  auto *cube = lastChild<QComboBox>(
      lab, [](QComboBox *box) { return box->findText("Virtual cube") >= 0; });
  QVERIFY(cube);
  QTest::qWait(400);
  QTest::keyClick(window_.get(), Qt::Key_Space); // the next alg
  cube->setCurrentIndex(cube->findText("Virtual cube"));
  QTest::keyClick(window_.get(), Qt::Key_Escape); // set up on the cube
  auto *view =
      lastChild<CubeView>(lab, [](CubeView *v) { return v->isVisible(); });
  QVERIFY(view);
  view->finishAnimations();
  // The alg the session asks for, as the page shows it.
  std::string asked;
  for (QLabel *l : lab->findChildren<QLabel *>()) {
    for (const std::string &a : {std::string(kTPerm), other}) {
      if (l->isVisible() && l->text() == qs(a)) {
        asked = a;
      }
    }
  }
  QVERIFY(!asked.empty());
  std::optional<Alg> moves =
      withAufs(view->displayedState(), parseAlgOrEmpty(asked));
  QVERIFY2(moves, "the case shown isn't T perm");
  typeMoves(*moves);
  QTRY_VERIFY(!lab->isBusy());
  finishBackgroundWrites();
  AlgLabStore saved(QDir(dataDir_).filePath("alglab.json"));
  QVERIFY(saved.load());
  QCOMPARE(saved.attempts().size(), std::size_t{2});
  const LabAttempt &v = saved.attempts()[1];
  QVERIFY(v.cube == CubeKind::Virtual);
  QVERIFY(!v.dnf);
  QVERIFY(!v.deviated);
  QVERIFY(!v.moves.empty());

  // Library shows the times beside the set's alg.
  OPEN_PAGE(library, LibraryPage, Library);
  library->selectCase("pll", "T");
  auto *algs = library->findChild<AlgListWidget *>();
  QVERIFY(algs);
  QVERIFY(algs->topLevelItemCount() >= 1);
  // Interleaved, each alg was timed once: the set's on one of the cubes.
  QVERIFY(algs->topLevelItem(0)->text(2).contains("mean of 1"));
}

// Times erased on the Search tab move the others: Delete on the Test tab
// still deletes the time just made.
void GuiTest::algLabDeleteAfterTimesWereCleared() {
  OPEN_PAGE(lab, AlgLabPage, AlgLab);
  lab->selectCase("pll", "T");
  QTabWidget *tabs = lab->findChild<QTabWidget *>();
  QVERIFY(tabs);
  tabs->setCurrentIndex(0);
  QTableWidget *candidates = candidateTable(lab);
  QVERIFY(candidates);
  auto *add = lastChild<QLineEdit>(lab, [](QLineEdit *e) {
    return e->placeholderText().startsWith("Type an alg");
  });
  QVERIFY(add);
  // Two algs in the session, unless the tests before left them there.
  if (candidates->rowCount() < 2) {
    add->setText("R2 F2 U R2 U2 F' U F' R2 F U' F' U F2");
    QMetaObject::invokeMethod(add, "returnPressed");
    candidates->selectAll();
    auto *toSession = lastChild<QPushButton>(
        lab, [](QPushButton *b) { return b->text() == "Add to session"; });
    QVERIFY(toSession);
    toSession->click();
  }
  QVERIFY(candidates->rowCount() >= 2);
  tabs->setCurrentIndex(1);
  for (QSpinBox *box : lab->findChildren<QSpinBox *>()) {
    if (box->prefix().startsWith("warm-up")) {
      box->setValue(0);
    }
  }
  auto *cube = lastChild<QComboBox>(
      lab, [](QComboBox *box) { return box->findText("Virtual cube") >= 0; });
  QVERIFY(cube);
  cube->setCurrentIndex(cube->findText("Physical cube"));
  // Each alg timed once, on a physical cube.
  for (int i = 0; i < 2; ++i) {
    QTest::keyClick(window_.get(), Qt::Key_Space); // the session, the next alg
    QVERIFY(holdSpaceUntilBusy(lab));
    QTest::qWait(50);
    QTest::keyClick(window_.get(), Qt::Key_A);
    QVERIFY(!lab->isBusy());
    QTest::qWait(400);
  }
  auto savedAttempts = [this] {
    finishBackgroundWrites();
    AlgLabStore saved(QDir(dataDir_).filePath("alglab.json"));
    return saved.load() ? saved.attempts() : std::vector<LabAttempt>{};
  };
  const std::vector<LabAttempt> all = savedAttempts();
  QVERIFY(all.size() >= 2);
  const std::string last = all.back().alg;
  const auto ofLast = static_cast<std::size_t>(std::ranges::count_if(
      all, [&](const LabAttempt &a) { return a.alg == last; }));
  QVERIFY(ofLast < all.size());

  // The other alg's times are cleared: the last time made moves down.
  tabs->setCurrentIndex(0);
  candidates->clearSelection();
  for (int r = 0; r < candidates->rowCount(); ++r) {
    if (candidates->item(r, 0)->data(Qt::UserRole).toString() != qs(last)) {
      candidates->selectRow(r);
    }
  }
  auto *clear = lastChild<QPushButton>(
      lab, [](QPushButton *b) { return b->text().startsWith("Clear times"); });
  QVERIFY(clear);
  {
    ModalWatcher watcher([](QWidget *m) {
      if (auto *box = qobject_cast<QMessageBox *>(m)) {
        box->button(QMessageBox::Yes)->click();
      }
    });
    clear->click();
    QCOMPARE(watcher.seen, QStringList{"QMessageBox"});
  }
  QCOMPARE(savedAttempts().size(), ofLast);
  window_->activateWindow(); // the message box took it
  QVERIFY(QTest::qWaitForWindowActive(window_.get()));
  tabs->setCurrentIndex(1);
  QTest::keyClick(window_.get(), Qt::Key_Delete);
  QCOMPARE(savedAttempts().size(), ofLast - 1);
}

void GuiTest::fingertrickGuidance() {
  OPEN_PAGE(lab, AlgLabPage, AlgLab);
  lab->selectCase("pll", "T");
  lab->findChild<QTabWidget *>()->setCurrentIndex(0);
  QTableWidget *candidates = candidateTable(lab);
  QVERIFY(candidates);
  // The default score is the grip profile's.
  auto *profiles = lastChild<QComboBox>(
      lab, [](QComboBox *b) { return b->findText(qs(kGripProfileName)) >= 0; });
  QVERIFY(profiles);
  QCOMPARE(profiles->currentText(), qs(kGripProfileName));
  GripModel model = standardGripModel();
  double best = gripCost(parseAlgOrEmpty(kTPerm), model);
  QCOMPARE(candidates->item(0, 5)->text(), QString::number(best, 'f', 1));

  // Selecting the alg shows how to turn it: a column per move.
  auto *view = lab->findChild<GripView *>();
  QVERIFY(view);
  candidates->selectRow(0);
  auto *lanes =
      lastChild<QTableWidget>(view, [](QTableWidget *) { return true; });
  QVERIFY(lanes);
  QCOMPARE(lanes->columnCount(), 14);
  QCOMPARE(lanes->item(0, 5)->text(), QString("F"));
  QCOMPARE(lanes->item(1, 5)->text(), QString("index push from the top"));
  QLabel *summary = view->findChild<QLabel *>();
  QVERIFY(summary->text().contains("Start:"));
  QVERIFY(!summary->text().contains("your picks"));

  // Another way to turn F: the plan follows, and the cost shows.
  lanes->selectColumn(5);
  auto *options = view->findChild<QListWidget *>();
  QVERIFY(options->count() >= 2);
  QVERIFY(options->item(0)->text().startsWith("✓"));
  options->setCurrentRow(1);
  emit options->itemClicked(options->item(1));
  QVERIFY(summary->text().contains("your picks"));
  QVERIFY(lanes->item(1, 5)->text() != "index push from the top" ||
          lanes->item(2, 5)->text() != "");

  // Library shows the same guidance for the selected alg.
  OPEN_PAGE(library, LibraryPage, Library);
  library->selectCase("pll", "T");
  auto *algs = library->findChild<AlgListWidget *>();
  algs->setCurrentItem(algs->topLevelItem(0));
  auto *libView = library->findChild<GripView *>();
  QVERIFY(libView && libView->isVisible());
  QVERIFY(libView->findChild<QLabel *>()->text().contains("Start:"));
  QCOMPARE(libView->findChild<QTableWidget *>()->columnCount(), 14);
}

// A profile's cost cells are written and read with the locale's decimal
// separator, as the spin boxes beside them are, and with a point too; a
// cell that can't be read is said to be left out.
void GuiTest::profileCostsAreReadInTheLocale() {
  const QLocale was;
  QLocale::setDefault(QLocale(QLocale::German, QLocale::Germany));
  auto restore = qScopeGuard([&] { QLocale::setDefault(was); });
  QCOMPARE(costText(1.5), QString("1,5"));
  QCOMPARE(costText(1000.0), QString("1000"));
  QCOMPARE(costFromText("1,5"), std::optional<double>(1.5));
  QCOMPARE(costFromText(" 1.5 "), std::optional<double>(1.5));
  QCOMPARE(costFromText("2"), std::optional<double>(2.0));
  QVERIFY(!costFromText("x"));
  QVERIFY(!costFromText(""));

  ErgoProfile p;
  p.name = "Mine";
  p.moves["R"] = 1.5;
  p.rules.push_back({"R*", "L*", 0.25});
  ProfileDialog dialog(p);
  QCOMPARE(dialog.profile(), p);
  auto *moves = lastChild<QTableWidget>(
      &dialog, [](QTableWidget *t) { return t->columnCount() == 2; });
  auto *rules = lastChild<QTableWidget>(
      &dialog, [](QTableWidget *t) { return t->columnCount() == 3; });
  QVERIFY(moves && rules);
  int row = -1;
  for (int r = 0; r < moves->rowCount(); ++r) {
    if (moves->item(r, 0)->text() == "R") {
      row = r;
    }
  }
  QVERIFY(row >= 0);
  QCOMPARE(moves->item(row, 1)->text(), QString("1,5"));
  auto problems = [&] {
    QStringList said;
    for (QLabel *l : dialog.findChildren<QLabel *>()) {
      if (l->text().contains("can't be read and will be left out")) {
        said << l->text();
      }
    }
    return said.join("\n");
  };
  QCOMPARE(problems(), QString());

  moves->item(row, 1)->setText("2,5");
  rules->item(0, 2)->setText("0,75");
  QCOMPARE(dialog.profile().moves.at("R"), 2.5);
  QCOMPARE(dialog.profile().rules.at(0).cost, 0.75);
  QCOMPARE(problems(), QString());

  // Not costs: both rows are left out, and it says so.
  moves->item(row, 1)->setText("cheap");
  rules->item(0, 2)->setText("-1");
  QVERIFY(!dialog.profile().moves.contains("R"));
  QVERIFY(dialog.profile().rules.empty());
  VERIFY_CONTAINS(problems(), "2 rows can't be read");
  // A move with no cost isn't a mistake.
  moves->item(row, 1)->setText("");
  VERIFY_CONTAINS(problems(), "1 row can't be read");
}

// An alg edit still on its way to being stored when the alg menu opens is
// stored first: the menu's Edit works on the list as it was rebuilt.
void GuiTest::algMenuAfterAnEditOnItsWay() {
  OPEN_PAGE(library, LibraryPage, Library);
  library->selectCase("pll", "T");
  auto *algs = library->findChild<AlgListWidget *>();
  QVERIFY(algs);
  QVERIFY(algs->topLevelItemCount() >= 1);
  const QString original = algs->topLevelItem(0)->text(0);
  const QString edited = original + " U2 U2";
  algs->topLevelItem(0)->setText(0, edited); // stored by a queued call
  bool chose = false;
  QTimer pick;
  connect(&pick, &QTimer::timeout, &pick, [&] {
    auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
    if (!menu) {
      return;
    }
    pick.stop();
    for (QAction *a : menu->actions()) {
      if (a->text().remove('&') == "Edit") {
        chose = true;
        a->trigger();
      }
    }
    menu->close();
  });
  pick.start(20);
  emit algs->customContextMenuRequested(
      algs->visualItemRect(algs->topLevelItem(0)).center());
  QVERIFY(chose);
  const std::vector<std::string> saved = savedAlgs("pll", "T");
  QVERIFY(!saved.empty());
  QCOMPARE(saved.front(), edited.toStdString());
  // The editor is open, on the first alg of the rebuilt list.
  QCOMPARE(algs->topLevelItem(0)->text(0), edited);
  auto *editor = algs->viewport()->findChild<QLineEdit *>();
  QVERIFY(editor);

  // The alg as it was, for the tests that follow.
  QTest::keyClick(editor, Qt::Key_Escape);
  algs = library->findChild<AlgListWidget *>();
  algs->topLevelItem(0)->setText(0, original);
  QTRY_COMPARE(savedAlgs("pll", "T").front(), original.toStdString());
  window_->activateWindow(); // the menu took it
  QVERIFY(QTest::qWaitForWindowActive(window_.get()));
}

void GuiTest::f2lLearnAndTimed() {
  OPEN_PAGE(f2l, F2LPage, F2L);
  // ZZ F2L, as a new install has it.
  QVERIFY(f2l->config().eo);
  auto shownCube = [f2l] {
    CubeView *view = f2l->findChild<CubeView *>();
    view->finishAnimations();
    return centredCubie(view->displayedState());
  };
  auto card = [f2l](const std::string &key) {
    return f2l->data().cards.at(key).card;
  };
  // A chosen solution as it is done from the state on the cube.
  auto chosenHere = [f2l](std::size_t i = 0) {
    std::vector<Alg> chosen = f2l->chosenSolutions(f2l->currentCard());
    std::optional<Alg> here;
    if (i < chosen.size()) {
      here = chosenFor(f2l->startState(), *f2l->target(), chosen[i],
                       f2l->config());
    }
    return here.value_or(Alg{});
  };

  // Learn: the first card is new, so its solutions are chosen first, from
  // the best ones for its side's own slot.
  QCOMPARE(f2l->tab(), Tab::Learn);
  QCOMPARE(f2l->phase(), Phase::Choose);
  const std::vector<std::string> pool = pairCardPool(Edges::Oriented);
  QCOMPARE(f2l->currentCard(), pool.front());
  QVERIFY(f2l->target());
  QVERIFY(sideOf(*f2l->target()) == PairSide::Front);
  QVERIFY(f2lBase(f2l->startState(), f2l->config()));
  QCOMPARE(cardKey(pairCardOf(f2l->startState(), *f2l->target())),
           pool.front());
  QVERIFY(f2l->promptHtml().contains("New case"));
  QTRY_VERIFY_WITH_TIMEOUT(f2l->candidatesReady(), 30000);
  QVERIFY(!f2l->candidates().empty());
  QVERIFY(f2l->candidates().size() <= F2LPage::kCandidates);
  // Nothing ticked: Enter doesn't do; turning keys don't turn.
  KEY_TO(f2l, Choose, Qt::Key_Return);
  typeMoves({Move{MoveType::R, 1}});
  QVERIFY(f2l->cube() == f2l->startCube());
  QTest::keyClick(window_.get(), Qt::Key_1);
  QVERIFY(f2l->candidates().front().ticked);
  KEY_TO(f2l, Demo, Qt::Key_Return);
  QCOMPARE(f2l->chosenSolutions(pool.front()).size(), std::size_t{1});
  // The demo is the solution chosen, as done from here.
  QVERIFY(!chosenHere().empty());
  QVERIFY(f2l->shownDemo() == chosenHere());
  QTest::keyClick(window_.get(), Qt::Key_Return);
  QVERIFY(f2l->cube() == f2l->startCube());
  typeMoves(chosenHere());
  QCOMPARE(f2l->phase(), Phase::Done);
  QVERIFY(!f2l->grade());
  QCOMPARE(card(pool.front()).state, CardState::Learning);
  QVERIFY(card(pool.front()).introduced != 0);
  // Two more come in (each chosen, then Space skips the showing); then no
  // more until fewer are in their first steps.
  for (int i = 1; i <= 2; ++i) {
    KEY_TO(f2l, Choose, Qt::Key_Space);
    QCOMPARE(f2l->currentCard(), pool[static_cast<std::size_t>(i)]);
    QTRY_VERIFY_WITH_TIMEOUT(f2l->candidatesReady(), 30000);
    QTest::keyClick(window_.get(), Qt::Key_1);
    KEY_TO(f2l, Demo, Qt::Key_Return);
    KEY_TO(f2l, Done, Qt::Key_Space);
  }
  QVERIFY(sideOf(*f2l->target()) == PairSide::Front ||
          cardFromKey(pool[1])->side == PairSide::Back);
  // Only shown, it has no try to judge when its solutions change.
  QVERIFY(f2l->verdictHtml().contains("Shown"));
  KEY_TO(f2l, Choose, Qt::Key_0);
  QTRY_VERIFY_WITH_TIMEOUT(f2l->candidatesReady(), 30000);
  KEY_TO(f2l, Done, Qt::Key_Return);
  VERIFY_CONTAINS(f2l->verdictHtml(), "Shown");
  QVERIFY(!f2l->offersToAdd());
  KEY_TO(f2l, Idle, Qt::Key_Space);
  VERIFY_CONTAINS(f2l->promptHtml(), "Nothing is due");

  // Space takes a learning card early. Solved with a chosen solution it is
  // Good; 1-4 change the grade.
  KEY_TO(f2l, Solving, Qt::Key_Space);
  QVERIFY(f2l->graded());
  const std::string key = f2l->currentCard();
  QCOMPARE(cardKey(pairCardOf(f2l->startState(), *f2l->target())), key);
  // The case isn't named while it is recognised.
  QVERIFY(!f2l->promptHtml().contains("New case"));
  typeMoves(chosenHere());
  QCOMPARE(f2l->phase(), Phase::Done);
  auto done = shownCube();
  QVERIFY(done);
  QVERIFY(slotSolved(*done, *f2l->target()));
  QVERIFY(edgesOriented(*done));
  QVERIFY(crossSolved(*done));
  QVERIFY(f2l->grade() == Grade::Good);
  QCOMPARE(card(key).reps, 1);
  VERIFY_CONTAINS(f2l->verdictHtml(), "Your solution");
  QVERIFY(f2l->verdictHtml().contains("Good"));
  QVERIFY(!f2l->offersToAdd());
  const std::size_t attempts = f2l->data().cards.at(key).attempts.size();
  QTest::keyClick(window_.get(), Qt::Key_1);
  QVERIFY(f2l->grade() == Grade::Again);
  QVERIFY(f2l->verdictHtml().contains("Again"));
  QVERIFY(f2l->data().cards.at(key).attempts.back().failed);
  QCOMPARE(f2l->data().cards.at(key).attempts.size(), attempts);
  QTest::keyClick(window_.get(), Qt::Key_3);
  QVERIFY(f2l->grade() == Grade::Good);

  // The details are behind Tab; Enter plays your solution.
  QVERIFY(!f2l->detailShown());
  QTest::keyClick(window_.get(), Qt::Key_Tab);
  QVERIFY(f2l->detailShown());
  QVERIFY(f2l->detailHtml().contains("Your solutions"));
  QVERIFY(f2l->detailHtml().contains("play:"));
  QTest::keyClick(window_.get(), Qt::Key_Return);
  auto played = shownCube();
  QVERIFY(played && slotSolved(*played, *f2l->target()));

  // 0 changes the solutions: Esc leaves them as they were; one of your own
  // can be typed in (as done for the slot shown).
  KEY_TO(f2l, Choose, Qt::Key_0);
  QTRY_VERIFY_WITH_TIMEOUT(f2l->candidatesReady(), 30000);
  QVERIFY(std::any_of(f2l->candidates().begin(), f2l->candidates().end(),
                      [](const F2LPage::Candidate &c) { return c.ticked; }));
  QVERIFY(!f2l->addOwnSolution("D2").isEmpty()); // doesn't solve it
  {
    // A bad alg typed and entered keeps the field; Esc leaves it, and only
    // then is Esc the page's again.
    auto *own = f2l->findChild<QLineEdit *>("f2lOwnSolution");
    QVERIFY(own);
    QCOMPARE(own->accessibleName(), QString("Your own solution"));
    own->setFocus();
    QTRY_VERIFY(own->hasFocus());
    QTest::keyClicks(own, "D2");
    QTest::keyClick(own, Qt::Key_Return);
    QVERIFY(own->hasFocus());
    QTest::keyClick(own, Qt::Key_Escape);
    QVERIFY(!own->hasFocus());
    QCOMPARE(f2l->phase(), Phase::Choose);
    window_->setFocus();
  }
  KEY_TO(f2l, Done, Qt::Key_Escape);
  QCOMPARE(f2l->chosenSolutions(key).size(), std::size_t{1});
  QTRY_VERIFY_WITH_TIMEOUT(f2l->analysisReady(), 30000);
  std::optional<Alg> other;
  for (const RankedSolution &s : f2l->shownSolutions()) {
    if (comparableSolution(s.alg) != comparableSolution(chosenHere())) {
      other = s.alg;
      break;
    }
  }
  if (other) {
    KEY_TO(f2l, Choose, Qt::Key_0);
    QCOMPARE(f2l->addOwnSolution(qs(toString(*other))), QString());
    KEY_TO(f2l, Done, Qt::Key_Return);
    QCOMPARE(f2l->chosenSolutions(key).size(), std::size_t{2});
    QVERIFY(f2l->grade() == Grade::Good); // kept as it was
  }

  // The same state again isn't recorded or graded; a hint is in words.
  KEY_TO(f2l, Solving, Qt::Key_Escape);
  QVERIFY(!f2l->graded());
  QVERIFY(f2l->cube() == f2l->startCube());
  QTest::keyClick(window_.get(), Qt::Key_Tab);
  // Under the cube, larger than the text around it.
  auto *hint = f2l->findChild<QLabel *>("practiceHint");
  QVERIFY(hint && hint->isVisible());
  QVERIFY2(hint->text().startsWith("Hint:"), qPrintable(hint->text()));
  QVERIFY(hint->font().pointSizeF() > QApplication::font().pointSizeF());
  QVERIFY(f2l->cube() == f2l->startCube());
  KEY_TO(f2l, Done, Qt::Key_Space, Qt::ShiftModifier);
  QCOMPARE(f2l->data().cards.at(key).attempts.size(), attempts);
  QCOMPARE(card(key).reps, 1);

  // A case picked from the list is practice: not graded, its solutions
  // chosen first when it has none.
  const std::string wanted =
      cardKey({PairSide::Back, pairCases(Edges::Oriented)[20]});
  f2l->practiseCard(wanted);
  QCOMPARE(f2l->phase(), Phase::Choose);
  QVERIFY(sideOf(*f2l->target()) == PairSide::Back);
  QVERIFY(cardKey(pairCardOf(f2l->startState(), *f2l->target())) == wanted);
  KEY_TO(f2l, Choose, Qt::Key_Escape); // nothing to go back to
  // One typed in while the candidates are still being searched for stays,
  // ticked, once they come.
  {
    AnalysisOptions own;
    own.config = f2l->config();
    own.profile = builtinErgoProfiles().front();
    const std::vector<RankedSolution> found =
        analysePair(f2l->startState(), *f2l->target(), own).solutions;
    QVERIFY(!found.empty());
    QCOMPARE(f2l->addOwnSolution(qs(toString(found.back().alg))), QString());
    const Alg typed = comparableSolution(sideToSlot(
        fixedFrame(found.back().alg), PairSide::Back, *f2l->target()));
    // The search's own come too (it finds more than one).
    QTRY_VERIFY_WITH_TIMEOUT(f2l->candidates().size() > 1, 30000);
    QVERIFY(std::any_of(f2l->candidates().begin(), f2l->candidates().end(),
                        [&typed](const F2LPage::Candidate &c) {
                          return c.ticked &&
                                 comparableSolution(c.solution.alg) == typed;
                        }));
    // Untick it again, to choose as before.
    for (std::size_t i = 0; i < f2l->candidates().size(); ++i) {
      if (comparableSolution(f2l->candidates()[i].solution.alg) == typed) {
        QTest::keyClick(window_.get(),
                        static_cast<Qt::Key>(Qt::Key_1 + static_cast<int>(i)));
      }
    }
  }
  QTRY_VERIFY_WITH_TIMEOUT(f2l->candidatesReady(), 30000);
  QTest::keyClick(window_.get(), Qt::Key_2);
  KEY_TO(f2l, Solving, Qt::Key_Return);
  QVERIFY(!f2l->graded());
  typeMoves(chosenHere());
  QCOMPARE(f2l->phase(), Phase::Done);
  QVERIFY(f2l->verdictHtml().contains("Your solution"));
  QVERIFY(isQueued(card(wanted)));

  // Untimed: the whole F2L, every slot open;
  // a line on each pair as it goes in.
  AnalysisOptions options;
  options.config = f2l->config();
  options.profile = builtinErgoProfiles().front();
  auto solveWhole = [&] {
    CubieCube state = f2l->startState();
    for (int algs = 0; !f2lDone(state, options.config); ++algs) {
      if (algs >= 4) {
        return false;
      }
      std::vector<PairRank> ranks = rankPairs(state, options);
      if (ranks.empty()) {
        return false;
      }
      const Alg &alg = ranks.front().pair.best()->alg;
      typeMoves(alg);
      if (algs == 0) {
        QTest::qWait(20); // a time for the splits
      }
      state.apply(alg);
    }
    return unsolvedSlots(state).empty();
  };
  f2l->selectTab(Tab::Untimed);
  QCOMPARE(f2l->phase(), Phase::Solving);
  QVERIFY(!f2l->target());
  QVERIFY(f2l->currentCard().empty());
  QCOMPARE(unsolvedSlots(f2l->startState()).size(), std::size_t{4});
  {
    // The first pair in: its line, then what it was against the best.
    CubieCube state = f2l->startState();
    std::vector<PairRank> ranks = rankPairs(state, options);
    QVERIFY(!ranks.empty());
    typeMoves(ranks.front().pair.best()->alg);
    QCOMPARE(f2l->progressLines().size(), qsizetype{1});
    QTRY_VERIFY_WITH_TIMEOUT(!f2l->progressLines().front().contains("…"),
                             30000);
    // (An alg that happens to put a second pair in with its own is said
    // to do them together, with nothing to set it against.)
    QVERIFY2(f2l->progressLines().front().contains("its best") ||
                 f2l->progressLines().front().contains("together"),
             qPrintable(f2l->progressLines().front()));
    QTest::keyClick(window_.get(), Qt::Key_Escape); // from the start again
    QVERIFY(f2l->progressLines().isEmpty());
  }
  QVERIFY(solveWhole());
  QCOMPARE(f2l->phase(), Phase::Done);
  QCOMPARE(f2l->data().learn.at("whole").size(), std::size_t{1});
  QVERIFY(f2l->data().learn.at("whole").back().moves > 0);
  VERIFY_CONTAINS(f2l->verdictHtml(), "F2L in");
  QTRY_VERIFY_WITH_TIMEOUT(f2l->analysisReady(), 60000);
  QVERIFY(f2l->data().learn.at("whole").back().extra >= 0.0);
  QVERIFY(f2l->data().learn.at("whole").back().best > 0);
  QTest::keyClick(window_.get(), Qt::Key_Tab);
  QVERIFY(f2l->detailHtml().contains("Best for that pair"));

  // Timed, as Drill: nothing turns but the whole cube until Space arms
  // the timer; the first face turn starts it and the F2L done stops it.
  // The result is about the time; the efficiency is behind Tab.
  f2l->selectTab(Tab::Timed);
  QCOMPARE(f2l->timedPhase(), DrillFlow::Phase::Waiting);
  QCOMPARE(unsolvedSlots(f2l->startState()).size(), std::size_t{4});
  typeMoves({Move{MoveType::R, 1}});
  QVERIFY(f2l->cube() == f2l->startCube());
  QVERIFY(!f2l->isBusy());
  QTest::keyClick(window_.get(), Qt::Key_Space);
  QVERIFY(solveWhole());
  QCOMPARE(f2l->timedPhase(), DrillFlow::Phase::Revealed);
  QVERIFY(!f2l->isBusy());
  VERIFY_CONTAINS(f2l->verdictHtml(), "TPS");
  QVERIFY(!f2l->verdictHtml().contains("cheapest"));
  QTest::qWait(DrillFlow::kGuardMs + 50); // keys right after are held back
  QTest::keyClick(window_.get(), Qt::Key_Tab);
  VERIFY_CONTAINS(f2l->detailHtml(), "Where the time went");
  QTest::keyClick(window_.get(), Qt::Key_Tab);
  const std::string timedGroup = timedKey(CubeKind::Virtual, "zz");
  QCOMPARE(f2l->data().timed.at(timedGroup).size(), std::size_t{1});
  QVERIFY(f2l->data().timed.at(timedGroup).back().ms > 0);
  QVERIFY(f2l->data().timed.at(timedGroup).back().moves > 0);
  QVERIFY(!f2l->data().timed.at(timedGroup).back().dnf);
  // Backspace makes it a DNF and back; Delete deletes it.
  QTest::keyClick(window_.get(), Qt::Key_Backspace);
  QVERIFY(f2l->data().timed.at(timedGroup).back().dnf);
  QTest::keyClick(window_.get(), Qt::Key_Backspace);
  QVERIFY(!f2l->data().timed.at(timedGroup).back().dnf);
  QTest::keyClick(window_.get(), Qt::Key_Delete);
  QVERIFY(!f2l->data().timed.contains(timedGroup));
  QTest::keyClick(window_.get(), Qt::Key_Space);
  QCOMPARE(f2l->timedPhase(), DrillFlow::Phase::Waiting);

  // On a physical cube: a scramble, Space held and let go, any key stops.
  f2l->setPhysical(true);
  QCOMPARE(f2l->timedPhase(), DrillFlow::Phase::Waiting);
  QVERIFY(f2l->cubeHidden());
  QVERIFY(!f2l->ticking()); // nothing to redraw while it waits
  QTRY_VERIFY_WITH_TIMEOUT(!f2l->scrambleText().isEmpty(), 30000);
  {
    // The scramble gives the state, held as the solve is.
    FaceletCube scrambled;
    scrambled.apply(parseAlgOrEmpty(f2l->scrambleText().toStdString()));
    QVERIFY(!scrambled.isSolved());
    QVERIFY(!stepReachedHolds(scrambled, SolveStep::EOCross).empty());
  }
  holdSpace();
  QCOMPARE(f2l->timedPhase(), DrillFlow::Phase::Running);
  QVERIFY(f2l->isBusy());
  QVERIFY(f2l->ticking());
  QTest::qWait(DrillFlow::kMinPhysicalMs + 100);
  QTest::keyClick(window_.get(), Qt::Key_A);
  QCOMPARE(f2l->timedPhase(), DrillFlow::Phase::Revealed);
  QVERIFY(!f2l->ticking());
  const std::string physicalGroup = timedKey(CubeKind::Physical, "zz");
  QCOMPARE(f2l->data().timed.at(physicalGroup).size(), std::size_t{1});
  QCOMPARE(f2l->data().timed.at(physicalGroup).back().moves, 0);
  QVERIFY(!f2l->cubeHidden()); // back, to play the best way on
  f2l->setPhysical(false);

  // CFOP has the cases with flipped edges too, each front and back.
  f2l->selectTab(Tab::Learn);
  F2LConfig cfop = f2l->config();
  cfop.eo = false;
  f2l->setConfig(cfop);
  auto *tree = f2l->findChild<QTreeWidget *>("practiceList");
  QVERIFY(tree);
  QCOMPARE(caseRows(tree), 334);
  // A solution chosen without EO that breaks it isn't one with EO: the
  // case is chosen for again there (each keeps its own choices).
  {
    auto quarterFB = [](const Alg &alg) {
      return std::any_of(alg.begin(), alg.end(), [](Move m) {
        return (m.type == MoveType::F || m.type == MoveType::B) &&
               m.amount != 2;
      });
    };
    AnalysisOptions wide;
    wide.config = f2l->config();
    wide.profile = builtinErgoProfiles().front();
    wide.keep = 100;
    std::string cfopKey;
    Alg breaking;
    for (std::size_t i = 40; i < pool.size() && cfopKey.empty(); ++i) {
      f2l->practiseCard(pool[i]);
      QCOMPARE(f2l->phase(), Phase::Choose);
      for (const RankedSolution &s :
           analysePair(f2l->startState(), *f2l->target(), wide).solutions) {
        if (quarterFB(s.alg)) {
          cfopKey = pool[i];
          breaking = s.alg;
          break;
        }
      }
    }
    QVERIFY(!cfopKey.empty());
    QTRY_VERIFY_WITH_TIMEOUT(f2l->candidates().size() > 1, 30000);
    for (std::size_t i = 0; i < f2l->candidates().size(); ++i) {
      if (f2l->candidates()[i].ticked) {
        QTest::keyClick(window_.get(),
                        static_cast<Qt::Key>(Qt::Key_1 + static_cast<int>(i)));
      }
    }
    QCOMPARE(f2l->addOwnSolution(qs(toString(breaking))), QString());
    KEY_TO(f2l, Solving, Qt::Key_Return);
    QCOMPARE(f2l->chosenSolutions(cfopKey).size(), std::size_t{1});
    QCOMPARE(f2l->usableSolutions().size(), std::size_t{1});

    F2LConfig zz = cfop;
    zz.eo = true;
    f2l->setConfig(zz);
    f2l->practiseCard(cfopKey);
    QCOMPARE(f2l->phase(), Phase::Choose);
    QVERIFY(f2l->usableSolutions().empty());
    QTRY_VERIFY_WITH_TIMEOUT(f2l->candidates().size() > 1, 30000);
    // Searched for again with ZZ's moves, not CFOP's kept.
    for (const F2LPage::Candidate &c : f2l->candidates()) {
      QVERIFY(!quarterFB(c.solution.alg));
      QVERIFY(!c.ticked);
    }
    QTest::keyClick(window_.get(), Qt::Key_1);
    KEY_TO(f2l, Solving, Qt::Key_Return);
    QCOMPARE(f2l->chosenSolutions(cfopKey).size(), std::size_t{1});
    QCOMPARE(f2l->usableSolutions().size(), std::size_t{1});

    f2l->setConfig(cfop);
    f2l->practiseCard(cfopKey);
    QCOMPARE(f2l->phase(), Phase::Solving);
    QCOMPARE(f2l->chosenSolutions(cfopKey).size(), std::size_t{1});
    QCOMPARE(f2l->usableSolutions().size(), std::size_t{1});
  }
  cfop.eo = true;
  f2l->setConfig(cfop);

  // What was recorded is in the file.
  finishBackgroundWrites();
  PracticeStore saved(QDir(dataDir_).filePath("f2l.json"));
  QVERIFY(saved.load());
  QVERIFY(saved.data == f2l->data());
}

void GuiTest::f2lEoToggleSwitchesStore() {
  OPEN_PAGE(f2l, F2LPage, F2L);
  QCheckBox *box = nullptr;
  for (QCheckBox *c : f2l->findChildren<QCheckBox *>()) {
    if (c->text() == "EO") {
      box = c;
    }
  }
  QVERIFY(box);
  QVERIFY(box->isChecked());
  QVERIFY(f2l->config().eo);

  // A whole timed F2L, solved with the page's own moves; the attempt lands
  // in the store of the check box's state, under that state's group.
  auto timedSolve = [&] {
    AnalysisOptions options;
    options.config = f2l->config();
    options.profile = builtinErgoProfiles().front();
    f2l->selectTab(Tab::Timed);
    QCOMPARE(f2l->timedPhase(), DrillFlow::Phase::Waiting);
    QTest::keyClick(window_.get(), Qt::Key_Space);
    CubieCube state = f2l->startState();
    for (int algs = 0; !f2lDone(state, options.config); ++algs) {
      QVERIFY(algs < 4);
      std::vector<PairRank> ranks = rankPairs(state, options);
      QVERIFY(!ranks.empty());
      const Alg &alg = ranks.front().pair.best()->alg;
      typeMoves(alg);
      state.apply(alg);
    }
    QCOMPARE(f2l->timedPhase(), DrillFlow::Phase::Revealed);
  };
  // What each store holds, as written to its file.
  auto onDisk = [this](const char *file) {
    finishBackgroundWrites();
    PracticeStore store(QDir(dataDir_).filePath(file));
    store.load();
    return store.data;
  };
  auto timedCount = [&](const char *file, const std::string &group) {
    const PracticeData d = onDisk(file);
    return d.timed.contains(group) ? d.timed.at(group).size() : 0;
  };
  const std::string eoGroup = timedKey(CubeKind::Virtual, "zz");
  const std::string noEoGroup = timedKey(CubeKind::Virtual, "cfop");
  const std::size_t eoBefore = timedCount("f2l.json", eoGroup);
  const std::size_t noEoBefore = timedCount("f2l-noeo.json", noEoGroup);

  box->click();
  QVERIFY(!box->isChecked());
  QVERIFY(!f2l->config().eo);
  timedSolve();
  QCOMPARE(timedCount("f2l-noeo.json", noEoGroup), noEoBefore + 1);
  QCOMPARE(timedCount("f2l.json", noEoGroup), std::size_t{0});
  QCOMPARE(timedCount("f2l.json", eoGroup), eoBefore);
  QVERIFY(f2l->data() == onDisk("f2l-noeo.json"));

  QTest::qWait(DrillFlow::kGuardMs + 50);
  box->click();
  QVERIFY(box->isChecked());
  QVERIFY(f2l->config().eo);
  QVERIFY(f2l->data() == onDisk("f2l.json"));
  timedSolve();
  QCOMPARE(timedCount("f2l.json", eoGroup), eoBefore + 1);
  QCOMPARE(timedCount("f2l-noeo.json", noEoGroup), noEoBefore + 1);
  QCOMPARE(timedCount("f2l-noeo.json", eoGroup), std::size_t{0});
  // Learn's cards come from the store selected.
  f2l->selectTab(Tab::Learn);
  auto *tree = f2l->findChild<QTreeWidget *>("practiceList");
  QVERIFY(tree);
  QCOMPARE(static_cast<std::size_t>(caseRows(tree)),
           pairCardPool(Edges::Oriented).size());
  box->click();
  QCOMPARE(static_cast<std::size_t>(caseRows(tree)),
           pairCardPool(Edges::Any).size());
  QVERIFY(f2l->data() == onDisk("f2l-noeo.json"));
  box->click();
  QVERIFY(f2l->data() == onDisk("f2l.json"));

  // Undo is of the store the grade went to: after a toggle there is
  // nothing to take back, and neither store changes.
  if (f2l->phase() == Phase::Idle) {
    QTest::keyClick(window_.get(), Qt::Key_Space);
  }
  QCOMPARE(f2l->phase(), Phase::Solving);
  QVERIFY(f2l->graded());
  const std::string graded = f2l->currentCard();
  {
    const std::vector<Alg> chosen = f2l->chosenSolutions(graded);
    QVERIFY(!chosen.empty());
    const std::optional<Alg> here = chosenFor(f2l->startState(), *f2l->target(),
                                              chosen.front(), f2l->config());
    QVERIFY(here);
    typeMoves(*here);
  }
  QCOMPARE(f2l->phase(), Phase::Done);
  QVERIFY(f2l->grade() == Grade::Good);
  const PracticeData eoAfterGrade = f2l->data();
  box->click();
  const PracticeData noEoBeforeUndo = f2l->data();
  QTest::keyClick(window_.get(), Qt::Key_Z, Qt::ControlModifier);
  QVERIFY(f2l->data() == noEoBeforeUndo);
  QVERIFY(!f2l->data().cards.contains(graded) ||
          f2l->data().cards.at(graded).attempts.empty());
  box->click();
  QVERIFY(f2l->data() == eoAfterGrade);
  QTest::keyClick(window_.get(), Qt::Key_Z, Qt::ControlModifier);
  QVERIFY(f2l->data() == eoAfterGrade); // gone with the toggle
  // The choice is kept for the next start, in place of the old one.
  QSettings q;
  QVERIFY(q.value("f2l/eo").toBool());
  QVERIFY(!q.contains("f2l/method"));
}

void GuiTest::f2lEoFromOldSetting() {
  const std::vector<std::pair<QVariant, bool>> cases = {
      {"zz-1", true},    {"zz", true},       {"cfop", false},
      {"cfop-1", false}, {QVariant(), true}, {"garbage", true}};
  for (const auto &[method, eo] : cases) {
    QSettings q;
    q.remove("f2l/eo");
    q.remove("f2l/method");
    if (method.isValid()) {
      q.setValue("f2l/method", method);
    }
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AppData data(dir.path());
    F2LPage fresh(settings_, data.library, data.lab, data.f2l, data.f2lNoEo);
    QCOMPARE(fresh.config().eo, eo);
    QCheckBox *box = nullptr;
    for (QCheckBox *c : fresh.findChildren<QCheckBox *>()) {
      if (c->text() == "EO") {
        box = c;
      }
    }
    QVERIFY2(box, qPrintable(method.toString()));
    QCOMPARE(box->isChecked(), eo);
    QCOMPARE(&fresh.data() == &data.f2l.data, eo);
  }
  QSettings q;
  q.remove("f2l/eo");
  q.remove("f2l/method");
}

// The Timed list's rows for EO and without are each read from their own
// store, so the setting not in use still shows its history.
void GuiTest::f2lTimedListShowsBothStores() {
  const QVariant tab = QSettings().value("f2l/tab");
  QSettings().setValue("f2l/eo", true);
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  AppData data(dir.path());
  data.load();
  data.f2lNoEo.data.addTimed(timedKey(CubeKind::Virtual, "cfop"),
                             {.timestamp = 7, .ms = 9000});
  data.f2lNoEo.data.addTimed(timedKey(CubeKind::Virtual, "cfop"),
                             {.timestamp = 8, .ms = 11000});
  data.f2l.data.addTimed(timedKey(CubeKind::Virtual, "zz"),
                         {.timestamp = 9, .ms = 8000});
  F2LPage fresh(settings_, data.library, data.lab, data.f2l, data.f2lNoEo);
  QVERIFY(fresh.config().eo);
  fresh.selectTab(Tab::Timed);
  auto *tree = fresh.findChild<QTreeWidget *>("practiceList");
  QVERIFY(tree);
  auto rowNamed = [&](const QString &name) -> QTreeWidgetItem * {
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
      if (tree->topLevelItem(i)->text(0) == name) {
        return tree->topLevelItem(i);
      }
    }
    return nullptr;
  };
  QTreeWidgetItem *zz = rowNamed("ZZ F2L");
  QTreeWidgetItem *cfop = rowNamed("CFOP F2L");
  QVERIFY(zz && cfop);
  QCOMPARE(zz->text(1), QString("1"));
  QCOMPARE(cfop->text(1), QString("2"));
  // Double-clicking the other setting's row switches to it.
  emit tree->itemDoubleClicked(cfop, 0);
  QVERIFY(!fresh.config().eo);
  QCOMPARE(&fresh.data(), &data.f2lNoEo.data);
  zz = rowNamed("ZZ F2L");
  cfop = rowNamed("CFOP F2L");
  QVERIFY(zz && cfop);
  QCOMPARE(zz->text(1), QString("1"));
  QCOMPARE(cfop->text(1), QString("2"));
  QSettings().setValue("f2l/eo", true);
  if (tab.isValid()) {
    QSettings().setValue("f2l/tab", tab);
  } else {
    QSettings().remove("f2l/tab");
  }
}

// The generator's old default, <U, R, F>, becomes <U, R, r, M> once; any
// other saved move set, or <U, R, F> chosen after that, is kept.
void GuiTest::algLabMoveSetFromOldSetting() {
  struct Case {
    QVariant saved;
    bool upgraded;
    const char *shown;
  };
  const std::vector<Case> cases = {{"U, R, F", false, "U, R, r, M"},
                                   {QVariant(), false, "U, R, r, M"},
                                   {"U, R, F2", false, "U, R, F2"},
                                   {"U, R, D", false, "U, R, D"},
                                   {"U, R, F", true, "U, R, F"}};
  for (const auto &[saved, upgraded, shown] : cases) {
    QSettings q;
    q.remove("alglab/moveSet");
    q.remove("alglab/moveSetUpgraded");
    if (saved.isValid()) {
      q.setValue("alglab/moveSet", saved);
    }
    if (upgraded) {
      q.setValue("alglab/moveSetUpgraded", true);
    }
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AppData data(dir.path());
    AlgLabPage fresh(settings_, data.library, data.lab);
    bool found = false;
    for (QComboBox *box : fresh.findChildren<QComboBox *>()) {
      found = found || box->currentData().toString().mid(2) == QString(shown);
    }
    QVERIFY2(found, shown);
    if (saved.isValid() || upgraded) {
      QCOMPARE(QSettings().value("alglab/moveSet").toString(), QString(shown));
    }
    QVERIFY(QSettings().value("alglab/moveSetUpgraded").toBool());
  }
  // Chosen again after the upgrade, <U, R, F> stays.
  {
    QTemporaryDir dir;
    AppData data(dir.path());
    QSettings().setValue("alglab/moveSet", "U, R, F");
    AlgLabPage again(settings_, data.library, data.lab);
    QCOMPARE(QSettings().value("alglab/moveSet").toString(),
             QString("U, R, F"));
  }
  QSettings q;
  q.remove("alglab/moveSet");
  q.remove("alglab/moveSetUpgraded");
}

// An old file had a built-in profile edited, so it was kept: Alg Lab says
// so once, when it is first shown, not at startup.
void GuiTest::algLabEditedProfilesNoteWhenShown() {
  QSettings().remove("alglab/profilesNoteShown");
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  ErgoProfile edited = previousBuiltinErgoProfiles().front();
  QVERIFY(edited.grips);
  edited.grips->tricks.front().cost += 0.5;
  AlgLabData old;
  old.profiles = {edited};
  QJsonObject o = algLabToJson(old);
  o["version"] = 2;
  {
    QFile f(QDir(dir.path()).filePath("alglab.json"));
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(QJsonDocument(o).toJson());
  }
  AppData data(dir.path());
  data.load();
  QVERIFY(data.lab.keptEditedProfiles());
  QStringList messages;
  {
    AlgLabPage fresh(settings_, data.library, data.lab);
    connect(&fresh, &AlgLabPage::message, this,
            [&](const QString &m) { messages << m; });
    QTest::qWait(20);
    QVERIFY(messages.isEmpty());
    QVERIFY(!QSettings().value("alglab/profilesNoteShown").toBool());
    fresh.activate();
    QTRY_COMPARE(messages.size(), 1);
    VERIFY_CONTAINS(messages.front(), "Restore the built-in profiles");
    QVERIFY(QSettings().value("alglab/profilesNoteShown").toBool());
    fresh.deactivate();
    fresh.activate();
    QTest::qWait(20);
    QCOMPARE(messages.size(), 1);
  }
  // Said once: not again by the next start.
  AlgLabPage again(settings_, data.library, data.lab);
  connect(&again, &AlgLabPage::message, this,
          [&](const QString &m) { messages << m; });
  again.activate();
  QTest::qWait(20);
  QCOMPARE(messages.size(), 1);
  QSettings().remove("alglab/profilesNoteShown");
}

void GuiTest::todayShowsEachF2LStore() {
  // A row for each F2L store, counted from that store alone; one with no
  // card started has none, unless F2L is set to it.
  QSettings().setValue("f2l/eo", true);
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  AppData data(dir.path());
  data.load();
  TodayPage fresh(settings_, data);
  auto rowNamed = [&](const QString &name) -> QTreeWidgetItem * {
    for (QTreeWidget *tree : fresh.findChildren<QTreeWidget *>()) {
      for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        if (tree->topLevelItem(i)->text(0) == name) {
          return tree->topLevelItem(i);
        }
      }
    }
    return nullptr;
  };
  auto cell = [](int n) { return n > 0 ? QString::number(n) : QString("-"); };
  auto check = [&](QTreeWidgetItem *row, const PracticeStore &store,
                   Edges edges) {
    const PracticeWaiting w =
        practiceWaiting(pairCardPool(edges), store.data.cards, unixNow(),
                        localDayStart(), localDayEnd(), settings_.srs);
    QCOMPARE(row->text(1), cell(w.due));
    QCOMPARE(row->text(2), cell(w.newLeft));
    QCOMPARE(row->text(3), cell(w.total - w.started));
    QCOMPARE(row->text(4), cell(w.learned));
  };
  fresh.activate();
  QVERIFY(rowNamed("ZZ F2L pairs"));
  QVERIFY(!rowNamed("CFOP F2L pairs"));
  QVERIFY(!rowNamed("F2L pairs"));
  check(rowNamed("ZZ F2L pairs"), data.f2l, Edges::Oriented);

  // A CFOP card started, a day ago: its own row, due, and ZZ's unchanged.
  const std::string card = pairCardPool(Edges::Any).front();
  review(data.f2lNoEo.data.cards[card].card, Grade::Good,
         unixNow() - 2 * kSecondsPerDay, settings_.srs);
  fresh.deactivate();
  fresh.activate();
  QTreeWidgetItem *zz = rowNamed("ZZ F2L pairs");
  QTreeWidgetItem *cfop = rowNamed("CFOP F2L pairs");
  QVERIFY(zz && cfop);
  check(zz, data.f2l, Edges::Oriented);
  check(cfop, data.f2lNoEo, Edges::Any);
  QCOMPARE(zz->text(1), QString("-"));

  // Each row opens F2L with its own EO setting, and Next up points at the
  // CFOP cards due.
  std::vector<std::pair<AppMode::Id, bool>> asked;
  connect(&fresh, &TodayPage::practiceRequested, this,
          [&](AppMode::Id mode, bool eo) { asked.emplace_back(mode, eo); });
  auto *button = qobject_cast<QPushButton *>(
      cfop->treeWidget()->itemWidget(cfop, 5)->findChild<QPushButton *>());
  QVERIFY(button);
  button->click();
  button = qobject_cast<QPushButton *>(
      zz->treeWidget()->itemWidget(zz, 5)->findChild<QPushButton *>());
  QVERIFY(button);
  button->click();
  QCOMPARE(asked, (std::vector<std::pair<AppMode::Id, bool>>{
                      {AppMode::F2L, false}, {AppMode::F2L, true}}));
  for (QPushButton *b : fresh.findChildren<QPushButton *>()) {
    if (b->objectName() == "todayNext") {
      VERIFY_CONTAINS(b->accessibleDescription(), "CFOP F2L pairs");
      b->click();
    }
  }
  QCOMPARE(asked.size(), std::size_t{3});
  QCOMPARE(asked.back(), std::pair(AppMode::F2L, false));

  // In the window, the request switches F2L's EO setting first.
  OPEN_PAGE(today, TodayPage, Today);
  auto *f2l = page<F2LPage>();
  QVERIFY(f2l->config().eo);
  emit today->practiceRequested(AppMode::F2L, false);
  QVERIFY(shownPage(*window_) == f2l);
  QVERIFY(!f2l->config().eo);
  QCOMPARE(f2l->tab(), Tab::Learn);
  OPEN_PAGE(today2, TodayPage, Today);
  emit today2->practiceRequested(AppMode::F2L, true);
  QVERIFY(f2l->config().eo);
}

void GuiTest::eoCrossLearnAndTimed() {
  OPEN_PAGE(eo, EoCrossPage, EoCross);
  const SolveStep step = SolveStep::EOCross;
  eo->setStep(step);
  const std::vector<Hold> holds = eo->allowedHolds();
  QCOMPARE(holds.size(), std::size_t{2}); // one cross, either EO axis
  auto tries = [](const PracticeTries &all, const char *group) {
    auto it = all.find(group);
    return it == all.end() ? std::size_t{0} : it->second.size();
  };
  // The best hold's optimal solution, typed from the hold shown.
  auto solveOptimally = [&](bool pause = false) {
    std::vector<HeldOptimum> ranked =
        solveStepHeld(eo->scrambled(), eo->step(), holds, 1);
    typeMoves(holdRotation(ranked.front().hold));
    const Alg &moves = ranked.front().optimum.solutions.front();
    for (std::size_t i = 0; i < moves.size(); ++i) {
      typeMoves({moves[i]});
      if (pause && i == 0) {
        QTest::qWait(20); // a time to measure
      }
    }
    return ranked.front().optimum.length;
  };

  // Inspection: nothing timed starts by itself. Space shows a state and
  // starts the clock; rotations look, the first face turn hides the cube.
  QCOMPARE(eo->tab(), Tab::Inspection);
  QCOMPARE(eo->inspectionLimit(), 15);
  QCOMPARE(eo->phase(), Phase::Ready);
  QVERIFY(eo->promptHtml().contains("Ready"));
  QVERIFY(!eo->ticking());
  KEY_TO(eo, Solving, Qt::Key_Space);
  QVERIFY(eo->inspecting());
  QVERIFY(eo->ticking());
  QCOMPARE(eo->shownHold(), settings_.neutrality.main);
  QVERIFY(!doneHold(eo->cube(), step, holds));
  typeMoves(parseAlgOrEmpty("y"));
  QVERIFY(eo->inspecting());
  QVERIFY(!eo->cubeHidden());
  typeMoves(parseAlgOrEmpty("y'"));
  QTest::qWait(30);
  int optimum = solveOptimally();
  QVERIFY(!eo->inspecting());
  QVERIFY(!eo->ticking());
  QVERIFY(eo->inspectedMs() > 0);
  QVERIFY(eo->cubeHidden());
  QCOMPARE(eo->phase(), Phase::Solving);
  KEY_TO(eo, Done, Qt::Key_Space);
  QTRY_VERIFY_WITH_TIMEOUT(eo->analysisReady(), 30000); // the verdict waits
  QVERIFY(!eo->cubeHidden());
  QCOMPARE(tries(eo->data().inspection, "eocross"), std::size_t{1});
  QCOMPARE(eo->data().inspection.at("eocross").back().extra, 0.0);
  QCOMPARE(eo->data().inspection.at("eocross").back().moves, optimum);
  QVERIFY(eo->data().inspection.at("eocross").back().inspectMs > 0);
  QVERIFY(!eo->data().inspection.at("eocross").back().over);
  QVERIFY2(eo->verdictHtml().contains("optimal") &&
               eo->verdictHtml().contains("looked"),
           qPrintable(eo->verdictHtml()));
  // The next state comes at once; a plan that didn't do the step counts
  // as not done.
  KEY_TO(eo, Solving, Qt::Key_Space);
  QVERIFY(eo->inspecting());
  typeMoves(parseAlgOrEmpty("R"));
  QVERIFY(eo->cubeHidden());
  KEY_TO(eo, Done, Qt::Key_Space);
  QTRY_VERIFY_WITH_TIMEOUT(eo->analysisReady(), 30000); // the verdict waits
  QVERIFY(eo->data().inspection.at("eocross").back().dnf);
  VERIFY_CONTAINS(eo->verdictHtml(), "Not done");
  // Esc while planning gives the same state again, not recorded.
  QTest::keyClick(window_.get(), Qt::Key_Space);
  CubieCube planned = eo->scrambled();
  typeMoves(parseAlgOrEmpty("R"));
  KEY_TO(eo, Solving, Qt::Key_Escape);
  QVERIFY(eo->inspecting());
  QVERIFY(!eo->cubeHidden());
  QVERIFY(eo->scrambled() == planned);
  // Backspace only says which key gives up (Drill's: Shift+Space)...
  auto *bar = eo->findChild<HintBar *>();
  QVERIFY(bar);
  QVERIFY(keyNames(bar->keys()).contains("Shift+Space"));
  KEY_TO(eo, Solving, Qt::Key_Backspace);
  VERIFY_CONTAINS(bar->message(), "Shift+Space");
  KEY_TO(eo, Done, Qt::Key_Space, Qt::ShiftModifier);
  QTRY_VERIFY_WITH_TIMEOUT(eo->analysisReady(), 30000); // the verdict waits
  QCOMPARE(tries(eo->data().inspection, "eocross"), std::size_t{2});
  // ...and Delete takes a try just recorded back (a retry has none).
  auto hasDelete = [bar] { return keyNames(bar->keys()).contains("Delete"); };
  QVERIFY(!hasDelete());
  KEY_TO(eo, Solving, Qt::Key_Space);
  KEY_TO(eo, Done, Qt::Key_Space, Qt::ShiftModifier);
  QTRY_VERIFY_WITH_TIMEOUT(eo->analysisReady(), 30000); // the verdict waits
  QCOMPARE(tries(eo->data().inspection, "eocross"), std::size_t{3});
  QVERIFY(eo->data().inspection.at("eocross").back().dnf);
  QVERIFY(hasDelete());
  QTest::keyClick(window_.get(), Qt::Key_Delete);
  QCOMPARE(tries(eo->data().inspection, "eocross"), std::size_t{2});
  QVERIFY(!hasDelete());
  QTest::keyClick(window_.get(), Qt::Key_Delete); // only the one just made
  QCOMPARE(tries(eo->data().inspection, "eocross"), std::size_t{2});
  auto *tree = eo->findChild<QTreeWidget *>("practiceList");
  QCOMPARE(tree->columnCount(), 5);

  // Untimed: a scramble to solve at once, in view.
  eo->selectTab(Tab::Untimed);
  QCOMPARE(eo->phase(), Phase::Solving);
  QVERIFY(!eo->inspecting());
  optimum = solveOptimally();
  QCOMPARE(eo->phase(), Phase::Done);
  QTRY_VERIFY_WITH_TIMEOUT(eo->analysisReady(), 30000); // the verdict waits
  QVERIFY(eo->analysisReady());
  QCOMPARE(tries(eo->data().learn, "eocross"), std::size_t{1});
  QCOMPARE(eo->data().learn.at("eocross").back().extra, 0.0);
  QCOMPARE(eo->data().learn.at("eocross").back().moves, optimum);
  VERIFY_CONTAINS(eo->verdictHtml(), "optimal");
  QVERIFY(!eo->verdictHtml().contains("looked"));
  // The details list the holds; a solution listed does the step from the
  // start, and so does the best one on Enter.
  QVERIFY(eo->detailHtml().isEmpty());
  QTest::keyClick(window_.get(), Qt::Key_Tab);
  QVERIFY(eo->detailHtml().contains("play:"));
  QVERIFY(eo->detailHtml().contains("Where the moves went"));
  QVERIFY(eo->shownSolutions().size() >= 2);
  QTest::keyClick(window_.get(), Qt::Key_Return);
  QVERIFY(doneHold(eo->cube(), step, holds).has_value());
  // A retry isn't recorded.
  CubieCube state = eo->scrambled();
  KEY_TO(eo, Solving, Qt::Key_Escape);
  QVERIFY(eo->scrambled() == state);
  QVERIFY(eo->cube() == eo->startCube());
  KEY_TO(eo, Done, Qt::Key_Space, Qt::ShiftModifier);
  QTRY_VERIFY_WITH_TIMEOUT(eo->analysisReady(), 30000); // the verdict waits
  QCOMPARE(tries(eo->data().learn, "eocross"), std::size_t{1});

  // Another step is kept apart.
  eo->setStep(SolveStep::EO);
  QCOMPARE(eo->phase(), Phase::Solving);
  solveOptimally();
  QCOMPARE(eo->phase(), Phase::Done);
  QTRY_VERIFY_WITH_TIMEOUT(eo->analysisReady(), 30000); // the verdict waits
  QCOMPARE(tries(eo->data().learn, "eo"), std::size_t{1});
  QCOMPARE(tries(eo->data().learn, "eocross"), std::size_t{1});
  eo->setStep(step);

  // Timed: looking (rotations) before the start, then the clock runs from
  // the first face turn to the step done.
  eo->selectTab(Tab::Timed);
  QCOMPARE(eo->timedPhase(), DrillFlow::Phase::Waiting);
  QTest::keyClick(window_.get(), Qt::Key_Space);
  optimum = solveOptimally(true);
  QCOMPARE(eo->timedPhase(), DrillFlow::Phase::Revealed);
  const std::string group = timedKey(CubeKind::Virtual, "eocross");
  QCOMPARE(eo->data().timed.at(group).size(), std::size_t{1});
  QCOMPARE(eo->data().timed.at(group).back().moves, optimum);
  QCOMPARE(eo->data().timed.at(group).back().extra, 0.0);
  QVERIFY(eo->data().timed.at(group).back().ms > 0);
  VERIFY_CONTAINS(eo->verdictHtml(), "TPS");
  QTest::qWait(DrillFlow::kGuardMs + 50);
  QTest::keyClick(window_.get(), Qt::Key_Tab);
  QVERIFY(eo->detailHtml().contains("optimal"));

  finishBackgroundWrites();
  PracticeStore saved(QDir(dataDir_).filePath("eocross.json"));
  QVERIFY(saved.load());
  QVERIFY(saved.data == eo->data());
  eo->selectTab(Tab::Untimed);
}

void GuiTest::practiceModesComeBackAsLeft() {
  auto *eo = page<EoCrossPage>();
  auto *f2l = page<F2LPage>();
  // Untimed isn't timed: a solve under way is there on the way back.
  QVERIFY(switchTo(AppMode::EoCross, eo));
  QCOMPARE(eo->tab(), Tab::Untimed);
  if (eo->phase() == Phase::Done) {
    QTest::keyClick(window_.get(), Qt::Key_Space);
  }
  QCOMPARE(eo->phase(), Phase::Solving);
  typeMoves(parseAlgOrEmpty("R U"));
  const FaceletCube turned = eo->cube();
  const CubieCube state = eo->scrambled();
  QVERIFY(switchTo(AppMode::F2L, f2l));
  QVERIFY(switchTo(AppMode::EoCross, eo));
  QCOMPARE(eo->phase(), Phase::Solving);
  QVERIFY(eo->scrambled() == state);
  QVERIFY(eo->cube() == turned);

  // Inspection is: a state whose clock ran is put away, and the way back
  // waits for Space.
  eo->selectTab(Tab::Inspection);
  QCOMPARE(eo->phase(), Phase::Ready);
  QTest::keyClick(window_.get(), Qt::Key_Space);
  QVERIFY(eo->inspecting());
  const std::size_t inspected = eo->data().inspection.size();
  QVERIFY(switchTo(AppMode::F2L, f2l));
  QVERIFY(switchTo(AppMode::EoCross, eo));
  QCOMPARE(eo->phase(), Phase::Ready);
  QCOMPARE(eo->data().inspection.size(), inspected);

  // Timed: an armed timer is disarmed by leaving, and a new state waits
  // on the way back; nothing is recorded.
  eo->selectTab(Tab::Timed);
  QCOMPARE(eo->timedPhase(), DrillFlow::Phase::Waiting);
  const std::size_t before = eo->data().timed.size();
  QTest::keyClick(window_.get(), Qt::Key_Space);
  QVERIFY(!eo->isBusy());
  QVERIFY(switchTo(AppMode::F2L, f2l));
  QVERIFY(switchTo(AppMode::EoCross, eo));
  QCOMPARE(eo->timedPhase(), DrillFlow::Phase::Waiting);
  QCOMPARE(eo->data().timed.size(), before);
  // While the clock runs the mode can't be left.
  QTest::keyClick(window_.get(), Qt::Key_Space);
  typeMoves(parseAlgOrEmpty("R"));
  QCOMPARE(eo->timedPhase(), DrillFlow::Phase::Running);
  QVERIFY(eo->isBusy());
  QTest::keySequence(window_.get(), AppMode::shortcut(AppMode::F2L));
  QVERIFY(shownPage(*window_) == eo);
  QTest::keyClick(window_.get(), Qt::Key_Escape);
  QVERIFY(!eo->isBusy());
  eo->selectTab(Tab::Untimed);
}

namespace {

// The figure in a column of the practice list's row for `key`; empty when
// there is no such row.
QString listCell(QWidget *page, const std::string &key, int column) {
  auto *tree = page->findChild<QTreeWidget *>("practiceList");
  if (!tree) {
    return {};
  }
  for (QTreeWidgetItemIterator it(tree); *it; ++it) {
    if ((*it)->data(0, Qt::UserRole).toString() == qs(key)) {
      return (*it)->text(column);
    }
  }
  return {};
}

std::size_t triesUnder(const PracticeTries &all, const std::string &key) {
  auto it = all.find(key);
  return it == all.end() ? std::size_t{0} : it->second.size();
}

// The Virtual/Physical picker of a practice page.
QComboBox *cubePicker(QWidget *page) {
  for (QComboBox *box : page->findChildren<QComboBox *>()) {
    if (box->count() == 2 && box->itemText(1) == "Physical") {
      return box;
    }
  }
  return nullptr;
}

} // namespace

// Untimed on a physical cube: a scramble, Space when the step is done,
// then the optimal solutions to compare with, kept apart from the virtual
// cube's solves.
void GuiTest::eoCrossPhysicalUntimed() {
  OPEN_PAGE(eo, EoCrossPage, EoCross);
  const SolveStep step = SolveStep::EOCross;
  eo->setStep(step);
  eo->selectTab(Tab::Untimed);
  QComboBox *picker = cubePicker(eo);
  QVERIFY(picker);
  QVERIFY(picker->isVisibleTo(eo));
  const std::string virtualKey = "eocross";
  const std::string physicalKey = untimedKey(CubeKind::Physical, "eocross");
  const std::size_t virtualBefore = triesUnder(eo->data().learn, virtualKey);
  const std::size_t physicalBefore = triesUnder(eo->data().learn, physicalKey);

  eo->setPhysical(true);
  QCOMPARE(eo->cubeKind(), CubeKind::Physical);
  QCOMPARE(eo->phase(), Phase::Solving);
  QVERIFY(eo->cubeHidden());
  QTRY_VERIFY_WITH_TIMEOUT(!eo->scrambleText().isEmpty(), 30000);
  {
    // The scramble gives the state, held as it is shown.
    FaceletCube scrambled;
    scrambled.apply(parseAlgOrEmpty(eo->scrambleText().toStdString()));
    QVERIFY(!scrambled.isSolved());
  }
  // The turning keys don't turn a cube that isn't there.
  typeMoves({Move{MoveType::R, 1}});
  QVERIFY(eo->cube() == eo->startCube());
  QCOMPARE(eo->phase(), Phase::Solving);

  KEY_TO(eo, Done, Qt::Key_Space);
  QTRY_VERIFY_WITH_TIMEOUT(eo->analysisReady(), 30000); // the verdict waits
  QTRY_VERIFY(eo->verdictHtml().contains("optimum"));
  QVERIFY(!eo->cubeHidden());
  // The optimal solutions are up, to compare with.
  QVERIFY(!eo->shownSolutions().empty());
  VERIFY_CONTAINS(eo->detailHtml(), "play:");
  QCOMPARE(triesUnder(eo->data().learn, physicalKey), physicalBefore + 1);
  QCOMPARE(eo->data().learn.at(physicalKey).back().moves, 0);
  QVERIFY(!eo->data().learn.at(physicalKey).back().dnf);
  QCOMPARE(triesUnder(eo->data().learn, virtualKey), virtualBefore);
  QCOMPARE(listCell(eo, virtualKey, 1), QString::number(physicalBefore + 1));
  // Enter plays the best from the start.
  QTest::keyClick(window_.get(), Qt::Key_Return);
  QVERIFY(doneHold(eo->cube(), step, eo->allowedHolds()).has_value());

  // The virtual cube's figures are its own.
  eo->setPhysical(false);
  QCOMPARE(eo->cubeKind(), CubeKind::Virtual);
  QVERIFY(!eo->cubeHidden());
  QCOMPARE(listCell(eo, virtualKey, 1),
           virtualBefore ? QString::number(virtualBefore) : QString("-"));
  finishBackgroundWrites();
  PracticeStore saved(QDir(dataDir_).filePath("eocross.json"));
  QVERIFY(saved.load());
  QVERIFY(saved.data == eo->data());
}

void GuiTest::f2lPhysicalUntimed() {
  OPEN_PAGE(f2l, F2LPage, F2L);
  QVERIFY(f2l->config().eo);
  f2l->selectTab(Tab::Untimed);
  QComboBox *picker = cubePicker(f2l);
  QVERIFY(picker);
  QVERIFY(picker->isVisibleTo(f2l));
  const std::string virtualKey = untimedKey(CubeKind::Virtual, "whole");
  const std::string physicalKey = untimedKey(CubeKind::Physical, "whole");
  auto onDisk = [this](const char *file) {
    finishBackgroundWrites();
    PracticeStore store(QDir(dataDir_).filePath(file));
    store.load();
    return store.data;
  };
  // A physical try: the scramble, Space, then the best way through the
  // pairs.
  auto physicalTry = [&] {
    QCOMPARE(f2l->phase(), Phase::Solving);
    QVERIFY(f2l->cubeHidden());
    QTRY_VERIFY_WITH_TIMEOUT(!f2l->scrambleText().isEmpty(), 30000);
    typeMoves({Move{MoveType::R, 1}});
    QVERIFY(f2l->cube() == f2l->startCube());
    KEY_TO(f2l, Done, Qt::Key_Space);
    QTRY_VERIFY_WITH_TIMEOUT(f2l->analysisReady(), 60000);
    QTRY_VERIFY(f2l->verdictHtml().contains("→"));
    QVERIFY(!f2l->cubeHidden());
    VERIFY_CONTAINS(f2l->detailHtml(), "play:");
  };
  const std::size_t virtualBefore = triesUnder(f2l->data().learn, virtualKey);
  const std::size_t physicalBefore = triesUnder(f2l->data().learn, physicalKey);
  const std::size_t noEoBefore =
      triesUnder(onDisk("f2l-noeo.json").learn, physicalKey);

  f2l->setPhysical(true);
  physicalTry();
  QCOMPARE(triesUnder(f2l->data().learn, physicalKey), physicalBefore + 1);
  QCOMPARE(f2l->data().learn.at(physicalKey).back().moves, 0);
  QCOMPARE(triesUnder(f2l->data().learn, virtualKey), virtualBefore);
  QCOMPARE(listCell(f2l, "whole", 1), QString::number(physicalBefore + 1));
  QVERIFY(f2l->data() == onDisk("f2l.json"));

  // Without EO the try goes to that store.
  F2LConfig cfop = f2l->config();
  cfop.eo = false;
  f2l->setConfig(cfop);
  physicalTry();
  QCOMPARE(triesUnder(onDisk("f2l-noeo.json").learn, physicalKey),
           noEoBefore + 1);
  QCOMPARE(triesUnder(onDisk("f2l.json").learn, physicalKey),
           physicalBefore + 1);
  cfop.eo = true;
  f2l->setConfig(cfop);

  f2l->setPhysical(false);
  QCOMPARE(f2l->phase(), Phase::Solving);
  QVERIFY(!f2l->cubeHidden());
  QCOMPARE(listCell(f2l, "whole", 1),
           virtualBefore ? QString::number(virtualBefore) : QString("-"));
}

// A scramble still being made when the alg sets change is of the cases
// as they were: the feed drops it.
void GuiTest::scrambleFeedDropsAScrambleOfTheOldCases() {
  AlgLibrary lib(QDir(dataDir_).filePath("algsets"), ":/algsets");
  lib.load();
  AlgSet *pll = lib.find("pll");
  QVERIFY(pll);
  ScrambleFeed feed(lib);
  feed.setType("set:pll");
  // Only the T perm is left, while the first scramble is on its way.
  for (auto &g : pll->groups) {
    std::erase_if(g.cases, [](const AlgCase &c) { return c.id != "T"; });
  }
  QVERIFY(pll->findCase("T"));
  feed.regenerate();
  QTRY_VERIFY_WITH_TIMEOUT(feed.current().has_value(), 30000);
  QCOMPARE(feed.current()->caseId, std::string("T"));
  feed.advance();
  QTRY_VERIFY_WITH_TIMEOUT(feed.current().has_value(), 30000);
  QCOMPARE(feed.current()->caseId, std::string("T"));
}

void GuiTest::timedPhysicalSolve() {
  OPEN_PAGE(timed, TimerPage, Timed);
  // Let go too early: nothing starts.
  QTest::keyPress(window_.get(), Qt::Key_Space);
  QTest::keyRelease(window_.get(), Qt::Key_Space);
  QVERIFY(!timed->isBusy());

  // Held and let go (again, if the first scramble wasn't ready yet).
  QVERIFY(holdSpaceUntilBusy(timed));
  // Running: the mode can't be left from the Mode menu (a key would stop
  // the timer first).
  QVERIFY(timed->isBusy());
  auto *learnMode = lastChild<QAction>(window_.get(), [](QAction *a) {
    return a->shortcut() == AppMode::shortcut(AppMode::Learn);
  });
  QVERIFY(learnMode);
  learnMode->trigger();
  QCOMPARE(shownPage(*window_), timed);
  QVERIFY(timed->isBusy());
  // Settings and the command list say why they don't open.
  for (QAction *a : window_->findChildren<QAction *>()) {
    if (a->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_K) ||
        a->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_Comma)) {
      window_->statusBar()->clearMessage();
      a->trigger();
      QCOMPARE(window_->statusBar()->currentMessage(),
               QString("Finish or cancel the solve (Esc) first"));
    }
  }
  QVERIFY(timed->isBusy());
  QTest::qWait(400);
  QTest::keyClick(window_.get(), Qt::Key_A); // any key stops it
  QVERIFY(!timed->isBusy());

  finishBackgroundWrites();
  SessionStore saved(QDir(dataDir_).filePath("sessions.json"));
  QVERIFY(saved.load());
  const Session &s = saved.sessions().front();
  QVERIFY(s.cube == CubeKind::Physical);
  QCOMPARE(s.solves.size(), std::size_t{1});
  QVERIFY(s.solves[0].timeMs >= 300);
  QVERIFY(s.solves[0].penalty == Penalty::None);
  QVERIFY(!s.solves[0].scramble.empty());
  QVERIFY(s.solves[0].moves.empty());

  // Backspace toggles the DNF on the solve just finished, and not once
  // another key has been pressed.
  auto penalty = [this] {
    finishBackgroundWrites();
    SessionStore store(QDir(dataDir_).filePath("sessions.json"));
    return store.load() ? store.sessions().front().solves.back().penalty
                        : Penalty::Plus2;
  };
  QTest::keyClick(window_.get(), Qt::Key_Backspace);
  QVERIFY(penalty() == Penalty::Dnf);
  QTest::keyClick(window_.get(), Qt::Key_Backspace);
  QVERIFY(penalty() == Penalty::None);
  QTest::keyClick(window_.get(), Qt::Key_Escape);
  QTest::keyClick(window_.get(), Qt::Key_Backspace);
  QVERIFY(penalty() == Penalty::None);
}

// Deleting the current session puts another in its place in the list:
// Backspace then doesn't mark that one's last solve.
void GuiTest::backspaceAfterDeletingTheSession() {
  OPEN_PAGE(timed, TimerPage, Timed);
  auto *panel = timed->findChild<SessionPanel *>();
  QVERIFY(panel);
  auto solve = [&] {
    QVERIFY(holdSpaceUntilBusy(timed));
    QTest::qWait(50);
    QTest::keyClick(window_.get(), Qt::Key_A);
    QVERIFY(!timed->isBusy());
  };
  auto answer = [](QWidget *m) {
    if (auto *box = qobject_cast<QMessageBox *>(m)) {
      box->button(QMessageBox::Yes)->click();
    } else if (auto *dialog = qobject_cast<QDialog *>(m)) {
      dialog->accept();
    }
  };
  auto savedSessions = [this] {
    finishBackgroundWrites();
    SessionStore store(QDir(dataDir_).filePath("sessions.json"));
    return store.load() ? store.sessions() : std::vector<Session>{};
  };
  const std::size_t before = savedSessions().size();
  QVERIFY(before >= 1);
  // Two new sessions after those there: a solve in the last, then one in
  // the one before it, which is deleted.
  for (int i = 0; i < 2; ++i) {
    ModalWatcher watcher(answer);
    emit panel->newSessionRequested();
    QCOMPARE(watcher.seen.size(), 1);
  }
  solve();
  emit panel->sessionChosen(before);
  solve();
  {
    ModalWatcher watcher(answer);
    emit panel->deleteSessionRequested();
    QCOMPARE(watcher.seen, QStringList{"QMessageBox"});
  }
  QTest::keyClick(window_.get(), Qt::Key_Backspace);
  std::vector<Session> saved = savedSessions();
  QCOMPARE(saved.size(), before + 1);
  QCOMPARE(saved.back().solves.size(), std::size_t{1});
  QVERIFY(saved.back().solves.back().penalty == Penalty::None);

  // The sessions as they were, for the tests that follow.
  {
    ModalWatcher watcher(answer);
    emit panel->deleteSessionRequested();
    QCOMPARE(watcher.seen, QStringList{"QMessageBox"});
  }
  emit panel->sessionChosen(0);
  QCOMPARE(savedSessions().size(), before);
  window_->activateWindow(); // the dialogs took it
  QVERIFY(QTest::qWaitForWindowActive(window_.get()));
}

void GuiTest::untimedVirtualSolve() {
  OPEN_PAGE(untimed, UntimedPage, Untimed);
  CubeView *view = waitForCase(untimed);
  QVERIFY(view);
  std::optional<Alg> solution = solutionFor(view->displayedState());
  QVERIFY(solution);
  QVERIFY(!solution->empty());

  // Face turns don't turn the cube before the solve starts.
  FaceletCube before = view->displayedState();
  typeMoves({Move{MoveType::R, 1}});
  view->finishAnimations();
  QCOMPARE(view->displayedState(), before);

  holdSpace();
  QVERIFY(untimed->isBusy());
  typeMoves(*solution);
  view->finishAnimations();
  QVERIFY(view->displayedState().isSolved());
  // Auto stop: solved ends the solve.
  QTRY_VERIFY(!untimed->isBusy());

  finishBackgroundWrites();
  MoveCountStore saved(QDir(dataDir_).filePath("untimed.json"),
                       SolveLog::Untimed);
  QVERIFY(saved.load());
  const MoveCountSession &s = saved.sessions().front();
  QVERIFY(s.cube == CubeKind::Virtual);
  QCOMPARE(s.attempts.size(), std::size_t{1});
  QVERIFY(!s.attempts[0].dnf);
  QCOMPARE(s.attempts[0].moves, static_cast<int>(solution->size()));
  QCOMPARE(s.attempts[0].solution, toString(*solution));
}

void GuiTest::learnStartsACase() {
  OPEN_PAGE(learn, LearnPage, Learn);
  // Learn's button in the sidebar: its tip says what is due and new.
  auto sidebarTip = [&] {
    for (auto *b : window_->findChildren<QToolButton *>()) {
      if (b->toolTip().startsWith("Learn (")) {
        return b->toolTip();
      }
    }
    return QString();
  };
  const QString tipBefore = sidebarTip();
  QVERIFY(!tipBefore.isEmpty());
  // Nothing is due until a case is put in the learn queue.
  auto *start = lastChild<QPushButton>(
      learn, [](QPushButton *b) { return b->text() == "Add new cases"; });
  QVERIFY(start);
  QVERIFY(start->isVisible());
  start->click();
  // The sidebar counts the case put in the queue at once, not at the next
  // minute.
  QVERIFY(page<TodayPage>()->totals().newLeft > 0);
  QVERIFY2(sidebarTip() != tipBefore, qPrintable(sidebarTip()));
  VERIFY_CONTAINS(
      sidebarTip(),
      QString(", %1 new case").arg(page<TodayPage>()->totals().newLeft));
  // The case waits for Space: nothing of it is shown, and no clock runs.
  QVERIFY(learn->waitingForSpace());
  QVERIFY(mainCube(learn)->displayedState().isSolved());
  typeMoves({Move{MoveType::R, 1}});
  QVERIFY(mainCube(learn)->displayedState().isSolved());
  QTest::keyClick(window_.get(), Qt::Key_Space);
  QVERIFY(!learn->waitingForSpace());
  // The one case with an alg is set up on the cube.
  CubeView *view = waitForCase(learn);
  QVERIFY(view);
  std::optional<Alg> moves =
      withAufs(view->displayedState(), parseAlgOrEmpty(kTPerm));
  QVERIFY2(moves, "the case shown isn't T perm");
  typeMoves(*moves);
  view->finishAnimations();
  QVERIFY(view->displayedState().isSolved());

  // Solved with its alg and no hint: graded and saved.
  QTRY_VERIFY_WITH_TIMEOUT(
      [&] {
        SetProgress p = savedProgress("pll");
        return p.contains("T") && p["T"].card.reps > 0;
      }(),
      5000);
  SetProgress p = savedProgress("pll");
  QVERIFY(!p["T"].attempts.empty());
  QVERIFY(!p["T"].attempts.back().failed);
  QVERIFY(p["T"].attempts.back().mode == AttemptMode::Learn);
  // The sidebar counts follow the grade at once, not at the next minute.
  {
    const TodayPage::Totals t = page<TodayPage>()->totals();
    const QString tip = sidebarTip();
    VERIFY_CONTAINS(tip, QString(": %1 review").arg(t.due));
    if (t.newLeft > 0) {
      VERIFY_CONTAINS(tip, QString(", %1 new case").arg(t.newLeft));
    } else {
      QVERIFY2(!tip.contains("new case"), qPrintable(tip));
    }
  }

  // Resetting it from the case list goes on the undo stack: Ctrl+Z
  // brings its schedule and Learn attempts back.
  const SrsCard card = p["T"].card;
  const std::vector<Attempt> attempts = p["T"].attempts;
  QTreeWidgetItem *row = nullptr;
  for (auto *tree : learn->findChildren<QTreeWidget *>()) {
    for (QTreeWidgetItemIterator it(tree); *it && !row; ++it) {
      if ((*it)->data(0, Qt::UserRole).toString() == "T") {
        row = *it;
        tree->setCurrentItem(row);
      }
    }
  }
  QVERIFY(row);
  QMenu menu;
  learn->fillModeMenu(menu);
  QAction *reset = nullptr;
  for (QAction *a : menu.actions()) {
    if (a->text() == "Reset learning progress") {
      reset = a;
    }
  }
  QVERIFY(reset);
  reset->trigger();
  p = savedProgress("pll");
  QCOMPARE(p["T"].card.reps, 0);
  QVERIFY(p["T"].attempts.empty());
  QTest::keyClick(window_.get(), Qt::Key_Z, Qt::ControlModifier);
  p = savedProgress("pll");
  QVERIFY(p["T"].card == card);
  QVERIFY(p["T"].attempts == attempts);
}

// The quiz's choices and answers as they are worded (the picking is
// tested in test_learn.cpp).
void GuiTest::quizAsksAmongLookAlikes() {
  AlgSet set;
  std::vector<std::string> ticked;
  auto addGroup = [&](const std::string &prefix, int cases) {
    CaseGroup g;
    g.name = prefix;
    for (int i = 1; i <= cases; ++i) {
      AlgCase c;
      c.id = prefix + std::to_string(i);
      c.name = "Case " + c.id;
      ticked.push_back(c.id);
      g.cases.push_back(c);
    }
    set.groups.push_back(g);
  };
  addGroup("a", 8);
  addGroup("b", 2);
  Rng rng = makeRng();
  auto none = [](const std::string &) { return false; };
  auto quiz = LearnQuiz::pick(set, ticked, none, {}, rng);
  QVERIFY(quiz);
  const QStringList names = quizChoiceNames(*quiz, set);
  QCOMPARE(static_cast<std::size_t>(names.size()), quiz->choices());
  for (std::size_t i = 0; i < quiz->choices(); ++i) {
    QCOMPARE(names[static_cast<qsizetype>(i)],
             qs("Case " + quiz->choiceIds()[i]));
  }

  auto started = [](const std::string &id) { return id.front() == 'b'; };
  quiz = LearnQuiz::pick(set, ticked, started, "b1", rng);
  QVERIFY(quiz);
  quiz->shown(100);
  const LearnQuiz::Result right = quiz->answered(quiz->answer(), 350);
  QCOMPARE(quizResultText(*quiz, &set, right), QString("Right, in 0.25 s."));
  const LearnQuiz::Result wrong = quiz->answered(1 - quiz->answer(), 350);
  QCOMPARE(quizResultText(*quiz, &set, wrong), QString("It was Case b2."));
}

void GuiTest::drillArmsAndStopsItself() {
  OPEN_PAGE(drill, DrillPage, Drill);
  drill->drillSet("pll", false); // the set with the T perm alg
  // Drill every case, not only those learned in Learn.
  auto *pool = lastChild<QComboBox>(drill, [](QComboBox *box) {
    return box->findText("Being learned") >= 0;
  });
  QVERIFY(pool);
  int all = pool->findText("All");
  QVERIFY(all >= 0);
  pool->setCurrentIndex(all);
  emit pool->activated(all);
  // Kept under the name it always had.
  QCOMPARE(saved::drillPool("pll").get(), QString("ticked"));
  CubeView *view = waitForCase(drill);
  QVERIFY(view);
  std::optional<Alg> moves =
      withAufs(view->displayedState(), parseAlgOrEmpty(kTPerm));
  QVERIFY2(moves, "the case shown isn't T perm");
  // A tap of Space arms the timer; the first face turn starts it.
  QTest::keyClick(window_.get(), Qt::Key_Space);
  QVERIFY(!drill->isBusy());
  typeMoves(*moves);
  // The step is done: the timer stopped by itself.
  QTRY_VERIFY(!drill->isBusy());
  SetProgress p = savedProgress("pll");
  QCOMPARE(p["T"].drillCount(AttemptMode::VirtualDrill), std::size_t{1});
  QCOMPARE(p["T"].failRate(AttemptMode::VirtualDrill), 0.0);
  // Delete deletes the attempt and Ctrl+Z (only by itself) puts it back,
  // as in Timed.
  QTest::qWait(DrillFlow::kGuardMs + 50);
  QTest::keyClick(window_.get(), Qt::Key_Delete);
  QCOMPARE(savedProgress("pll")["T"].drillCount(AttemptMode::VirtualDrill),
           std::size_t{0});
  QTest::keyClick(window_.get(), Qt::Key_Z,
                  Qt::ControlModifier | Qt::ShiftModifier);
  QCOMPARE(savedProgress("pll")["T"].drillCount(AttemptMode::VirtualDrill),
           std::size_t{0});
  QTest::keyClick(window_.get(), Qt::Key_Z, Qt::ControlModifier);
  p = savedProgress("pll");
  QCOMPARE(p["T"].drillCount(AttemptMode::VirtualDrill), std::size_t{1});
  QCOMPARE(p["T"].failRate(AttemptMode::VirtualDrill), 0.0);
  // Once more does nothing: it is back.
  QTest::keyClick(window_.get(), Qt::Key_Z, Qt::ControlModifier);
  QCOMPARE(savedProgress("pll")["T"].drillCount(AttemptMode::VirtualDrill),
           std::size_t{1});
}

void GuiTest::libraryAddsAnAlgAndUndoes() {
  OPEN_PAGE(library, LibraryPage, Library);
  library->selectCase("pll", "Ua");
  auto *edit = lastChild<QLineEdit>(library, [](QLineEdit *e) {
    return e->placeholderText().startsWith("New alg");
  });
  QVERIFY(edit);
  QVERIFY(edit->isEnabled());
  const std::string ua = "R U' R U R U R U' R' U' R2";
  QVERIFY(savedAlgs("pll", "Ua").empty());
  edit->setFocus();
  edit->setText(qs(ua));
  QTest::keyClick(edit, Qt::Key_Return);
  QCOMPARE(savedAlgs("pll", "Ua"), std::vector<std::string>{ua});
  QVERIFY(edit->text().isEmpty());

  // Ctrl+Z, with the focus back on the window.
  edit->clearFocus();
  window_->setFocus();
  QTest::keySequence(window_.get(), QKeySequence::Undo);
  QCOMPARE(savedAlgs("pll", "Ua"), std::vector<std::string>{});
  QTest::keySequence(window_.get(), QKeySequence::Redo);
  QCOMPARE(savedAlgs("pll", "Ua"), std::vector<std::string>{ua});
  QTest::keySequence(window_.get(), QKeySequence::Undo);
  QCOMPARE(savedAlgs("pll", "Ua"), std::vector<std::string>{});
  // The T perm alg was never touched.
  QCOMPARE(savedAlgs("pll", "T"), std::vector<std::string>{kTPerm});
}

void GuiTest::libraryPictureFollowsSelection() {
  OPEN_PAGE(library, LibraryPage, Library);
  const std::string first = "R U R' U R' U' R2 U' R' U R' U R";
  const std::string second = "R U' R U R U R U' R' U' R2";
  QVERIFY(library->setCaseAlgs("pll", "Ua", {first, second}, "Set algs"));
  finishBackgroundWrites();
  AlgLibrary lib(QDir(dataDir_).filePath("algsets"), ":/algsets");
  lib.load();
  const AlgSet *set = lib.find("pll");
  QVERIFY(set);
  const AlgCase *c = set->findCase("Ua");
  const CaseGroup *g = set->groupOf("Ua");
  QVERIFY(c && g);
  const StepSpec &spec = set->specFor(*g);
  auto expected = [&](const std::string &alg) {
    auto view = algView(c->state, alg, spec.free, aufsOf(*set));
    return view ? maskedFacelets(view->state, spec.mask, spec.free)
                : FaceletCube{};
  };
  auto *list =
      lastChild<AlgListWidget>(library, [](AlgListWidget *) { return true; });
  QVERIFY(list);
  QCOMPARE(list->topLevelItemCount(), 2);

  list->setCurrentItem(list->topLevelItem(0));
  QCOMPARE(list->topLevelItem(0)->text(1), QString("✓ main · 13 moves"));
  QVERIFY(!list->topLevelItem(0)->text(1).contains("(U"));
  const FaceletCube pictureOne = library->pictureShown();
  QVERIFY(pictureOne == expected(first));

  list->setCurrentItem(list->topLevelItem(1));
  const FaceletCube pictureTwo = library->pictureShown();
  QVERIFY(pictureTwo == expected(second));
  QVERIFY(pictureTwo != pictureOne);
  QVERIFY(list->topLevelItem(0)->text(1).contains("(U2)"));
  QVERIFY(!list->topLevelItem(1)->text(1).contains("(U"));

  list->setCurrentItem(list->topLevelItem(0));
  QVERIFY(library->pictureShown() == pictureOne);
  QVERIFY(!list->topLevelItem(0)->text(1).contains("(U"));
  QVERIFY(library->caseSummaryText().startsWith("Shown from this alg"));

  // A failing alg selected: the picture is the main alg's, and says so.
  QVERIFY(
      library->setCaseAlgs("pll", "Ua", {first, second, "R U R'"}, "Set algs"));
  list->setCurrentItem(list->topLevelItem(2));
  QVERIFY(library->pictureShown() == pictureOne);
  VERIFY_CONTAINS(library->caseSummaryText(), "Shown from the main alg");
}

// Two cases may share a name: "Other case…" still files the alg under the
// one that was picked, not the first of that name.
void GuiTest::pastedAlgGoesToTheNamesakeChosen() {
  AlgSet set;
  set.id = "twins";
  set.name = "Twins";
  set.spec.free = *parseFree("LL:p");
  CaseGroup g{"Group", std::nullopt, {}};
  g.cases.push_back(
      {"a", "Case", stateSolvedBy(parseAlgOrEmpty("R U R' U R U2 R'")), {}});
  g.cases.push_back(
      {"b", "Case", stateSolvedBy(parseAlgOrEmpty("R U R' U' R' F R F'")), {}});
  set.groups.push_back(g);

  const CaseChoices choices = caseChoices(set);
  QCOMPARE(choices.ids, (std::vector<std::string>{"a", "b"}));
  QCOMPARE(choices.labels.size(), 2);
  QVERIFY(choices.labels[0] != choices.labels[1]);

  PasteDialog dialog(set, -1, "F R U R' U' F'\n");
  dialog.show();
  auto *check = lastChild<QPushButton>(
      &dialog, [](QPushButton *b) { return b->text() == "Check >"; });
  QVERIFY(check);
  // No new case for it: it stays to be given one.
  auto *create = dialog.findChild<QCheckBox *>();
  QVERIFY(create);
  create->setChecked(false);
  check->click();
  QCOMPARE(dialog.plan().results.size(), std::size_t{1});
  QVERIFY(!dialog.plan().results[0].filed());
  auto *table = dialog.findChild<QTableWidget *>();
  QVERIFY(table);
  auto *combo = qobject_cast<QComboBox *>(table->cellWidget(0, 2));
  QVERIFY(combo);
  const int other = combo->findText("Other case…");
  QVERIFY(other >= 0);
  {
    ModalWatcher watcher([&](QWidget *m) {
      if (auto *input = qobject_cast<QInputDialog *>(m)) {
        input->setTextValue(choices.labels[1]);
        input->accept();
      }
    });
    combo->setCurrentIndex(other);
    emit combo->activated(other);
    QCOMPARE(watcher.seen, QStringList{"QInputDialog"});
  }
  QCoreApplication::processEvents(); // the plan is redone after the signal
  QCOMPARE(dialog.plan().results[0].caseId, std::string("b"));
  QVERIFY(dialog.plan().results[0].filed());
  // The keyboard back with the window, for the tests that follow.
  dialog.close();
  window_->activateWindow();
  QVERIFY(QTest::qWaitForWindowActive(window_.get()));
}

// Checking tries every alg on every case, so a paste of more algs than the
// window can check without standing still is turned down, and says so.
void GuiTest::aPasteOfTooManyAlgsIsTurnedDown() {
  AlgSet set;
  set.id = "few";
  set.name = "Few";
  set.spec.free = *parseFree("LL:p");
  set.groups.push_back({"Group", std::nullopt, {}});
  QString text;
  for (std::size_t i = 0; i <= kMaxPastedAlgs; ++i) {
    text += "R U R' U'\n";
  }
  PasteDialog dialog(set, -1, text);
  dialog.show();
  auto *check = lastChild<QPushButton>(
      &dialog, [](QPushButton *b) { return b->text() == "Check >"; });
  auto *pages = dialog.findChild<QStackedWidget *>();
  auto *edit = dialog.findChild<QPlainTextEdit *>();
  QVERIFY(check && pages && edit);
  {
    ModalWatcher watcher;
    check->click();
    QCOMPARE(watcher.seen, QStringList{"QMessageBox"});
    VERIFY_CONTAINS(watcher.texts.join("\n"),
                    QString("At most %1 can be checked").arg(kMaxPastedAlgs));
  }
  QCOMPARE(pages->currentIndex(), 0);
  QVERIFY(dialog.plan().results.empty());

  // One alg fewer is checked.
  edit->setPlainText(text.chopped(10));
  {
    ModalWatcher watcher;
    check->click();
    QCOMPARE(watcher.seen, QStringList{});
  }
  QCOMPARE(pages->currentIndex(), 1);
  QCOMPARE(dialog.plan().results.size(), kMaxPastedAlgs);
  dialog.close();
  window_->activateWindow();
  QVERIFY(QTest::qWaitForWindowActive(window_.get()));
}

namespace {

// The WCAG contrast ratio of two colours.
double contrast(const QColor &a, const QColor &b) {
  auto luminance = [](const QColor &c) {
    auto channel = [](double v) {
      return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * channel(c.redF()) + 0.7152 * channel(c.greenF()) +
           0.0722 * channel(c.blueF());
  };
  double la = luminance(a), lb = luminance(b);
  return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

} // namespace

void GuiTest::doneMovesAreShownAsTurned() {
  // Two quarter turns the same way show as the half turn they make, in the
  // direction they were turned; a half turn keeps its spelling.
  QCOMPARE(movesHtml(parseAlgOrEmpty("R R U' U' R2' R3 R3"), std::nullopt),
           QString("R2 U2' R2' R3 R3"));
}

void GuiTest::practiceResultsAreWorded() {
  // The splits: a part's time runs from the end of the one before, its
  // pause to its first turn, and its TPS is of the turning alone.
  const Alg moves = parseAlgOrEmpty("R U R' y F");
  const std::vector<std::int64_t> at = {1000, 1500, 2000, 2500, 4000};
  const std::vector<PracticeSplit> parts = {{"pair", 3}};
  QVERIFY(splitsHtml({}, moves, at, 2, "#888888").isEmpty());
  QVERIFY(splitsHtml(parts, moves, {1000}, 2, "#888888").isEmpty());
  QVERIFY(splitsHtml(parts, {}, {}, 2, "#888888").isEmpty());
  auto row = [](const QString &name, std::int64_t time, std::int64_t pause,
                const QString &htm, const QString &tps) {
    return QString("<tr><td>%1</td><td align='right'>%2</td><td "
                   "align='right'>%3</td><td align='right'>%4</td><td "
                   "align='right'>%5</td></tr>")
        .arg(name, timeText(time, 2), timeText(pause, 2), htm, tps);
  };
  const QString splits = splitsHtml(parts, moves, at, 2, "#888888");
  VERIFY_CONTAINS(splits, row("pair", 2000, 1000, "3", "3.0"));
  // What is left after the parts: the rotation before its turn is looking,
  // and one move has no speed.
  VERIFY_CONTAINS(splits, row("the rest", 2000, 2000, "1", "-"));
  // A part that ends past the solve takes what there is, and nothing is
  // left for the rest.
  const QString whole = splitsHtml({{"all", 9}}, moves, at, 2, "#888888");
  VERIFY_CONTAINS(whole, row("all", 4000, 1000, "4", "1.3"));
  QVERIFY(!whole.contains("the rest"));

  // A timed solve: its moves and speed, and how it compares.
  QCOMPARE(
      timedLine({.moves = 20, .ms = 10000, .dnf = false, .meanBefore = {}}, 2),
      QString("20 moves · 2.00 TPS"));
  const QString under = timedLine(
      {.moves = 0, .ms = 10000, .dnf = false, .meanBefore = 12000.0}, 2);
  VERIFY_CONTAINS(under, QString("%1 under your mean (%2)")
                             .arg(timeText(2000, 2), timeText(12000, 2)));
  const QString over = timedLine(
      {.moves = 0, .ms = 10000, .dnf = false, .meanBefore = 9000.0}, 2);
  QCOMPARE(over, QString("%1 over your mean (%2)")
                     .arg(timeText(1000, 2), timeText(9000, 2)));
  const QString dnf = timedLine(
      {.moves = 20, .ms = 10000, .dnf = true, .meanBefore = 9000.0}, 2);
  QVERIFY2(dnf.contains("DNF") && dnf.endsWith("20 moves") &&
               !dnf.contains("TPS") && !dnf.contains("mean"),
           qPrintable(dnf));

  // The Inspection clock counts down whole seconds, then up over the
  // limit; stopped, it says the time looked.
  const QColor ink(1, 2, 3);
  auto clock = [&ink](std::int64_t used, std::int64_t limit, bool running) {
    return inspectionClock(used, limit, running, ink);
  };
  QCOMPARE(clock(1000, 15000, true),
           QString("<span style='color:#010203'>14</span>"));
  QVERIFY(clock(12500, 15000, true).endsWith(">3</span>"));
  QVERIFY(!clock(12500, 15000, true).contains("#010203"));
  QVERIFY(clock(16000, 15000, true).endsWith(">+1.0</span>"));
  QCOMPARE(clock(9300, 0, true),
           QString("<span style='color:#010203'>9.3</span>"));
  QVERIFY(clock(9300, 15000, false).endsWith(">Looked 9.3 s</span>"));
  QVERIFY(inspectionLine(0, 15000).isEmpty());
  QCOMPARE(inspectionLine(9300, 15000), QString("looked 9.3 s"));
  QVERIFY(inspectionLine(16000, 15000)
              .contains("looked 16.0 s, over the 15.0 s limit"));

  // The verdict: nothing of the result while it is being worked out.
  PracticeVerdict v;
  v.result = "2 moves over";
  v.best = "Best: <b>R U R'</b>";
  v.note = "Deleted";
  QCOMPARE(verdictHtml(v, "#888888"),
           QString("2 moves over<br>Best: <b>R U R'</b><br>"
                   "<span style='color:#888888'>Deleted</span>"));
  v.waiting = true;
  QVERIFY(!verdictHtml(v, "#888888").contains("2 moves over"));
  QVERIFY(verdictHtml({}, "#888888").isEmpty());
  PracticeOutcome o;
  QVERIFY(bestLine(o).isEmpty() && efficiencyHtml(o).isEmpty());
  o.best = parseAlgOrEmpty("R U R'");
  QCOMPARE(bestLine(o), QString("Best: <b>R U R'</b>"));
  o.bestLabel = "Yours";
  o.bestText = "<i>as chosen</i>";
  QCOMPARE(bestLine(o), QString("Yours: <b><i>as chosen</i></b>"));

  // When a card comes back.
  const std::int64_t now = 1000000, dayEnd = now + 7200;
  QCOMPARE(dueSentence(now, now, dayEnd), QString("now"));
  QCOMPARE(dueSentence(now + 30, now, dayEnd), QString("in <1 min"));
  QCOMPARE(dueSentence(now + 90, now, dayEnd), QString("in 2 min"));
  QCOMPARE(dueSentence(now + 3600, now, dayEnd), QString("in 1 h"));
  QCOMPARE(dueSentence(dayEnd, now, dayEnd), QString("tomorrow"));
  QCOMPARE(dueSentence(dayEnd + 3 * 86400, now, dayEnd), QString("in 4 d"));
  // Every page rounds a length of time the same way.
  QCOMPARE(durationText(59), QString("<1 min"));
  QCOMPARE(durationText(90), QString("2 min"));
  QCOMPARE(durationText(5500), QString("2 h"));
  QCOMPARE(durationText(3 * 86400 + 3600), QString("3 d"));
  CaseProgress card;
  QCOMPARE(dueCell(nullptr, now, dayEnd), QString("-"));
  QCOMPARE(dueCell(&card, now, dayEnd), QString("-"));
  card.card.state = CardState::Learning;
  card.card.due = now + 90;
  QCOMPARE(dueCell(&card, now, dayEnd), QString("2 min"));
  card.card.state = CardState::Review;
  QCOMPARE(dueCell(&card, now, dayEnd), QString("today"));
  card.card.due = dayEnd + 86400;
  QCOMPARE(dueCell(&card, now, dayEnd), QString("1 d"));
}

void GuiTest::practiceKeysFollowThePhase() {
  auto names = [](const PracticeKeys &k) { return keyNames(k.keys).join(' '); };
  using P = PracticePhase;
  auto untimed = [](P phase, auto set, const QList<KeyHint> &modeKeys = {}) {
    PracticeFlow::State s;
    s.phase = phase;
    set(s);
    return untimedKeys(s, modeKeys);
  };
  auto asIs = [](PracticeFlow::State &) {};
  QCOMPARE(names(untimed(P::Idle, asIs)), QString("Space"));
  QCOMPARE(names(untimed(P::Choose, asIs)), QString("1-9 Enter"));
  QCOMPARE(names(untimed(P::Choose, [](auto &s) { s.choosingAgain = true; })),
           QString("1-9 Enter Esc"));
  QCOMPARE(names(untimed(P::Solving, [](auto &s) { s.hints = true; })),
           QString("Tab Shift+Space Esc"));
  // Drill's give-up key, whichever it is.
  QCOMPARE(
      names(untimed(P::Solving, [](auto &s) { s.shiftSpaceGivesUp = false; })),
      QString("Backspace Esc"));
  // A hidden cube has no hint to give, and says so.
  const PracticeKeys hidden =
      untimed(P::Solving, [](auto &s) { s.hidden = s.hints = true; });
  QCOMPARE(names(hidden), QString("Space Shift+Space Esc"));
  QVERIFY(!hidden.message.isEmpty());
  // A physical cube's try: Space once its scramble is shown.
  QCOMPARE(names(untimed(P::Solving, [](auto &s) { s.physical = true; })),
           QString("Shift+Space"));
  const PracticeKeys physical = untimed(P::Solving, [](auto &s) {
    s.physical = s.scrambleShown = s.hints = true;
  });
  QCOMPARE(names(physical), QString("Space Shift+Space"));
  QVERIFY(!physical.message.isEmpty());
  // Nothing goes on while the verdict is worked out.
  const PracticeKeys waiting =
      untimed(P::Done, [](auto &s) { s.waiting = s.best = true; });
  QVERIFY(waiting.keys.isEmpty() && !waiting.message.isEmpty());
  QCOMPARE(names(untimed(P::Done,
                         [](auto &s) { s.best = s.graded = s.chooser = true; },
                         {{"+", "add"}})),
           QString("Space Enter Tab 1-4 Ctrl+Z + 0 Esc"));
  QCOMPARE(names(untimed(P::Done, asIs)), QString("Space Tab Esc"));
  // An Untimed or Inspection try just kept can be deleted.
  QCOMPARE(names(untimed(P::Done, [](auto &s) { s.recorded = true; })),
           QString("Space Tab Delete Esc"));

  // Every key a hint names does something in the state it is shown in:
  // the hints and the keys are read from the same state.
  auto keyOf = [](const QString &name) -> std::optional<TrainKeyEvent> {
    TrainKeyEvent k;
    if (name == "Space" || name == "Shift+Space") {
      k.key = TrainKey::Space;
      k.shift = name == "Shift+Space";
    } else if (name == "Backspace") {
      k.key = TrainKey::Backspace;
    } else if (name == "Enter") {
      k.key = TrainKey::Enter;
    } else if (name == "Tab") {
      k.key = TrainKey::Tab;
    } else if (name == "Esc") {
      k.key = TrainKey::Escape;
    } else if (name == "Delete") {
      k.key = TrainKey::Delete;
    } else if (name == "Ctrl+Z") {
      k.key = TrainKey::Undo;
    } else if (name == "1-9" || name == "1-4" || name == "0") {
      k.key = TrainKey::Digit;
      k.digit = name == "0" ? 0 : 1;
    } else {
      return std::nullopt;
    }
    return k;
  };
  for (int bits = 0; bits < (1 << 12); ++bits) {
    for (P phase :
         {P::Idle, P::Ready, P::Choose, P::Demo, P::Solving, P::Done}) {
      PracticeFlow::State s;
      s.phase = phase;
      s.tab = bits & 1 ? PracticeTab::Inspection : PracticeTab::Learn;
      s.hidden = bits & 2;
      s.waiting = bits & 4;
      s.hints = bits & 8;
      s.graded = bits & 16;
      s.chooser = bits & 32;
      s.recorded = bits & 64;
      s.choosingAgain = bits & 128;
      s.shiftSpaceGivesUp = bits & 256;
      s.best = bits & 512;
      s.physical = bits & 1024;
      s.scrambleShown = bits & 2048;
      for (const KeyHint &h : untimedKeys(s).keys) {
        const std::optional<TrainKeyEvent> k = keyOf(h.key);
        QVERIFY2(k, qPrintable(h.key));
        const PracticeFlow::Step step = PracticeFlow::key(*k, s);
        QVERIFY2(step.handled && step.action != PracticeFlow::Action::None,
                 qPrintable(h.key));
      }
    }
  }

  DrillFlow flow;
  DrillFlow::Config config;
  DrillSettings drill;
  drill.tapToArm = true;
  drill.shiftSpaceGivesUp = true;
  TimedKeysState timed;
  QCOMPARE(names(timedKeys(flow, drill, timed)), QString("Space"));
  config.virtualCube = false;
  flow.setConfig(config);
  flow.setUp(0);
  const PracticeKeys awaited = timedKeys(flow, drill, timed);
  QCOMPARE(names(awaited), QString("hold Space Shift+Space"));
  QVERIFY(awaited.message.isEmpty());
  timed.scrambleShown = true;
  QVERIFY(!timedKeys(flow, drill, timed).message.isEmpty());
  drill.shiftSpaceGivesUp = false;
  config.virtualCube = true;
  flow.setConfig(config);
  flow.setUp(0);
  timed = {};
  QCOMPARE(names(timedKeys(flow, drill, timed)), QString("Space Backspace"));
  // The result: only an attempt that is kept can be marked or deleted.
  flow.finished(1000, DrillFlow::Result::Solved, {}, 0);
  QCOMPARE(names(timedKeys(flow, drill, timed)), QString("Space Tab Esc"));
  timed.best = timed.recorded = true;
  QCOMPARE(names(timedKeys(flow, drill, timed)),
           QString("Space Enter Tab Backspace Delete Esc"));

  QVERIFY(timedHintText(DrillFlow::Hint::None, drill).isEmpty());
  DrillSettings held = drill;
  held.tapToArm = false;
  QVERIFY(timedHintText(DrillFlow::Hint::OnlyRotations, drill) !=
          timedHintText(DrillFlow::Hint::OnlyRotations, held));
}

void GuiTest::themeColoursAreReadable() {
  for (bool dark : {true, false}) {
    applyTheme(*qApp, dark);
    QCOMPARE(darkTheme(), dark);
    const QPalette pal = QGuiApplication::palette();
    const QColor window = pal.color(QPalette::Window);
    const QColor base = pal.color(QPalette::Base);
    auto readable = [&](const QColor &c, double need, const char *what) {
      for (const QColor &bg : {window, base}) {
        QVERIFY2(contrast(c, bg) >= need,
                 qPrintable(QString("%1 %2 on %3 (%4 theme): %5")
                                .arg(what, c.name(), bg.name(),
                                     dark ? "dark" : "light")
                                .arg(contrast(c, bg), 0, 'f', 2)));
      }
    };
    // Text.
    readable(roleColour(Role::Fail), 4.5, "fail");
    readable(roleColour(Role::Info), 4.5, "info");
    readable(roleColour(Role::Muted), 4.5, "muted");
    readable(statusColour(Status::Good), 4.5, "good");
    readable(statusColour(Status::Warning), 4.5, "warning");
    readable(statusColour(Status::Bad), 4.5, "bad");
    readable(pal.color(QPalette::Link), 4.5, "link");
    // The keys strip's chips are buttons with muted text on them.
    QVERIFY(contrast(roleColour(Role::Muted), pal.color(QPalette::Button)) >=
            4.5);
    // Chart lines, named in their colours.
    for (Role r : {Role::Series1, Role::Series2, Role::Series3}) {
      readable(roleColour(r), 4.5, "chart series");
    }
    // Alg Lab's series are marks with names beside them.
    for (std::size_t i = 0; i < 8; ++i) {
      readable(labSeriesColour(i), 3.0, "lab series");
    }
    readable(roleColour(Role::FieldEdge), 3.0, "field edge");
    // White text on a selection, a grade badge or the banner.
    QVERIFY(contrast(pal.color(QPalette::HighlightedText),
                     pal.color(QPalette::Highlight)) >= 4.5);
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    // The accent is the app's, not the desktop's.
    QCOMPARE(pal.color(QPalette::Accent), pal.color(QPalette::Highlight));
    QVERIFY(pal.isBrushSet(QPalette::Active, QPalette::Accent));
#endif
    for (Role r :
         {Role::GradeAgain, Role::GradeHard, Role::GradeGood, Role::GradeEasy,
          Role::GradeNone, Role::GradeWalked, Role::Banner}) {
      QVERIFY(contrast(roleColour(Role::OnBadge), roleColour(r)) >= 4.5);
    }
  }
  applyTheme(*qApp, settings_.darkTheme);

  // A selected row shows a case picture as it is.
  QPixmap picture(8, 8);
  picture.fill(QColor(0xff, 0xd5, 0x00));
  QIcon icon = cube_painter::caseIcon(picture);
  QCOMPARE(icon.pixmap(8, 8, QIcon::Selected).toImage(),
           icon.pixmap(8, 8, QIcon::Normal).toImage());

  // A flat sticker sits on a plate of the body colour, so that a white one
  // still has an edge on a light window.
  CubeLook look;
  QPixmap net(480, 360);
  net.fill(Qt::transparent);
  {
    QPainter p(&net);
    cube_painter::paintNet(p, QRectF(0, 0, 480, 360), FaceletCube(), look);
  }
  // Between the first two U stickers (cells of 40 px, U's block at x 120).
  QImage image = net.toImage();
  QCOMPARE(image.pixelColor(160, 20).rgb(), look.scheme.body.rgb());
}

// Today, Alg Lab's Search tab and the mode menus work from the keyboard
// (and the command list), and a page's message goes with it.
void GuiTest::pagesTakeTheKeyboard() {
  // Alg Lab's candidates: the arrows select, Enter adds to the session.
  OPEN_PAGE(lab, AlgLabPage, AlgLab);
  lab->selectCase("pll", "T");
  QTabWidget *tabs = lab->findChild<QTabWidget *>();
  QVERIFY(tabs);
  tabs->setCurrentIndex(0);
  QTableWidget *candidates = candidateTable(lab);
  QVERIFY(candidates);
  QVERIFY(candidates->rowCount() >= 1);
  candidates->clearSelection();
  window_->setFocus();
  QTest::keyClick(window_.get(), Qt::Key_Down);
  QVERIFY(!candidates->selectedItems().isEmpty());
  QTest::keyClick(window_.get(), Qt::Key_Return);
  QVERIFY2(window_->statusBar()->currentMessage().startsWith("Added"),
           qPrintable(window_->statusBar()->currentMessage()));
  // The times kept (by algLabTimesEachAlg): the time columns show.
  QVERIFY(!candidates->isColumnHidden(candidates->columnCount() - 1));

  // The message doesn't follow to another mode.
  OPEN_PAGE(today, TodayPage, Today);
  QCOMPARE(window_->statusBar()->currentMessage(), QString());

  // Today: one button for what is next, rows as tall in both tables, and
  // the keys pick and open a set.
  QPushButton *next = today->findChild<QPushButton *>("todayNext");
  QVERIFY(next);
  QVERIFY(!next->text().isEmpty());
  auto tables = today->findChildren<QTreeWidget *>();
  QCOMPARE(tables.size(), 2);
  QCOMPARE(tables[0]->visualItemRect(tables[0]->topLevelItem(0)).height(),
           tables[1]->visualItemRect(tables[1]->topLevelItem(0)).height());
  // A refresh with the same sets writes the rows in place: the items and
  // their buttons stay (and so the scroll position and the mouse's button).
  QTreeWidgetItem *firstRow = tables[0]->topLevelItem(0);
  QWidget *firstButton = tables[0]->itemWidget(firstRow, 5);
  QTreeWidgetItem *firstMode = tables[1]->topLevelItem(0);
  QVERIFY(firstButton);
  today->activate();
  QCOMPARE(tables[0]->topLevelItem(0), firstRow);
  QCOMPARE(tables[0]->itemWidget(firstRow, 5), firstButton);
  QCOMPARE(tables[1]->topLevelItem(0), firstMode);
  QVERIFY(!firstButton->findChild<QPushButton *>()->text().isEmpty());
  QTest::keyClick(window_.get(), Qt::Key_Down);
  QTreeWidgetItem *picked = tables[0]->currentItem();
  QVERIFY(picked && picked->isSelected());
  QCOMPARE(picked->text(0), QString("OCLL"));
  QTest::keyClick(window_.get(), Qt::Key_Return);
  QTRY_COMPARE(shownPage(*window_), page<LearnPage>());

  // Drill's mode menu has what its buttons and the list's header offer.
  OPEN_PAGE(drill, DrillPage, Drill);
  QMenu menu;
  drill->fillModeMenu(menu);
  QStringList texts;
  for (QAction *a : menu.actions()) {
    texts << a->text();
  }
  QVERIFY2(texts.contains("Reset tally"), qPrintable(texts.join(", ")));
  QVERIFY(texts.contains("Tick all"));
  QVERIFY(texts.contains("Columns"));

  // Library shows only a line until a case is selected.
  OPEN_PAGE(library, LibraryPage, Library);
  library->selectCase("pll", {});
  auto *empty = lastChild<QLabel>(library, [](QLabel *l) {
    return l->text() == "Select a case to see and edit its algs";
  });
  QVERIFY(empty);
  QVERIFY(empty->isVisible());
  library->selectCase("pll", "T");
  QVERIFY(!empty->isVisible());
}

// The command list: headings that can't be selected, keys on the right,
// and the commands last run first when nothing is typed.
void GuiTest::keysAreReadTheSameForEveryPage() {
  using K = TrainKey;
  auto read = [](int key, Qt::KeyboardModifiers mods, KeyChords chords) {
    QKeyEvent e(QEvent::KeyPress, key, mods);
    return trainKeyEvent(&e, true, chords);
  };
  const auto all = {KeyChords::None, KeyChords::Undo, KeyChords::Attempt};
  // The keys by themselves are the same keys whatever the page's chords.
  const std::vector<std::pair<int, K>> plain = {
      {Qt::Key_Space, K::Space},
      {Qt::Key_Return, K::Enter},
      {Qt::Key_Enter, K::Enter},
      {Qt::Key_Tab, K::Tab},
      {Qt::Key_Backspace, K::Backspace},
      {Qt::Key_Delete, K::Delete},
      {Qt::Key_Escape, K::Escape},
      {Qt::Key_Left, K::Left},
      {Qt::Key_Right, K::Right},
      {Qt::Key_Home, K::Home},
      {Qt::Key_Shift, K::Modifier},
      {Qt::Key_Control, K::Modifier},
      {Qt::Key_Z, K::Other},
      {Qt::Key_F9, K::Other}};
  for (KeyChords chords : all) {
    for (const auto &[key, expected] : plain) {
      QCOMPARE(read(key, Qt::NoModifier, chords).key, expected);
    }
    for (int d = 0; d <= 9; ++d) {
      const TrainKeyEvent k = read(Qt::Key_0 + d, Qt::NoModifier, chords);
      QCOMPARE(k.key, K::Digit);
      QCOMPARE(k.digit, d);
      QVERIFY(!k.modified && !k.shift && k.press && !k.autoRepeat);
    }
    // The number pad's keys are the keys they show.
    QCOMPARE(read(Qt::Key_Enter, Qt::KeypadModifier, chords).key, K::Enter);
    QCOMPARE(read(Qt::Key_Delete, Qt::KeypadModifier, chords).key, K::Delete);
    // What is held is told apart from the key.
    const TrainKeyEvent shifted =
        read(Qt::Key_Space, Qt::ShiftModifier, chords);
    QCOMPARE(shifted.key, K::Space);
    QVERIFY(shifted.shift && !shifted.modified);
    const TrainKeyEvent ctrl = read(Qt::Key_Space, Qt::ControlModifier, chords);
    QCOMPARE(ctrl.key, K::Space);
    QVERIFY(ctrl.modified && !ctrl.shift);
    QVERIFY(read(Qt::Key_1, Qt::AltModifier, chords).modified);
    QVERIFY(read(Qt::Key_1, Qt::MetaModifier, chords).modified);
  }
  QKeyEvent repeat(QEvent::KeyPress, Qt::Key_Backspace, Qt::NoModifier, {},
                   true);
  QVERIFY(trainKeyEvent(&repeat, true, KeyChords::Attempt).autoRepeat);
  QVERIFY(!trainKeyEvent(&repeat, false, KeyChords::Attempt).press);

  // Ctrl+Z: nothing to Alg Lab, Undo in the rest only by itself
  // (Ctrl+Shift+Z is Library's redo).
  const Qt::KeyboardModifiers ctrlShift =
      Qt::ControlModifier | Qt::ShiftModifier;
  QCOMPARE(read(Qt::Key_Z, Qt::ControlModifier, KeyChords::None).key, K::Other);
  QCOMPARE(read(Qt::Key_Z, Qt::ControlModifier, KeyChords::Undo).key, K::Undo);
  QCOMPARE(read(Qt::Key_Z, ctrlShift, KeyChords::Undo).key, K::Other);
  QCOMPARE(read(Qt::Key_Z, Qt::ControlModifier, KeyChords::Attempt).key,
           K::Undo);
  QCOMPARE(read(Qt::Key_Z, ctrlShift, KeyChords::Attempt).key, K::Other);

  // The chords of Untimed and Move Count are theirs alone: in Learn Alt+3
  // is the digit and Ctrl+Right the arrow.
  QCOMPARE(read(Qt::Key_3, Qt::AltModifier, KeyChords::Attempt).key, K::Dnf);
  QCOMPARE(read(Qt::Key_C, Qt::AltModifier, KeyChords::Attempt).key,
           K::Comment);
  QCOMPARE(read(Qt::Key_R, Qt::AltModifier, KeyChords::Attempt).key, K::Review);
  QCOMPARE(read(Qt::Key_Right, Qt::ControlModifier, KeyChords::Attempt).key,
           K::Skip);
  QCOMPARE(
      read(Qt::Key_3, Qt::AltModifier | Qt::ShiftModifier, KeyChords::Attempt)
          .key,
      K::Digit);
  for (KeyChords chords : {KeyChords::None, KeyChords::Undo}) {
    const TrainKeyEvent three = read(Qt::Key_3, Qt::AltModifier, chords);
    QCOMPARE(three.key, K::Digit);
    QCOMPARE(three.digit, 3);
    QCOMPARE(read(Qt::Key_C, Qt::AltModifier, chords).key, K::Other);
    QCOMPARE(read(Qt::Key_Right, Qt::ControlModifier, chords).key, K::Right);
    // Delete deletes with anything held; in Untimed and Move Count only
    // by itself.
    QCOMPARE(read(Qt::Key_Delete, Qt::ShiftModifier, chords).key, K::Delete);
  }
  QCOMPARE(read(Qt::Key_Delete, Qt::ShiftModifier, KeyChords::Attempt).key,
           K::Other);
}

void GuiTest::commandListGroupsAndRemembers() {
  int ran = 0;
  auto commands = [&ran] {
    return std::vector<CommandPalette::Command>{
        {"Go: Learn", "Ctrl+1", [] {}, "Go"},
        {"Tick all", {}, [&ran] { ++ran; }, "This page"},
        {"View: Sidebar (on)", "Ctrl+B", [] {}, "Menus"}};
  };
  {
    CommandPalette palette(commands(), window_.get());
    auto *list = palette.findChild<QListWidget *>();
    QVERIFY(list);
    QCOMPARE(list->count(), 6); // three headings
    QCOMPARE(list->item(0)->text(), QString("Go"));
    QVERIFY(!(list->item(0)->flags() & Qt::ItemIsSelectable));
    QCOMPARE(list->item(1)->text(), QString("Learn")); // under "Go"
    QCOMPARE(list->currentRow(), 1);
    auto *search = palette.findChild<QLineEdit *>();
    QVERIFY(search);
    QTest::keyClick(search, Qt::Key_Down); // over the heading
    QCOMPARE(list->currentItem()->text(), QString("Tick all"));
    QTest::keyClick(search, Qt::Key_Return);
  }
  QTRY_COMPARE(ran, 1);
  CommandPalette palette(commands(), window_.get());
  auto *list = palette.findChild<QListWidget *>();
  QVERIFY(list);
  QCOMPARE(list->item(0)->text(), QString("Recent"));
  QCOMPARE(list->item(1)->text(), QString("Tick all"));
  window_->activateWindow();
}

namespace {

// A style in which one click activates an item, as KDE can be set to.
class SingleClickStyle : public QProxyStyle {
public:
  int styleHint(StyleHint hint, const QStyleOption *option = nullptr,
                const QWidget *widget = nullptr,
                QStyleHintReturn *data = nullptr) const override {
    return hint == SH_ItemView_ActivateItemOnSingleClick
               ? 1
               : QProxyStyle::styleHint(hint, option, widget, data);
  }
};

} // namespace

void GuiTest::commandListRunsTheRowClickedOnce() {
  const QStringList recent = saved::recentCommands().get();
  int first = 0, second = 0;
  SingleClickStyle style;
  {
    CommandPalette palette(
        std::vector<CommandPalette::Command>{
            {"Alpha", {}, [&first] { ++first; }, "One"},
            {"Beta", {}, [&second] { ++second; }, "Two"}},
        window_.get());
    auto *list = palette.findChild<QListWidget *>();
    QVERIFY(list);
    list->setStyle(&style);
    palette.show();
    QVERIFY(QTest::qWaitForWindowExposed(&palette));
    const int rows = list->count();
    QVERIFY(rows >= 4);
    QListWidgetItem *heading = list->item(rows - 2);
    QListWidgetItem *beta = list->item(rows - 1);
    QCOMPARE(heading->text(), QString("Two"));
    QCOMPARE(beta->text(), QString("Beta"));
    QCOMPARE(list->currentItem()->text(), QString("Alpha"));
    // A click on a heading runs nothing: not the command highlighted.
    QTest::mouseClick(list->viewport(), Qt::LeftButton, {},
                      list->visualItemRect(heading).center());
    QTest::qWait(50);
    QCOMPARE(first, 0);
    QCOMPARE(second, 0);
    QVERIFY(palette.isVisible());
    // A click on a command runs that one, once, though the style sends
    // both the click and the activation.
    QTest::mouseClick(list->viewport(), Qt::LeftButton, {},
                      list->visualItemRect(beta).center());
    QTRY_COMPARE(second, 1);
    QTest::qWait(50);
  }
  QCOMPARE(first, 0);
  QCOMPARE(second, 1);
  saved::recentCommands().set(recent);
  window_->activateWindow();
}

// A menu filled each time it opens is cleared first, which deletes its
// actions only: a submenu or an action group made for each filling would
// be left behind every time.
void GuiTest::menusFilledAgainLeaveNothingBehind() {
  auto fillAll = [&] {
    QList<QPointer<QMenu>> menus;
    for (QMenu *m : window_->findChildren<QMenu *>()) {
      menus << m;
    }
    for (const QPointer<QMenu> &m : menus) {
      if (m) {
        emit m->aboutToShow();
      }
    }
  };
  auto check = [&](AppMode::Id mode, ModePage *expected) {
    QVERIFY(switchTo(mode, expected));
    fillAll();
    fillAll(); // the submenus of the first filling are filled too
    const qsizetype menus = window_->findChildren<QMenu *>().size();
    const qsizetype groups = window_->findChildren<QActionGroup *>().size();
    for (int i = 0; i < 5; ++i) {
      fillAll();
    }
    QCOMPARE(window_->findChildren<QMenu *>().size(), menus);
    QCOMPARE(window_->findChildren<QActionGroup *>().size(), groups);
  };
  check(AppMode::Learn, page<LearnPage>());
  check(AppMode::Drill, page<DrillPage>());
  check(AppMode::Timed, page<TimerPage>());
  check(AppMode::Untimed, page<UntimedPage>());
  // The palette lists the commands by filling the menus, too.
  {
    const qsizetype menus = window_->findChildren<QMenu *>().size();
    for (int i = 0; i < 3; ++i) {
      CommandPalette::fromMenus(window_->menuBar());
    }
    QCOMPARE(window_->findChildren<QMenu *>().size(), menus);
  }
  // A session's name is put in the menu as it is, placeholders and all.
  auto *timer = page<TimerPage>();
  QVERIFY(switchTo(AppMode::Timed, timer));
  auto *panel = timer->findChild<SessionPanel *>();
  QVERIFY(panel);
  panel->fillSessionMenu({{"OH %1", 12}, {"Feet %2 %1", 3}}, 0);
  QCOMPARE(panel->menu()->actions().at(0)->text(), QString("OH %1 (12)"));
  QCOMPARE(panel->menu()->actions().at(1)->text(), QString("Feet %2 %1 (3)"));
  QVERIFY(panel->menu()->actions().at(0)->isChecked());
  emit panel->menu()->aboutToShow(); // the page's own sessions again
}

void GuiTest::settingsDialogOpensAndCloses() {
  QVERIFY(switchTo(AppMode::Timed, page<TimerPage>()));
  bool settingsShown = false;
  {
    ModalWatcher watcher([&](QWidget *m) {
      settingsShown = settingsShown || qobject_cast<SettingsDialog *>(m);
    });
    QTest::keySequence(window_.get(), QKeySequence(Qt::CTRL | Qt::Key_Comma));
    QTRY_VERIFY(settingsShown);
    QTRY_VERIFY(!QApplication::activeModalWidget());
    QCOMPARE(watcher.seen, QStringList{"vcube::SettingsDialog"});
  }
  // The window has the keyboard again.
  window_->activateWindow();
  QVERIFY(QTest::qWaitForWindowActive(window_.get()));
  // Closed without OK: the settings are as they were.
  QCOMPARE(settings_.holdMs, AppSettings{}.holdMs);
  QCOMPARE(shownPage(*window_), page<TimerPage>());
}

void GuiTest::interfaceTextSizeScalesTheText() {
  // A size scales in the unit the font gives it, points or pixels.
  {
    QFont points, pixels, f;
    points.setPointSizeF(10);
    pixels.setPixelSize(14);
    scaleSize(f, points, 1.5);
    QCOMPARE(f.pointSizeF(), 15.0);
    scaleSize(f, pixels, 1.5);
    QCOMPARE(f.pixelSize(), 21);
  }
  // Chooses an interface text size in Settings and presses OK.
  auto choose = [this](int percent) {
    ModalWatcher watcher([percent](QWidget *m) {
      auto *dialog = qobject_cast<SettingsDialog *>(m);
      if (!dialog) {
        return;
      }
      for (auto *box : dialog->findChildren<QComboBox *>()) {
        if (box->findData(108) >= 0 && box->findData(133) >= 0) {
          box->setCurrentIndex(box->findData(percent));
        }
      }
      dialog->findChild<QDialogButtonBox *>()
          ->button(QDialogButtonBox::Ok)
          ->click();
    });
    QTest::keySequence(window_.get(), QKeySequence(Qt::CTRL | Qt::Key_Comma));
    QTRY_VERIFY(!watcher.seen.isEmpty());
    QTRY_VERIFY(!QApplication::activeModalWidget());
    window_->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(window_.get()));
  };
  QVERIFY(switchTo(AppMode::Today, page<TodayPage>()));
  auto *title = lastChild<QLabel>(page<TodayPage>(), [](QLabel *label) {
    return label->text() == "Today";
  });
  QVERIFY(title);
  const double body = QApplication::font().pointSizeF();
  const double display = title->font().pointSizeF();
  QVERIFY(display > body * 1.5);

  // The largest size: the text and everything worked out from it grow,
  // at once.
  choose(133);
  QCOMPARE(settings_.interfaceTextPercent, 133);
  QVERIFY(QApplication::font().pointSizeF() > body * 1.3);
  QVERIFY(page<TodayPage>()->font().pointSizeF() > body * 1.3);
  QVERIFY(title->font().pointSizeF() > display * 1.3);
  QCOMPARE(AppSettings::load().interfaceTextPercent, 133);

  choose(100);
  QCOMPARE(QApplication::font().pointSizeF(), body);
  QCOMPARE(title->font().pointSizeF(), display);
}

void GuiTest::tipsShowInTheStatusBar() {
  QVERIFY(switchTo(AppMode::Timed, page<TimerPage>()));
  QWidget *tipped = nullptr;
  for (auto *w : page<TimerPage>()->findChildren<QWidget *>()) {
    if (w->isVisible() && !w->toolTip().isEmpty()) {
      tipped = w;
      break;
    }
  }
  QVERIFY(tipped);
  QStatusBar *bar = window_->statusBar();
  bar->clearMessage();
  // Never as a tooltip; in the status bar while the mouse is over it.
  QHelpEvent help(QEvent::ToolTip, QPoint(1, 1),
                  tipped->mapToGlobal(QPoint(1, 1)));
  QVERIFY(QApplication::sendEvent(tipped, &help));
  QCOMPARE(bar->currentMessage(), tipped->toolTip().simplified());
  bar->clearMessage();
  QEnterEvent enter(QPointF(1, 1), QPointF(1, 1), QPointF(1, 1));
  QApplication::sendEvent(tipped, &enter);
  QCOMPARE(bar->currentMessage(), tipped->toolTip().simplified());
  QEvent leave(QEvent::Leave);
  QApplication::sendEvent(tipped, &leave);
  QVERIFY(bar->currentMessage().isEmpty());

  // A dialog has no status bar: its tips pop up as tooltips.
  QDialog dialog(window_.get());
  auto *button = new QPushButton("Tipped", &dialog);
  button->setToolTip("What the button does");
  dialog.show();
  QVERIFY(QTest::qWaitForWindowExposed(&dialog));
  QHelpEvent dialogHelp(QEvent::ToolTip, QPoint(1, 1),
                        button->mapToGlobal(QPoint(1, 1)));
  QApplication::sendEvent(button, &dialogHelp);
  QVERIFY(bar->currentMessage().isEmpty());
  QTRY_COMPARE(QToolTip::text(), button->toolTip());
  QToolTip::hideText();
  dialog.close();
  window_->activateWindow();
  QVERIFY(QTest::qWaitForWindowActive(window_.get()));
}

// A chart of something other than solves (the drill history's days) names
// its points and lines as it is told, and its text grows with the font.
void GuiTest::trendChartNamesWhatItCharts() {
  TrendChart chart;
  chart.setPointName("day mean");
  chart.setAverages(false);
  chart.setPointLabels({"Mon 1", "Tue 2", "Wed 3"});
  chart.setSeries({{"daily best", Role::Series3, {1000, 1100, 900}}});
  std::vector<Solve> means(3);
  means[0].timeMs = 1500;
  means[1].timeMs = 1600;
  means[2].timeMs = 1400;
  chart.setSolves(means);
  const QString said = chart.accessibleDescription();
  VERIFY_CONTAINS(said, "Wed 3: 1.40");
  VERIFY_CONTAINS(said, "daily best: 0.90");
  QVERIFY2(!said.contains("ao5") && !said.contains("#3"), qPrintable(said));
  // Paints at a large text size without trouble.
  QFont big = chart.font();
  big.setPointSizeF(big.pointSizeF() * 1.33);
  chart.setFont(big);
  chart.resize(260, 140);
  QVERIFY(!chart.grab().isNull());
}

// A long session: hovering only draws the marker over the plot drawn
// before, so it is quick, and leaves the plot as it was.
void GuiTest::trendChartHoverKeepsThePlot() {
  TrendChart chart;
  std::vector<Solve> solves(20000);
  for (std::size_t i = 0; i < solves.size(); ++i) {
    solves[i].timeMs = 9000 + static_cast<std::int64_t>((i * 7919) % 5000);
  }
  chart.setSolves(solves);
  chart.resize(760, 260); // not shown: the main window keeps the focus
  const QImage before = chart.grab().toImage();
  QElapsedTimer timer;
  timer.start();
  for (int x = 100; x < 300; x += 2) {
    QMouseEvent move(QEvent::MouseMove, QPointF(x, 100), QPointF(x, 100),
                     Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(&chart, &move);
    (void)chart.grab(); // paints it
  }
  // 100 hovers: about a whole plot drawn each, before the plot was kept.
  QVERIFY2(timer.elapsed() < 2000,
           qPrintable(QString::number(timer.elapsed())));
  QEvent leave(QEvent::Leave);
  QApplication::sendEvent(&chart, &leave);
  QCOMPARE(chart.grab().toImage(), before);
  // A new solve is charted.
  solves.push_back(solves.front());
  solves.back().timeMs = 60000;
  chart.setSolves(solves);
  QVERIFY(chart.grab().toImage() != before);
}

void GuiTest::helpPanelShowsTheKeys() {
  auto *help = page<HelpPanel>();
  QVERIFY(!help->isVisible());
  QTest::keyClick(window_.get(), Qt::Key_F1);
  QTRY_VERIFY(help->isVisible());
  auto *text = help->findChild<QTextBrowser *>();
  QVERIFY(text);
  QString timed = text->toPlainText();
  QVERIFY(timed.contains("Space"));
  // It takes no focus, but Alt+Page Down and Up scroll it.
  QScrollBar *scroll = text->verticalScrollBar();
  QTRY_VERIFY(scroll->maximum() > 0);
  scroll->setValue(0);
  QTest::keyClick(window_.get(), Qt::Key_PageDown, Qt::AltModifier);
  QVERIFY(scroll->value() > 0);
  QTest::keyClick(window_.get(), Qt::Key_PageUp, Qt::AltModifier);
  QCOMPARE(scroll->value(), 0);
  // It follows the mode.
  QVERIFY(switchTo(AppMode::Library, page<LibraryPage>()));
  QTRY_VERIFY(text->toPlainText() != timed);
  QTest::keyClick(window_.get(), Qt::Key_F1);
  QTRY_VERIFY(!help->isVisible());
}

// The help panel floated is a window of its own: keys pressed while it is
// the active window still reach the page (Space starts Timed's clock).
void GuiTest::floatingHelpPanelPassesKeysOn() {
  OPEN_PAGE(timed, TimerPage, Timed);
  auto *help = page<HelpPanel>();
  QTest::keyClick(window_.get(), Qt::Key_F1);
  QTRY_VERIFY(help->isVisible());
  help->setFloating(true);
  QVERIFY(help->isWindow());
  help->activateWindow();
  QTRY_COMPARE(QApplication::activeWindow(), static_cast<QWidget *>(help));
  QVERIFY(holdSpaceUntilBusy(timed, help));
  QTest::qWait(50);
  QTest::keyClick(help, Qt::Key_A); // any key stops it
  QVERIFY(!timed->isBusy());
  help->setFloating(false);
  help->hide();
  window_->activateWindow();
  QTRY_VERIFY(window_->isActiveWindow());
}

// Space held in Timed, then another window takes the keyboard (Alt+Tab)
// and the release goes there: the hold is dropped rather than left
// waiting, nothing starts, and the next hold works as before.
void GuiTest::spaceHoldEndsWhenTheWindowIsLeft() {
  OPEN_PAGE(timed, TimerPage, Timed);
  QTest::keyPress(window_.get(), Qt::Key_Space);
  QTest::qWait(settings_.holdMs + 150);
  QVERIFY(timed->isBusy()); // the hold is shown
  QWidget other;
  other.show();
  other.activateWindow();
  QTRY_COMPARE(QApplication::activeWindow(), &other);
  QVERIFY(!timed->isBusy());
  QTest::keyRelease(&other, Qt::Key_Space); // lost to the other window
  window_->activateWindow();
  QTRY_VERIFY(window_->isActiveWindow());
  QVERIFY(!timed->isBusy());
  QVERIFY(holdSpaceUntilBusy(timed));
  QTest::qWait(50);
  QTest::keyClick(window_.get(), Qt::Key_A); // any key stops it
  QVERIFY(!timed->isBusy());
}

// São Paulo's clocks went from 00:00 to 01:00 on 4 November 2018: that
// day started at 01:00 local time (03:00 UTC), and lasted 23 hours.
void GuiTest::aDayStartsAfterAMissingMidnight() {
  const QTimeZone zone("America/Sao_Paulo");
  if (!zone.isValid() ||
      zone.offsetFromUtc(QDateTime(QDate(2018, 11, 5), QTime(12, 0),
                                   QTimeZone::UTC)) != -2 * 3600) {
    QSKIP("no history for America/Sao_Paulo here");
  }
  const QDate day(2018, 11, 4);
  const std::int64_t start = dayStart(day, zone);
  QCOMPARE(start,
           QDateTime(day, QTime(3, 0), QTimeZone::UTC).toSecsSinceEpoch());
  QCOMPARE(dayStart(day.addDays(1), zone) - start, 23 * 3600);
  QCOMPARE(dayStart(day.addDays(-1), zone) + 24 * 3600, start);
}

// The day of each time, with the last day's bounds kept, is the one a
// conversion of that time gives: through a day of 23 hours, times out of
// order and times far apart.
void GuiTest::daysAreFoundAsTheClockGivesThem() {
  const QTimeZone zone("America/Sao_Paulo");
  if (!zone.isValid()) {
    QSKIP("no America/Sao_Paulo here");
  }
  auto day = [&zone](std::int64_t unix) {
    return QDateTime::fromSecsSinceEpoch(unix, zone).date().toJulianDay();
  };
  const std::int64_t start = dayStart(QDate(2018, 11, 2), zone);
  DayFinder find(zone);
  // Every 17 minutes over five days, the short one among them.
  for (std::int64_t t = start; t < start + 5 * 24 * 3600; t += 17 * 60) {
    QCOMPARE(find(t), day(t));
  }
  // The last second of a day and the first of the next, both ways.
  const std::int64_t short4 = dayStart(QDate(2018, 11, 4), zone);
  for (std::int64_t t :
       {short4 - 1, short4, short4 - 1, short4 + 23 * 3600,
        short4 + 23 * 3600 - 1, start, start + std::int64_t{400} * 86400,
        start - std::int64_t{400} * 86400, std::int64_t{1}}) {
    QCOMPARE(find(t), day(t));
  }
  // The local zone is the default.
  DayFinder local;
  const std::int64_t now = unixNow();
  for (std::int64_t t = now - 3 * 86400; t <= now; t += 3601) {
    QCOMPARE(local(t), QDateTime::fromSecsSinceEpoch(t).date().toJulianDay());
  }
}

// A lock left by a crash under another host name is never stale by
// itself: it is named, and Start anyway takes it over.
void GuiTest::aLockFromAnotherHostCanBeTakenOver() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QString lock = dir.filePath("v-cube.lock");
  QVERIFY(writeFile(lock, "999999\nv-cube\nsome-other-host\n"));
  SingleInstance instance(dir.path());
  QVERIFY(instance.claim() == SingleInstance::Claim::Running);
  QCOMPARE(instance.lockPath(), lock);
  VERIFY_CONTAINS(instance.lockHolder(), "some-other-host");
  QVERIFY(instance.takeOver());
  // Now this copy holds it, and another is turned away or signalled.
  SingleInstance second(dir.path());
  QVERIFY(second.claim() != SingleInstance::Claim::First);
}

// docs/keys.md is written from the key table; VCUBE_WRITE_DOCS=1 writes
// it again after the table changed.
void GuiTest::keysDocMatchesTheKeyTable() {
  QFile file(QStringLiteral(VCUBE_SOURCE_DIR "/docs/keys.md"));
  QString expected = controlsMarkdown();
  if (qEnvironmentVariableIsSet("VCUBE_WRITE_DOCS")) {
    QVERIFY(writeFile(file.fileName(), expected.toUtf8()));
    return;
  }
  QVERIFY(file.open(QIODevice::ReadOnly));
  QString actual = QString::fromUtf8(file.readAll()).remove('\r');
  QVERIFY2(actual == expected,
           "docs/keys.md is out of date: run the GUI tests once with "
           "VCUBE_WRITE_DOCS=1");
}

// Two key events that look alike (the same object sent twice has the same
// address, key and time) are two key presses.
void GuiTest::theSameKeyTwiceArrivesTwice() {
  OPEN_PAGE(today, TodayPage, Today);
  auto tables = today->findChildren<QTreeWidget *>();
  QCOMPARE(tables.size(), 2);
  QVERIFY(tables[0]->topLevelItemCount() >= 3);
  window_->setFocus();
  QTest::keyClick(window_.get(), Qt::Key_Home);
  QCOMPARE(tables[0]->indexOfTopLevelItem(tables[0]->currentItem()), 0);
  QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
  QApplication::sendEvent(window_.get(), &down);
  QCOMPARE(tables[0]->indexOfTopLevelItem(tables[0]->currentItem()), 1);
  QApplication::sendEvent(window_.get(), &down);
  QCOMPARE(tables[0]->indexOfTopLevelItem(tables[0]->currentItem()), 2);
}

// A deleted set whose file name was taken before the undo comes back
// under another id, with its progress.
void GuiTest::undoneDeletionKeepsProgressUnderANewId() {
  OPEN_PAGE(library, LibraryPage, Library);
  library->selectCase("pll", "T");
  const std::size_t graded = savedProgress("pll").size();
  QVERIFY(graded > 0);
  auto *deleteSet = lastChild<QAction>(library, [](QAction *a) {
    return a->text().remove('&').startsWith("Delete set");
  });
  QVERIFY(deleteSet);
  {
    ModalWatcher watcher([](QWidget *m) {
      if (auto *box = qobject_cast<QMessageBox *>(m)) {
        box->button(QMessageBox::Yes)->click();
      }
    });
    deleteSet->trigger();
    QCOMPARE(watcher.seen, QStringList{"QMessageBox"});
  }
  const QString sets = QDir(dataDir_).filePath("algsets");
  const QString taken = QDir(sets).filePath("pll.json");
  const QString oldProgress = QDir(sets).filePath("progress/pll.json");
  finishBackgroundWrites();
  QVERIFY(!QFile::exists(taken));
  QVERIFY(!QFile::exists(oldProgress));
  QVERIFY(writeFile(taken, "{}"));

  window_->activateWindow();
  QVERIFY(QTest::qWaitForWindowActive(window_.get()));
  window_->setFocus();
  QTest::keySequence(window_.get(), QKeySequence::Undo);
  QVERIFY(QFile::remove(taken));
  QCOMPARE(savedAlgs("pll-2", "T"), std::vector<std::string>{kTPerm});
  QCOMPARE(savedProgress("pll-2").size(), graded);
  QVERIFY(!QFile::exists(oldProgress));

  // Redo deletes the set that came back, and undo brings it back again.
  QTest::keySequence(window_.get(), QKeySequence::Redo);
  QVERIFY(!QFile::exists(QDir(sets).filePath("pll-2.json")));
  QTest::keySequence(window_.get(), QKeySequence::Undo);
  QCOMPARE(savedAlgs("pll-2", "T"), std::vector<std::string>{kTPerm});
  QCOMPARE(savedProgress("pll-2").size(), graded);
}

// A name that was typed or read from a file is shown as it is written, in
// a message as in a tooltip: markup in it isn't taken for the message's.
void GuiTest::messagesShowNamesAsWritten() {
  const QString name = "OH <b>%2</b>";
  QList<Qt::TextFormat> formats;
  auto answer = [&](QMessageBox::StandardButton button) {
    return [&formats, button](QWidget *m) {
      if (auto *box = qobject_cast<QMessageBox *>(m)) {
        formats.append(box->textFormat());
        if (QAbstractButton *b = box->button(button)) {
          b->click();
        }
      }
    };
  };
  {
    ModalWatcher watcher(answer(QMessageBox::Yes));
    QVERIFY(confirmDeleteSession(window_.get(), name, 3, "solves"));
    QCOMPARE(watcher.texts,
             QStringList{"Delete session \"OH <b>%2</b>\" and its 3 solves?"});
  }
  {
    ModalWatcher watcher(answer(QMessageBox::No));
    QVERIFY(!askPlain(window_.get(), "v-cube", name));
    QVERIFY(!askPlain(window_.get(), "v-cube", name, AskAs::Warning));
    informPlain(window_.get(), "v-cube", name);
    warnPlain(window_.get(), "v-cube", name);
    QCOMPARE(watcher.texts, QStringList({name, name, name, name}));
  }
  QCOMPARE(formats.size(), 5);
  QVERIFY(std::ranges::all_of(
      formats, [](Qt::TextFormat f) { return f == Qt::PlainText; }));

  // A tooltip: left alone unless it would be read as HTML.
  QCOMPARE(plainTip("Named Sune"), QString("Named Sune"));
  QCOMPARE(plainTip("Tom & Jerry"), QString("Tom & Jerry"));
  const QString tip = plainTip("Named <b>T</b>\nperm");
  QVERIFY(Qt::mightBeRichText(tip));
  VERIFY_CONTAINS(tip, "&lt;b&gt;T&lt;/b&gt;<br>perm");
  window_->activateWindow();
  QVERIFY(QTest::qWaitForWindowActive(window_.get()));
}

void GuiTest::timedDriverDoesWhatTheFlowAsks() {
  // The host Drill and the practice Timed tabs give the driver: what it
  // was asked to do, in order.
  struct Host : TimedHost {
    QStringList calls;
    bool done = false;
    void timedNext(bool fromIdle) override {
      calls << (fromIdle ? "next from idle" : "next");
    }
    void timedRetry() override { calls << "retry"; }
    void timedResetCube() override { calls << "reset"; }
    void timedRotate(Move) override { calls << "rotate"; }
    void timedStarted(std::int64_t) override { calls << "started"; }
    std::optional<DrillFlow::Turn> timedTurn(Move m, std::int64_t) override {
      calls << "turn";
      return isRotation(m.type) ? DrillFlow::Turn::Rotation
                                : DrillFlow::Turn::OffUdFace;
    }
    bool timedStepDone() override { return done; }
    void timedFinish(std::int64_t, DrillFlow::Result r) override {
      calls << (r == DrillFlow::Result::Solved   ? "solved"
                : r == DrillFlow::Result::Failed ? "failed"
                                                 : "gave up");
    }
    void timedPractise(bool) override { calls << "practise"; }
    void timedToggleWrong() override { calls << "wrong"; }
    void timedDelete() override { calls << "delete"; }
    void timedFinishAnimations() override {}
    void timedShowKeys() override {}
    void timedSay(const QString &text) override { calls << "say " + text; }
    void timedCancelled(const QString &why) override {
      calls << "cancelled " + why;
    }
  } host;
  DrillSettings drill;
  drill.tapToArm = true;
  drill.autoStop = true;
  drill.shiftSpaceGivesUp = true;
  TimeDisplay display;
  TimedDriver driver(host, drill);
  driver.setDisplay(&display);
  DrillFlow::Config config;
  config.virtualCube = true;
  driver.flow().setConfig(config);
  driver.flow().setUp(0);
  auto press = [](TrainKey key, bool shift = false) {
    TrainKeyEvent k;
    k.key = key;
    k.shift = shift;
    return k;
  };
  auto turn = [](MoveType t) {
    TrainKeyEvent k;
    k.move = Move{t, 1};
    return k;
  };
  auto release = [&press] {
    TrainKeyEvent k = press(TrainKey::Space);
    k.press = false;
    return k;
  };
  std::int64_t now = 1000;
  // A face turn before the timer can start is said, a rotation looks.
  QVERIFY(driver.key(turn(MoveType::R), now, Scramble::Shown));
  QCOMPARE(host.calls.takeFirst(),
           "say " + timedHintText(DrillFlow::Hint::OnlyRotations, drill));
  QVERIFY(driver.key(turn(MoveType::Y), now, Scramble::Shown));
  QCOMPARE(host.calls.takeFirst(), QString("rotate"));
  // Backspace says which key gives up.
  driver.key(press(TrainKey::Backspace), now, Scramble::Shown);
  QVERIFY(host.calls.takeFirst().contains("Shift+Space"));
  // Armed, the first face turn starts the timer and is a turn of the
  // solve; the turn that does the step stops it.
  driver.key(press(TrainKey::Space), now, Scramble::Shown);
  driver.key(release(), now, Scramble::Shown);
  host.calls.clear();
  driver.key(turn(MoveType::R), now += 100, Scramble::Shown);
  QCOMPARE(host.calls, QStringList({"started", "turn"}));
  host.calls.clear();
  host.done = true;
  driver.key(turn(MoveType::U), now += 500, Scramble::Shown);
  QCOMPARE(host.calls, QStringList({"turn", "solved"}));
  host.calls.clear();
  // Esc during a solve cancels it, saying so.
  driver.flow().setUp(now);
  driver.key(press(TrainKey::Space), now, Scramble::Shown);
  driver.key(release(), now, Scramble::Shown);
  host.done = false;
  driver.key(turn(MoveType::R), now += 100, Scramble::Shown);
  host.calls.clear();
  driver.key(press(TrainKey::Escape), now += 100, Scramble::Shown);
  QCOMPARE(host.calls, QStringList({"reset", "cancelled " + cancelledText()}));
  QCOMPARE(driver.flow().phase(), DrillFlow::Phase::Waiting);
  // Shift+Space gives up.
  host.calls.clear();
  driver.key(press(TrainKey::Space, true), now, Scramble::Shown);
  QCOMPARE(host.calls, QStringList({"gave up"}));
}

// The main window has no Tab focus (Tab is a page key): every control
// that can't take the focus can be reached from the keyboard another way,
// through the command list (which lists the page's buttons and choices),
// a key of its own or one its tip names.
void GuiTest::mouseOnlyControlsHaveAKey() {
  static const QRegularExpression namedKey(
      R"(\((?:[^()]*\b)?(?:Ctrl|Alt|Shift|F\d+|Space|Enter|Esc|Tab|Home|End|Delete|Backspace|[←→↑↓]|[A-Z0-9])(?![A-Za-z0-9])[^()]*\)\s*$)");
  QVERIFY2(namedKey.isValid(), qPrintable(namedKey.errorString()));
  for (AppMode::Id mode : AppMode::all()) {
    // The pages are stacked in the order of the modes.
    ModePage *expected = nullptr;
    for (QStackedWidget *stack : window_->findChildren<QStackedWidget *>()) {
      if (auto *p = qobject_cast<ModePage *>(stack->widget(mode))) {
        expected = p;
      }
    }
    QVERIFY(expected);
    QVERIFY(switchTo(mode, expected));
    ModePage *page = expected;
    QStringList listed;
    for (const auto &c : CommandPalette::fromControls(page)) {
      listed << c.text;
    }
    QStringList missing;
    auto reachable = [&](QWidget *w, const QString &text) {
      QString tip = w->toolTip().simplified();
      if (namedKey.match(tip).hasMatch()) {
        return true;
      }
      if (auto *b = qobject_cast<QAbstractButton *>(w);
          b && !b->shortcut().isEmpty()) {
        return true;
      }
      if (auto *t = qobject_cast<QToolButton *>(w);
          t && t->defaultAction() &&
          !t->defaultAction()->shortcut().isEmpty()) {
        return true;
      }
      return !text.isEmpty() &&
             std::ranges::any_of(listed, [&](const QString &entry) {
               return entry.startsWith(text) || entry.contains(": " + text);
             });
    };
    for (QAbstractButton *b : page->findChildren<QAbstractButton *>()) {
      if (b->focusPolicy() != Qt::NoFocus || !b->isVisibleTo(page) ||
          !b->isEnabled() || b->window() != window_.get()) {
        continue;
      }
      // As the command list writes it.
      QString text =
          QString(b->text()).remove('&').remove(QStringLiteral("…")).trimmed();
      if (!reachable(b, text)) {
        missing << QString("%1 button \"%2\" (%3)")
                       .arg(AppMode::label(mode), text, b->toolTip());
      }
    }
    for (QComboBox *box : page->findChildren<QComboBox *>()) {
      if (box->focusPolicy() != Qt::NoFocus || !box->isVisibleTo(page) ||
          !box->isEnabled() || box->isEditable() || box->count() == 0) {
        continue;
      }
      if (!reachable(box, box->itemText(0))) {
        missing << QString("%1 choice \"%2\" (%3)")
                       .arg(AppMode::label(mode), box->currentText(),
                            box->toolTip());
      }
    }
    QVERIFY2(missing.isEmpty(), qPrintable(missing.join("\n")));
  }
}

// The review's buttons take no focus: C, W and R do what they do, and the
// key strip says so.
void GuiTest::reviewButtonsHaveKeys() {
  ReviewedSolve solve;
  solve.title = "Test solve";
  solve.scramble = parseAlgOrEmpty("R U R' U'");
  solve.solution = parseAlgOrEmpty("U R U' R'");
  ReviewDialog dialog(solve, settings_, nullptr, window_.get());
  dialog.setRetryEnabled(true);
  QSignalSpy retried(&dialog, &ReviewDialog::retryRequested);
  dialog.show();
  QVERIFY(QTest::qWaitForWindowExposed(&dialog));
  dialog.activateWindow();
  QVERIFY(QTest::qWaitForWindowActive(&dialog));
  HintBar *keys = dialog.findChild<HintBar *>();
  QVERIFY(keys);
  const QStringList shown = keyNames(keys->keys());
  QVERIFY2(shown.contains("C") && shown.contains("W") && shown.contains("R"),
           qPrintable(shown.join(", ")));
  QApplication::clipboard()->clear();
  QTest::keyClick(&dialog, Qt::Key_C);
  VERIFY_CONTAINS(QApplication::clipboard()->text(), "R U R' U'");
  QTest::keyClick(&dialog, Qt::Key_R);
  QCOMPARE(retried.count(), 1);
  QVERIFY(!dialog.isVisible());
  window_->activateWindow();
  QVERIFY(QTest::qWaitForWindowActive(window_.get()));
}

// A file that can't be saved puts up the banner, which File > Dismiss save
// warning hides as its button does.
void GuiTest::saveWarningCanBeDismissedFromTheMenu() {
  auto *dismiss = lastChild<QAction>(window_.get(), [](QAction *a) {
    return a->text() == "Dismiss save warning";
  });
  QVERIFY(dismiss);
  QVERIFY(!dismiss->isVisible());
  QWidget *banner = window_->findChild<QWidget *>("saveBanner");
  QVERIFY(banner);
  reportWrite(QDir(dataDir_).filePath("nowhere.json"), false, "disk full");
  QTRY_VERIFY(banner->isVisible());
  QVERIFY(dismiss->isVisible());
  dismiss->trigger();
  QVERIFY(!banner->isVisible());
  QVERIFY(!dismiss->isVisible());
  // Another failure brings it back.
  reportWrite(QDir(dataDir_).filePath("other.json"), false, "disk full");
  QTRY_VERIFY(banner->isVisible());
  // Saved after all: nothing is left for the check when quitting.
  reportWrite(QDir(dataDir_).filePath("nowhere.json"), true, QString());
  reportWrite(QDir(dataDir_).filePath("other.json"), true, QString());
  QTRY_VERIFY(!banner->isVisible());
}

// The timer is named "Timer"; what it shows is said in its description,
// though not on every frame of a running solve.
void GuiTest::timerSaysItsResult() {
  TimeDisplay display;
  display.showTime(12340, Penalty::Plus2);
  QCOMPARE(display.accessibleName(), QString("Timer"));
  QCOMPARE(display.accessibleDescription(), display.text());
  QVERIFY(display.text().contains("+"));
  display.showText("DNF");
  QCOMPARE(display.accessibleDescription(), QString("DNF"));
}

// F10 is focus mode, so the menu bar is reached without a mnemonic by a
// bare Alt press, as the style offers (Fusion included).
void GuiTest::bareAltReachesTheMenuBar() {
  QVERIFY(switchTo(AppMode::Today, page<TodayPage>()));
  window_->activateWindow();
  QVERIFY(QTest::qWaitForWindowActive(window_.get()));
  QVERIFY(window_->style()->styleHint(QStyle::SH_MenuBar_AltKeyNavigation));
  QWidget *target =
      QApplication::focusWidget() ? QApplication::focusWidget() : window_.get();
  QTest::keyPress(target, Qt::Key_Alt, Qt::AltModifier);
  QTest::keyRelease(target, Qt::Key_Alt);
  QTRY_VERIFY(window_->menuBar()->activeAction() != nullptr);
  QTest::keyClick(window_->menuBar(), Qt::Key_Escape);
  QTRY_VERIFY(window_->menuBar()->activeAction() == nullptr);
  window_->setFocus();
}

// Y, T, X and . turn S, S', E and E'; a saved keymap gains the ones whose
// key and move are both free, and keeps every binding it has.
void GuiTest::sliceKeysAreDefaultAndAddedToSavedKeymaps() {
  auto move = [](const char *text) { return parseAlgOrEmpty(text).front(); };
  const Keymap defaults = Keymap::defaultLayout();
  QCOMPARE(defaults.lookup(Qt::Key_Y, false), std::optional<Move>(move("S")));
  QCOMPARE(defaults.lookup(Qt::Key_T, false), std::optional<Move>(move("S'")));
  QCOMPARE(defaults.lookup(Qt::Key_X, false), std::optional<Move>(move("E")));
  QCOMPARE(defaults.lookup(Qt::Key_Period, false),
           std::optional<Move>(move("E'")));

  // T is taken by x: it stays, so S' gets no key.
  Keymap saved = Keymap::fromStrings({"T=x", "I=R"});
  Keymap loaded = Keymap::withNewDefaults(saved);
  QCOMPARE(loaded.lookup(Qt::Key_T, false), std::optional<Move>(move("x")));
  QCOMPARE(loaded.lookup(Qt::Key_I, false), std::optional<Move>(move("R")));
  QCOMPARE(loaded.lookup(Qt::Key_Y, false), std::optional<Move>(move("S")));
  QCOMPARE(loaded.lookup(Qt::Key_X, false), std::optional<Move>(move("E")));
  QCOMPARE(loaded.lookup(Qt::Key_Period, false),
           std::optional<Move>(move("E'")));
  for (const KeyBinding &b : loaded.bindings) {
    QVERIFY(!(b.move == move("S'")));
  }
  QCOMPARE(loaded.bindings.size(), saved.bindings.size() + 3);

  // A move turned by another key is not added; S2 is not S.
  loaded = Keymap::withNewDefaults(Keymap::fromStrings({"B=S", "C=S2"}));
  QVERIFY(!loaded.lookup(Qt::Key_Y, false));
  QCOMPARE(loaded.lookup(Qt::Key_T, false), std::optional<Move>(move("S'")));

  // A key bound with Shift only still counts as bound.
  loaded = Keymap::withNewDefaults(Keymap::fromStrings({"Shift+X=R"}));
  QVERIFY(!loaded.lookup(Qt::Key_X, false));
  QCOMPARE(loaded.bindings.size(), std::size_t{1 + 3});

  // Nothing to add to a full default keymap.
  QCOMPARE(Keymap::withNewDefaults(defaults), defaults);

  // The slice keys are added to a saved keymap once: a deleted one stays
  // deleted at the next load.
  QSettings q;
  q.remove("input/sliceKeysAdded");
  q.setValue("input/keymap", QStringList{"I=R"});
  Keymap first = AppSettings::load().keymap;
  QCOMPARE(first.lookup(Qt::Key_Y, false), std::optional<Move>(move("S")));
  QVERIFY(q.contains("input/sliceKeysAdded"));
  first.bindings.erase(
      std::remove_if(first.bindings.begin(), first.bindings.end(),
                     [](const KeyBinding &b) { return b.key == Qt::Key_Y; }),
      first.bindings.end());
  q.setValue("input/keymap", first.toStrings());
  QVERIFY(!AppSettings::load().keymap.lookup(Qt::Key_Y, false));
  q.remove("input/sliceKeysAdded");
  q.remove("input/keymap");
  QVERIFY(AppSettings::load().keymap.lookup(Qt::Key_Y, false));
}

// The key bindings as they are kept in the settings: lines that can't be
// read, or bind a key the modes use, are left out and counted.
void GuiTest::keymapIsSavedAndReadBack() {
  const Keymap defaults = Keymap::defaultLayout();
  int dropped = -1;
  QCOMPARE(Keymap::fromStrings(defaults.toStrings(), &dropped), defaults);
  QCOMPARE(dropped, 0);

  // Shift turns the wide layer, and the = key is split at the last '='.
  Keymap read = Keymap::fromStrings({"Shift+I=r", "==M"}, &dropped);
  QCOMPARE(dropped, 0);
  const std::vector<KeyBinding> expected = {
      {Qt::Key_I, true, parseAlgOrEmpty("r").front()},
      {Qt::Key_Equal, false, parseAlgOrEmpty("M").front()}};
  QVERIFY(read.bindings == expected);
  QCOMPARE(read.toStrings(), (QStringList{"Shift+I=r", "==M"}));

  // A key turns its layer once: R3 is R'.
  read = Keymap::fromStrings({"I=R3"}, &dropped);
  QCOMPARE(dropped, 0);
  QCOMPARE(read.bindings.size(), std::size_t{1});
  QVERIFY(read.bindings.front().move == parseAlgOrEmpty("R'").front());

  // Reserved keys, lines that aren't a binding, and keys the cube never
  // sees: Ctrl and Alt are left to the shortcuts, and a sequence of keys
  // can't be pressed at once.
  const QStringList bad = {"Space=R", "F1=U",     "5=U",     "Left=U",
                           "garbage", "=R",       "I=R U",   "I=Q",
                           "I=",      "Ctrl+I=R", "Alt+J=U", "I, J=R"};
  for (const QString &line : bad) {
    read = Keymap::fromStrings({line}, &dropped);
    QVERIFY2(read.bindings.empty(), qPrintable(line));
    QVERIFY2(dropped == 1, qPrintable(line));
  }
  read = Keymap::fromStrings(bad + QStringList{"J=U"}, &dropped);
  QCOMPARE(dropped, static_cast<int>(bad.size()));
  QCOMPARE(read.toStrings(), QStringList{"J=U"});

  QVERIFY(!Keymap::reservedReason(Qt::Key_Space).isEmpty());
  QVERIFY(!Keymap::reservedReason(Qt::Key_Home).isEmpty());
  QVERIFY(!Keymap::reservedReason(Qt::Key_9).isEmpty());
  QVERIFY(!Keymap::reservedReason(Qt::Key_F12).isEmpty());
  QVERIFY(Keymap::reservedReason(Qt::Key_I).isEmpty());
  QVERIFY(Keymap::reservedReason(Qt::Key_Equal).isEmpty());
}

// The SRS learning and relearning steps as they are kept in the settings
// and typed in Settings: a list of lengths, each with its unit.
void GuiTest::srsStepsAreWrittenAndRead() {
  using Steps = std::vector<std::int64_t>;
  const Steps steps = {60, 600, 3600, 86400, 90};
  QCOMPARE(stepsToText(steps), QString("1m 10m 1h 1d 90s"));
  QVERIFY(stepsFromText(stepsToText(steps)) == steps);
  // A bare number is minutes, and spaces around the steps don't count.
  QVERIFY(stepsFromText("5") == Steps{300});
  QVERIFY(stepsFromText("  1m   10m ") == (Steps{60, 600}));
  QVERIFY(stepsFromText("").empty());

  // Anything that isn't a whole number with a unit spoils the list.
  for (const char *text : {"abc", "1.5m", "1M", "-1m", "1m abc", "m", "1 m"}) {
    QVERIFY2(stepsFromText(text).empty(), text);
  }

  // At most ten years a step: a longer one, or one of so many digits that
  // it can't be read, spoils the list too.
  QVERIFY(stepsFromText("3650d") == Steps{std::int64_t{3650} * 86400});
  QVERIFY(stepsFromText("3651d").empty());
  QVERIFY(stepsFromText("999999999999999d").empty());
  QVERIFY(stepsFromText("99999999999999999999").empty());

  // As it is now, a step of no time is read (and written as days).
  QVERIFY(stepsFromText("0") == Steps{0});
  QVERIFY(stepsFromText("0m") == Steps{0});
  QCOMPARE(stepsToText({0}), QString("0d"));
}

// The case search and status choice of Learn, Drill and Library, on a
// list of its own.
void GuiTest::caseFilterHidesWhatDoesntMatch() {
  QWidget host;
  auto *tree = new QTreeWidget(&host);
  auto addGroup = [&](const QString &name, const QStringList &cases,
                      const QStringList &algs) {
    auto *group = new QTreeWidgetItem(tree, {name});
    for (qsizetype i = 0; i < cases.size(); ++i) {
      auto *item = new QTreeWidgetItem(group, {cases[i]});
      item->setData(0, CaseFilter::kSearchRole, algs[i]);
    }
    return group;
  };
  QTreeWidgetItem *bl =
      addGroup("BL", {"Case 1", "Case 2"}, {"R U R'", "L' U' L"});
  QTreeWidgetItem *fr =
      addGroup("FR", {"Case 3", "Started 4"}, {"F R U R' U' F'", "R U2 R'"});
  auto *filter = new CaseFilter(tree, &host);
  // The status: the cases whose name says they are started.
  filter->setStatuses({{"Started", [](const QTreeWidgetItem *item) {
                          return item->text(0).startsWith("Started");
                        }}});
  auto *search = filter->findChild<QLineEdit *>();
  auto *status = filter->findChild<QComboBox *>();
  QVERIFY(search && status);
  QSignalSpy changed(filter, &CaseFilter::changed);
  auto hidden = [&] {
    QStringList out;
    for (QTreeWidgetItem *group : {bl, fr}) {
      if (group->isHidden()) {
        out << group->text(0);
      }
      for (int i = 0; i < group->childCount(); ++i) {
        if (group->child(i)->isHidden()) {
          out << group->child(i)->text(0);
        }
      }
    }
    return out;
  };
  filter->apply();
  QVERIFY(!filter->isActive());
  QCOMPARE(hidden(), QStringList{});

  // A group's name finds all its cases, whatever the case.
  search->setText("bl");
  QVERIFY(filter->isActive());
  QCOMPARE(changed.count(), 1);
  QCOMPARE(hidden(), (QStringList{"FR", "Case 3", "Started 4"}));
  // So does an alg kept with a case, for that case alone.
  search->setText("u2");
  QCOMPARE(hidden(), (QStringList{"BL", "Case 1", "Case 2", "Case 3"}));
  search->setText("case 2");
  QCOMPARE(hidden(), (QStringList{"Case 1", "FR", "Case 3", "Started 4"}));
  search->setText("nothing");
  QCOMPARE(hidden(), (QStringList{"BL", "Case 1", "Case 2", "FR", "Case 3",
                                  "Started 4"}));

  // The status alone, and with a search.
  search->clear();
  status->setCurrentIndex(1);
  QVERIFY(filter->isActive());
  QCOMPARE(hidden(), (QStringList{"BL", "Case 1", "Case 2", "Case 3"}));
  search->setText("bl");
  QCOMPARE(hidden(), (QStringList{"BL", "Case 1", "Case 2", "FR", "Case 3",
                                  "Started 4"}));
  // Clearing the search keeps the status.
  filter->clearSearch();
  QCOMPARE(search->text(), QString());
  QCOMPARE(status->currentIndex(), 1);
  QCOMPARE(hidden(), (QStringList{"BL", "Case 1", "Case 2", "Case 3"}));
  status->setCurrentIndex(0);
  QVERIFY(!filter->isActive());
  QCOMPARE(hidden(), QStringList{});
}

// The holds the optimal EO Cross and step counts are taken over: all of
// them, or the colour neutrality's with either EO axis.
void GuiTest::optimalCountsUseTheChosenHolds() {
  AppSettings s;
  s.optimalAnyHold = true;
  std::vector<Hold> holds = optimalHolds(s);
  QVERIFY(std::ranges::equal(holds, allHolds()));

  s.optimalAnyHold = false;
  s.neutrality.holds = {kWcaHold};
  holds = optimalHolds(s);
  QCOMPARE(holds.size(), std::size_t{2});
  QVERIFY(std::ranges::find(holds, kWcaHold) != holds.end());
  QVERIFY(holds == withBothEoAxes({kWcaHold}));
  // The hold and the hold turned a quarter (y): white on top in both.
  for (const Hold &h : holds) {
    QCOMPARE(h.top, kWcaHold.top);
  }
}

// Each solve adds its row above the others, and the table and the
// statistics keep showing what the whole session gives, through penalties
// (which work everything out again) too.
void GuiTest::timerTableAndStatsFollowEachSolve() {
  OPEN_PAGE(timed, TimerPage, Timed);
  auto *table = lastChild<QTableView>(timed->sidePanel(),
                                      [](QTableView *) { return true; });
  QVERIFY(table);
  auto *statsLabel = lastChild<QLabel>(timed->sidePanel(), [](QLabel *l) {
    return l->text().contains("Solves:");
  });
  QVERIFY(statsLabel);
  auto solve = [&] {
    QVERIFY(holdSpaceUntilBusy(timed));
    QTest::keyClick(window_.get(), Qt::Key_A); // any key stops it
    QVERIFY(!timed->isBusy());
  };
  // What the table and statistics show that the saved session doesn't
  // give; empty when they match.
  auto mismatch = [&]() -> QString {
    finishBackgroundWrites();
    SessionStore saved(QDir(dataDir_).filePath("sessions.json"));
    if (!saved.load()) {
      return "the sessions weren't saved";
    }
    const std::vector<Solve> &solves = saved.current().solves;
    const int d = settings_.decimals;
    const std::int64_t unit = statUnit(d);
    const QAbstractItemModel *model = table->model();
    if (model->rowCount() != static_cast<int>(solves.size())) {
      return QString("%1 rows for %2 solves")
          .arg(model->rowCount())
          .arg(solves.size());
    }
    std::vector<StatValue> ao5 = rollingAverages(solves, 5, unit);
    std::vector<StatValue> ao12 = rollingAverages(solves, 12, unit);
    for (int row = 0; row < model->rowCount(); ++row) {
      // The newest solve first.
      std::size_t i = solves.size() - 1 - static_cast<std::size_t>(row);
      auto cell = [&](int col) {
        return model->index(row, col).data().toString();
      };
      if (cell(1) != qs(formatSolve(solves[i], d)) ||
          cell(2) != timeText(ao5[i], d) || cell(3) != timeText(ao12[i], d)) {
        return QString("row %1: %2 %3 %4")
            .arg(row)
            .arg(cell(1), cell(2), cell(3));
      }
    }
    QString html = statsLabel->text();
    for (std::size_t n : {5u, 12u}) {
      StatValue best = bestAverage(solves, n, unit);
      if (best && !html.contains(timeText(best, d))) {
        return QString("the best ao%1, %2, isn't in the statistics")
            .arg(n)
            .arg(timeText(best, d));
      }
    }
    if (!html.contains(QString("Solves: %1").arg(solves.size()))) {
      return "the statistics count other solves";
    }
    return {};
  };
  for (int i = 0; i < 6; ++i) {
    solve();
  }
  QString m = mismatch();
  QVERIFY2(m.isEmpty(), qPrintable(m));
  QTest::keyClick(window_.get(), Qt::Key_2, Qt::AltModifier); // +2
  m = mismatch();
  QVERIFY2(m.isEmpty(), qPrintable(m));
  for (int i = 0; i < 3; ++i) {
    solve();
  }
  QTest::keyClick(window_.get(), Qt::Key_3, Qt::AltModifier); // DNF
  m = mismatch();
  QVERIFY2(m.isEmpty(), qPrintable(m));
  for (int i = 0; i < 4; ++i) {
    solve();
    m = mismatch();
    QVERIFY2(m.isEmpty(), qPrintable(m));
  }
}

// A virtual solve's splits are worked out off the GUI thread and come a
// moment after its row: they are written into that row, and the table
// keeps its rows and what is selected in it.
void GuiTest::splitsArriveInTheirRows() {
  OPEN_PAGE(timed, TimerPage, Timed);
  auto *panel = timed->findChild<SessionPanel *>();
  QVERIFY(panel);
  auto *table = lastChild<QTableView>(timed->sidePanel(),
                                      [](QTableView *) { return true; });
  QVERIFY(table);
  const QAbstractItemModel *model = table->model();
  // A new session, on the virtual cube; the first one is shown again at
  // the end, for the tests that follow.
  {
    ModalWatcher watcher([](QWidget *m) {
      if (auto *dialog = qobject_cast<QInputDialog *>(m)) {
        dialog->accept();
      }
    });
    emit panel->newSessionRequested();
  }
  window_->activateWindow();
  QVERIFY(QTest::qWaitForWindowActive(window_.get()));
  auto back = qScopeGuard([&] { emit panel->sessionChosen(0); });
  QCOMPARE(model->rowCount(), 0);
  auto *cube = lastChild<QComboBox>(timed, [](QComboBox *b) {
    return b->toolTip().startsWith("The cube this session");
  });
  QVERIFY(cube);
  cube->setCurrentIndex(0);
  emit cube->activated(0);
  int cross = -1;
  for (int c = 0; c < model->columnCount(); ++c) {
    if (model->headerData(c, Qt::Horizontal).toString() == "Cross" &&
        !table->isColumnHidden(c)) {
      cross = c;
    }
  }
  QVERIFY(cross >= 0);

  QSignalSpy resets(model, &QAbstractItemModel::modelReset);
  QSignalSpy inserted(model, &QAbstractItemModel::rowsInserted);
  QSignalSpy changed(model, &QAbstractItemModel::dataChanged);
  auto solve = [&] {
    CubeView *view = waitForCase(timed);
    QVERIFY(view);
    std::optional<Alg> solution = solutionFor(view->displayedState());
    QVERIFY(solution);
    QVERIFY(holdSpaceUntilBusy(timed));
    typeMoves(*solution);
    view->finishAnimations();
    QTRY_VERIFY(!timed->isBusy());
  };
  // Whether the splits of the solve in `row` have come.
  auto known = [&](int row) {
    return model->index(row, cross).data().toString() != "…";
  };

  solve();
  QCOMPARE(model->rowCount(), 1);
  QTRY_VERIFY(known(0));
  QVERIFY(changed.count() >= 1);
  // The row is the solve's still.
  QCOMPARE(model->index(0, 0).data(Qt::UserRole).toInt(), 0);
  QCOMPARE(model->index(0, 0).data().toString(), QString("1"));

  table->selectRow(0);
  const int before = static_cast<int>(changed.count());
  solve();
  QCOMPARE(model->rowCount(), 2);
  QTRY_VERIFY(known(0));
  QVERIFY(changed.count() > before);
  QVERIFY(known(1));
  // Nothing was made anew: a row for each solve, and the selected solve
  // (now the second row) is selected still.
  QCOMPARE(resets.count(), 0);
  QCOMPARE(inserted.count(), 2);
  const QModelIndexList selected = table->selectionModel()->selectedRows();
  QCOMPARE(selected.size(), 1);
  QCOMPARE(selected.front().row(), 1);

  // The table is what a fresh look at the session gives.
  auto shown = [&] {
    QStringList cells;
    for (int r = 0; r < model->rowCount(); ++r) {
      for (int c = 0; c < model->columnCount(); ++c) {
        cells << model->index(r, c).data().toString();
      }
    }
    return cells;
  };
  const QStringList inPlace = shown();
  finishBackgroundWrites();
  SessionStore saved(QDir(dataDir_).filePath("sessions.json"));
  QVERIFY(saved.load());
  QCOMPARE(saved.current().solves.size(), std::size_t{2});
  emit panel->sessionChosen(saved.currentIndex()); // the same, shown afresh
  QVERIFY(resets.count() > 0);
  QTRY_VERIFY(known(0) && known(1));
  QCOMPARE(shown(), inPlace);
}

// Each attempt of Move Count adds its row above the others, and an optimal
// length worked out later is written into its row: the table and the
// statistics keep showing what the whole session gives, through a DNF, a
// deletion and its undoing (which work everything out again) too.
void GuiTest::attemptTableAndStatsFollowEachAttempt() {
  OPEN_PAGE(counts, MoveCountPage, MoveCount);
  auto *table = lastChild<QTableView>(counts->sidePanel(),
                                      [](QTableView *) { return true; });
  QVERIFY(table);
  const QAbstractItemModel *model = table->model();
  auto *statsLabel = lastChild<QLabel>(counts->sidePanel(), [](QLabel *l) {
    return l->text().contains("Solves:");
  });
  QVERIFY(statsLabel);
  // The counts are typed in, as for a physical cube.
  QCOMPARE(model->rowCount(), 0);
  auto *cube = lastChild<QComboBox>(counts, [](QComboBox *b) {
    return b->toolTip().startsWith("The cube this session");
  });
  QVERIFY(cube);
  cube->setCurrentIndex(1);
  emit cube->activated(1);

  QSignalSpy resets(model, &QAbstractItemModel::modelReset);
  QSignalSpy inserted(model, &QAbstractItemModel::rowsInserted);
  // Types a count and records it, or records a DNF with no keys: again if
  // the scramble wasn't there yet.
  auto record = [&](std::initializer_list<Qt::Key> digits) {
    const int rows = model->rowCount();
    return QTest::qWaitFor(
        [&] {
          QTest::keyClick(window_.get(), Qt::Key_Escape);
          for (Qt::Key k : digits) {
            QTest::keyClick(window_.get(), k);
          }
          if (digits.size() == 0) {
            QTest::keyClick(window_.get(), Qt::Key_3, Qt::AltModifier);
          } else {
            QTest::keyClick(window_.get(), Qt::Key_Return);
          }
          return model->rowCount() == rows + 1;
        },
        10000);
  };
  // What the table and statistics show that the saved session doesn't
  // give; empty when they match. The optimal lengths are waited for.
  auto mismatch = [&]() -> QString {
    finishBackgroundWrites();
    MoveCountStore saved(QDir(dataDir_).filePath("movecounts.json"));
    if (!saved.load()) {
      return "the sessions weren't saved";
    }
    const std::vector<MoveCountAttempt> &attempts = saved.current().attempts;
    if (saved.current().cube != CubeKind::Physical) {
      return "the session isn't for a physical cube";
    }
    if (model->rowCount() != static_cast<int>(attempts.size())) {
      return QString("%1 rows for %2 attempts")
          .arg(model->rowCount())
          .arg(attempts.size());
    }
    const bool optimal = QTest::qWaitFor(
        [&] {
          for (int row = 0; row < model->rowCount(); ++row) {
            if (model->index(row, 2).data().toString() == "…") {
              return false;
            }
          }
          return true;
        },
        20000);
    if (!optimal) {
      return "an optimal length never came";
    }
    std::vector<Solve> solves = attemptsAsSolves(attempts);
    std::vector<StatValue> ao5 = rollingAverages(solves, 5);
    std::vector<StatValue> ao12 = rollingAverages(solves, 12);
    std::size_t counted = solves.size();
    for (int row = 0; row < model->rowCount(); ++row) {
      // The newest attempt first.
      std::size_t i = attempts.size() - 1 - static_cast<std::size_t>(row);
      auto cell = [&](int col) {
        return model->index(row, col).data().toString();
      };
      QString a5 = "-", a12 = "-";
      if (attempts[i].counted) {
        --counted;
        a5 = qs(formatMoves(ao5[counted], 2));
        a12 = qs(formatMoves(ao12[counted], 2));
      }
      bool number = false;
      cell(2).toInt(&number);
      if (model->index(row, 0).data(Qt::UserRole).toInt() !=
              static_cast<int>(i) ||
          cell(0) != QString::number(i + 1) ||
          cell(1) != qs(formatAttempt(attempts[i])) || !number ||
          cell(3) != a5 || cell(4) != a12) {
        return QString("row %1: %2 %3 %4 %5 %6")
            .arg(row)
            .arg(cell(0), cell(1), cell(2), cell(3), cell(4));
      }
    }
    QString html = statsLabel->text();
    for (std::size_t n : {5u, 12u}) {
      StatValue best = bestAverage(solves, n);
      if (best && !html.contains(qs(formatMoves(best, 2)))) {
        return QString("the best ao%1, %2, isn't in the statistics")
            .arg(n)
            .arg(qs(formatMoves(best, 2)));
      }
    }
    if (!html.contains(QString("Solves: %1").arg(attempts.size()))) {
      return "the statistics count other attempts";
    }
    if (!html.contains("Over optimal:")) {
      return "the statistics don't say how far over the optimal";
    }
    return {};
  };
  const std::initializer_list<Qt::Key> counts1[] = {
      {Qt::Key_9}, {Qt::Key_7}, {Qt::Key_1, Qt::Key_2}, {Qt::Key_8},
      {},          {Qt::Key_6}, {Qt::Key_1, Qt::Key_0}};
  for (const auto &digits : counts1) {
    QVERIFY(record(digits));
  }
  QString m = mismatch();
  QVERIFY2(m.isEmpty(), qPrintable(m));
  // A row for each attempt, none made anew, though the optimal lengths
  // came after the rows.
  QCOMPARE(resets.count(), 0);
  QCOMPARE(inserted.count(), 7);

  // The selected attempt stays selected as others are added above it and
  // its optimal length, if it comes late, is written in.
  table->selectRow(1);
  for (const auto &digits :
       {std::initializer_list<Qt::Key>{Qt::Key_5},
        std::initializer_list<Qt::Key>{Qt::Key_1, Qt::Key_1}}) {
    QVERIFY(record(digits));
    m = mismatch();
    QVERIFY2(m.isEmpty(), qPrintable(m));
  }
  QCOMPARE(resets.count(), 0);
  QModelIndexList selected = table->selectionModel()->selectedRows();
  QCOMPARE(selected.size(), 1);
  QCOMPARE(selected.front().row(), 3);

  // Deleting the last attempt and putting it back work everything out
  // again, and attempts added after that go on from there.
  QTest::keyClick(window_.get(), Qt::Key_Delete);
  QCOMPARE(model->rowCount(), 8);
  m = mismatch();
  QVERIFY2(m.isEmpty(), qPrintable(m));
  QVERIFY(record({Qt::Key_4}));
  m = mismatch();
  QVERIFY2(m.isEmpty(), qPrintable(m));
  QTest::keyClick(window_.get(), Qt::Key_Delete);
  QTest::keyClick(window_.get(), Qt::Key_Z, Qt::ControlModifier);
  QCOMPARE(model->rowCount(), 9);
  m = mismatch();
  QVERIFY2(m.isEmpty(), qPrintable(m));
  for (int i = 0; i < 4; ++i) {
    QVERIFY(record({i % 2 ? Qt::Key_7 : Qt::Key_6}));
    m = mismatch();
    QVERIFY2(m.isEmpty(), qPrintable(m));
  }
  QVERIFY(record({})); // a DNF
  m = mismatch();
  QVERIFY2(m.isEmpty(), qPrintable(m));
}

// Untimed on a physical cube keeps each scramble that was done, without a
// count: each adds its row above the others too.
void GuiTest::keptScramblesAddTheirRows() {
  OPEN_PAGE(untimed, UntimedPage, Untimed);
  auto *panel = untimed->findChild<SessionPanel *>();
  QVERIFY(panel);
  auto *table = lastChild<QTableView>(untimed->sidePanel(),
                                      [](QTableView *) { return true; });
  QVERIFY(table);
  const QAbstractItemModel *model = table->model();
  // A new session, for a physical cube; the first one is shown again at
  // the end, for the tests that follow.
  {
    ModalWatcher watcher([](QWidget *m) {
      if (auto *dialog = qobject_cast<QInputDialog *>(m)) {
        dialog->accept();
      }
    });
    emit panel->newSessionRequested();
  }
  window_->activateWindow();
  QVERIFY(QTest::qWaitForWindowActive(window_.get()));
  auto back = qScopeGuard([&] { emit panel->sessionChosen(0); });
  QCOMPARE(model->rowCount(), 0);
  auto *cube = lastChild<QComboBox>(untimed, [](QComboBox *b) {
    return b->toolTip().startsWith("The cube this session");
  });
  QVERIFY(cube);
  cube->setCurrentIndex(1);
  emit cube->activated(1);

  QSignalSpy resets(model, &QAbstractItemModel::modelReset);
  for (int n = 1; n <= 4; ++n) {
    // Space keeps the scramble shown, once there is one.
    QVERIFY(QTest::qWaitFor(
        [&] {
          QTest::keyClick(window_.get(), Qt::Key_Space);
          return model->rowCount() == n;
        },
        10000));
  }
  QCOMPARE(resets.count(), 0);
  finishBackgroundWrites();
  MoveCountStore saved(QDir(dataDir_).filePath("untimed.json"),
                       SolveLog::Untimed);
  QVERIFY(saved.load());
  const MoveCountSession &s = saved.current();
  QVERIFY(s.cube == CubeKind::Physical);
  QCOMPARE(s.attempts.size(), std::size_t{4});
  for (int row = 0; row < 4; ++row) {
    const std::size_t i = 3 - static_cast<std::size_t>(row);
    QVERIFY(!s.attempts[i].counted);
    QCOMPARE(model->index(row, 0).data().toString(), QString::number(i + 1));
    QCOMPARE(model->index(row, 1).data().toString(),
             qs(s.attempts[i].scramble));
  }
  // Deleting one makes the rows anew, with the same rows left.
  QTest::keyClick(window_.get(), Qt::Key_Delete);
  QCOMPARE(model->rowCount(), 3);
  QCOMPARE(model->index(0, 1).data().toString(), qs(s.attempts[2].scramble));
}

// Typing in Alg Lab's case filter shows the case again only when another
// one is left selected.
void GuiTest::algLabFilterKeepsTheCaseShown() {
  OPEN_PAGE(lab, AlgLabPage, AlgLab);
  lab->selectCase("oll", "oll21");
  lab->findChild<QTabWidget *>()->setCurrentIndex(0);
  QTableWidget *candidates = candidateTable(lab);
  QVERIFY(candidates);
  // An alg of the case, typed in.
  const std::string h = "R U2 R' U' R U R' U' R U' R'";
  auto *add = lastChild<QLineEdit>(lab, [](QLineEdit *e) {
    return e->placeholderText().startsWith("Type an alg");
  });
  QVERIFY(add);
  add->setText(qs(h));
  QMetaObject::invokeMethod(add, "returnPressed");
  QCOMPARE(candidates->rowCount(), 1);
  auto *filter = lastChild<QLineEdit>(
      lab, [](QLineEdit *e) { return e->placeholderText() == "Search cases"; });
  QVERIFY(filter);
  // A mark that a fill of the table wouldn't keep.
  candidates->item(0, 0)->setData(Qt::UserRole + 7, "kept");
  QTest::keyClicks(filter, "OLL 21");
  QTest::qWait(400);
  QVERIFY(candidates->item(0, 0));
  QCOMPARE(candidates->item(0, 0)->data(Qt::UserRole + 7).toString(),
           QString("kept"));
  // No case left: none is shown. Cleared, the case is shown again.
  QTest::keyClicks(filter, "zzz");
  QTRY_COMPARE(candidates->rowCount(), 0);
  filter->clear();
  QTRY_COMPARE(candidates->rowCount(), 1);
  QCOMPARE(candidates->item(0, 0)->data(Qt::UserRole).toString(),
           qs(labAlgKey(h)));
  QVERIFY(!candidates->item(0, 0)->data(Qt::UserRole + 7).isValid());
}

// Alg Lab's picture is the case as the selected alg sees it: that alg is
// shown as typed, the others with the AUF they need from there.
void GuiTest::algLabPictureFollowsSelection() {
  OPEN_PAGE(lab, AlgLabPage, AlgLab);
  lab->selectCase("pll", "Ua");
  lab->findChild<QTabWidget *>()->setCurrentIndex(0);
  QTableWidget *candidates = candidateTable(lab);
  QVERIFY(candidates);
  const std::string first = "R U R' U R' U' R2 U' R' U R' U R";
  const std::string second = "R U' R U R U R U' R' U' R2";
  auto *add = lastChild<QLineEdit>(lab, [](QLineEdit *e) {
    return e->placeholderText().startsWith("Type an alg");
  });
  QVERIFY(add);
  for (const std::string &alg : {first, second}) {
    add->setText(qs(alg));
    QMetaObject::invokeMethod(add, "returnPressed");
  }
  QVERIFY(candidates->rowCount() >= 2);
  auto rowOf = [&](const std::string &alg) {
    for (int r = 0; r < candidates->rowCount(); ++r) {
      if (candidates->item(r, 0)->data(Qt::UserRole).toString() ==
          qs(labAlgKey(alg))) {
        return r;
      }
    }
    return -1;
  };
  AlgLibrary lib(QDir(dataDir_).filePath("algsets"), ":/algsets");
  lib.load();
  const AlgSet *set = lib.find("pll");
  QVERIFY(set);
  const AlgCase *c = set->findCase("Ua");
  const CaseGroup *g = set->groupOf("Ua");
  QVERIFY(c && g);
  const StepSpec &spec = set->specFor(*g);
  auto expected = [&](const std::string &alg) {
    auto view = algView(c->state, alg, spec.free, aufsOf(*set));
    return view ? maskedFacelets(view->state, spec.mask, spec.free)
                : FaceletCube{};
  };
  QVERIFY(rowOf(first) >= 0 && rowOf(second) >= 0);
  // The rows may move as their texts change: look each up again.
  auto text = [&](const std::string &alg) {
    return candidates->item(rowOf(alg), 0)->text();
  };

  candidates->selectRow(rowOf(first));
  QVERIFY(lab->pictureShown() == expected(first));
  QVERIFY(!text(first).contains("(U"));
  const FaceletCube pictureOne = lab->pictureShown();

  candidates->selectRow(rowOf(second));
  QVERIFY(lab->pictureShown() == expected(second));
  QVERIFY(lab->pictureShown() != pictureOne);
  QVERIFY(!text(second).contains("(U"));
  QVERIFY(text(first).contains("(U"));
  QVERIFY(text(first).contains(qs(first)));

  candidates->selectRow(rowOf(first));
  QVERIFY(lab->pictureShown() == pictureOne);
  QVERIFY(!text(first).contains("(U"));
  QVERIFY(text(second).contains("(U"));
  // Sorted by alg, the rows stay where they are as the selection moves.
  candidates->sortByColumn(0, Qt::AscendingOrder);
  auto order = [&] {
    QStringList keys;
    for (int r = 0; r < candidates->rowCount(); ++r) {
      keys << candidates->item(r, 0)->data(Qt::UserRole).toString();
    }
    return keys;
  };
  const QStringList sorted = order();
  for (const std::string &alg : {first, second, first}) {
    candidates->clearSelection();
    candidates->selectRow(rowOf(alg));
    QCOMPARE(order(), sorted);
    QCOMPARE(candidates->currentItem()->data(Qt::UserRole).toString(),
             qs(labAlgKey(alg)));
    QCOMPARE(candidates->selectionModel()->selectedRows().size(), 1);
  }
  candidates->sortByColumn(1, Qt::AscendingOrder);
  removeCandidates(lab, {first, second}); // for the tests that follow
}

// The set keeps one alg for each effect: R2' is R2, so adding "R2'" for an
// alg it has asks whether to replace it (one undoable edit), and making it
// main moves the one it has.
void GuiTest::algLabSetKeepsOneOfEachEffect() {
  OPEN_PAGE(library, LibraryPage, Library);
  QVERIFY(library->setCaseAlgs("pll", "T", {kTPerm}, "Set algs"));
  OPEN_PAGE(lab, AlgLabPage, AlgLab);
  lab->selectCase("pll", "T");
  lab->findChild<QTabWidget *>()->setCurrentIndex(0);
  QTableWidget *candidates = candidateTable(lab);
  QVERIFY(candidates);
  auto *add = lastChild<QLineEdit>(lab, [](QLineEdit *e) {
    return e->placeholderText().startsWith("Type an alg");
  });
  auto *toSet = lastChild<QPushButton>(
      lab, [](QPushButton *b) { return b->text() == "Add to set"; });
  auto *makeMain = lastChild<QPushButton>(
      lab, [](QPushButton *b) { return b->text() == "Make main alg"; });
  QVERIFY(add && toSet && makeMain);
  auto typeAndSelect = [&](const std::string &alg) {
    add->setText(qs(alg));
    QMetaObject::invokeMethod(add, "returnPressed");
    for (int r = 0; r < candidates->rowCount(); ++r) {
      if (candidates->item(r, 0)->data(Qt::UserRole).toString() ==
          qs(labAlgKey(alg))) {
        candidates->clearSelection();
        candidates->selectRow(r);
        return;
      }
    }
    QFAIL("the alg isn't in the table");
  };
  const std::string turned = "R U R' U' R' F R2' U' R' U' R U R' F'";
  typeAndSelect(turned);
  auto answer = [](const QString &button) {
    return [button](QWidget *m) {
      if (auto *box = qobject_cast<QMessageBox *>(m)) {
        for (QAbstractButton *b : box->buttons()) {
          if (b->text() == button) {
            b->click();
          }
        }
      }
    };
  };
  {
    ModalWatcher watcher(answer("Cancel"));
    toSet->click();
    QCOMPARE(watcher.seen, QStringList{"QMessageBox"});
    VERIFY_CONTAINS(
        watcher.texts.front(),
        QString("Replace \"%1\" with \"%2\"?").arg(kTPerm, qs(turned)));
  }
  QCOMPARE(savedAlgs("pll", "T"), std::vector<std::string>{kTPerm});
  {
    ModalWatcher watcher(answer("Replace"));
    toSet->click();
    QCOMPARE(watcher.seen, QStringList{"QMessageBox"});
  }
  QCOMPARE(savedAlgs("pll", "T"), std::vector<std::string>{turned});
  QVERIFY(library->undoLast());
  QCOMPARE(savedAlgs("pll", "T"), std::vector<std::string>{kTPerm});
  lab->selectCase("pll", "T");

  const std::string other = "R2 F2 U R2 U2 F' U F' R2 F U' F' U F2";
  typeAndSelect(other);
  toSet->click();
  QCOMPARE(savedAlgs("pll", "T"), (std::vector<std::string>{kTPerm, other}));

  typeAndSelect("R2' F2 U R2 U2 F' U F' R2 F U' F' U F2");
  makeMain->click();
  QCOMPARE(savedAlgs("pll", "T"), (std::vector<std::string>{other, kTPerm}));

  // Put back as it was, for the tests that follow.
  QVERIFY(library->setCaseAlgs("pll", "T", {kTPerm}, "Set algs"));
  removeCandidates(lab, {turned, "R2' F2 U R2 U2 F' U F' R2 F U' F' U F2"});
  window_->activateWindow(); // the message boxes took it
  QVERIFY(QTest::qWaitForWindowActive(window_.get()));
}

// An alg added in Library that the case has spelled otherwise (R2' for R2,
// as Respell for hands may give) can replace the one it has, as one
// undoable edit, or not.
void GuiTest::librarySpellingOnlyDuplicateCanReplace() {
  OPEN_PAGE(library, LibraryPage, Library);
  QVERIFY(library->setCaseAlgs("pll", "T", {kTPerm}, "Set algs"));
  library->selectCase("pll", "T");
  auto *field = lastChild<QLineEdit>(library, [](QLineEdit *e) {
    return e->placeholderText().startsWith("New alg");
  });
  QVERIFY(field);
  const std::string turned = "R U R' U' R' F R2' U' R' U' R U R' F'";
  auto answer = [](const QString &button) {
    return [button](QWidget *m) {
      if (auto *box = qobject_cast<QMessageBox *>(m)) {
        for (QAbstractButton *b : box->buttons()) {
          if (b->text() == button) {
            b->click();
          }
        }
      }
    };
  };
  {
    ModalWatcher watcher(answer("Cancel"));
    field->setText(qs(turned));
    QMetaObject::invokeMethod(field, "returnPressed");
    QCOMPARE(watcher.seen, QStringList{"QMessageBox"});
    VERIFY_CONTAINS(
        watcher.texts.front(),
        QString("Replace \"%1\" with \"%2\"?").arg(kTPerm, qs(turned)));
  }
  QCOMPARE(savedAlgs("pll", "T"), std::vector<std::string>{kTPerm});
  QCOMPARE(field->text(), qs(turned)); // kept, to change or clear
  {
    ModalWatcher watcher(answer("Replace"));
    QMetaObject::invokeMethod(field, "returnPressed");
    QCOMPARE(watcher.seen, QStringList{"QMessageBox"});
  }
  QCOMPARE(savedAlgs("pll", "T"), std::vector<std::string>{turned});
  QVERIFY(field->text().isEmpty());
  // The very same alg again isn't asked about.
  {
    ModalWatcher watcher;
    field->setText(qs(turned));
    QMetaObject::invokeMethod(field, "returnPressed");
    QVERIFY(watcher.seen.isEmpty());
  }
  QCOMPARE(savedAlgs("pll", "T"), std::vector<std::string>{turned});
  field->clear();
  QVERIFY(library->undoLast());
  QCOMPARE(savedAlgs("pll", "T"), std::vector<std::string>{kTPerm});
  window_->activateWindow(); // the message boxes took it
  QVERIFY(QTest::qWaitForWindowActive(window_.get()));
}

// "Respell for hands" offers the respelled alg and leaves the one typed as
// it was: a new candidate beside it in Alg Lab, the new-alg field in
// Library.
void GuiTest::respellForHandsOnlyProposes() {
  const std::string typed = "x R' U R' D2 R U' R' D2 R2 x'";
  OPEN_PAGE(lab, AlgLabPage, AlgLab);
  lab->selectCase("pll", "Aa");
  lab->findChild<QTabWidget *>()->setCurrentIndex(0);
  QTableWidget *candidates = candidateTable(lab);
  auto *add = lastChild<QLineEdit>(lab, [](QLineEdit *e) {
    return e->placeholderText().startsWith("Type an alg");
  });
  QVERIFY(candidates && add);
  auto keys = [&] {
    std::vector<std::string> out;
    for (int r = 0; r < candidates->rowCount(); ++r) {
      out.push_back(
          candidates->item(r, 0)->data(Qt::UserRole).toString().toStdString());
    }
    std::ranges::sort(out);
    return out;
  };
  const std::vector<std::string> before = keys();
  add->setText(qs(typed));
  QMetaObject::invokeMethod(add, "returnPressed");
  for (int r = 0; r < candidates->rowCount(); ++r) {
    if (candidates->item(r, 0)->data(Qt::UserRole).toString() == qs(typed)) {
      candidates->clearSelection();
      candidates->selectRow(r);
    }
  }
  QMenu menu;
  lab->fillModeMenu(menu);
  QAction *respell = nullptr;
  for (QAction *a : menu.actions()) {
    if (a->text() == "Respell for hands") {
      respell = a;
    }
  }
  QVERIFY(respell);
  respell->trigger();
  std::vector<std::string> added;
  std::ranges::set_difference(keys(), before, std::back_inserter(added));
  QCOMPARE(added.size(), std::size_t{2});
  QVERIFY(std::ranges::find(added, typed) != added.end());
  const std::string respelled = added[0] == typed ? added[1] : added[0];
  QVERIFY(fitAlg(stateSolvedBy(parseAlgOrEmpty(typed)),
                 parseAlgOrEmpty(respelled), PieceMask{}, Aufs::None));
  removeCandidates(lab, {typed, respelled});

  OPEN_PAGE(library, LibraryPage, Library);
  const std::vector<std::string> saved = savedAlgs("pll", "Aa");
  QVERIFY(library->setCaseAlgs("pll", "Aa", {typed}, "Set algs"));
  library->selectCase("pll", "Aa");
  auto *algs = library->findChild<AlgListWidget *>();
  auto *field = lastChild<QLineEdit>(library, [](QLineEdit *e) {
    return e->placeholderText().startsWith("New alg");
  });
  QVERIFY(algs && field && algs->topLevelItemCount() == 1);
  field->setText("R U R'");
  bool chose = false;
  QTimer pick;
  connect(&pick, &QTimer::timeout, &pick, [&] {
    auto *popup = qobject_cast<QMenu *>(QApplication::activePopupWidget());
    if (!popup) {
      return;
    }
    pick.stop();
    for (QAction *a : popup->actions()) {
      if (a->text() == "Respell for hands") {
        chose = true;
        a->trigger();
      }
    }
    popup->close();
  });
  pick.start(20);
  emit algs->customContextMenuRequested(
      algs->visualItemRect(algs->topLevelItem(0)).center());
  QVERIFY(chose);
  QCOMPARE(field->text().toStdString(), respelled);
  QCOMPARE(savedAlgs("pll", "Aa"), std::vector<std::string>{typed});
  QCOMPARE(algs->topLevelItem(0)->text(0), qs(typed));
  // What the field held comes back with an undo.
  field->undo();
  QCOMPARE(field->text(), QString("R U R'"));

  // Only a rotation: nothing to propose, and the field keeps what it held.
  QVERIFY(library->setCaseAlgs("pll", "Aa", {typed, "y"}, "Set algs"));
  QCOMPARE(algs->topLevelItemCount(), 2);
  chose = false;
  pick.start(20);
  emit algs->customContextMenuRequested(
      algs->visualItemRect(algs->topLevelItem(1)).center());
  QVERIFY(chose);
  QCOMPARE(field->text(), QString("R U R'"));

  field->clear();
  QVERIFY(library->setCaseAlgs("pll", "Aa", saved, "Set algs"));
  window_->activateWindow(); // the menu took it
  QVERIFY(QTest::qWaitForWindowActive(window_.get()));
}

// While the generator runs, what it finds is added to the table, which
// keeps its rows and the selection.
void GuiTest::algLabSearchAddsRowsAsItFindsThem() {
  OPEN_PAGE(lab, AlgLabPage, AlgLab);
  lab->selectCase("oll", "oll1");
  lab->findChild<QTabWidget *>()->setCurrentIndex(0);
  QTableWidget *candidates = candidateTable(lab);
  QVERIFY(candidates);
  auto *lengthMode = lastChild<QComboBox>(
      lab, [](QComboBox *b) { return b->findText("Every length") >= 0; });
  auto *maxLength = lastChild<QSpinBox>(
      lab, [](QSpinBox *b) { return b->prefix() == "up to "; });
  auto *maxResults = lastChild<QSpinBox>(
      lab, [](QSpinBox *b) { return b->prefix() == "at most "; });
  auto *find = lastChild<QPushButton>(
      lab, [](QPushButton *b) { return b->text() == "Find algs"; });
  auto *stop = lastChild<QPushButton>(
      lab, [](QPushButton *b) { return b->text() == "Stop"; });
  QVERIFY(lengthMode && maxLength && maxResults && find && stop);
  const int wasMode = lengthMode->currentIndex();
  const int wasLength = maxLength->value();
  const int wasResults = maxResults->value();
  lengthMode->setCurrentIndex(lengthMode->findText("Every length"));
  // Long enough that it is still finding algs when it is stopped.
  maxLength->setValue(20);
  maxResults->setValue(5000);
  find->click();
  QVERIFY(stop->isEnabled());
  // Rows while it runs: one selected stays selected as more come.
  QTRY_VERIFY_WITH_TIMEOUT(candidates->rowCount() > 0 || !stop->isEnabled(),
                           20000);
  QVERIFY2(stop->isEnabled(), "the search ended before a refresh");
  candidates->selectRow(0);
  const QString picked = candidates->item(0, 0)->data(Qt::UserRole).toString();
  const int first = candidates->rowCount();
  QTRY_VERIFY_WITH_TIMEOUT(candidates->rowCount() > first || !stop->isEnabled(),
                           20000);
  auto selected = [&] {
    QStringList keys;
    for (const QModelIndex &i : candidates->selectionModel()->selectedRows(0)) {
      keys << i.data(Qt::UserRole).toString();
    }
    return keys;
  };
  QCOMPARE(selected(), QStringList{picked});
  stop->click();
  QTRY_VERIFY_WITH_TIMEOUT(!stop->isEnabled(), 20000);
  QCOMPARE(selected(), QStringList{picked});
  // Each alg found once, and every one of them.
  finishBackgroundWrites();
  AlgLabStore saved(QDir(dataDir_).filePath("alglab.json"));
  QVERIFY(saved.load());
  std::size_t found = saved.candidates({"oll", "oll1"}).size();
  QVERIFY(found > static_cast<std::size_t>(first));
  QCOMPARE(candidates->rowCount(), static_cast<int>(found));
  QSet<QString> keys;
  for (int row = 0; row < candidates->rowCount(); ++row) {
    keys.insert(candidates->item(row, 0)->data(Qt::UserRole).toString());
  }
  QCOMPARE(keys.size(), candidates->rowCount());
  lengthMode->setCurrentIndex(wasMode);
  maxLength->setValue(wasLength);
  maxResults->setValue(wasResults);
}

// Algs found but still waiting to be respelled when the search is stopped
// are kept as found: the table has every alg the summary counts.
void GuiTest::algLabStopKeepsAlgsWaitingToBeRespelled() {
  OPEN_PAGE(lab, AlgLabPage, AlgLab);
  lab->selectCase("oll", "oll2");
  lab->findChild<QTabWidget *>()->setCurrentIndex(0);
  QTableWidget *candidates = candidateTable(lab);
  auto *lengthMode = lastChild<QComboBox>(
      lab, [](QComboBox *b) { return b->findText("Every length") >= 0; });
  auto *maxLength = lastChild<QSpinBox>(
      lab, [](QSpinBox *b) { return b->prefix() == "up to "; });
  auto *maxResults = lastChild<QSpinBox>(
      lab, [](QSpinBox *b) { return b->prefix() == "at most "; });
  auto *find = lastChild<QPushButton>(
      lab, [](QPushButton *b) { return b->text() == "Find algs"; });
  auto *stop = lastChild<QPushButton>(
      lab, [](QPushButton *b) { return b->text() == "Stop"; });
  QVERIFY(candidates && lengthMode && maxLength && maxResults && find && stop);
  const int wasMode = lengthMode->currentIndex();
  const int wasLength = maxLength->value();
  const int wasResults = maxResults->value();
  lengthMode->setCurrentIndex(lengthMode->findText("Every length"));
  maxLength->setValue(20);
  maxResults->setValue(8);
  const int before = candidates->rowCount();
  lab->holdSpellingForTests(true);
  find->click();
  // The search reaches its cap with every alg it found still waiting.
  QTRY_VERIFY_WITH_TIMEOUT(lab->spellingBacklog() == 8, 30000);
  QVERIFY(stop->isEnabled());
  QCOMPARE(candidates->rowCount(), before);
  stop->click();
  QTRY_VERIFY_WITH_TIMEOUT(!stop->isEnabled(), 20000);
  lab->holdSpellingForTests(false);
  QCOMPARE(lab->spellingBacklog(), 0);
  auto *status = lastChild<QLabel>(
      lab, [](QLabel *l) { return l->text().contains(", shortest "); });
  QVERIFY(status);
  QVERIFY2(status->text().startsWith("8 algs"), qPrintable(status->text()));
  QCOMPARE(candidates->rowCount(), before + 8);

  std::vector<std::string> added;
  for (int r = 0; r < candidates->rowCount(); ++r) {
    added.push_back(
        candidates->item(r, 0)->data(Qt::UserRole).toString().toStdString());
  }
  removeCandidates(lab, added); // the set's algs stay
  lengthMode->setCurrentIndex(wasMode);
  maxLength->setValue(wasLength);
  maxResults->setValue(wasResults);
}

// A shorter "longest alg shown" set while a search runs hides the rows over
// it at once, not only the rows found after it.
void GuiTest::algLabLengthLimitAppliesDuringASearch() {
  OPEN_PAGE(lab, AlgLabPage, AlgLab);
  lab->selectCase("oll", "oll1");
  lab->findChild<QTabWidget *>()->setCurrentIndex(0);
  QTableWidget *candidates = candidateTable(lab);
  QVERIFY(candidates);
  auto *lengthMode = lastChild<QComboBox>(
      lab, [](QComboBox *b) { return b->findText("Every length") >= 0; });
  auto *maxLength = lastChild<QSpinBox>(
      lab, [](QSpinBox *b) { return b->prefix() == "up to "; });
  auto *maxResults = lastChild<QSpinBox>(
      lab, [](QSpinBox *b) { return b->prefix() == "at most "; });
  auto *maxHtm = lastChild<QSpinBox>(
      lab, [](QSpinBox *b) { return b->suffix() == " HTM"; });
  auto *find = lastChild<QPushButton>(
      lab, [](QPushButton *b) { return b->text() == "Find algs"; });
  auto *stop = lastChild<QPushButton>(
      lab, [](QPushButton *b) { return b->text() == "Stop"; });
  QVERIFY(lengthMode && maxLength && maxResults && maxHtm && find && stop);
  int htmColumn = -1;
  for (int c = 0; c < candidates->columnCount(); ++c) {
    if (candidates->horizontalHeaderItem(c)->text() == "HTM") {
      htmColumn = c;
    }
  }
  QVERIFY(htmColumn >= 0);
  const int wasMode = lengthMode->currentIndex();
  const int wasLength = maxLength->value();
  const int wasResults = maxResults->value();
  const int wasHtm = maxHtm->value();
  lengthMode->setCurrentIndex(lengthMode->findText("Every length"));
  maxLength->setValue(20); // still finding algs when it is stopped
  maxResults->setValue(5000);
  maxHtm->setValue(0); // any length
  find->click();
  QVERIFY(stop->isEnabled());
  auto longest = [&] {
    int most = 0;
    for (int row = 0; row < candidates->rowCount(); ++row) {
      most = std::max(most, candidates->item(row, htmColumn)->text().toInt());
    }
    return most;
  };
  // Algs longer than the limit are shown, then the limit is set.
  const int limit = 13;
  QTRY_VERIFY_WITH_TIMEOUT(longest() > limit || !stop->isEnabled(), 20000);
  QVERIFY2(stop->isEnabled(), "the search ended before a longer alg");
  maxHtm->setValue(limit);
  QTRY_VERIFY_WITH_TIMEOUT(longest() <= limit, 5000);
  QVERIFY2(stop->isEnabled(), "the search ended before the limit applied");
  stop->click();
  QTRY_VERIFY_WITH_TIMEOUT(!stop->isEnabled(), 20000);
  QVERIFY(longest() <= limit);
  lengthMode->setCurrentIndex(wasMode);
  maxLength->setValue(wasLength);
  maxResults->setValue(wasResults);
  maxHtm->setValue(wasHtm);
}

// Everything that couldn't be read at start-up is listed in one window
// after the window is shown, not in a message box each.
// A set's name is shown as typed where a number follows it: a "%2" in the
// name isn't taken for the place of the number.
void GuiTest::aSetNameKeepsItsPercentSigns() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  AlgSet set;
  set.id = "odd";
  set.name = "Top %2 of %1";
  set.spec.free = *parseFree("LL:p");
  CaseGroup g{"Group", std::nullopt, {}};
  g.cases.push_back(
      {"a", "Sune", stateSolvedBy(parseAlgOrEmpty("R U R' U R U2 R'")), {}});
  set.groups.push_back(g);
  QVERIFY(writeFile(dir.filePath("algsets/odd.json"),
                    QJsonDocument(algSetToJson(set)).toJson()));
  ModalWatcher watcher;
  MainWindow second(settings_, dir.path());
  int shown = 0;
  for (QComboBox *box : second.findChildren<QComboBox *>()) {
    int at = box->findData("odd");
    // Other boxes list the set by its name alone.
    if (at >= 0 && box->itemText(at) != qs(set.name)) {
      VERIFY_CONTAINS(box->itemText(at), "Top %2 of %1 (1)");
      ++shown;
    }
  }
  QVERIFY(shown > 0);
  QCOMPARE(watcher.seen, QStringList{});
  window_->activateWindow();
}

void GuiTest::startupProblemsShowInOneWindow() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QVERIFY(writeFile(dir.filePath("sessions.json"), "not json"));
  QVERIFY(writeFile(dir.filePath("f2l.json"), "not json"));
  QVERIFY(writeFile(dir.filePath("eocross.json"), "not json either"));
  QVERIFY(writeFile(dir.filePath("algsets/broken.json"), "{"));
  ModalWatcher watcher;
  MainWindow second(settings_, dir.path());
  QCOMPARE(watcher.seen, QStringList{});
  const QStringList problems = second.startupProblems();
  QVERIFY2(problems.size() >= 4, qPrintable(problems.join("\n")));
  for (const char *file : {"f2l.json", "eocross.json", "broken.json"}) {
    QVERIFY2(std::ranges::any_of(
                 problems, [&](const QString &p) { return p.contains(file); }),
             file);
  }
  second.showStartupProblems();
  QCOMPARE(watcher.seen, QStringList{}); // not modal
  auto *list = second.findChild<QTextBrowser *>("startupProblems");
  QVERIFY(list);
  QVERIFY(list->window()->isVisible());
  QString shown = list->toPlainText();
  for (const QString &p : problems) {
    QVERIFY2(shown.contains(p), qPrintable(p));
  }
  QVERIFY(lastChild<QPushButton>(list->window(), [](QPushButton *b) {
    return b->text() == "Open data folder";
  }));
  list->window()->close();
  window_->activateWindow();
}

// The settings file is looked after as the data files are: lines that
// can't be read are named at start-up with the file kept, and a file that
// can't be written puts up the banner.
void GuiTest::settingsFileProblemsAreReported() {
  const QString ini = QSettings().fileName();
  const QString folder = QFileInfo(ini).absolutePath();
  QSettings().sync();
  QFile file(ini);
  QVERIFY(file.open(QIODevice::ReadOnly));
  const QByteArray was = file.readAll();
  file.close();
  QCOMPARE(initSettingsStorage(false), QString());
  const QString learnSet = QSettings().value("learn/set").toString();
  QVERIFY(!learnSet.isEmpty());

  const QByteArray broken = was + "\n[broken\nno equals sign here\n";
  QVERIFY(writeFile(ini, broken));
  const QString problem = initSettingsStorage(false);
  QVERIFY2(problem.contains(QFileInfo(ini).fileName()), qPrintable(problem));
  const QStringList kept = QDir(folder).entryList(
      {QFileInfo(ini).fileName() + ".unreadable-*"}, QDir::Files);
  QCOMPARE(kept.size(), 1);
  QVERIFY2(problem.contains(kept.front()), qPrintable(problem));
  QFile copy(QDir(folder).filePath(kept.front()));
  QVERIFY(copy.open(QIODevice::ReadOnly));
  QCOMPARE(copy.readAll(), broken);
  copy.close();
  QVERIFY(copy.remove());
  // What could be read still is.
  QCOMPARE(QSettings().value("learn/set").toString(), learnSet);
  QVERIFY(writeFile(ini, was));

#ifdef Q_OS_UNIX
  // A folder and a file that can't be written to (not so for root).
  const auto folderWas = QFile::permissions(folder);
  const auto fileWas = QFile::permissions(ini);
  QFile::setPermissions(ini, QFileDevice::ReadOwner);
  QFile::setPermissions(folder, QFileDevice::ReadOwner | QFileDevice::ExeOwner);
  QFile probe(QDir(folder).filePath("probe"));
  if (probe.open(QIODevice::WriteOnly)) {
    probe.close();
    probe.remove();
    QFile::setPermissions(folder, folderWas);
    QFile::setPermissions(ini, fileWas);
    QSKIP("the folder stays writable (running as root?)");
  }
  QWidget *banner = window_->findChild<QWidget *>("saveBanner");
  QVERIFY(banner);
  QVERIFY(!banner->isVisible());
  const QString exportTo = saved::exportFolder().get();
  saved::exportFolder().set(exportTo + "/elsewhere");
  const QString error = saved::settingsWriteError();
  window_->checkSettingsSaved();
  const bool shown = banner->isVisible();
  QFile::setPermissions(folder, folderWas);
  QFile::setPermissions(ini, fileWas);
  QVERIFY2(error.contains(QFileInfo(ini).fileName()), qPrintable(error));
  QVERIFY(shown);
  // Once it can be written, the change that was waiting is, and the
  // banner goes.
  window_->checkSettingsSaved();
  QVERIFY(!banner->isVisible());
  QVERIFY(file.open(QIODevice::ReadOnly));
  QVERIFY(file.readAll().contains("elsewhere"));
  file.close();
  saved::exportFolder().set(exportTo);
  QCOMPARE(saved::settingsWriteError(), QString());
#endif
}

// Untimed's hold of Space runs on the page's clock: it ticks only while
// Space is held, turns Ready after the hold time, and is let go of by a
// release too early, by Esc and by a popup taking the release.
void GuiTest::untimedSpaceHoldRunsOnThePageClock() {
  OPEN_PAGE(untimed, UntimedPage, Untimed);
  // Enter asks for the next scramble after a solve.
  QTest::keyClick(window_.get(), Qt::Key_Return);
  QVERIFY(waitForCase(untimed));
  auto hint = [untimed](const QString &text) {
    return lastChild<QLabel>(untimed, [&](QLabel *l) {
             return l->text() == text && l->isVisible();
           }) != nullptr;
  };
  const QString holding = "Keep holding Space…";
  const QString ready = "Release Space to start";
  QVERIFY(!untimed->ticking());

  // Let go too early: nothing starts, and the clock stops.
  QTest::keyPress(window_.get(), Qt::Key_Space);
  QVERIFY(untimed->isBusy());
  QVERIFY(untimed->ticking());
  QVERIFY(hint(holding));
  QTest::qWait(settings_.holdMs / 4);
  QVERIFY(hint(holding));
  QTest::keyRelease(window_.get(), Qt::Key_Space);
  QVERIFY(!untimed->isBusy());
  QVERIFY(!untimed->ticking());

  // Esc lets go of a hold.
  QTest::keyPress(window_.get(), Qt::Key_Space);
  QVERIFY(untimed->ticking());
  QTest::keyClick(window_.get(), Qt::Key_Escape);
  QVERIFY(!untimed->isBusy());
  QVERIFY(!untimed->ticking());
  QTest::keyRelease(window_.get(), Qt::Key_Space);
  QVERIFY(!untimed->isBusy());

  // Held long enough it is Ready; a popup then takes the release.
  QTest::keyPress(window_.get(), Qt::Key_Space);
  QTRY_VERIFY_WITH_TIMEOUT(hint(ready), settings_.holdMs + 1000);
  QVERIFY(untimed->ticking());
  QMenu menu;
  menu.addAction("Popup");
  menu.popup(window_->geometry().center());
  QTRY_VERIFY(QApplication::activePopupWidget());
  QTRY_VERIFY(!untimed->isBusy());
  QVERIFY(!untimed->ticking());
  menu.close();
  QTRY_VERIFY(!QApplication::activePopupWidget());
  QTest::keyRelease(window_.get(), Qt::Key_Space);
  QVERIFY(!untimed->isBusy());

  // A solve started runs without the clock; Esc calls it off.
  QVERIFY(holdSpaceUntilBusy(untimed));
  QVERIFY(!untimed->ticking());
  QTest::keyClick(window_.get(), Qt::Key_Escape);
  QVERIFY(!untimed->isBusy());
}

// Leaving the page calls a running solve off through the host (Drill) or
// silently (the practice Timed tabs); the window losing the keyboard lets
// go of a hold of Space.
void GuiTest::timedDriverLeavesAndLosesTheKeyboard() {
  struct Host : TimedHost {
    QStringList calls;
    void timedNext(bool) override {}
    void timedRetry() override {}
    void timedResetCube() override { calls << "reset"; }
    void timedRotate(Move) override {}
    void timedStarted(std::int64_t) override {}
    std::optional<DrillFlow::Turn> timedTurn(Move, std::int64_t) override {
      return DrillFlow::Turn::OffUdFace;
    }
    bool timedStepDone() override { return false; }
    void timedFinish(std::int64_t, DrillFlow::Result) override {}
    void timedPractise(bool) override {}
    void timedToggleWrong() override {}
    void timedDelete() override {}
    void timedFinishAnimations() override {}
    void timedShowKeys() override {}
    void timedSay(const QString &) override {}
    void timedCancelled(const QString &why) override {
      calls << "cancelled " + why;
    }
  } host;
  DrillSettings drill;
  TimeDisplay display;
  TimedDriver driver(host, drill);
  driver.setDisplay(&display);
  DrillFlow::Config config;
  config.virtualCube = true;
  config.tapToArm = true;
  driver.flow().setConfig(config);
  auto key = [](TrainKey k, bool press = true) {
    TrainKeyEvent e;
    e.key = k;
    e.press = press;
    return e;
  };
  auto faceTurn = [] {
    TrainKeyEvent e;
    e.move = Move{MoveType::R, 1};
    return e;
  };
  std::int64_t now = 1000;
  auto run = [&] {
    driver.flow().setUp(now);
    driver.key(key(TrainKey::Space), now, Scramble::Shown);
    driver.key(key(TrainKey::Space, false), now, Scramble::Shown);
    driver.key(faceTurn(), now += 100, Scramble::Shown);
    host.calls.clear();
    return driver.flow().phase() == DrillFlow::Phase::Running;
  };

  // Through the host: the cube set up again, and why.
  QVERIFY(run());
  QVERIFY(driver.leave(TimedDriver::OnLeave::Cancel, "left"));
  QCOMPARE(host.calls, QStringList({"reset", "cancelled left"}));
  QVERIFY(driver.flow().phase() == DrillFlow::Phase::Waiting);
  // Silently: nothing asked of the host.
  QVERIFY(run());
  QVERIFY(driver.leave(TimedDriver::OnLeave::Silently));
  QCOMPARE(host.calls, QStringList{});
  QVERIFY(driver.flow().phase() == DrillFlow::Phase::Waiting);
  // No solve running: nothing to call off.
  QVERIFY(!driver.leave(TimedDriver::OnLeave::Cancel, "left"));
  QCOMPARE(host.calls, QStringList{});

  // A hold of Space let go of when the window loses the keyboard.
  config.tapToArm = false;
  driver.flow().setConfig(config);
  driver.flow().setUp(now);
  driver.key(key(TrainKey::Space), now, Scramble::Shown);
  QVERIFY(driver.flow().holding());
  QVERIFY(driver.windowLost());
  QVERIFY(!driver.flow().holding());
  QVERIFY(!driver.windowLost());
  QCOMPARE(host.calls, QStringList{});
}

// Each page knows whether it is the one shown, as the window switches.
void GuiTest::onlyTheShownPageIsActive() {
  const std::array<ModePage *, AppMode::Count> pages = {
      page<LearnPage>(),   page<DrillPage>(),   page<LibraryPage>(),
      page<TimerPage>(),   page<UntimedPage>(), page<MoveCountPage>(),
      page<EoCrossPage>(), page<AlgLabPage>(),  page<F2LPage>(),
      page<TodayPage>()};
  for (AppMode::Id m : AppMode::sidebarOrder()) {
    ModePage *shown = pages[static_cast<std::size_t>(m)];
    QVERIFY2(switchTo(m, shown), qPrintable(AppMode::label(m)));
    for (ModePage *p : pages) {
      QCOMPARE(p->isActivePage(), p == shown);
    }
  }
  QVERIFY(switchTo(AppMode::Learn, pages[AppMode::Learn]));
}

void GuiTest::cleanupTestCase() {
  if (window_) {
    window_->close();
    // The window is destroyed as one that is shown and active, with the
    // focus in Library: the pages hear that the focus has gone, which must
    // be before the data they refer to goes (a sanitizer build sees it).
    auto *library = page<LibraryPage>();
    window_->show();
    window_->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(window_.get()));
    QVERIFY(switchTo(AppMode::Library, library));
    {
      AlgLibrary lib(QDir(dataDir_).filePath("algsets"), ":/algsets");
      lib.load();
      QVERIFY(lib.find("oll"));
      library->selectCase("oll",
                          qs(lib.find("oll")->groups.front().cases.front().id));
    }
    auto *list = library->findChild<AlgListWidget *>();
    QVERIFY(list);
    list->setFocus();
    QCOMPARE(QApplication::focusWidget(), list);
    window_.reset();
  }
  instance_.reset();
  QThreadPool::globalInstance()->waitForDone();
  finishBackgroundWrites();
}

int main(int argc, char **argv) {
  // Unbuffered, so that what was printed is seen even if the test dies.
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  std::setvbuf(stderr, nullptr, _IONBF, 0);
  // Before anything reads a path: the offscreen platform, and settings,
  // data and cache in a temporary folder. XDG_* folders must be absolute,
  // or Qt falls back to the user's own.
  QTemporaryDir root;
  if (!root.isValid()) {
    qFatal("no temporary folder");
  }
  tempRoot = &root;
  const QByteArray base = QDir(root.path()).absolutePath().toLocal8Bit();
  qputenv("QT_QPA_PLATFORM", "offscreen");
  qputenv("XDG_CONFIG_HOME", base + "/config");
  qputenv("XDG_DATA_HOME", base + "/data");
  qputenv("XDG_CACHE_HOME", base + "/cache");
  qputenv("XDG_STATE_HOME", base + "/state");
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope,
                     QString::fromLocal8Bit(base + "/config"));
#ifdef VCUBE_QT_PLUGIN_DIR
  // Where the platform plugins are when Qt's libraries were copied next
  // to the test (Windows).
  QCoreApplication::addLibraryPath(QStringLiteral(VCUBE_QT_PLUGIN_DIR));
#endif
#ifdef Q_OS_WIN
  // The offscreen platform looks for fonts next to Qt's libraries, where
  // Qt ships none; without any, text is measured far wider than it is
  // drawn and the layout checks fail. The system's fonts it is.
  if (qEnvironmentVariableIsEmpty("QT_QPA_FONTDIR")) {
    const QString windows = qEnvironmentVariable("WINDIR", "C:/Windows");
    qputenv("QT_QPA_FONTDIR", QDir(windows).filePath("Fonts").toLocal8Bit());
  }
#endif

  QApplication app(argc, argv);
  QApplication::setOrganizationName("v-cube");
  QApplication::setApplicationName("v-cube");
  GuiTest test;
  int result = QTest::qExec(&test, argc, argv);
  tempRoot = nullptr;
  return result;
}

#include "test_gui.moc"
