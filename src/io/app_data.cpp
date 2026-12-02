#include "io/app_data.hpp"

#include "io/backup.hpp"
#include "io/data_file.hpp"

#include <QCoreApplication>
#include <QDate>
#include <QDir>
#include <QSettings>

namespace vcube {

namespace {

// Dated copies of the data files kept in the backups folder.
constexpr int kBackupDays = 14;

QString tr(const char *text) {
  return QCoreApplication::translate("vcube::AppData", text);
}

// Makes today's backup. false, with why in `error`, when it fails.
bool backUp(const QString &dataDir, const QString &settingsFile,
            const QDate &today, QString *error) {
  QString why;
  if (makeDailyBackup(dataDir, settingsFile, today, kBackupDays, &why)) {
    return true;
  }
  *error = tr("Today's backup failed: %1").arg(why);
  return false;
}

// An unreadable file is kept, under another name if it could be moved.
QString kept(const QString &path) {
  return path.isEmpty()
             ? tr("It is left where it is, and nothing will be saved over it.")
             : tr("It was kept as %1.").arg(QDir::toNativeSeparators(path));
}

// Reads `store`. A file that can't be read is told in `warnings` with
// `message`, whose %1 is the reason, and what became of the file.
void loadStore(FileStore &store, const QString &message,
               QStringList &warnings) {
  QString error;
  if (!store.load(&error)) {
    warnings << message.arg(error) + " " + kept(store.setAsidePath());
  }
}

// Reads a practice mode's file, `name` in the data folder. What the mode
// kept before it had its tabs is dropped first.
void loadPractice(PracticeStore &store, const QString &name,
                  QStringList &warnings) {
  removeOldPracticeFile(store.path());
  loadStore(store,
            tr("Could not read %1 (%2), so the mode starts afresh.").arg(name),
            warnings);
}

} // namespace

AppData::AppData(QString dataDir)
    : library(QDir(dataDir).filePath("algsets"), ":/algsets"),
      sessions(QDir(dataDir).filePath("sessions.json")),
      untimed(QDir(dataDir).filePath("untimed.json"), SolveLog::Untimed),
      moveCounts(QDir(dataDir).filePath("movecounts.json")),
      lab(QDir(dataDir).filePath("alglab.json")),
      eoCross(QDir(dataDir).filePath("eocross.json")),
      f2l(QDir(dataDir).filePath("f2l.json")),
      f2lNoEo(QDir(dataDir).filePath("f2l-noeo.json")),
      dataDir_(std::move(dataDir)) {}

QString AppData::backupsDir() const {
  return QDir(dataDir_).filePath(kBackupsFolder);
}

bool AppData::backUpIfNewDay() {
  QDate today = QDate::currentDate();
  if (today == lastBackup_) {
    return false;
  }
  lastBackup_ = today;
  // Queued behind the writes waiting, so that the copy has them, and
  // reported as they are: under the backups folder.
  writeInBackground(backupsDir(),
                    [dataDir = dataDir_, settingsFile = QSettings().fileName(),
                     today](QString *error) {
                      return backUp(dataDir, settingsFile, today, error);
                    });
  return true;
}

AppData::LoadReport AppData::load() {
  LoadReport report;
  // Left by saves cut short (a crash): out of the way before the backup.
  moveSaveTemporaries(dataDir_, QDateTime::currentDateTime());
  lastBackup_ = QDate::currentDate();
  backUp(dataDir_, QSettings().fileName(), lastBackup_, &report.backupError);
  library.load();
  loadStore(sessions,
            tr("Could not read your timer sessions (%1), so the timer starts "
               "with an empty session."),
            report.warnings);
  loadStore(untimed,
            tr("Could not read your untimed solves (%1), so Untimed starts "
               "with an empty session."),
            report.warnings);
  loadStore(moveCounts,
            tr("Could not read your move counts (%1), so Move Count starts "
               "with the default sessions."),
            report.warnings);
  loadStore(lab,
            tr("Could not read your Alg Lab data (%1), so Alg Lab starts "
               "afresh."),
            report.warnings);
  loadPractice(eoCross, "eocross.json", report.warnings);
  loadPractice(f2l, "f2l.json", report.warnings);
  loadPractice(f2lNoEo, "f2l-noeo.json", report.warnings);
  // What F2L kept before it had the EO setting: CFOP's tries go to the
  // EO-off file, which is saved first so that an interruption between the
  // saves duplicates nothing that splitF2LByEo() doesn't undo, and loses
  // nothing. (A file that couldn't be read was set aside, or isn't saved
  // over.) If the EO-off file can't be saved, both are left as they were,
  // to be split at the next start.
  const PracticeData eoBefore = f2l.data, noEoBefore = f2lNoEo.data;
  splitF2LByEo(f2l.data, f2lNoEo.data);
  if (f2lNoEo.data != noEoBefore) {
    QString error;
    if (!f2lNoEo.save(&error)) {
      report.warnings << tr("Could not save f2l-noeo.json (%1), so CFOP's F2L "
                            "history stays in f2l.json for now.")
                             .arg(error);
      f2l.data = eoBefore;
      f2lNoEo.data = noEoBefore;
      return report;
    }
  }
  if (f2l.data != eoBefore) {
    f2l.save();
  }
  return report;
}

std::vector<ActivityEvent> activityEvents(const AppData &data,
                                          std::int64_t since) {
  std::vector<ActivityEvent> out;
  auto add = [&](int mode, std::int64_t t, std::int64_t ms) {
    if (t >= since) {
      out.push_back({mode, t, ms});
    }
  };
  for (const AlgSet &set : data.library.sets()) {
    for (const auto &[id, p] : data.library.progress(set.id)) {
      for (const Attempt &a : p.attempts) {
        bool learn = a.mode == AttemptMode::Learn;
        add(learn ? ActivityMode::Learn : ActivityMode::Drill, a.timestamp,
            learn ? 0 : a.timeMs);
      }
    }
  }
  for (const Session &s : data.sessions.sessions()) {
    for (const Solve &solve : s.solves) {
      add(ActivityMode::Timed, solve.timestamp, solve.timeMs);
    }
  }
  for (const auto &[store, mode] :
       {std::pair{&data.untimed, int(ActivityMode::Untimed)},
        std::pair{&data.moveCounts, int(ActivityMode::MoveCount)}}) {
    for (const MoveCountSession &s : store->sessions()) {
      for (const MoveCountAttempt &a : s.attempts) {
        add(mode, a.timestamp, 0);
      }
    }
  }
  for (const LabAttempt &a : data.lab.attempts()) {
    add(ActivityMode::AlgLab, a.timestamp, a.timeMs);
  }
  // The practice modes: every card's try and every solve kept.
  for (const auto &[practised, mode] :
       {std::pair{&data.eoCross.data, int(ActivityMode::EoCross)},
        std::pair{&data.f2l.data, int(ActivityMode::F2L)},
        std::pair{&data.f2lNoEo.data, int(ActivityMode::F2L)}}) {
    const PracticeData &kept = *practised;
    for (const auto &[id, p] : kept.cards) {
      for (const Attempt &a : p.attempts) {
        add(mode, a.timestamp, 0);
      }
    }
    for (const PracticeTries *tries :
         {&kept.learn, &kept.inspection, &kept.timed}) {
      for (const auto &[key, list] : *tries) {
        for (const PracticeTry &t : list) {
          add(mode, t.timestamp, t.ms + t.inspectMs);
        }
      }
    }
  }
  return out;
}

} // namespace vcube
