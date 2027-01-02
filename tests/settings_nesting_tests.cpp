// SETTINGS-LIMIT: how deep the contents of a settings file may be nested. What is deeper isn't used, wherever it comes from, and stays as
// it is. What the app itself writes is far from the limit.
#include "glancelot/display_manager.hpp"
#include "glancelot/monitor_customization.hpp"
#include "glancelot/pane_layout.hpp"
#include "glancelot/settings_file.hpp"
#include "glancelot/settings_recovery.hpp"
#include "settings_nesting.hpp"
#include "settings_transaction.hpp"
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>
#include <algorithm>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#endif

using namespace glancelot;
using glancelot::settings_detail::kMostLevels;

namespace {
constexpr int kWait = 15000;
constexpr qint64 kSoon = 10000;     // milliseconds
constexpr qint64 kLittle = 150;     // MB more than at the start
constexpr int kManyLevels = 1000;   // Qt's reader takes up to 1024
constexpr int kManyNumbers = 100000;

QByteArray bytesOf(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
bool write(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
// Lists in each other, with numbers in the innermost one.
QByteArray lists(int levels, int numbers = 1) {
    QByteArray inside = QByteArray("0,").repeated(numbers);
    inside.chop(1);
    return QByteArray(levels, '[') + inside + QByteArray(levels, ']');
}
// A whole file with so many levels: the outermost object, the presets, and the lists of one preset.
QByteArray file(int levels, int numbers = 1, int schema = 1) {
    return "{\"schema\":" + QByteArray::number(schema) + ",\"wheel\":\"pan\",\"layoutPresets\":{\"Trip\":" + lists(levels - 2, numbers) + "}}";
}
int levelsOf(const QJsonValue& value) {
    int inside = 0;
    if (value.isObject()) { const auto object = value.toObject(); for (const auto& one : object) inside = std::max(inside, levelsOf(one)); }
    else if (value.isArray()) { const auto array = value.toArray(); for (const auto& one : array) inside = std::max(inside, levelsOf(one)); }
    else return 0;
    return inside + 1;
}
// The most memory that this process has had so far, in MB. 0: the system doesn't say.
qint64 mostMemory() {
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS counters{};
    return GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)) ? qint64(counters.PeakPagefileUsage / (1024 * 1024)) : 0;
#else
    const auto lines = bytesOf("/proc/self/status").split('\n');
    for (const auto& line : lines) if (line.startsWith("VmHWM:")) return line.mid(6).simplified().split(' ').first().toLongLong() / 1024;
    return 0;
#endif
}
// How many bytes this process has read from files so far. -1: the system doesn't say.
qint64 bytesRead() {
#ifdef Q_OS_WIN
    IO_COUNTERS counters{};
    return GetProcessIoCounters(GetCurrentProcess(), &counters) ? qint64(counters.ReadTransferCount) : -1;
#else
    const auto lines = bytesOf("/proc/self/io").split('\n');
    for (const auto& line : lines) if (line.startsWith("rchar:")) return line.mid(6).trimmed().toLongLong();
    return -1;
#endif
}
// A settings folder of its own, and what is in it.
struct Config {
    QTemporaryDir dir;
    QString path{dir.filePath("settings.json")};
    Config() { qputenv("GLANCELOT_CONFIG_DIR", dir.path().toUtf8()); }
    QMap<QString, QByteArray> contents() const {
        QMap<QString, QByteArray> found;
        const auto names = QDir(dir.path()).entryList(QDir::Files | QDir::Hidden);
        for (const auto& name : names) if (!name.endsWith(".lock")) found[name] = bytesOf(dir.filePath(name));
        return found;
    }
};
}

class SettingsNestingTests final : public QObject {
    Q_OBJECT
    qint64 memoryAtStart{};
    QElapsedTimer clock;
    // Saying no takes little time and room.
    void cheap() {
        QVERIFY2(clock.elapsed() < kSoon, qPrintable(QString::number(clock.elapsed()) + " ms"));
        const qint64 more = mostMemory() - memoryAtStart;
        QVERIFY2(more < kLittle, qPrintable(QString::number(more) + " MB"));
    }
    static void files() {
        QTest::addColumn<QByteArray>("bytes");
        QTest::newRow("one level too many") << file(kMostLevels + 1);
        QTest::newRow("many levels") << file(kManyLevels, kManyNumbers);
    }
private slots:
    void initTestCase() {
        memoryAtStart = mostMemory();
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
        QVERIFY(memoryAtStart > 0);
#endif
    }
    void init() { clock.start(); }
    void cleanup() { qunsetenv("GLANCELOT_CONFIG_DIR"); }

