// LONG-PATHS: what the viewer hands to another program. Explorer and a terminal would take "trip" for "trip." and "trip ", so
// such a path isn't handed over, and the message says why. No window opens here, and the offscreen clipboard is this process's own.
#include <QtTest>
#include "glancelot/viewer_controller.hpp"
#include "name_guard.hpp"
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
