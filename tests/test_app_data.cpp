#include "io/app_data.hpp"
#include "io/backup.hpp"
#include "io/data_file.hpp"
#include "test_files.hpp"

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <utility>
#include <vector>

using namespace vcube;
using namespace vcube::testing;

TEST_CASE("the app data loads the practice files") {
  // The practice modes' files are read with the others, without a page:
  // a file that can't be read is reported with the rest, and the file of
  // the removed TSLE mode is left on disk, unread.
  QTemporaryDir dir;
  REQUIRE(dir.isValid());
  const QByteArray tsle = R"({"format": "v-cube.tsle", "version": 1})";
  writeText(dir.filePath("tsle.json"), tsle);
  writeText(dir.filePath("f2l.json"), "not json");
  AppData data(dir.path());
  const AppData::LoadReport report = data.load();
  CHECK(data.eoCross.data.cards.empty());
  REQUIRE(report.warnings.size() == 1);
  CHECK(report.warnings.front().contains("f2l.json"));
  CHECK(report.backupError.isEmpty());
  CHECK(readText(dir.filePath("tsle.json")) == tsle);
}

TEST_CASE("the app data splits F2L's history by EO") {
  QTemporaryDir dir;
  REQUIRE(dir.isValid());
  writeText(dir.filePath("f2l.json"),
            R"({"format": "v-cube.practice", "version": 1, "cards": {},
                "learn": {}, "notes": {},
                "timed": {"virtual/cfop": [{"timestamp": 7, "ms": 9000}],
                          "virtual/zz": [{"timestamp": 8, "ms": 8000}]}})");
  AppData data(dir.path());
  data.load();
  REQUIRE(data.f2lNoEo.data.timed.contains("virtual/cfop"));
  CHECK(data.f2lNoEo.data.timed.at("virtual/cfop").size() == 1);
  CHECK(!data.f2l.data.timed.contains("virtual/cfop"));
  CHECK(QFile::exists(dir.filePath("f2l-noeo.json")));
  CHECK(!readText(dir.filePath("f2l.json")).contains("cfop"));
  // Both stores' tries count as F2L activity.
  CHECK(activityEvents(data, 0).size() == 2);
  AppData again(dir.path());
  again.load();
  CHECK(again.f2lNoEo.data == data.f2lNoEo.data);
  CHECK(again.f2l.data == data.f2l.data);
}

TEST_CASE("an unreadable EO-off F2L file loses nothing in the split") {
  QTemporaryDir dir;
  REQUIRE(dir.isValid());
  writeText(dir.filePath("f2l.json"),
            R"({"format": "v-cube.practice", "version": 1, "cards": {},
                "learn": {}, "notes": {},
                "timed": {"virtual/cfop": [{"timestamp": 7, "ms": 9000}]}})");
  writeText(dir.filePath("f2l-noeo.json"), "not json");
  AppData data(dir.path());
  const AppData::LoadReport report = data.load();
  CHECK(report.warnings.size() == 1);
  // The tries are in the EO-off store, and the bad file is kept aside.
  CHECK(data.f2lNoEo.data.timed.at("virtual/cfop").size() == 1);
  CHECK(!data.f2lNoEo.setAsidePath().isEmpty());
  CHECK(readText(data.f2lNoEo.setAsidePath()) == "not json");
  CHECK(readText(dir.filePath("f2l-noeo.json")).contains("cfop"));
  CHECK(!readText(dir.filePath("f2l.json")).contains("cfop"));
}

