// PRESETS-UNREADABLE: saved layout presets that are no list of presets. They are kept in a file of their own, the list starts again and
// takes new presets, and one sentence names the file.
#include "glancelot/pane_layout.hpp"
#include "glancelot/settings_file.hpp"
#include "glancelot/viewer_controller.hpp"
#include "file_lock.hpp"
#include "restore_offer.hpp"
#include "settings_keys.hpp"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>
#include <algorithm>

using namespace glancelot;

namespace {
const QStringList kBuiltIn{"Default", "Review", "Browse"};
QByteArray bytesOf(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
// A settings folder of its own, with presets that can't be read.
struct Config {
    QTemporaryDir dir;
    QString file{dir.filePath("settings.json")};
    explicit Config(const QJsonValue& presets, const QString& folder = QDir::tempPath() + "/presets-XXXXXX") : dir(folder) {
        qputenv("GLANCELOT_CONFIG_DIR", dir.path().toUtf8());
        written = updateSettings([&](QJsonObject& root) { root["layoutPresets"] = presets; root["wheel"] = "pan"; }).ok();
    }
    bool written{};
    QJsonObject root() const { return QJsonDocument::fromJson(bytesOf(file)).object(); }
    QStringList kept() const {
        QStringList paths;
        for (const auto& name : QDir(dir.path()).entryList({"layout-presets.unreadable-*.json"}, QDir::Files)) paths << dir.filePath(name);
        return paths;
    }
    QJsonValue keptValue() const { return kept().size() == 1 ? QJsonDocument::fromJson(bytesOf(kept().first())).object().value("layoutPresets") : QJsonValue(QJsonValue::Undefined); }
    bool named(const QString& text) const { return kept().size() == 1 && text.contains("“" + QDir::toNativeSeparators(kept().first()) + "”"); }
};
// The names that the file could get within the next two minutes are taken: by files of somebody else, or by links to a folder that isn't
// there, so that a file can't be written under them.
struct Taken {
    static constexpr int kSeconds = 120;
    QDateTime from{QDateTime::currentDateTime()};
    QStringList paths;
    bool links, made{true};
    Taken(const Config& config, int forEachSecond, bool withLinks = false) : links(withLinks) {
        for (int second = 0; second <= kSeconds; ++second) for (int n = 1; n <= forEachSecond; ++n) {
            paths << config.dir.filePath("layout-presets.unreadable-" + from.addSecs(second).toString("yyyyMMdd-HHmmss") + (n == 1 ? QString() : '-' + QString::number(n)) + ".json");
            QFile file(paths.last());
            made = made && (links ? QFile::link(config.dir.filePath("gone/presets.json"), paths.last()) : file.open(QIODevice::WriteOnly) && file.write("mine") == 4);
        }
    }
    bool untouched() const {
        return std::all_of(paths.begin(), paths.end(), [this](const QString& path) { return links ? QFileInfo(path).isSymLink() : bytesOf(path) == "mine"; });
    }
    bool lasted() const { return from.secsTo(QDateTime::currentDateTime()) < kSeconds; } // else the test was too slow to show anything
};
bool exported(const QString& path) {
    QFile out(path);
    return out.open(QIODevice::WriteOnly) && out.write(QJsonDocument(QJsonObject{{"schema", 1}, {"wheel", "zoom"}, {"layoutPresets", QJsonObject{{"Trip", QJsonObject{{"version", 1}}}}}}).toJson()) > 0;
}
QString said(ViewerController& viewer) { return qobject_cast<RestoreOffer*>(viewer.workspaceRestore())->takePresetsText(); }
}

class UnreadablePresetsTests final : public QObject {
    Q_OBJECT
private slots:
    void cleanup() { qunsetenv("GLANCELOT_CONFIG_DIR"); }

