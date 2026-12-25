// LONG-PATHS: what the viewer hands to another program. Explorer and a terminal would take "trip" for "trip." and "trip ", so
// such a path isn't handed over, and the message says why. No window opens here, and the offscreen clipboard is this process's own.
#include <QtTest>
#include "glancelot/settings_file.hpp"
#include "glancelot/settings_recovery.hpp"
#include "glancelot/viewer_controller.hpp"
#include "name_guard.hpp"
#include "../app/startup_intent.hpp"
#include "system_path_test_support.hpp"
#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QTemporaryDir>
#include <QUrl>

using namespace glancelot;

class HandedPathsTests final : public QObject {
    Q_OBJECT
private slots:
#ifdef Q_OS_WIN
    void refused_data() {
        QTest::addColumn<QString>("ending");
        QTest::newRow("dot") << QString(".");
        QTest::newRow("space") << QString(" ");
    }
    void refused() {
        QFETCH(QString, ending);
        pathtest::Folder folder; QVERIFY(folder.valid());
        const QString odd = folder.path("trip" + ending), plain = folder.path("trip");
        const QString chosen = odd + "/a.png", other = plain + "/a.png";
        QVERIFY(pathtest::makeFolder(odd) && pathtest::makeFolder(plain) && pathtest::write(chosen, "mine") && pathtest::write(other, "other"));
        ViewerController viewer;
        QClipboard* clipboard = QGuiApplication::clipboard();
        clipboard->setText("before");
        // One such path stops the whole list, or a paste would silently miss a photo.
        for (const QStringList& paths : {QStringList{chosen}, {QUrl::fromLocalFile(chosen).toString()}, {other, chosen}, {odd}, {other + ending}}) {
            QVERIFY2(!viewer.copyFileUrls(paths), qPrintable(paths.join('|')));
            QCOMPARE(viewer.status(), name_guard::text());
            QCOMPARE(clipboard->text(), QString("before"));
            QVERIFY(!clipboard->mimeData()->hasUrls());
        }
        QVERIFY(viewer.copyFilePath({chosen})); // plain text names the right file
        QCOMPARE(clipboard->text(), QDir::toNativeSeparators(chosen));
        QVERIFY(viewer.copyFileUrls({other}));
        QCOMPARE(clipboard->mimeData()->urls(), QList<QUrl>{QUrl::fromLocalFile(other)});

        QVERIFY(name_guard::ambiguous({chosen}) && name_guard::ambiguous({odd})); // or the next two would open real windows
        QVERIFY(!viewer.revealInFileManager(chosen));
        QCOMPARE(viewer.status(), name_guard::text());
        QVERIFY(!viewer.copyFileUrls({chosen}) && viewer.copyFilePath({chosen})); // another status in between
        QVERIFY(!viewer.openTerminal(odd));
        QCOMPARE(viewer.status(), name_guard::text());
    }
    void settingsExport_data() { refused_data(); }
    void settingsExport() {
        QFETCH(QString, ending);
        pathtest::Folder folder; QVERIFY(folder.valid());
        const QString odd = folder.path("trip" + ending), plain = folder.path("trip");
        const QByteArray mine = R"({"schema":1,"wheel":"zoom"})", other = R"({"schema":1,"wheel":"navigate"})";
        QVERIFY(pathtest::makeFolder(odd) && pathtest::makeFolder(plain) && pathtest::write(odd + "/x.json", mine) && pathtest::write(plain + "/x.json", other));
        QVERIFY(updateSettings([](QJsonObject& root) { root["wheel"] = "zoom"; }).ok());
        ViewerController viewer;
        for (const QString& path : {odd + "/x.json", odd + "/new.json", plain + "/x.json" + ending}) {
            QVERIFY2(!viewer.exportSettings(path), qPrintable(path));
            QCOMPARE(viewer.status(), name_guard::text());
        }
        QCOMPARE(pathtest::read(odd + "/x.json"), std::optional(mine));
        QCOMPARE(pathtest::read(plain + "/x.json"), std::optional(other));
        QVERIFY(!pathtest::exists(plain + "/new.json"));
        QVERIFY(viewer.exportSettings(plain + "/new.json"));
    }
    void settingsImport_data() { refused_data(); }
    void settingsImport() {
        QFETCH(QString, ending);
        pathtest::Folder folder; QVERIFY(folder.valid());
        const QString odd = folder.path("trip" + ending), plain = folder.path("trip");
        QVERIFY(pathtest::makeFolder(odd) && pathtest::makeFolder(plain) && pathtest::write(plain + "/x.json", R"({"schema":1,"wheel":"navigate"})"));
        ViewerController viewer;
        QVERIFY(!viewer.importSettings(odd + "/x.json"));
        QCOMPARE(viewer.status(), name_guard::text());
    }
    void settingsBackup_data() { refused_data(); }
    void settingsBackup() {
        QFETCH(QString, ending);
        pathtest::Folder folder; QVERIFY(folder.valid());
        const QString odd = folder.path("trip" + ending), plain = folder.path("trip");
        QVERIFY(pathtest::makeFolder(odd) && pathtest::makeFolder(plain));
        QVERIFY(updateSettings([](QJsonObject& root) { root["wheel"] = "zoom"; }).ok());
        const auto backup = recovery::captureBackup({settingsDirectory()}, odd + "/backup");
        QVERIFY(!(backup.status.code == recovery::Code::Ok));
        QCOMPARE(backup.status.detail, name_guard::text());
        QVERIFY(!pathtest::exists(odd + "/backup") && !pathtest::exists(plain + "/backup"));
        const recovery::GlobalScope viewing{recovery::GlobalSection::Viewing}; // needs no theme catalog, which this program has none of
        // Comparing with a backup and restoring one read it through the same step, here with a good one in the neighbour.
        QCOMPARE(int(recovery::captureBackup({settingsDirectory()}, plain + "/backup").status.code), int(recovery::Code::Ok));
        QCOMPARE(int(recovery::preview({settingsDirectory()}, plain + "/backup", viewing).status.code), int(recovery::Code::Ok));
        const auto preview = recovery::preview({settingsDirectory()}, odd + "/backup", viewing);
        QCOMPARE(int(preview.status.code), int(recovery::Code::Unreadable));
        QCOMPARE(preview.status.detail, name_guard::text());
    }
    void commandLine_data() { refused_data(); }
    void commandLine() {
        QFETCH(QString, ending);
        const auto parse = [](const QStringList& arguments) { QCommandLineParser parser; startup::configure(parser); return startup::parse(arguments, parser); };
        for (const QString option : {"--screenshot", "--report", "--perf-report"}) {
            const auto ordinary = parse({"glancelot", option, "C:/trip/x.out"});
            QVERIFY2(ordinary.mode == startup::Mode::Viewer, qPrintable(ordinary.error));
            QCOMPARE(parse({"glancelot", option, "C:/trip" + ending + "/x.out"}).error, QString("Invalid output path."));
        }
        const auto backup = parse({"glancelot", "--settings-backup", "C:/x/./trip" + ending + "/new"});
        QCOMPARE(int(backup.mode), int(startup::Mode::Backup));
        QCOMPARE(backup.packageDirectory, "C:/x/trip" + ending + "/new"); // so that writing it is refused
    }
    void openingKeepsTheName_data() { refused_data(); }
    void openingKeepsTheName() {
        QFETCH(QString, ending);
        pathtest::Folder folder; QVERIFY(folder.valid());
        const QString odd = folder.path("trip" + ending);
        QVERIFY(pathtest::makeFolder(odd) && pathtest::makeFolder(folder.path("trip")) && pathtest::write(odd + "/a.png", "mine")
                && pathtest::write(folder.path("trip") + "/a.png", "other"));
        for (const QString& path : {folder.path(".") + "/trip" + ending + "/a.png", folder.path() + "//trip" + ending + "/a.png"}) {
            ViewerController viewer;
            viewer.open(path);
            QCOMPARE(viewer.filePath(), odd + "/a.png");
        }
        ViewerController viewer;
        viewer.openFolder(folder.path(".") + "/trip" + ending);
        QTRY_COMPARE_WITH_TIMEOUT(viewer.filePath(), odd + "/a.png", 10000);
    }
#else
    void refused() { QSKIP("Only Windows mixes up such names."); }
#endif
};

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    const QTemporaryDir config;
    if (!config.isValid()) return 1;
    qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
    QGuiApplication app(argc, argv);
    HandedPathsTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "handed_paths_tests.moc"