TEST_CASE("a failed save of the EO-off F2L file keeps CFOP's history") {
  // f2l-noeo.json is from a newer version, so it isn't saved over: the
  // CFOP tries stay in f2l.json.
  QTemporaryDir dir;
  REQUIRE(dir.isValid());
  writeText(dir.filePath("f2l.json"),
            R"({"format": "v-cube.practice", "version": 1, "cards": {},
                "learn": {}, "notes": {},
                "timed": {"virtual/cfop": [{"timestamp": 7, "ms": 9000}]}})");
  const QByteArray newer = R"({"format": "v-cube.practice", "version": 99})";
  writeText(dir.filePath("f2l-noeo.json"), newer);
  AppData data(dir.path());
  const AppData::LoadReport report = data.load();
  CHECK(readText(dir.filePath("f2l-noeo.json")) == newer);
  CHECK(readText(dir.filePath("f2l.json")).contains("virtual/cfop"));
  CHECK(data.f2l.data.timed.contains("virtual/cfop")); // a later save too
  REQUIRE(report.warnings.size() == 2);
  CHECK(report.warnings.back().contains("f2l-noeo.json"));
}

TEST_CASE("the app data backs up the files before it reads them") {
  QTemporaryDir dir;
  REQUIRE(dir.isValid());
  writeText(dir.filePath("sessions.json"), "not json");
  writeText(dir.filePath("untimed.json.aBcDeF"), "partial");
  AppData data(dir.path());
  const AppData::LoadReport report = data.load();
  CHECK(report.backupError.isEmpty());
  // Today's copy has the file as it was, before it was set aside, and not
  // the save temporary, which was moved out of the way first.
  QDir today(QDir(data.backupsDir())
                 .filePath(QDate::currentDate().toString(Qt::ISODate)));
  CHECK(readText(today.filePath("sessions.json")) == "not json");
  CHECK_FALSE(QFile::exists(today.filePath("untimed.json.aBcDeF")));
  CHECK_FALSE(QFile::exists(dir.filePath("untimed.json.aBcDeF")));
  REQUIRE(report.warnings.size() == 1);
  CHECK(report.warnings.front().contains("timer sessions"));
  CHECK(report.warnings.front().contains(
      QDir::toNativeSeparators(data.sessions.setAsidePath())));
}

namespace {

// The write reports made while it lives, under an application of its own
// (the reports go through the application's event queue).
struct ReportLog {
  int argc = 1;
  char name[8] = "test";
  char *argv[2] = {name, nullptr};
  QCoreApplication app{argc, argv};
  std::vector<std::pair<QString, QString>> reports;

  ReportLog() {
    setWriteReporter([this](const QString &path, const QString &error) {
      reports.emplace_back(path, error);
    });
  }
  ~ReportLog() {
    finishBackgroundWrites();
    setWriteReporter({});
  }
  void takeQueued() {
    finishBackgroundWrites();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
  }
};

} // namespace

TEST_CASE("a new day's backup is made after the writes waiting") {
  ReportLog log;
  QTemporaryDir dir;
  REQUIRE(dir.isValid());
  AppData data(dir.path());
  // A write still waiting goes into the copy.
  const QString file = dir.filePath("sessions.json");
  writeInBackground(file, [file](QString *) {
    QFile f(file); // no checks off the test's thread
    return f.open(QIODevice::WriteOnly) && f.write("s1") == 2;
  });
  REQUIRE(data.backUpIfNewDay());
  CHECK_FALSE(data.backUpIfNewDay()); // made once a day
  log.takeQueued();
  QDir today(QDir(data.backupsDir())
                 .filePath(QDate::currentDate().toString(Qt::ISODate)));
  CHECK(readText(today.filePath("sessions.json")) == "s1");
  REQUIRE(log.reports.size() == 2);
  CHECK(log.reports[1].first == data.backupsDir());
  CHECK(log.reports[1].second.isEmpty());
}

TEST_CASE("a new day's backup that fails is reported for the backups folder") {
  ReportLog log;
  QTemporaryDir dir;
  REQUIRE(dir.isValid());
  AppData data(dir.path());
  // A file where the backups folder would be.
  writeText(data.backupsDir(), "in the way");
  REQUIRE(data.backUpIfNewDay());
  log.takeQueued();
  REQUIRE(log.reports.size() == 1);
  CHECK(log.reports[0].first == data.backupsDir());
  CHECK(log.reports[0].second.startsWith("Today's backup failed"));
}