    void theyAreCounted_data() {
        QTest::addColumn<QByteArray>("json"); QTest::addColumn<bool>("tooDeep");
        QTest::newRow("as many as allowed") << lists(kMostLevels) << false;
        QTest::newRow("one more") << lists(kMostLevels + 1) << true;
        QTest::newRow("lists and objects") << QByteArray("[{\"a\":").repeated(kMostLevels / 2) + "[]" + QByteArray("}]").repeated(kMostLevels / 2) << true;
        QTest::newRow("beside each other") << "[" + QByteArray("[[]],").repeated(100) + "0]" << false;
        QTest::newRow("in a name") << "{\"" + QByteArray(100, '[') + "\":\"" + QByteArray(100, '{') + "\"}" << false;
        QTest::newRow("after a quotation mark in a text") << "{\"a\":\"\\\"" + QByteArray(100, '[') + "\"}" << false;
        QTest::newRow("after a text that ends with a backslash") << "{\"a\\\\\":" + lists(kMostLevels) + "}" << true;
    }
    void theyAreCounted() {
        QFETCH(QByteArray, json); QFETCH(bool, tooDeep);
        QVERIFY(!QJsonDocument::fromJson(json).isNull());
        QCOMPARE(settings_detail::nestedTooDeeply(json), tooDeep);
    }

    void anImportIsRefused_data() { files(); }
    void anImportIsRefused() {
        QFETCH(QByteArray, bytes);
        QVERIFY(!QJsonDocument::fromJson(bytes).isNull()); // it isn't refused as damaged
        const Config config; QVERIFY(write(config.path, "{\"schema\":1,\"wheel\":\"zoom\"}"));
        const auto before = config.contents();
        QTemporaryDir other; QVERIFY(write(other.filePath("import.json"), bytes));
        QString error;
        QVERIFY(!importSettings(other.filePath("import.json"), &error));
        QCOMPARE(error, QString("Import file is nested too deeply to be used."));
        QCOMPARE(config.contents(), before);
        cheap();
    }
    void asManyAsAllowedAreImportedAndReadAgain() {
        const Config config; QVERIFY(write(config.path, "{\"schema\":1,\"wheel\":\"zoom\",\"note\":\"" + QByteArray(100, '[') + "\"}"));
        QTemporaryDir other; QVERIFY(write(other.filePath("import.json"), file(kMostLevels)));
        QString error;
        QVERIFY2(importSettings(other.filePath("import.json"), &error), qPrintable(error));
        QJsonObject settings;
        QVERIFY(readSettings(settings).ok());
        QCOMPARE(levelsOf(settings), kMostLevels);
        QCOMPARE(settings.value("wheel").toString(), QString("pan"));
        QCOMPARE(settings.value("note").toString(), QString(100, '['));
        QCOMPARE(settings.value("layoutPresets"), QJsonDocument::fromJson(file(kMostLevels)).object().value("layoutPresets"));
    }