    void aStartPutsThemAside_data() {
        QTest::addColumn<QJsonValue>("damaged");
        QTest::newRow("a list") << QJsonValue(QJsonArray{1, QJsonObject{{"Trip", 2}}});
        QTest::newRow("text") << QJsonValue("Größe “x”");
        QTest::newRow("nothing") << QJsonValue(QJsonValue::Null);
    }
    void aStartPutsThemAside() {
        QFETCH(QJsonValue, damaged);
        const Config config(damaged); QVERIFY(config.written);
        ViewerController viewer;
        QCOMPARE(config.keptValue(), damaged);
        QVERIFY(!config.root().contains("layoutPresets")); QCOMPARE(config.root().value("wheel").toString(), QString("pan"));
        const QString text = said(viewer);
        QVERIFY2(config.named(text), qPrintable(text)); QVERIFY2(!text.contains(QRegularExpression("\\breset", QRegularExpression::CaseInsensitiveOption)), qPrintable(text));
        QCOMPARE(said(viewer), QString()); // once
        PaneLayout layout; layout.setSlot(1);
        QCOMPARE(layout.presetNames(), kBuiltIn);
        QVERIFY(layout.savePreset("Trip")); QCOMPARE(layout.presetNames(), kBuiltIn + QStringList{"Trip"}); QCOMPARE(layout.feedback(), QString());
        ViewerController next; QCOMPARE(said(next), QString()); QCOMPARE(config.kept().size(), 1);
    }
    void presetsThatCanBeReadStay() {
        const QJsonObject presets{{"Trip", QJsonObject{{"version", 2}}}, {"Odd", 5}};
        const Config config(presets); QVERIFY(config.written);
        const QByteArray before = bytesOf(config.file);
        ViewerController viewer;
        QCOMPARE(said(viewer), QString()); QCOMPARE(config.kept(), QStringList()); QVERIFY(bytesOf(config.file) == before);
    }
    // While another window writes, they stay in the settings. Saving a preset does it then, and says so.
    void savingAPresetPutsThemAsideToo() {
        const QJsonValue damaged = QJsonArray{1, 2};
        const Config config(damaged); QVERIFY(config.written);
        PaneLayout layout; layout.setSlot(1);
        {
            FileLock lock(config.file + ".lock"); QVERIFY(lock.acquire(0));
            ViewerController viewer;
            QCOMPARE(said(viewer), QString()); QCOMPARE(config.kept(), QStringList()); QCOMPARE(config.root().value("layoutPresets"), damaged);
            QVERIFY(!layout.savePreset("Trip")); QCOMPARE(layout.feedback(), QString("The preset could not be saved."));
        }
        QVERIFY(layout.savePreset("Trip"));
        QCOMPARE(config.keptValue(), damaged); QVERIFY2(config.named(layout.feedback()), qPrintable(layout.feedback()));
        QCOMPARE(layout.presetNames(), kBuiltIn + QStringList{"Trip"});
    }
    // The settings can't be written after the old presets have their own file: a folder has the name of their backup. Then that file goes
    // again, because the settings still have them.
    void theyStayWhenTheSettingsCantBeWritten() {
        const QJsonValue damaged = QJsonArray{1, 2};
        const Config config(damaged); QVERIFY(config.written);
        QFile::remove(config.file + ".bak"); QVERIFY(QDir(config.dir.path()).mkpath("settings.json.bak/inside"));
        PaneLayout layout; layout.setSlot(1);
        QVERIFY(!layout.savePreset("Trip")); QCOMPARE(layout.feedback(), QString("The preset could not be saved."));
        QCOMPARE(config.kept(), QStringList()); QCOMPARE(config.root().value("layoutPresets"), damaged); QCOMPARE(layout.presetNames(), kBuiltIn);
    }
    // No file can be written for them: nothing leaves the settings, and whoever saves or imports is told why it didn't work.
    void withoutAPlaceTheyStay_data() {
        QTest::addColumn<bool>("links");
        QTest::newRow("every name is taken") << false;
#ifndef Q_OS_WIN // it needs a right to make links
        QTest::newRow("the file can't be written") << true;
#endif
    }
    void withoutAPlaceTheyStay() {
        QFETCH(bool, links);
        const QJsonValue damaged = true;
        const Config config(damaged); QVERIFY(config.written);
        QTemporaryDir files; QVERIFY(files.isValid() && exported(files.filePath("exported.json")));
        const Taken taken(config, links ? 1 : 9, links); QVERIFY(taken.made);
        const QStringList before = config.kept();
        ViewerController viewer;
        QCOMPARE(said(viewer), QString()); QCOMPARE(config.root().value("layoutPresets"), damaged);
        PaneLayout layout; layout.setSlot(1);
        QVERIFY(!layout.savePreset("Trip"));
        QVERIFY2(layout.feedback().contains("there is no room to keep them elsewhere. Check “" + QDir::toNativeSeparators(config.dir.path()) + "”"), qPrintable(layout.feedback()));
        QCOMPARE(config.root().value("layoutPresets"), damaged); QCOMPARE(layout.presetNames(), kBuiltIn);
        QVERIFY(!viewer.importSettings(files.filePath("exported.json")));
        QCOMPARE(viewer.status(), QString("The layout presets on this computer can't be read, so nothing was imported."));
        QCOMPARE(config.root().value("layoutPresets"), damaged); QCOMPARE(config.root().value("wheel").toString(), QString("pan"));
        QVERIFY(taken.untouched()); QCOMPARE(config.kept(), before); QVERIFY(taken.lasted());
    }
    // CLEAN-TEXT: both sentences show the folder as every name is shown.
    void theFileIsNamedAsNamesAreShown() {
        const QString text = settings_detail::presetsAsideText(QString("/a") + QChar(0x2067) + "b/c.json");
        QVERIFY2(text.contains("“" + QDir::toNativeSeparators(QString("/a") + QChar(0xFFFD) + "b/c.json") + "”"), qPrintable(text));
    }
    void theFolderIsNamedAsNamesAreShown() {
#ifdef Q_OS_WIN
        QSKIP("qputenv can't hand such a folder on here; the line is the same");
#else
        const Config config(QJsonArray{1, 2}, QDir::tempPath() + "/a" + QChar(0x2067) + "b-XXXXXX"); QVERIFY(config.written);
        const Taken taken(config, 9); QVERIFY(taken.made);
        PaneLayout layout; layout.setSlot(1);
        QVERIFY(!layout.savePreset("Trip")); QVERIFY(taken.lasted());
        QVERIFY2(layout.feedback().contains("“" + config.dir.path().replace(QChar(0x2067), QChar(0xFFFD)) + "”"), qPrintable(layout.feedback()));
#endif
    }
    void aNameThatIsTakenIsLeftAlone() {
        const QJsonValue damaged = 7;
        const Config config(damaged); QVERIFY(config.written);
        const Taken taken(config, 1); QVERIFY(taken.made);
        PaneLayout layout; layout.setSlot(1);
        QVERIFY(layout.savePreset("Trip"));
        QVERIFY(taken.untouched()); QVERIFY(taken.lasted());
        QStringList added = config.kept(); added.removeIf([&](const QString& path) { return taken.paths.contains(path); });
        QCOMPARE(added.size(), 1); QVERIFY2(added.first().endsWith("-2.json"), qPrintable(added.first()));
        QCOMPARE(QJsonDocument::fromJson(bytesOf(added.first())).object().value("layoutPresets"), damaged);
        QVERIFY2(layout.feedback().contains("“" + QDir::toNativeSeparators(added.first()) + "”"), qPrintable(layout.feedback()));
    }
    void anImportPutsThemAsideToo() {
        const QJsonValue damaged = "no list";
        const Config config(QJsonObject{}); QVERIFY(config.written);
        ViewerController viewer;
        QVERIFY(updateSettings([&](QJsonObject& root) { root["layoutPresets"] = damaged; }).ok()); // while the window is open
        QTemporaryDir files; QVERIFY(files.isValid());
        const QString source = files.filePath("exported.json");
        QVERIFY(exported(source));
        QVERIFY2(viewer.importSettings(source), qPrintable(viewer.status()));
        QCOMPARE(config.keptValue(), damaged); QVERIFY2(config.named(viewer.status()), qPrintable(viewer.status()));
        QCOMPARE(config.root().value("layoutPresets").toObject().keys(), QStringList{"Trip"});
        // The same with a file that isn't wanted: nothing is moved for it.
        QVERIFY(updateSettings([&](QJsonObject& root) { root["layoutPresets"] = damaged; }).ok());
        FileLock lock(config.file + ".lock"); QVERIFY(lock.acquire(0));
        QVERIFY(!viewer.importSettings(source)); QCOMPARE(config.kept().size(), 1); QCOMPARE(config.root().value("layoutPresets"), damaged);
    }
};

QTEST_MAIN(UnreadablePresetsTests)
#include "unreadable_presets_tests.moc"
