// DIAG-OPEN-FOLDER: "Open diagnostics folder" through the shipped Main.qml. The opener is a fake and the folder belongs to
// the test, so no file manager opens and the user's own diagnostics folder is never read.
#include "ui_test_support.hpp"
#include "diagnostics.hpp"
#include "diagnostics_folder.hpp"
#include <QFile>
#include <QMutex>
#include <QSignalSpy>
#include <QThread>
#include <atomic>
#include <memory>
#include <utility>

namespace {
QMutex warningLock;
QStringList qmlWarnings;
QtMessageHandler previousHandler = nullptr;
void captureQmlWarnings(QtMsgType type, const QMessageLogContext& context, const QString& message) {
    if (type != QtDebugMsg && type != QtInfoMsg && message.contains(QLatin1String(".qml:"))) {
        QMutexLocker lock(&warningLock);
        qmlWarnings << message;
    }
    if (previousHandler) previousHandler(type, context, message);
}

// Outlives the service: the worker may still hold a copy of the opener.
struct FakeOpener {
    QMutex lock;
    QStringList folders;
    std::atomic<bool> works{true}, onMainThread{false};
    QSemaphore gate; // taken once per call
    QStringList calls() { QMutexLocker locker(&lock); return folders; }
};

struct Bench {
    QTemporaryDir dir;
    std::shared_ptr<FakeOpener> opener = std::make_shared<FakeOpener>();
    Harness h;
    DiagnosticsFolder* service{};
    explicit Bench(bool blocked = false) {
        if (!blocked) opener->gate.release(100);
        service = h.engine.singletonInstance<DiagnosticsFolder*>("Glancelot", "DiagnosticsFolder");
        if (!service || !h.window) return;
        service->setDirectory(folder());
        service->setOpener([fake = opener](const QString& path) {
            if (QThread::currentThread() == QCoreApplication::instance()->thread()) fake->onMainThread = true;
            { QMutexLocker locker(&fake->lock); fake->folders << path; }
            return fake->gate.tryAcquire(1, 20000) && fake->works.load();
        });
        h.window->resize(1180, 780);
    }
    ~Bench() { opener->gate.release(100); }
    bool ready() const { return h.window && service && dir.isValid(); }
    QString folder() const { return dir.filePath("diagnostics"); }
    bool write(const QString& name, const QByteArray& bytes) const {
        if (!QDir().mkpath(folder())) return false;
        QFile file(folder() + '/' + name);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    }
    QObject* sheet() const { return h.object("shortcutCheatSheet"); }
    bool sheetOpen() const { return sheet()->property("opened").toBool(); }
    QString message() const {
        auto* label = h.object("diagnosticsFolderMessage");
        return sheetOpen() && label && label->property("visible").toBool() ? label->property("text").toString() : QString();
    }
    QString shownPath() const {
        auto* path = h.object("diagnosticsFolderPath");
        return sheetOpen() && path && path->property("visible").toBool() ? path->property("text").toString() : QString();
    }
};
const QString nothing = QStringLiteral("Nothing has been recorded.");
} // namespace

