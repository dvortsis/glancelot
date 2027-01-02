// QML-GC-CRASH: Qt 6.8.3 can free QML objects that are still in use when a collection is interrupted by the app's own work. The app
// therefore sets QV4_GC_TIMELIMIT=0 before its QML engine exists (app/startup_environment.hpp). This starts the shipped program.
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

class QmlMemoryStartTests final : public QObject {
    Q_OBJECT
private slots:
    void theAppSetsItAndKeepsAValueThatIsSet_data() {
        QTest::addColumn<bool>("preset");
        QTest::addColumn<QString>("value"); // what was set before the start
        QTest::addColumn<QString>("used");  // what the QML engine was made with
        QTest::newRow("nothing set") << false << QString() << "0";
        QTest::newRow("a limit is set") << true << "7" << "7";
    }
    void theAppSetsItAndKeepsAValueThatIsSet() {
        QFETCH(bool, preset); QFETCH(QString, value); QFETCH(QString, used);
        QTemporaryDir work; QVERIFY(work.isValid());
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.remove("QV4_GC_TIMELIMIT"); // CTest sets it for every test, and the app would inherit that
        if (preset) environment.insert("QV4_GC_TIMELIMIT", value);
        environment.insert("QT_QPA_PLATFORM", "offscreen");
        environment.insert("GLANCELOT_CONFIG_DIR", work.filePath("config"));
        const auto reportPath = work.filePath("report.json");
        QProcess process; process.setProcessEnvironment(environment);
        process.start(QStringLiteral(GLANCELOT_APP_PATH), {"--no-resume", "--report", reportPath, "--quit-after", "800"});
        const bool finished = process.waitForFinished(60000);
        if (!finished) { process.kill(); process.waitForFinished(10000); }
        const auto errors = process.readAllStandardError();
        QVERIFY2(finished && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0, errors.constData());
        QFile report(reportPath); QVERIFY2(report.open(QIODevice::ReadOnly), errors.constData());
        QCOMPARE(QJsonDocument::fromJson(report.readAll()).object().value("qml_gc_time_limit").toString(), used);
    }
    void everyTestProgramGetsIt() { // from cmake/TestLabels.cmake; started by hand, this fails
        QCOMPARE(qEnvironmentVariable("QV4_GC_TIMELIMIT"), QStringLiteral("0"));
    }
};

QTEST_GUILESS_MAIN(QmlMemoryStartTests)
#include "qml_memory_start_tests.moc"
