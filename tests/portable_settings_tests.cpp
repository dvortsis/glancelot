// FILE-SAFETY-02: a settings file that is exported or imported carries the preferences and nothing else. src/app/settings_keys.hpp lists
// what is one, and no setting may be missing there.
#include "glancelot/favorites_model.hpp"
#include "glancelot/settings_file.hpp"
#include "glancelot/viewer_controller.hpp"
#include "glancelot/window_slot.hpp"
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
    root["monitorCustomization"] = QJsonObject{{"version", 1}, {"slots", QJsonObject{}}};
    return root;
}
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

    // What a restored backup may change is a preference too, except the place of a window.
    void whatABackupRestoresIsListed() {
        using namespace recovery;
        QStringList wrong;
        const auto look = [&](policy::Selection selection, bool preference) {
            const auto merged = policy::merge({{"schema", 1}}, {{"schema", 1}}, selection);
            QCOMPARE(int(merged.status.code), int(Code::Ok));
            QVERIFY(!merged.ownedPaths.isEmpty());
            for (const auto& path : merged.ownedPaths) {
                const auto* key = settings_keys::find(path.first());
                if (!key || key->preference != preference) wrong << path.first();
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
        const QJsonObject own{{"schema", 1}, {"windows", "own"}, {"recovery", "own"}, {"favorites", "own"}, {"somethingNewer", "own"}, {"tree", "own"}};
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
            QCOMPARE(second.viewer.status(), file == exported ? QString("Settings imported.")
                : QString("Settings imported. 3 entries in the file aren't preferences, so they were left out."));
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
