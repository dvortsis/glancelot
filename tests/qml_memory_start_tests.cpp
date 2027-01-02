// QML-GC-CRASH: Qt 6.8.3 can free QML objects that are still in use, when a collection is interrupted by the app's own work or runs under
// JavaScript that was compiled meanwhile. The app makes its QML engine with both left out (app/startup_environment.hpp). This starts the
// shipped program.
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
        QTest::addColumn<QString>("limit"); // what was set before the start; empty: nothing
        QTest::addColumn<QString>("interpreter");
        QTest::addColumn<QString>("used");  // what the QML engine was made with
        QTest::addColumn<QString>("left");  // what is set afterwards, and passed on to a program that the app opens
        QTest::newRow("nothing set") << QString() << QString() << "0 1" << "- -";
        QTest::newRow("a limit is set") << "7" << QString() << "7 1" << "7 -";
        QTest::newRow("the interpreter is set") << QString() << "yes" << "0 yes" << "- yes";
    }
    void theAppSetsItAndKeepsAValueThatIsSet() {
        QFETCH(QString, limit); QFETCH(QString, interpreter); QFETCH(QString, used); QFETCH(QString, left);
        QTemporaryDir work; QVERIFY(work.isValid());
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.remove("QV4_GC_TIMELIMIT"); environment.remove("QV4_FORCE_INTERPRETER"); // CTest sets them for every test, and the app would inherit that
        if (!limit.isEmpty()) environment.insert("QV4_GC_TIMELIMIT", limit);
        if (!interpreter.isEmpty()) environment.insert("QV4_FORCE_INTERPRETER", interpreter);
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
        const auto said = QJsonDocument::fromJson(report.readAll()).object();
        QCOMPARE(said.value("qml_made_with").toString(), used);
        QCOMPARE(said.value("qml_variables").toString(), left);
    }
    void everyTestProgramGetsIt() { // from cmake/TestLabels.cmake; started by hand, this fails
        QCOMPARE(qEnvironmentVariable("QV4_GC_TIMELIMIT"), QStringLiteral("0"));
        QCOMPARE(qEnvironmentVariable("QV4_FORCE_INTERPRETER"), QStringLiteral("1"));
    }
};

QTEST_GUILESS_MAIN(QmlMemoryStartTests)
#include "qml_memory_start_tests.moc"