class DiagnosticsFolderUiTests : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config;
private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Basic");
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        previousHandler = qInstallMessageHandler(captureQmlWarnings);
    }
    void init() {
        config = std::make_unique<QTemporaryDir>();
        QVERIFY(config->isValid());
        qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8());
    }
    void cleanup() {
        QMutexLocker lock(&warningLock);
        const QStringList warnings = std::exchange(qmlWarnings, {});
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void filesThereOpensTheFolder_data() {
        QTest::addColumn<QString>("file");
        QTest::newRow("log") << "glancelot.log";
        QTest::newRow("decoder log") << "decoder.1.log";
        QTest::newRow("crash file") << "app-crash-1.dmp";
    }
    void filesThereOpensTheFolder() {
        QFETCH(QString, file);
        Bench b; QVERIFY(b.ready());
        QVERIFY(b.write(file, "x"));
        QSignalSpy opened(b.service, &DiagnosticsFolder::opened);
        b.h.viewer.trigger("open-diagnostics-folder");
        QTRY_COMPARE_WITH_TIMEOUT(opened.count(), 1, 10000);
        QCOMPARE(b.opener->calls(), QStringList{b.folder()});
        QVERIFY(!b.sheetOpen());
    }
    void emptyFolderSaysNothingRecorded_data() {
        QTest::addColumn<bool>("lockFiles");
        QTest::newRow("no files") << false;
        QTest::newRow("only lock files") << true;
    }
    void emptyFolderSaysNothingRecorded() {
        QFETCH(bool, lockFiles);
        Bench b; QVERIFY(b.ready());
        QVERIFY(QDir().mkpath(b.folder()));
        if (lockFiles) QVERIFY(b.write("glancelot.log.lock", "") && b.write("decoder.log.lock", ""));
        b.h.viewer.trigger("open-diagnostics-folder");
        QTRY_VERIFY_WITH_TIMEOUT(b.message().startsWith(nothing), 10000);
        QCOMPARE(b.shownPath(), QString());
        QCOMPARE(b.opener->calls(), QStringList());
    }
    void missingFolderSaysNothingRecordedAndIsNotCreated() {
        Bench b; QVERIFY(b.ready());
        b.h.viewer.trigger("open-diagnostics-folder");
        QTRY_VERIFY_WITH_TIMEOUT(b.message().startsWith(nothing), 10000);
        QCOMPARE(b.opener->calls(), QStringList());
        QVERIFY(!QFileInfo::exists(b.folder()));
    }
    // As in the Docker version, which has no file manager.
    void aFailureNamesTheFolder() {
        Bench b; QVERIFY(b.ready());
        QVERIFY(b.write("glancelot.log", "x"));
        b.opener->works = false;
        b.h.viewer.trigger("open-diagnostics-folder");
        QTRY_COMPARE_WITH_TIMEOUT(b.shownPath(), QDir::toNativeSeparators(b.folder()), 10000);
        QVERIFY2(b.message().contains("couldn't open the folder"), qPrintable(b.message()));
    }
    // Something else in the folder's place can't be listed.
    void aFolderThatCannotBeReadIsNotCalledEmpty() {
        Bench b; QVERIFY(b.ready());
        QFile file(b.folder()); QVERIFY(file.open(QIODevice::WriteOnly)); file.close();
        b.h.viewer.trigger("open-diagnostics-folder");
        QTRY_COMPARE_WITH_TIMEOUT(b.shownPath(), QDir::toNativeSeparators(b.folder()), 10000);
        QCOMPARE(b.opener->calls(), QStringList());
    }
    void aSlowOpenerDoesNotHoldTheWindow() {
        Bench b(true); QVERIFY(b.ready());
        QVERIFY(b.write("glancelot.log", "x"));
        QSignalSpy opened(b.service, &DiagnosticsFolder::opened);
        b.h.viewer.trigger("open-diagnostics-folder");
        QTRY_COMPARE_WITH_TIMEOUT(b.opener->calls().size(), 1, 10000); // the opener now waits, and this loop still runs
        b.h.viewer.trigger("open-diagnostics-folder"); // ignored while the first one runs
        QCOMPARE(opened.count(), 0);
        QVERIFY(!b.opener->onMainThread);
        b.opener->gate.release(100);
        QTRY_COMPARE_WITH_TIMEOUT(opened.count(), 1, 10000);
        b.h.viewer.trigger("open-diagnostics-folder");
        QTRY_COMPARE_WITH_TIMEOUT(opened.count(), 2, 10000);
        QCOMPARE(b.opener->calls().size(), 2);
    }
    // Keys must not reach the photo behind the message, and Help is itself again afterwards.
    void theMessageIsModalAndHelpComesBack() {
        Media media(3); Bench b; QVERIFY(b.ready());
        QVERIFY(openFolder(b.h, media)); QVERIFY(activate(b.h));
        b.h.viewer.trigger("open-diagnostics-folder");
        QTRY_VERIFY_WITH_TIMEOUT(b.message().startsWith(nothing), 10000);
        auto* done = b.h.window->findChild<QQuickItem*>("shortcutSheetDone"); QVERIFY(done);
        QTRY_VERIFY_WITH_TIMEOUT(done->hasActiveFocus(), 10000);
        const QString photo = b.h.viewer.filePath();
        QTest::keyClick(b.h.window, Qt::Key_Right);
        QCOMPARE(b.h.viewer.filePath(), photo);
        QVERIFY(flag(b.h, "modalOpen"));
        QTRY_VERIFY_WITH_TIMEOUT(b.sheet()->property("height").toReal() < 300, 10000); // a small message, not the full sheet
        QTest::keyClick(b.h.window, Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!flag(b.h, "modalOpen"), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(b.h.canvas()->hasActiveFocus(), 10000);
        b.h.viewer.trigger("shortcuts-help");
        QTRY_VERIFY_WITH_TIMEOUT(b.sheetOpen(), 10000);
        QCOMPARE(b.message(), QString());
        QCOMPARE(b.sheet()->property("title").toString(), QString("Keyboard Shortcuts"));
    }
    void theCommandListFindsAndRunsIt() {
        Bench b; QVERIFY(b.ready()); QVERIFY(activate(b.h));
        b.h.viewer.trigger("palette");
        auto* search = b.h.window->findChild<QQuickItem*>("commandSearch"); QVERIFY(search);
        QTRY_VERIFY_WITH_TIMEOUT(search->hasActiveFocus(), 10000);
        for (const char c : std::string("open diagnostics")) QTest::keyClick(b.h.window, c);
        QTest::keyClick(b.h.window, Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(b.message().startsWith(nothing), 10000);
    }
    void helpListsIt() {
        Bench b; QVERIFY(b.ready());
        auto* sheet = b.sheet(); QVERIFY(sheet);
        b.h.viewer.trigger("shortcuts-help");
        QTRY_VERIFY_WITH_TIMEOUT(b.sheetOpen(), 10000);
        sheet->setProperty("filterText", "diagnostics");
        QVariant matches;
        QVERIFY(QMetaObject::invokeMethod(sheet, "totalMatchCount", Q_RETURN_ARG(QVariant, matches)));
        QCOMPARE(matches.toInt(), 1);
    }
    // Last: the session stays installed for the rest of the process. The folder comes from it, not from the variable that
    // tells the decoder where to write.
    void theFolderIsTheOneOfTheAppsSession() {
        QCOMPARE(glancelot::diagnostics::folder(), QString());
        const QTemporaryDir settings; QVERIFY(settings.isValid());
        const glancelot::diagnostics::Session session(glancelot::diagnostics::Process::App, settings.path());
        qputenv("GLANCELOT_DIAGNOSTICS_DIR", "elsewhere");
        const QString expected = QDir::cleanPath(settings.path()) + "/diagnostics";
        QCOMPARE(glancelot::diagnostics::folder(), expected);
        QVERIFY(QDir().mkpath(expected));
        QFile file(expected + "/app-crash-1.dmp"); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("x"); file.close();
        auto fake = std::make_shared<FakeOpener>(); fake->gate.release(1);
        DiagnosticsFolder service;
        service.setOpener([fake](const QString& path) { QMutexLocker locker(&fake->lock); fake->folders << path; return true; });
        QSignalSpy opened(&service, &DiagnosticsFolder::opened);
        service.open();
        QTRY_COMPARE_WITH_TIMEOUT(opened.count(), 1, 10000);
        QCOMPARE(fake->calls(), QStringList{expected});
    }
};

QTEST_MAIN(DiagnosticsFolderUiTests)
#include "diagnostics_folder_ui_tests.moc"
