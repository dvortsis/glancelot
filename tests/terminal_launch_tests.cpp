// SAFETY-01: "Open terminal here" never puts the folder path inside an argument or a command
// string. The plan is checked for both platforms on every platform, with folder names holding
// the characters that end or start a quoted string or a command in PowerShell, cmd, wt.exe or sh.
#include <QTest>
#include "terminal_launch.hpp"

using glancelot::detail::TerminalLaunch;

namespace {

QStringList hostileNames() {
    return {
        QString::fromUtf8("right \u2019 quote"),
        QString::fromUtf8("left \u2018 quote"),
        QString::fromUtf8("low \u201A and reversed \u201B quotes"),
        QStringLiteral("ascii ' quote"),
        QStringLiteral("semi ; colon"),
        QStringLiteral("sub $(expression)"),
        QStringLiteral("amp & ersand"),
        QStringLiteral("double \" quote"),
        QStringLiteral("back ` tick and | pipe"),
        QStringLiteral("x'; new-tab marker; '"),
        QString::fromUtf8("x\u2019; Write-Output marker; \u2018"),
        QStringLiteral("  spaces  "),
    };
}

void verifyPathOnlyAsWorkingDirectory(const QList<TerminalLaunch>& launches, const QString& directory, const QString& name) {
    QVERIFY(!launches.isEmpty());
    for (const auto& launch : launches) {
        QCOMPARE(launch.workingDirectory, directory);
        QVERIFY2(!launch.program.contains(name), qPrintable(launch.program));
        for (const auto& argument : launch.arguments) {
            QVERIFY2(!argument.contains(name), qPrintable(argument));
            QVERIFY2(!argument.contains(directory), qPrintable(argument));
            for (const auto* commandFlag : {"-Command", "-c", "/c", "/k", "-EncodedCommand", "-e"})
                QVERIFY2(argument.compare(QLatin1String(commandFlag), Qt::CaseInsensitive) != 0, qPrintable(argument));
        }
    }
}

} // namespace

class TerminalLaunchTests : public QObject {
    Q_OBJECT
private slots:
    void windowsPathIsOnlyTheWorkingDirectory_data() {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("windowsTerminal");
        for (const auto& name : hostileNames()) {
            QTest::newRow(qPrintable(QStringLiteral("wt: ") + name)) << name << true;
            QTest::newRow(qPrintable(QStringLiteral("powershell: ") + name)) << name << false;
        }
    }
    void windowsPathIsOnlyTheWorkingDirectory() {
        QFETCH(QString, name);
        QFETCH(bool, windowsTerminal);
        const QString directory = QStringLiteral("C:\\Users\\me\\Pictures\\") + name;
        const QString wt = QStringLiteral("C:\\Program Files\\WindowsApps\\wt.exe");
        const auto launches = glancelot::detail::windowsTerminalLaunches(directory, windowsTerminal ? wt : QString());
        verifyPathOnlyAsWorkingDirectory(launches, directory, name);
        QCOMPARE(launches.size(), windowsTerminal ? 2 : 1);
        if (windowsTerminal) {
            QCOMPARE(launches.first().program, wt);
            QCOMPARE(launches.first().arguments, QStringList({QStringLiteral("-d"), QStringLiteral(".")}));
        }
        QCOMPARE(launches.last().program, QStringLiteral("powershell.exe"));
        QCOMPARE(launches.last().arguments, QStringList({QStringLiteral("-NoExit")}));
    }
    void unixPathIsOnlyTheWorkingDirectory_data() {
        QTest::addColumn<QString>("name");
        for (const auto& name : hostileNames()) QTest::newRow(qPrintable(name)) << name;
    }
    void unixPathIsOnlyTheWorkingDirectory() {
        QFETCH(QString, name);
        const QString directory = QStringLiteral("/home/me/Pictures/") + name;
        const auto launches = glancelot::detail::unixTerminalLaunches(
            directory, QStringLiteral("/opt/my terminal/bin/term"), {QStringLiteral("/usr/bin/x-terminal-emulator"), QStringLiteral("/usr/bin/xterm")});
        verifyPathOnlyAsWorkingDirectory(launches, directory, name);
        QCOMPARE(launches.size(), 3);
        // $TERMINAL is one program path with no arguments: never split, never handed to sh -c.
        QCOMPARE(launches.at(0).program, QStringLiteral("/opt/my terminal/bin/term"));
        QCOMPARE(launches.at(1).program, QStringLiteral("/usr/bin/x-terminal-emulator"));
        QCOMPARE(launches.at(2).program, QStringLiteral("/usr/bin/xterm"));
        for (const auto& launch : launches) QVERIFY(launch.arguments.isEmpty());
    }
    void unixSkipsMissingOverrideAndEmptyCandidates() {
        const QString directory = QStringLiteral("/tmp/a ; b");
        const auto launches = glancelot::detail::unixTerminalLaunches(directory, QString(), {QString(), QStringLiteral("/usr/bin/konsole")});
        QCOMPARE(launches.size(), 1);
        QCOMPARE(launches.first().program, QStringLiteral("/usr/bin/konsole"));
        QCOMPARE(launches.first().workingDirectory, directory);
        QVERIFY(glancelot::detail::unixTerminalLaunches(directory, QString(), {}).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TerminalLaunchTests)
#include "terminal_launch_tests.moc"
