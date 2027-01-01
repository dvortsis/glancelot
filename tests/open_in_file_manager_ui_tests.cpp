// OPEN-IN-FILE-MANAGER: "Reveal in File Manager" never holds the window up, and its message comes when it is still of use. A
// stand-in takes the place of the system, so no file manager opens. What the system is asked for: platform_integration_tests.cpp.
#include <QtTest>
#include "glancelot/platform_integration.hpp"
#include "glancelot/viewer_controller.hpp"
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QMutex>
#include <QProcess>
#include <QSemaphore>
#include <QTemporaryDir>
#include <memory>

using glancelot::PlatformIntegration;
using namespace std::chrono_literals;

namespace {
constexpr auto quitWhileHanging = "GLANCELOT_TEST_QUIT_WHILE_HANGING";
const QString untouched = QStringLiteral("Open a photo to begin."), failed = QStringLiteral("Could not open file manager.");

// The system: a name with "held" waits until the test lets it go, a name with "bad" fails.
struct Desk {
    QMutex lock;
    QStringList names;
    bool onMainThread{};
    QSemaphore gate{0};
    bool show(const QString& path) {
        const QString name = QFileInfo(path).fileName();
        {
            const QMutexLocker locker(&lock);
            names << name;
            onMainThread = onMainThread || QThread::currentThread() == QCoreApplication::instance()->thread();
        }
        return (!name.contains("held") || gate.tryAcquire(1, 60000)) && !name.contains("bad");
    }
    QStringList calls() { const QMutexLocker locker(&lock); return names; }
};
} // namespace

class OpenInFileManagerUiTests final : public QObject {
    Q_OBJECT
    std::shared_ptr<Desk> desk;
    QList<QFuture<bool>> asked;

    void use(std::chrono::milliseconds patience) {
        PlatformIntegration::setRevealer([desk = desk](const QString& path) { return desk->show(path); }, patience);
    }
    QFuture<bool> ask(const QString& name) {
        asked << PlatformIntegration::revealInFileManager(QDir::tempPath() + '/' + name);
        return asked.last();
    }
    bool running(const QString& name) { return QTest::qWaitFor([&] { return desk->calls().contains(name); }, 10000); }
    static bool answered(const QFuture<bool>& future) { return QTest::qWaitFor([&] { return future.isFinished(); }, 10000); }
    // Whatever the viewer had to say about earlier requests has been said when this one's answer is here: answers come in order.
    bool settled() {
        const auto heard = ask("last").then(this, [](bool) {});
        return QTest::qWaitFor([&] { return heard.isFinished(); }, 10000);
    }
private slots:
    void init() {
        desk = std::make_shared<Desk>();
        use(60s);
    }
    void cleanup() {
        desk->gate.release(100);
        for (const auto& future : std::exchange(asked, {})) QVERIFY(answered(future));
    }