    // The app's own file: nothing in it is used, and no byte in the folder changes, by an ordinary change, a checkpoint or an export.
    void theOwnFileStaysAsItIs_data() { files(); }
    void theOwnFileStaysAsItIs() {
        using namespace recovery;
        QFETCH(QByteArray, bytes);
        const Config config; QVERIFY(write(config.path, bytes)); QVERIFY(write(config.path + ".bak", "{\"schema\":1,\"wheel\":\"zoom\"}"));
        const auto before = config.contents();
        QJsonObject settings;
        QCOMPARE(int(readSettings(settings).code), int(SettingsStatus::Unsupported)); QVERIFY(settings.isEmpty());
        QCOMPARE(int(updateSettings([](QJsonObject& root) { root["wheel"] = "navigate"; }).code), int(SettingsStatus::Unsupported));
        QTemporaryDir other; QVERIFY(!exportSettings(other.filePath("export.json"))); QVERIFY(!QFile::exists(other.filePath("export.json")));
        const auto raw = readRaw({config.dir.path(), {}});
        QCOMPARE(int(raw.status.code), int(Code::Ok)); QVERIFY(raw.snapshot);
        QCOMPARE(int(raw.snapshot->primary.kind), int(ParseKind::Unsupported)); QCOMPARE(raw.snapshot->primary.bytes, bytes);
        settings_detail::Request request; request.context.directory = config.dir.path();
        const auto checkpoint = settings_detail::transact(request, [](const settings_detail::View& view) {
            auto root = view.base; root["recovery"] = QJsonObject{{"version", 1}};
            return settings_detail::Edit{Code::Committed, root};
        });
        QCOMPARE(int(checkpoint.status.code), int(Code::Unsupported));
        QCOMPARE(config.contents(), before);
        cheap();
        // --reset-settings helps, as with every other file that can't be used.
        QString aside;
        QVERIFY(resetSettings(&aside)); QCOMPARE(bytesOf(aside), bytes);
        QVERIFY(readSettings(settings).ok());
    }
    // A file that can't be opened for a moment is read again after a pause, up to eight times. This one stays as it is, so one look is enough.
    void theOwnFileIsReadOnce() {
#if !defined(Q_OS_WIN) && !defined(Q_OS_LINUX)
        QSKIP("Only Linux and Windows say how much a program has read.");
#endif
        const QByteArray bytes = file(kManyLevels, kManyNumbers);
        const Config config; QVERIFY(write(config.path, bytes));
        const qint64 before = bytesRead(); QVERIFY(before >= 0);
        QJsonObject settings; const auto status = readSettings(settings);
        const qint64 read = bytesRead() - before;
        QVERIFY2(read >= bytes.size() && read < 2 * bytes.size(), qPrintable(QString("%1 of %2 bytes").arg(read).arg(bytes.size())));
        QCOMPARE(int(status.code), int(SettingsStatus::Unsupported));
    }
    // The last good copy isn't good either, so a damaged file isn't replaced by it.
    void theLastGoodCopyIsNotUsed_data() { files(); }
    void theLastGoodCopyIsNotUsed() {
        QFETCH(QByteArray, bytes);
        const Config config; QVERIFY(write(config.path, "damaged")); QVERIFY(write(config.path + ".bak", bytes));
        const auto before = config.contents();
        QJsonObject settings;
        QCOMPARE(int(readSettings(settings).code), int(SettingsStatus::Corrupt)); QVERIFY(settings.isEmpty());
        QCOMPARE(int(updateSettings([](QJsonObject& root) { root["wheel"] = "navigate"; }).code), int(SettingsStatus::Corrupt));
        QCOMPARE(config.contents(), before);
        cheap();
    }
    void aNewerVersionsFileIsStillThat() {
        const Config config; QVERIFY(write(config.path, file(kMostLevels + 1, 1, 2)));
        const auto before = config.contents();
        QJsonObject settings;
        QCOMPARE(int(readSettings(settings).code), int(SettingsStatus::Unsupported));
        QCOMPARE(int(updateSettings([](QJsonObject& root) { root["wheel"] = "navigate"; }).code), int(SettingsStatus::Unsupported));
        QCOMPARE(config.contents(), before);
    }
    void aBackupIsNotRestored_data() { files(); }
    void aBackupIsNotRestored() {
        using namespace recovery;
        QFETCH(QByteArray, bytes);
        QTemporaryDir here, source, packages; QVERIFY(here.isValid() && source.isValid() && packages.isValid());
        QVERIFY(write(here.filePath("settings.json"), "{\"schema\":1}")); QVERIFY(write(source.filePath("settings.json"), bytes));
        const auto captured = captureBackup({source.path(), {}}, packages.filePath("package"));
        QCOMPARE(int(captured.status.code), int(Code::Ok));
        QCOMPARE(bytesOf(packages.filePath("package/settings.json")), bytes); // kept as it is
        const auto offered = preview({here.path(), {}}, captured.destination);
        QCOMPARE(int(offered.status.code), int(Code::Unsupported)); QVERIFY(!offered.plan.applicable());
        QCOMPARE(bytesOf(here.filePath("settings.json")), QByteArray("{\"schema\":1}"));
        cheap();
    }

    // Whatever a change adds, the file can be read again afterwards.
    void whatCouldNotBeReadAgainIsNotWritten_data() {
        QTest::addColumn<QByteArray>("added");
        QTest::newRow("one level too many") << lists(kMostLevels);
        QTest::newRow("many levels") << lists(kManyLevels, kManyNumbers);
        QTest::newRow("too large") << lists(1, 600000);
        QTest::newRow("too large once it is indented") << lists(1, 200000);
    }
    void whatCouldNotBeReadAgainIsNotWritten() {
        QFETCH(QByteArray, added);
        const QJsonValue value(QJsonDocument::fromJson(added).array()); QVERIFY(!value.toArray().isEmpty());
        const Config config; QVERIFY(write(config.path, "{\"schema\":1,\"wheel\":\"zoom\"}"));
        const auto before = config.contents();
        QCOMPARE(int(updateSettings([&](QJsonObject& root) { root["added"] = value; }).code), int(SettingsStatus::WriteFailed));
        QCOMPARE(config.contents(), before);
        cheap();
    }

    void theDeepestThatTheAppWritesIsReadAgain() {
        const Config config;
        {
            DisplayManager displays; PaneLayout panes; panes.setSlot(1);
            MonitorCustomization monitor(&displays, &panes); monitor.setSlot(1);
            QVERIFY2(monitor.savePreset({}, "Trip", "workspace"), qPrintable(monitor.feedback()));
            QTRY_VERIFY_WITH_TIMEOUT(!monitor.saving() && monitor.presets().size() == 1, kWait);
        }
        QJsonObject settings;
        QVERIFY(readSettings(settings).ok());
        QCOMPARE(levelsOf(settings), 10); // src/app/settings_nesting.hpp names them
        QVERIFY(levelsOf(settings) * 2 < kMostLevels);
        DisplayManager displays; PaneLayout panes; panes.setSlot(1);
        MonitorCustomization monitor(&displays, &panes); monitor.setSlot(1);
        QCOMPARE(monitor.presets().size(), 1); QCOMPARE(monitor.presets().first().toMap().value("name").toString(), QString("Trip"));
    }
};

QTEST_MAIN(SettingsNestingTests)
#include "settings_nesting_tests.moc"
