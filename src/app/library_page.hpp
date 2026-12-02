#pragma once

#include "io/alglab_store.hpp"

#include "app/app_settings.hpp"
#include "app/cube_painter.hpp"
#include "app/library_editor.hpp"
#include "app/mode_page.hpp"
#include "app/mode_table.hpp"
#include "io/library.hpp"
#include "train/case_logic.hpp"

#include <QList>
#include <QTreeWidget>
#include <QVariantMap>

#include <map>
#include <optional>
#include <string>
#include <vector>

class QAction;
class QFormLayout;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QMenu;
class QTreeWidgetItem;
class QUndoStack;

namespace vcube {

class GripView;

// The alg list of a case: algs in order (the first passing one is the main
// alg) with each one's check result; reordered by drag and drop.
class AlgListWidget : public QTreeWidget {
  Q_OBJECT
public:
  explicit AlgListWidget(QWidget *parent = nullptr);

signals:
  void reordered();

protected:
  void dropEvent(QDropEvent *event) override;
};

// The case tree of a set: groups and their cases, several of which can be
// selected and dragged to another place or group. The page moves them.
class CaseTreeWidget : public QTreeWidget {
  Q_OBJECT
public:
  explicit CaseTreeWidget(QWidget *parent = nullptr);

  // Where beside an item a drop lands (a drop indicator position); a drop
  // on it, or past the items, is neither.
  enum Drop : int { DropAbove = AboveItem, DropBelow = BelowItem };

signals:
  // The selected items were dropped on `target` (nullptr: below the last
  // item) at `position` (see Drop).
  void dropped(QTreeWidgetItem *target, int position);

protected:
  void dropEvent(QDropEvent *event) override;
};

class CaseFilter;

// Browse and edit alg sets: the set list, each set's case tree, and the
// selected case with its algs. Set properties and step settings live in a
// dialog; set and case actions in the Set and Cases menus of the menu bar
// (shown while the page is) and in context menus. Every change is saved
// at once and can be undone.
class LibraryPage : public ModePage {
  Q_OBJECT
public:
  // `lab` is Alg Lab's file, for its times beside each alg.
  LibraryPage(AppSettings &settings, AlgLibrary &library,
              const AlgLabStore &lab, QWidget *parent = nullptr);

  void selectCase(const QString &setId, const QString &caseId);
  // The case picture's facelets as drawn (for tests): the case as the
  // selected alg sees it.
  const FaceletCube &pictureShown() const { return pictureShown_; }
  // The line under the picture (for tests).
  QString caseSummaryText() const;
  // Undoes the last change, as Edit > Undo does; false if there is none.
  bool undoLast();
  // Sets a case's algs for another mode (Alg Lab), as one undoable edit
  // named `text`, the case selected; false if it couldn't be saved.
  bool setCaseAlgs(const QString &setId, const QString &caseId,
                   std::vector<std::string> algs, const QString &text);
  SettingsParts settingsUsed() const override {
    return SettingsPart::Cube | SettingsPart::Neutrality;
  }
  void applySettings() override;
  void importSetFile();
  void exportSetFile();
  // Selects the set and opens Paste algs for it (from another mode's
  // empty state).
  void pasteAlgsInto(const QString &setId);
  void activated() override;
  void deactivated() override;

  // The Set and Cases menus, and Undo and Redo for the Edit menu.
  QList<QMenu *> pageMenus() const override;
  QList<QAction *> editActions() const override;

signals:
  // The library changed: `setId` names the set whose contents changed, or
  // is empty when sets were added, removed or renamed.
  void setsChanged(const QString &setId);
  // "Open in Alg Lab" on a case's alg.
  void algLabRequested(const QString &setId, const QString &caseId);
  // Show the case in Learn or Drill (an AppMode).
  void practiceRequested(AppMode::Id mode, const QString &setId,
                         const QString &caseId);

private:
  using Edit = LibraryEditor::Edit;

  AppSettings &settings_;
  AlgLibrary &library_;
  const AlgLabStore &lab_;
  QUndoStack *undo_;
  // The selected set and case, the edits and the checks of each set.
  LibraryEditor editor_;
  std::string caseTreeSet_; // the set the case tree was last built for
  bool loading_ = false;
  // Pasted algs that weren't filed, offered again by the next paste.
  std::map<std::string, QString> pasteLeftOver_;