    void theWindowGoesOnAndHearsOfAFailure() {
        ViewerController viewer;
        QVERIFY(viewer.revealInFileManager("held bad")); // taken
        QVERIFY(running("held bad"));
        QCOMPARE(viewer.status(), untouched);
        QVERIFY(!desk->onMainThread);
        desk->gate.release();
        QTRY_COMPARE_WITH_TIMEOUT(viewer.status(), failed, 10000);
    }
    void successNeedsNoMessage() {
        ViewerController viewer;
        QVERIFY(viewer.revealInFileManager("good"));
        QVERIFY(running("good"));
        QVERIFY(settled());
        QCOMPARE(viewer.status(), untouched);
    }
    void nothingToShowIsSaidAtOnce() {
        ViewerController viewer;
        QVERIFY(!viewer.revealInFileManager());
        QCOMPARE(viewer.status(), QString("No photo or folder is open to reveal."));
        const auto answer = PlatformIntegration::revealInFileManager({});
        QVERIFY(answer.isFinished() && !answer.result());
        QCOMPARE(desk->calls(), QStringList());
    }
    void aRefusalIsTheNewestNews() {
        ViewerController viewer;
        QVERIFY(viewer.revealInFileManager("held bad"));
        QVERIFY(running("held bad"));
        QVERIFY(!viewer.revealInFileManager()); // nothing is open
        desk->gate.release();
        QVERIFY(settled());
        QCOMPARE(viewer.status(), QString("No photo or folder is open to reveal."));
    }
    // Explorer takes no path of 260 characters or more; Linux has no such limit.
    void theMessageSaysThatAPathIsTooLong_data() {
        QTest::addColumn<int>("length");
        QTest::newRow("259") << 259;
        QTest::newRow("260") << 260;
    }
    void theMessageSaysThatAPathIsTooLong() {
        QFETCH(int, length);
        QString path = QDir::tempPath() + "/bad ";
        path += QString(length - path.size(), 'x');
        ViewerController viewer;
        QVERIFY(viewer.revealInFileManager(path));
#ifdef Q_OS_WIN
        const QString said = length < 260 ? failed : QStringLiteral("The path is too long for the file manager. Shorten the name of a folder above it, then try again.");
#else
        const QString said = failed;
#endif
        QTRY_COMPARE_WITH_TIMEOUT(viewer.status(), said, 10000);
    }
    void aLateFailureIsNoNews_data() {
        QTest::addColumn<QString>("then");
        for (const char* then : {"photo", "folder", "request"}) QTest::newRow(then) << QString(then);
    }
    void aLateFailureIsNoNews() {
        QFETCH(QString, then);
        QTemporaryDir media; QVERIFY(media.isValid());
        const QString photo = media.filePath("one.png"), other = media.filePath("two.png");
        QImage image(8, 8, QImage::Format_RGB32); image.fill(Qt::red);
        QVERIFY(image.save(photo) && image.save(other));
        ViewerController viewer;
        const auto visit = [&](const QString& name) { // a folder without photos, so that only the folder tells the two apart
            const QString folder = media.filePath(name);
            if (!QDir().mkdir(folder)) return false;
            viewer.navigateDirectory(folder);
            return QTest::qWaitFor([&] { return QFileInfo(viewer.directory()).fileName() == name && viewer.filePath().isEmpty(); }, 10000);
        };
        if (then == "folder") QVERIFY(visit("first folder"));
        else {
            viewer.open(photo);
            QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady(), 10000);
        }
        QVERIFY(viewer.revealInFileManager("held bad"));
        QVERIFY(running("held bad"));
        if (then == "photo") viewer.open(other);
        else if (then == "folder") QVERIFY(visit("second folder"));
        else QVERIFY(viewer.revealInFileManager("good"));
        QStringList said;
        connect(&viewer, &ViewerController::stateChanged, this, [&] { said << viewer.status(); });
        desk->gate.release();
        if (then == "request") QVERIFY(running("good")); // or the last one would take its place
        QVERIFY(settled());
        QVERIFY2(!said.contains(failed) && viewer.status() != failed, qPrintable(said.join('|')));
    }
    void aViewerThatIsGoneHearsNothing() {
        auto viewer = std::make_unique<ViewerController>();
        QVERIFY(viewer->revealInFileManager("held bad"));
        QVERIFY(running("held bad"));
        viewer.reset();
        desk->gate.release();
        QVERIFY(settled());
    }
    void theNewestRequestTakesTheWaitingOnesPlace() {
        const auto first = ask("held");
        QVERIFY(running("held"));
        const auto second = ask("second"), third = ask("third");
        QVERIFY(second.isCanceled());
        QCOMPARE(desk->calls(), QStringList{"held"}); // one at a time
        desk->gate.release();
        QVERIFY(answered(first) && first.result());
        QVERIFY(answered(third) && third.result());
        QCOMPARE(desk->calls(), QStringList({"held", "third"}));
    }
    void aDriveThatHangsHoldsNobodyUpForever() {
        use(50ms);
        const auto hanging = ask("held");
        QVERIFY(running("held"));
        const auto next = ask("next");
        QVERIFY(answered(next) && next.result());
        QVERIFY(!hanging.isFinished());
        desk->gate.release();
        QVERIFY(answered(hanging) && hanging.result()); // its own answer still comes
    }
    void theThreadsThatHangAreCounted() {
        use(50ms);
        QStringList names;
        for (int i = 0; i < 4; ++i) {
            names << QStringLiteral("held %1").arg(i);
            ask(names.last());
            QVERIFY(running(names.last()));
        }
        const auto tooMany = ask("one more");
        QVERIFY(answered(tooMany));
        QVERIFY(!tooMany.isCanceled() && !tooMany.result());
        QCOMPARE(desk->calls(), names);
        use(60s);
        desk->gate.release(4);
        for (const auto& future : std::as_const(asked)) QVERIFY(answered(future));
        const auto again = ask("again"); // the drives are back
        QVERIFY(answered(again) && again.result());
    }
    // The other half is in main().
    void theProgramEndsWhileADriveHangs() {
        QProcess program;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(quitWhileHanging, "1");
        program.setProcessEnvironment(environment);
        program.start(QCoreApplication::applicationFilePath(), QStringList());
        QVERIFY(program.waitForStarted(10000));
        const bool ended = program.waitForFinished(20000);
        if (!ended) { program.kill(); program.waitForFinished(10000); }
        QVERIFY(ended);
        QCOMPARE(program.exitStatus(), QProcess::NormalExit);
        QCOMPARE(program.exitCode(), 0);
    }
};

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    if (qEnvironmentVariableIsSet(quitWhileHanging)) {
        QGuiApplication app(argc, argv);
        static auto* const started = new QSemaphore(0);
        static auto* const never = new QSemaphore(0);
        PlatformIntegration::setRevealer([](const QString&) { started->release(); never->acquire(); return true; });
        const auto answer = PlatformIntegration::revealInFileManager(QDir::tempPath());
        const auto waiting = started->tryAcquire(1, 10000) ? PlatformIntegration::revealInFileManager(QDir::tempPath()) : answer;
        return answer.isFinished() || waiting.isFinished() ? 3 : 0;
    }
    const QTemporaryDir config;
    if (!config.isValid()) return 1;
    qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
    QGuiApplication app(argc, argv);
    OpenInFileManagerUiTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "open_in_file_manager_ui_tests.moc"
