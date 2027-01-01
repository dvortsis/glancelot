// FILE-SAFETY-02: a settings file that is exported or imported carries the preferences and nothing else. src/app/settings_keys.hpp lists
// what is one, and no setting may be missing there.
#include "glancelot/settings_file.hpp"
#include "glancelot/viewer_controller.hpp"
#include "glancelot/window_slot.hpp"
#include "file_lock.hpp"
#include "settings_keys.hpp"
#include "settings_policy.hpp"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

using namespace glancelot;

namespace {
constexpr int kWait = 15000;
QByteArray bytesOf(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
QJsonObject read(const QString& path) { return QJsonDocument::fromJson(bytesOf(path)).object(); }
bool write(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
bool write(const QString& path, const QJsonObject& root) { return write(path, QJsonDocument(root).toJson()); }
// A settings folder of its own. What reads or writes the settings finds them here until the next one is made.
struct Config {
    QTemporaryDir dir;
    QString file{dir.filePath("settings.json")};
    Config() { use(); }
    void use() const { qputenv("GLANCELOT_CONFIG_DIR", dir.path().toUtf8()); }
    QJsonObject root() const { return read(file); }
    QJsonObject record(int slot) const { return root().value("recovery").toObject().value("windows").toObject().value(QString::number(slot)).toObject(); }
    QString folder(int slot) const { return QDir::fromNativeSeparators(root().value("windows").toObject().value(QString::number(slot)).toObject().value("folder").toString()); }
};
quint64 sequence(const QJsonObject& record) { return record.value("sequence").toString().toULongLong(); }
struct Window {
    WindowSlot slot;
    ViewerController viewer;
    explicit Window(const Config& config) : slot(config.dir.path()) { viewer.setWindowClaim(slot.claimIdentity()); }
};
// Something for each entry, as it could be in the file.
QJsonObject everything() {
    QJsonObject root{{"schema", 1}, {"somethingNewer", true}};
    int i = 0;
    for (const auto& key : settings_keys::kKeys) root[QLatin1String(key.name)] = QJsonObject{{"number", ++i}};
    return root;
}
const QString kStay = " Favorites and open tabs stay as they are on this computer.";
QJsonObject preset(int extent) { return {{"version", 1}, {"panes", QJsonObject{{"tree", QJsonObject{{"extent", extent}}}}}}; }
QJsonObject presets(const QJsonObject& named) { return {{"schema", 1}, {"layoutPresets", named}}; }
int othersThanPreferences() { return int(std::ranges::count_if(settings_keys::kKeys, [](const auto& key) { return !key.preference; })); }
}

class PortableSettingsTests final : public QObject {
    Q_OBJECT
    static void go(Window& window, const Config& config, int slot, const QString& folder) {
        window.viewer.navigateDirectory(folder);
        QTRY_VERIFY_WITH_TIMEOUT(!window.viewer.directoryPending(), kWait);
        window.viewer.flushWindowPosition();
        QTRY_COMPARE_WITH_TIMEOUT(config.folder(slot), folder, kWait);
    }
    static void scan(const QStringList& arguments) {
        QProcess python;
        python.setProcessChannelMode(QProcess::MergedChannels);
        python.start(QStringLiteral(GLANCELOT_PYTHON), QStringList{"-B", QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/tests/settings_keys_scan.py")} + arguments);
        QVERIFY2(python.waitForFinished(60000), qPrintable(python.errorString()));
        const QByteArray said = python.readAll();
        QVERIFY2(python.exitStatus() == QProcess::NormalExit && python.exitCode() == 0, said.constData());
        qInfo("%s", said.trimmed().constData());
    }
private slots:
    void everySettingInTheSourcesIsListed() { scan({}); }
    void theLookThroughTheSourcesFindsThem() { scan({"--selftest"}); }

    // What a restored backup may change is a preference too, except the place of a window and what it shows on which display.
    void whatABackupRestoresIsListed() {
        using namespace recovery;
        QStringList wrong;
        const auto look = [&](policy::Selection selection, bool preference) {
            const auto merged = policy::merge({{"schema", 1}}, {{"schema", 1}}, selection);
            QCOMPARE(int(merged.status.code), int(Code::Ok));
            QVERIFY(!merged.ownedPaths.isEmpty());
            for (const auto& path : merged.ownedPaths) {
                const auto* key = settings_keys::find(path.first());
                if (!key || key->preference != (preference && path.first() != "monitorCustomization")) wrong << path.first();
            }
        };
        look({}, true);
        look({GlobalSection::All, SlotSection::Layout, 1}, true);
        look({GlobalSection::All, SlotSection::Position, 1}, false);
        QVERIFY2(wrong.isEmpty(), qPrintable("not listed rightly in src/app/settings_keys.hpp: " + wrong.join(", ")));
    }
    void everyPreferenceGoesAlongAndNothingElse() {
        QTemporaryDir files; QVERIFY(files.isValid());
        const QString exported = files.filePath("exported.json");
        const QJsonObject all = everything();
        const Config here; QVERIFY(write(here.file, all));
        QString error;
        QVERIFY2(exportSettings(exported, &error), qPrintable(error));
        QCOMPARE(here.root(), all);
        const QJsonObject carried = read(exported);
        for (const auto& key : carried.keys()) QVERIFY2(key == "schema" || (settings_keys::find(key) && settings_keys::find(key)->preference), qPrintable(key));
        QCOMPARE(int(carried.size()), 1 + int(std::size(settings_keys::kKeys)) - othersThanPreferences());

        // Another computer has its own windows, favourites and something that only its version knows.
        const QJsonObject own{{"schema", 1}, {"windows", "own"}, {"recovery", "own"}, {"favorites", "own"}, {"monitorCustomization", "own"}, {"somethingNewer", "own"}, {"tree", "own"}};
        for (const QString& file : {exported, here.file}) { // also a file of an earlier version, which holds everything
            const Config there; QVERIFY(write(there.file, own));
            int leftOut = -1;
            QVERIFY2(settings_detail::importSettings(file, &error, leftOut), qPrintable(error));
            QCOMPARE(leftOut, file == exported ? 0 : othersThanPreferences() + 1);
            const QJsonObject now = there.root();
            for (const auto& key : settings_keys::kKeys) {
                const QLatin1String name(key.name);
                QVERIFY2(now[name] == (key.preference ? all[name] : own[name]), key.name);
            }
            QCOMPARE(now["somethingNewer"], QJsonValue("own"));
        }
    }
    // Two windows are open, and one of them exports and imports. Both go on saving where they are.
    void openWindowsStayWhatTheyAre() {
        QTemporaryDir files, photos; QVERIFY(files.isValid() && photos.isValid());
        for (const char* name : {"one", "two", "three"}) QVERIFY(QDir(photos.path()).mkdir(name));
        const QString one = photos.filePath("one"), two = photos.filePath("two"), three = photos.filePath("three");
        const QString exported = files.filePath("exported.json"), earlier = files.filePath("earlier.json");
        const Config config;
        QVERIFY(updateSettings([&](QJsonObject& root) { root["favorites"] = QJsonArray{QJsonObject{{"path", one}}}; }).ok());
        Window first(config), second(config);
        QCOMPARE(first.slot.number(), 1);
        QCOMPARE(second.slot.number(), 2);
        for (const int slot : {1, 2}) QTRY_COMPARE_WITH_TIMEOUT(config.record(slot).value("state"), QJsonValue("dirty"), kWait);
        go(first, config, 1, one);
        go(second, config, 2, two);
        if (QTest::currentTestFailed()) return;
        first.viewer.setTextScale(1.25);
        QTRY_COMPARE_WITH_TIMEOUT(config.root().value("textScale"), QJsonValue(1.25), kWait);
        QVERIFY2(first.viewer.exportSettings(exported), qPrintable(first.viewer.status()));
        QVERIFY(QFile::copy(config.file, earlier)); // what an export was before
        for (const char* key : {"windows", "recovery", "favorites"}) QVERIFY2(!read(exported).contains(QLatin1String(key)) && read(earlier).contains(QLatin1String(key)), key);

        go(first, config, 1, three); // both files are old now
        if (QTest::currentTestFailed()) return;
        const QJsonArray favorites{QJsonObject{{"path", three}}};
        QVERIFY(updateSettings([&](QJsonObject& root) { root["favorites"] = favorites; }).ok());
        for (const QString& file : {exported, earlier}) {
            second.viewer.setTextScale(1.5);
            QTRY_COMPARE_WITH_TIMEOUT(config.root().value("textScale"), QJsonValue(1.5), kWait);
            const QJsonObject before[]{config.record(1), config.record(2)};
            QVERIFY2(second.viewer.importSettings(file), qPrintable(second.viewer.status()));
            QCOMPARE(second.viewer.status(), file == exported ? QString("Settings imported." + kStay)
                : QString("Settings imported. 3 entries in the file aren't preferences, so they were left out." + kStay));
            QCOMPARE(second.viewer.textScale(), 1.25);
            QCOMPARE(config.root().value("textScale"), QJsonValue(1.25));
            QCOMPARE(config.root().value("favorites"), QJsonValue(favorites));
            QCOMPARE(config.folder(1), three);
            QCOMPARE(config.folder(2), two);
            for (const int slot : {1, 2}) {
                QCOMPARE(config.record(slot).value("claimNonce"), before[slot - 1].value("claimNonce"));
                QVERIFY(sequence(config.record(slot)) >= sequence(before[slot - 1]));
            }
        }
        go(first, config, 1, one); // the next places are saved as well
        go(second, config, 2, three);
    }
    void presetsJoinThoseThatAreHere_data() {
        QTest::addColumn<QJsonObject>("here");
        QTest::addColumn<QJsonObject>("file");
        QTest::addColumn<QJsonObject>("together");
        const QJsonObject a = preset(100), b = preset(200), c = preset(300);
        const auto row = [](const char* name, const QJsonObject& here, const QJsonObject& file, const QJsonObject& together) {
            QTest::newRow(name) << presets(here) << presets(file) << presets(together);
        };
        QTest::newRow("a file without presets") << presets({{"Trip", a}}) << QJsonObject{{"schema", 1}} << presets({{"Trip", a}});
        row("only here", {{"Trip", a}}, {}, {{"Trip", a}});
        row("only in the file", {{"Trip", a}}, {{"Home", b}}, {{"Trip", a}, {"Home", b}});
        row("same name, same content", {{"Trip", a}}, {{"Trip", a}}, {{"Trip", a}});
        row("same name, other content", {{"Trip", a}}, {{"Trip", b}}, {{"Trip", a}, {"Trip (2)", b}});
        row("capitals", {{"Trip", a}}, {{"TRIP", a}, {"trip", b}}, {{"Trip", a}, {"trip (2)", b}});
        row("the number is taken here", {{"Trip", a}, {"Trip (2)", c}}, {{"Trip", b}}, {{"Trip", a}, {"Trip (2)", c}, {"Trip (3)", b}});
        row("the number is taken in the file", {{"Trip", a}}, {{"Trip", b}, {"Trip (2)", c}}, {{"Trip", a}, {"Trip (2)", c}, {"Trip (3)", b}});
        row("a preset that comes with the app", {}, {{"review", a}}, {{"review (2)", a}});
        const QString start(35, 'x'); // with a space and four letters more it is as long as a name can be
        row("a long name", {{start + " 2026", a}}, {{start + " 2026", b}}, {{start + " 2026", a}, {start + " (2)", b}});
        QJsonObject here, file, together;
        for (int i = 0; i < 10; ++i) {
            here[QString("Here %1").arg(i)] = together[QString("Here %1").arg(i)] = preset(100 + i);
            file[QString("There %1").arg(i)] = together[QString("There %1").arg(i)] = preset(200 + i);
        }
        row("more than one can save", here, file, together);
        const QJsonObject displays{{"version", 1}, {"slots", QJsonObject{{"3", QJsonObject{{"presets", QJsonArray{QJsonObject{{"name", "Studio"}}}}}}}}};
        QJsonObject used = presets({}), joined = presets({{"studio (2)", a}});
        used["monitorCustomization"] = joined["monitorCustomization"] = displays;
        QTest::newRow("a display preset") << used << presets({{"studio", a}}) << joined;
    }
    void presetsJoinThoseThatAreHere() {
        QFETCH(QJsonObject, here);
        QFETCH(QJsonObject, file);
        QFETCH(QJsonObject, together);
        QTemporaryDir files; QVERIFY(files.isValid());
        const QString source = files.filePath("exported.json");
        const Config config; QVERIFY(write(config.file, here) && write(source, file));
        QString error;
        for (int time = 1; time <= 2; ++time) { // the second time everything is here already
            QVERIFY2(importSettings(source, &error), qPrintable(error));
            QCOMPARE(config.root(), together);
        }
    }
    void layoutsOfOtherWindowsStay_data() {
        QTest::addColumn<QJsonValue>("file");
        QTest::addColumn<QJsonObject>("together");
        const QJsonObject a = preset(100), b = preset(200), c = preset(300);
        QTest::newRow("the same window and another one") << QJsonValue(QJsonObject{{"1", c}, {"3", a}}) << QJsonObject{{"1", c}, {"2", b}, {"3", a}};
        QTest::newRow("none") << QJsonValue(QJsonObject{}) << QJsonObject{{"1", a}, {"2", b}};
        QTest::newRow("unreadable") << QJsonValue(QJsonArray{1, 2}) << QJsonObject{{"1", a}, {"2", b}};
    }
    void layoutsOfOtherWindowsStay() {
        QFETCH(QJsonValue, file);
        QFETCH(QJsonObject, together);
        QTemporaryDir files; QVERIFY(files.isValid());
        const QString source = files.filePath("exported.json");
        const Config config;
        QVERIFY(write(config.file, QJsonObject{{"schema", 1}, {"layouts", QJsonObject{{"1", preset(100)}, {"2", preset(200)}}}}));
        QVERIFY(write(source, QJsonObject{{"schema", 1}, {"layouts", file}}));
        QString error;
        QVERIFY2(importSettings(source, &error), qPrintable(error));
        QCOMPARE(config.root().value("layouts"), QJsonValue(together));
    }
    void anImportThatFailsChangesNothing_data() {
        QTest::addColumn<QJsonValue>("here");
        QTest::addColumn<QJsonValue>("file");
        QTest::addColumn<bool>("inUse");
        QTest::addColumn<QString>("said");
        const QString unusable = "The layout presets in the file can't be used, so nothing was imported.", unsaved = "Could not save imported settings.";
        const auto big = [](const char* name) { return QJsonValue(QJsonObject{{name, QJsonObject{{"note", QString(600 * 1024, 'x')}}}}); };
        QJsonObject many;
        for (int i = 0; i <= 1000; ++i) many[QString::number(i)] = preset(i);
        const QJsonValue one = QJsonObject{{"Trip", preset(100)}}, list = QJsonArray{1, 2};
        QTest::newRow("presets of the file unreadable") << one << list << false << unusable;
        QTest::newRow("far too many") << one << QJsonValue(many) << false << unusable;
        QTest::newRow("presets here unreadable") << list << one << false << QString("The layout presets on this computer can't be read, so nothing was imported.");
        QTest::newRow("too large together") << big("Trip") << big("Home") << false << unsaved;
        QTest::newRow("settings in use") << one << one << true << unsaved;
    }
    void anImportThatFailsChangesNothing() {
        QFETCH(QJsonValue, here);
        QFETCH(QJsonValue, file);
        QFETCH(bool, inUse);
        QFETCH(QString, said);
        QTemporaryDir files; QVERIFY(files.isValid());
        const QString source = files.filePath("exported.json");
        const Config config;
        QVERIFY(write(source, {{"schema", 1}, {"textScale", 1.5}, {"wheel", "pan"}, {"layoutPresets", file}}));
        for (int time = 1; time <= 2; ++time) // the second time the last good copy is made
            QVERIFY(updateSettings([&](QJsonObject& root) { root["textScale"] = 1.25; root["layoutPresets"] = here; }).ok());
        const QByteArray before = bytesOf(config.file);
        QVERIFY(!before.isEmpty());
        QCOMPARE(bytesOf(config.file + ".bak"), before);
        FileLock lock(config.file + ".lock");
        if (inUse) QVERIFY(lock.acquire(0));
        QString error;
        QVERIFY(!importSettings(source, &error));
        QCOMPARE(error, said);
        QVERIFY(bytesOf(config.file) == before); // not QCOMPARE, which would write out a whole file
        QVERIFY(bytesOf(config.file + ".bak") == before);
    }
    void theSettingsFileIsNoPlaceForAnExport_data() {
        QTest::addColumn<QString>("path");
        QTest::newRow("itself") << QString("settings.json");
        QTest::newRow("by way of another folder") << QString("sub/../settings.json");
        QTest::newRow("its last good copy") << QString("settings.json.bak");
#ifdef Q_OS_WIN
        QTest::newRow("in capitals") << QString("SETTINGS.JSON");
#else
        QTest::newRow("through a link") << QString("link.json");
#endif
    }
    void theSettingsFileIsNoPlaceForAnExport() {
        QFETCH(QString, path);
        const Config config;
        const QJsonObject all = everything();
        QVERIFY(write(config.file, all) && write(config.file + ".bak", all) && QDir(config.dir.path()).mkdir("sub"));
#ifndef Q_OS_WIN
        QVERIFY(QFile::link(config.file, config.dir.filePath("link.json")));
#endif
        const QByteArray before = bytesOf(config.file);
        QString error;
        QVERIFY(!exportSettings(config.dir.path() + '/' + path, &error));
        QCOMPARE(error, QString("This is the file that holds your settings. Choose another name or another folder for the export."));
        QCOMPARE(bytesOf(config.file), before);
        QCOMPARE(bytesOf(config.file + ".bak"), before);
        QVERIFY2(exportSettings(config.dir.filePath("settings-export.json"), &error), qPrintable(error)); // beside it is fine
        QCOMPARE(bytesOf(config.file), before);
    }
};

QTEST_MAIN(PortableSettingsTests)
#include "portable_settings_tests.moc"
