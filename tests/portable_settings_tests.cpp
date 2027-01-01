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
#include <algorithm>
#include <cstring>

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
QJsonObject preset(int extent) { return {{"version", 1}, {"panes", QJsonObject{{"tree", QJsonObject{{"extent", extent}}}}}}; }
// Something for each entry, as it could be in the file.
QJsonObject everything() {
    QJsonObject root{{"schema", 1}, {"somethingNewer", true}};
    int i = 0;
    for (const auto& key : settings_keys::kKeys) {
        ++i;
        root[QLatin1String(key.name)] = key.name == QByteArray("layouts") ? QJsonValue(QJsonObject{{"1", preset(i)}})
            : key.type == QJsonValue::Bool ? QJsonValue(true) : key.type == QJsonValue::Double ? QJsonValue(double(i))
            : key.type == QJsonValue::String ? QJsonValue(QString::number(i)) : QJsonValue(QJsonObject{{"number", i}});
    }
    return root;
}
const QString kNextWindow = " Imported pane layouts apply from the next window on.";
const QString kStay = " Favorites, open tabs and display settings stay as they are on this computer.";
QJsonObject presets(const QJsonObject& named) { return {{"schema", 1}, {"layoutPresets", named}}; }
// A file that goes on for 8 MB, and how much of it was asked for.
struct LongFile final : QIODevice {
    static constexpr qint64 kLength = 8 * 1024 * 1024;
    qint64 given = 0;
    LongFile() { open(QIODevice::ReadOnly); }
    bool isSequential() const override { return true; }
    qint64 bytesAvailable() const override { return kLength - given + QIODevice::bytesAvailable(); }
    qint64 readData(char* data, qint64 wanted) override {
        const qint64 count = std::min(wanted, kLength - given);
        std::memset(data, ' ', size_t(count));
        given += count;
        return count;
    }
    qint64 writeData(const char*, qint64) override { return -1; }
};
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
            settings_detail::Imported details;
            QVERIFY2(settings_detail::importSettings(file, &error, details), qPrintable(error));
            QCOMPARE(details.leftOut, file == exported ? 0 : othersThanPreferences() + 1);
            QVERIFY(!details.wrongType);
            QCOMPARE(details.layouts, 1);
            QCOMPARE(details.unreadableLayouts, 0);
            const QJsonObject now = there.root();
            for (const auto& key : settings_keys::kKeys) {
                const QLatin1String name(key.name);
                QVERIFY2(now[name] == (key.preference ? all[name] : own[name]), key.name);
            }
            QCOMPARE(now["somethingNewer"], QJsonValue("own"));
        }
    }
    // A value that the preference can't have isn't taken over, and the rest of the file is.
    void aValueOfAnotherTypeStaysOut_data() {
        QTest::addColumn<QString>("name");
        for (const auto& key : settings_keys::kKeys) {
            const QByteArray name(key.name);
            if (key.preference && name != "layouts" && name != "layoutPresets") QTest::newRow(key.name) << QString(key.name); // those two have tests of their own
        }
    }
    void aValueOfAnotherTypeStaysOut() {
        QFETCH(QString, name);
        QTemporaryDir files; QVERIFY(files.isValid());
        const QString source = files.filePath("exported.json"), other = name == "wheel" ? "boundary" : "wheel";
        const QJsonObject own = everything();
        for (const QJsonValue& value : {QJsonValue(QJsonArray{1, 2}), QJsonValue(QJsonValue::Null), own.value(name).isString() ? QJsonValue(5) : QJsonValue("text")}) {
            const Config config;
            QVERIFY(write(config.file, own) && write(source, QJsonObject{{"schema", 1}, {name, value}, {other, "new"}}));
            settings_detail::Imported details;
            QString error;
            QVERIFY2(settings_detail::importSettings(source, &error, details), qPrintable(error));
            QCOMPARE(config.root().value(name), own.value(name));
            QCOMPARE(config.root().value(other), QJsonValue("new"));
            QVERIFY(details.wrongType);
            QCOMPARE(details.leftOut, 0);
        }
    }
    void aFileThatIsTooLargeIsntReadToItsEnd() {
        LongFile file;
        const auto bytes = settings_detail::importBytes(file);
        QCOMPARE(int(bytes.size()), 1024 * 1024 + 1);
        QVERIFY2(file.given < 2 * 1024 * 1024, qPrintable(QString::number(file.given)));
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
        QTest::addColumn<QString>("said");
        const QJsonObject a = preset(100), b = preset(200), c = preset(300), newer{{"version", 2}, {"panes", QJsonObject{}}}, none{{"panes", QJsonObject{}}};
        const QJsonObject here{{"1", a}, {"2", b}, {"9", newer}};
        const QString allStay = " The pane layouts in the file couldn't be read, so yours stayed.", someStay = " Some pane layouts in the file couldn't be read, so yours stayed.";
        QTest::newRow("the same window and another one") << QJsonValue(QJsonObject{{"1", c}, {"3", a}}) << QJsonObject{{"1", c}, {"2", b}, {"3", a}, {"9", newer}} << kNextWindow;
        QTest::newRow("none") << QJsonValue(QJsonObject{}) << here << QString();
        QTest::newRow("no layouts at all") << QJsonValue(QJsonArray{1, 2}) << here << allStay;
        QTest::newRow("a number") << QJsonValue(QJsonObject{{"1", 5}}) << here << allStay;
        QTest::newRow("a newer one") << QJsonValue(QJsonObject{{"1", newer}}) << here << allStay;
        QTest::newRow("one without a version") << QJsonValue(QJsonObject{{"1", none}}) << here << allStay;
        QTest::newRow("a good one and two others") << QJsonValue(QJsonObject{{"1", 5}, {"2", c}, {"3", newer}}) << QJsonObject{{"1", a}, {"2", c}, {"9", newer}} << QString(someStay + kNextWindow);
        QTest::newRow("a newer one is here, and one that can't be read") << QJsonValue(QJsonObject{{"1", 5}, {"9", c}}) << here << someStay;
        QTest::newRow("a newer one is here") << QJsonValue(QJsonObject{{"9", c}}) << here << QString();
    }
    void layoutsOfOtherWindowsStay() {
        QFETCH(QJsonValue, file);
        QFETCH(QJsonObject, together);
        QFETCH(QString, said);
        QTemporaryDir files; QVERIFY(files.isValid());
        const QString source = files.filePath("exported.json");
        const Config config;
        const QJsonObject newer{{"version", 2}, {"panes", QJsonObject{}}};
        QVERIFY(write(config.file, QJsonObject{{"schema", 1}, {"layouts", QJsonObject{{"1", preset(100)}, {"2", preset(200)}, {"9", newer}}}}));
        QVERIFY(write(source, QJsonObject{{"schema", 1}, {"layouts", file}}));
        ViewerController viewer;
        QVERIFY2(viewer.importSettings(source), qPrintable(viewer.status()));
        QCOMPARE(config.root().value("layouts"), QJsonValue(together));
        QCOMPARE(viewer.status(), QString("Settings imported." + said + kStay));
    }
    void anImportSaysThatAValueCouldntBeRead() {
        QTemporaryDir files; QVERIFY(files.isValid());
        const QString source = files.filePath("exported.json");
        const Config config;
        QVERIFY(write(config.file, QJsonObject{{"schema", 1}, {"bindings", QJsonObject{{"next", "N"}}}}));
        QVERIFY(write(source, QJsonObject{{"schema", 1}, {"bindings", 5}, {"wheel", "pan"}}));
        ViewerController viewer;
        QVERIFY2(viewer.importSettings(source), qPrintable(viewer.status()));
        QCOMPARE(config.root().value("bindings"), QJsonValue(QJsonObject{{"next", "N"}}));
        QCOMPARE(viewer.wheelMode(), QString("pan"));
        QCOMPARE(viewer.status(), QString("Settings imported. Some settings in the file couldn't be read, so yours stayed." + kStay));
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
        for (const double scale : {1.0, 1.25}) // the second time the last good copy is made, which is another one then
            QVERIFY(updateSettings([&](QJsonObject& root) { root["textScale"] = scale; root["layoutPresets"] = here; }).ok());
        const QByteArray before = bytesOf(config.file), lastGood = bytesOf(config.file + ".bak");
        QVERIFY(!before.isEmpty() && !lastGood.isEmpty() && lastGood != before);
        FileLock lock(config.file + ".lock");
        if (inUse) QVERIFY(lock.acquire(0));
        QString error;
        QVERIFY(!importSettings(source, &error));
        QCOMPARE(error, said);
        QVERIFY(bytesOf(config.file) == before); // not QCOMPARE, which would write out a whole file
        QVERIFY(bytesOf(config.file + ".bak") == lastGood);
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
