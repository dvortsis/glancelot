// PRESETS-UNREADABLE: saved layout presets that are no list of presets. They are kept in a file of their own, the list starts again and
// takes new presets, and one sentence names the file.
#include "glancelot/pane_layout.hpp"
#include "glancelot/settings_file.hpp"
#include "glancelot/viewer_controller.hpp"
#include "file_lock.hpp"
#include "restore_offer.hpp"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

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
    explicit Config(const QJsonValue& presets) {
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
        QVERIFY2(config.named(text), qPrintable(text)); QVERIFY2(!text.contains("reset", Qt::CaseInsensitive), qPrintable(text));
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
    void anImportPutsThemAsideToo() {
        const QJsonValue damaged = "no list";
        const Config config(QJsonObject{}); QVERIFY(config.written);
        ViewerController viewer;
        QVERIFY(updateSettings([&](QJsonObject& root) { root["layoutPresets"] = damaged; }).ok()); // while the window is open
        QTemporaryDir files; QVERIFY(files.isValid());
        const QString source = files.filePath("exported.json");
        {
            QFile out(source); QVERIFY(out.open(QIODevice::WriteOnly));
            QVERIFY(out.write(QJsonDocument(QJsonObject{{"schema", 1}, {"layoutPresets", QJsonObject{{"Trip", QJsonObject{{"version", 1}}}}}}).toJson()) > 0);
        }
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