  QListWidget *setList_;
  CaseFilter *caseFilter_;
  CaseTreeWidget *caseTree_ = nullptr;
  QGroupBox *caseBox_;
  QLabel *caseEmpty_;    // shown instead of the editor with no case
  QWidget *caseContent_; // the editor
  QLineEdit *caseNameEdit_;
  QLabel *caseDiagram_;
  FaceletCube pictureShown_;
  QLabel *caseGroup_;
  QLabel *caseAlgCount_;
  QLabel *caseProgress_;
  QLabel *caseHistory_;
  QLabel *caseSummary_;
  AlgListWidget *algList_ = nullptr;
  QLineEdit *newAlgEdit_;
  QLabel *gripTitle_;
  GripView *grips_;

  QMenu *setMenu_;
  QMenu *caseMenu_;
  QMenu *restoreSetMenu_;
  QMenu *moveToMenu_;
  QAction *undoAction_;
  QAction *redoAction_;
  QAction *editSeparator_;
  QAction *newSetAction_;
  QAction *duplicateSetAction_;
  QAction *deleteSetAction_;
  QAction *propertiesAction_;
  QAction *checkAction_;
  QAction *restoreCasesAction_;
  QAction *newGroupAction_;
  QAction *newCaseAction_;
  QAction *pasteAction_;
  QAction *renameAction_;
  QAction *deleteAction_;
  QAction *moveUpAction_;
  QAction *moveDownAction_;

  AlgSet *set() { return editor_.set(); }
  const AlgSet *set() const { return editor_.set(); }
  AlgCase *currentCase() { return editor_.currentCase(); }
  const AlgCase *currentCase() const { return editor_.currentCase(); }

  // The one way the page catches up with a change of the library, from an
  // edit, an undo or a redo.
  void refresh(const LibraryEditor::Change &change);

  void buildActions();
  // Shows the actions of the Set or Cases menu as a context menu at `at`.
  void execContextMenu(const QMenu &from, const QPoint &at);

  void updateActions();
  void fillRestoreSetMenu();
  void fillMoveToMenu();
  void refreshSetList();
  void buildCaseTree();
  void fillCaseItem(QTreeWidgetItem *item, const AlgSet &s, const CaseGroup &g,
                    const AlgCase &c);
  void fillGroupItem(QTreeWidgetItem *item, const CaseGroup &g);
  void loadCase();
  // The current set's progress on a case; null if it has none.
  const CaseProgress *progressOf(const std::string &caseId) const;
  // The case's Learn card and drill statistics, for the History tab.
  QString historyHtml(const AlgCase &c) const;
  void refreshAlgList();
  // The case as the selected alg sees it, worked out once for each case and
  // selection (see LibraryEditor::analysisOf).
  const CaseAnalysis *selectedAnalysis(const AlgCase &c);
  void refreshChecks(); // each alg's check text, from the selected alg
  void updatePicture(const AlgCase &c);
  void updateSummary(const AlgCase &c);
  void selectionChanged(); // another alg was selected
  void updateGrips();
  // Stores `texts` as the algs of a case of the current set, which need
  // not be the one shown.
  void storeAlgTexts(const QString &text, const std::string &caseId,
                     const QStringList &texts, std::optional<int> edited);
  // An alg edited in place in the list, for the case that was shown then.
  void storeAlgEdit(const std::string &setId, const std::string &caseId,
                    const QStringList &texts, int row);
  // The alg list's texts, as they stand.
  QStringList algTexts() const;
  void showAlgMenu(const QPoint &pos);

  // The selected cases in set order, and the selected groups (by index)
  // when no case is selected.
  std::vector<std::string> selectedCases() const;
  std::vector<std::size_t> selectedGroups() const;
  // The group of the current item, if any.
  std::optional<std::size_t> currentGroup() const;
  void selectItems(const std::vector<std::string> &cases,
                   const std::vector<std::size_t> &groups);

  void newSet();
  void duplicateSet();
  void deleteSet();
  void restoreSet();
  void restoreBuiltinSet(const std::string &id);
  void editProperties();
  void checkAlgs();
  void newGroup();
  void renameSelected();
  void deleteSelected();
  void moveSelected(int direction);
  void moveCasesTo(std::size_t group);
  void dropOnTree(QTreeWidgetItem *target, int position);
  void newCaseFromAlg();
  void pasteAlgs();
  void addAlg();
  void respellAlg(int row);
  void removeAlg(int row);
  void moveAlg(int row, int direction);
  void makeMain(int row);
  void warnIfFailing(std::size_t index);

  CubeLook look() const;
};

} // namespace vcube
