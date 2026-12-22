// SAFETY-01: "Open terminal here" never puts the folder path inside an argument or a command
// string. The plan is checked for both platforms on every platform, with folder names holding
// the characters that end or start a quoted string or a command in PowerShell, cmd, wt.exe or sh.
#include <QDir>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include "terminal_launch.hpp"

using glancelot::detail::TerminalLaunch;

namespace {

// The only command string any launch may hold. It is constant: no part of a path reaches it.
QStringList powershellArguments() {
    return {QStringLiteral("-NoExit"), QStringLiteral("-Command"),
            QStringLiteral("Set-Location -LiteralPath ([Environment]::CurrentDirectory)")};
}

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
        QStringLiteral("brackets [a] pair"),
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
            if (launch.arguments == powershellArguments()) continue;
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
        QCOMPARE(launches.last().arguments, powershellArguments());
    }
#ifdef Q_OS_WIN
    // Runs the real fallback: the argument checks above can't see where PowerShell ends up.
    void powershellOpensInTheFolder_data() {
        QTest::addColumn<QString>("name");
        QTest::newRow("plain") << QStringLiteral("plain");
        QTest::newRow("brackets") << QStringLiteral("trip [a] 2026");
        QTest::newRow("typographic quote") << QString::fromUtf8("x\u2019; exit 3; \u2018");
    }
    void powershellOpensInTheFolder() {
        QFETCH(QString, name);
        QTemporaryDir root;
        QVERIFY(root.isValid());
        QVERIFY(QDir(root.path()).mkdir(name));
        const QString folder = root.filePath(name);
        const auto launch = glancelot::detail::windowsTerminalLaunches(QDir::toNativeSeparators(folder), QString()).last();
        QProcess shell;
        shell.setWorkingDirectory(launch.workingDirectory);
        shell.start(launch.program, launch.arguments);
        QVERIFY2(shell.waitForStarted(30000), qPrintable(shell.errorString()));
        // A marker file written relative to the shell's location shows which folder it is in.
        shell.write("[IO.File]::WriteAllText((Join-Path $PWD.ProviderPath 'opened-here'), '')\nexit\n");
        shell.closeWriteChannel();
        QVERIFY2(shell.waitForFinished(60000), qPrintable(shell.errorString()));
        QVERIFY2(QFile::exists(QDir(folder).filePath(QStringLiteral("opened-here"))),
                 (shell.readAllStandardOutput() + shell.readAllStandardError()).constData());
    }
#endif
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
