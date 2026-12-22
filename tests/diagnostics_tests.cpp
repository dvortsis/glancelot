// DIAG: the local log and crash file. The rules under test are in docs/DIAGNOSTICS.md.
#include "diagnostics.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <thread>
#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <sys/resource.h>
#include <unistd.h>
#endif

using namespace glancelot::diagnostics;

namespace {
constexpr int kChildLimitMs = 60000;
const char kSecret[] = "PrivateMarkerInMemory";
const char kAddress[] = "4d61726b6572"; // "Marker" in letters, as an address

// ---- Child processes: this program again, with --child <mode>. The folder is in DIAG_TEST_CONFIG. ----

void faultInWriter() { detail::crash("access"); }
void hangInWriter() {
    for (;;) {
#ifdef Q_OS_WIN
        Sleep(1000); // sleep-ok: a writer that never ends
#else
        pause();
#endif
    }
}

[[maybe_unused]] void crashWithSecrets(const QByteArray& kind) {
    // The marker is on the stack, on the heap, and in the environment and command line the test chose.
    volatile char narrow[256];
    volatile char16_t wide[256];
    for (size_t i = 0; i < 256; ++i) { narrow[i] = kSecret[i % (sizeof(kSecret) - 1)]; wide[i] = char16_t(kSecret[i % (sizeof(kSecret) - 1)]); }
    const QString heap = QString::fromLatin1(kSecret).repeated(1000);
    detail::crash(kind);
    std::exit(int(narrow[3]) + int(wide[4]) + int(heap.size()));
}

int child(int argc, char** argv) {
    const QByteArray mode = argc > 2 ? argv[2] : "", argument = argc > 3 ? argv[3] : "";
    const QString config = qEnvironmentVariable("DIAG_TEST_CONFIG");
    if (mode == "console-plain" || mode == "crash-plain") {
        if (mode == "crash-plain") detail::crash(argument);
        qWarning("a warning"); qInfo("some information"); qCWarning(lcDecoder) << "in" << QString("C:/Photos/a.jpg"); qCInfo(lcDecoder) << "quiet";
        return 0;
    }
    if (mode == "log-file") {
        // Straight to the file, with small limits, so that several processes rotate all the time.
        LogFile log(config + "/diagnostics", {16 * 1024, 3});
        for (int i = 0; i < 400; ++i)
            if (!log.append({argument + " begin " + QByteArray::number(i) + QByteArray(100, 'x') + " end\n"})) return 9;
        return 0;
    }
    Session session(Process::App, config);
    if (mode == "quiet") { qDebug("debug"); qInfo("info"); qCInfo(lcViewer) << "info"; return 0; }
    if (mode == "console") {
        qWarning("a warning"); qInfo("some information"); qCWarning(lcDecoder) << "in" << QString("C:/Photos/a.jpg"); qCInfo(lcDecoder) << "quiet";
        return 0;
    }
    if (mode == "lines") { // slow enough that nothing is left out
        for (int i = 0; i < 1000; ++i) {
            qCWarning(lcFiles, "%s line %d end", argument.constData(), i);
            if (i % 100 == 99 && !detail::flush(30000)) return 9;
        }
        return 0;
    }
    if (mode == "flood") {
        for (int i = 0; i < 10000; ++i) qCWarning(lcFiles, "line %d %s", i, QByteArray(300, 'x').constData());
        return detail::flush(30000) ? 0 : 9;
    }
    if (mode == "warn") { qCWarning(lcFolders) << "one line"; return 0; }
    if (mode == "warn-many") { // more than enough failures to stop trying
        for (int i = 0; i < 20; ++i) { qCWarning(lcFolders) << "line" << i; detail::flush(30000); }
        return 0;
    }
    if (mode == "crash") crashWithSecrets(argument);
    if (mode == "crash-logged") { qCWarning(lcFolders) << "before the crash"; detail::crash(argument); }
    if (mode == "writer-faults") { detail::setCrashWriterForTest(faultInWriter); detail::crash(argument); }
    if (mode == "writer-hangs") { detail::setCrashWriterForTest(hangInWriter); detail::crash(argument); }
    if (mode == "crash-address") *reinterpret_cast<volatile int*>(std::uintptr_t(argument.toULongLong(nullptr, 16))) = 1;
    if (mode == "crash-threads") {
        std::thread first([&] { detail::crash(argument); }), second([&] { detail::crash(argument); });
        first.join(); second.join();
    }
    return 8;
}

struct Result {
    bool finished{}, crashed{};
    quint32 code{};
    QByteArray errors;
    qint64 milliseconds{};
};

using Variables = QList<QPair<QString, QString>>;

Result run(const QString& program, const QStringList& arguments, const Variables& variables) {
    QProcess process;
    auto environment = QProcessEnvironment::systemEnvironment();
    for (const auto* name : {"QT_LOGGING_RULES", "QT_LOGGING_CONF", "QT_LOGGING_TO_CONSOLE", "GLANCELOT_DIAGNOSTICS_DIR", "GLANCELOT_TEST_CRASH"}) environment.remove(name);
    environment.insert("QT_QPA_PLATFORM", "offscreen");
    environment.insert("QT_FORCE_STDERR_LOGGING", "1");
    for (const auto& [name, value] : variables) environment.insert(name, value);
    process.setProcessEnvironment(environment);
    process.setStandardOutputFile(QProcess::nullDevice());
    QElapsedTimer timer;
    timer.start();
    process.start(program, arguments);
    Result result;
    result.finished = process.waitForFinished(kChildLimitMs);
    if (!result.finished) { process.kill(); process.waitForFinished(10000); }
    result.milliseconds = timer.elapsed();
    result.crashed = process.exitStatus() == QProcess::CrashExit;
    result.code = quint32(process.exitCode());
    result.errors = process.readAllStandardError();
    return result;
}

Result runChild(const QString& config, const QString& mode, const QString& argument = {}, Variables variables = {}) {
    variables.append({"DIAG_TEST_CONFIG", config});
    return run(QCoreApplication::applicationFilePath(), {"--child", mode, argument}, variables);
}

QByteArray content(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QStringList tree(const QString& root) {
    QStringList found;
    QDirIterator it(root, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) found.append(QDir(root).relativeFilePath(it.next()));
    found.sort();
    return found;
}

#ifdef Q_OS_WIN
const QString kCrashFile = "%1-crash-%2.dmp";
#else
const QString kCrashFile = "%1-crash-%2.txt";
#endif
QString crashFile(const QString& config, const QString& process, int number) {
    return config + "/diagnostics/" + kCrashFile.arg(process).arg(number);
}

// The exit code (Windows) or signal (Linux) of each kind of crash.
quint32 expectedCode(const QString& kind) {
#ifdef Q_OS_WIN
    return kind == "access" ? 0xC0000005u : kind == "overflow" ? 0xC00000FDu : 0xC0000409u; // the last: abort's fail-fast
#else
    return quint32(kind == "access" || kind == "overflow" ? SIGSEGV : SIGABRT);
#endif
}

bool sameCrash(const Result& result, const QString& kind) {
    const bool same = result.finished && result.crashed && result.code == expectedCode(kind);
    if (!same) qWarning("finished %d crashed %d code %x after %lld ms: %s", result.finished, result.crashed, result.code, result.milliseconds, result.errors.constData());
    return same;
}

// A complete crash file that names the crash, is small and has no memory beyond the stacks. Empty when it is fine.
QString crashFileProblem(const QString& path, [[maybe_unused]] const QString& kind) {
    const QByteArray bytes = content(path);
    if (bytes.isEmpty()) return "missing or empty: " + path;
    if (bytes.size() > kMaxCrashFileBytes) return "too large";
#ifdef Q_OS_WIN
    const auto word = [&bytes](quint32 at) { return qsizetype(at) + 4 <= bytes.size() ? qFromLittleEndian<quint32>(bytes.constData() + at) : 0u; };
    if (!bytes.startsWith("MDMP")) return "not a minidump";
    const quint32 streams = word(8), directory = word(12);
    quint32 code = 0;
    bool threads = false, modules = false;
    for (quint32 i = 0; i < streams; ++i) {
        const quint32 type = word(directory + i * 12), at = word(directory + i * 12 + 8);
        if (type == 3) threads = word(at) > 0;
        if (type == 4) modules = word(at) > 0;
        if (type == 6) code = word(at + 8);
        // Threads, modules, stacks, the exception, the system and unloaded modules; nothing else, so no process memory.
        if (type != 0 && (type < 3 || type > 7) && type != 14) return QString("unexpected stream %1").arg(type);
    }
    // Aborts have no exception of their own; the C++ exception keeps the runtime's number.
    const quint32 wanted = kind == "access" ? 0xC0000005u : kind == "overflow" ? 0xC00000FDu : kind == "throw" ? 0xE06D7363u : 0x40000015u;
    if (code != wanted) return QString("exception %1").arg(code, 0, 16);
    if (!threads || !modules) return "no threads or modules";
#else
    if (!bytes.startsWith("Glancelot crash report")) return "no heading";
    if (!bytes.contains(expectedCode(kind) == quint32(SIGSEGV) ? "SIGSEGV" : "SIGABRT")) return "no signal name";
    if (!bytes.contains("Loaded code") || !bytes.contains("libc.so")) return "no list of loaded code";
    static const QRegularExpression frame("^[^ ]+\\+0x[0-9a-f]+$", QRegularExpression::MultilineOption);
    if (!frame.match(QString::fromLatin1(bytes)).hasMatch()) return "no addresses";
#endif
    return {};
}

// The last line of the log, which a crash writes.
QByteArray lastLine(const QString& config) {
    const auto lines = content(config + "/diagnostics/glancelot.log").trimmed().split('\n');
    return lines.last();
}
}

class DiagnosticsTests final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
#ifdef Q_OS_WIN
        // Children inherit it: no crash or missing-file dialog, and no report to Windows for a crash made on purpose.
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#else
        const rlimit none{0, 0};
        setrlimit(RLIMIT_CORE, &none);
#endif
    }

    void pathsAreReduced_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("expected");
        const auto row = [](const char* name, const char* text, const char* expected) { QTest::newRow(name) << QString::fromUtf8(text) << QString::fromUtf8(expected); };
        row("no path", "Unable to assign [undefined] to int", "Unable to assign [undefined] to int");
        row("words with a slash", "read/write error 3/4 in image/png", "read/write error 3/4 in image/png");
        row("windows", "Cannot open C:\\Users\\Ann\\a.jpg", "Cannot open <path .jpg>");
        row("forward slashes", "Cannot open C:/Users/Ann/a.JPG", "Cannot open <path .jpg>");
        row("reason stays", "Cannot open C:/Users/Ann/a.jpg: Permission denied", "Cannot open <path .jpg>: Permission denied");
        row("spaces", "Cannot open C:/My Photos/Day 1/our cat.jpg: Permission denied", "Cannot open <path .jpg>: Permission denied");
        row("unclear end", "Cannot list C:/My Photos/Day 1 because of Ann", "Cannot list <path>");
        row("quoted", "Cannot open \"C:\\\\Users\\\\Ann\\\\x y.nef\" now", "Cannot open \"<path .nef>\" now");
        row("quote in name", "Cannot open '/home/ann/Ben's trip/x' now", "Cannot open '<path>' now");
        row("two quoted", "copy \"C:/a/x.jpg\" to \"D:/b/y.png\" failed", "copy \"<path .png>\" failed");
        row("unc", "Cannot open \\\\server\\Ann\\a.tif", "Cannot open <path .tif>");
        row("long form", "Cannot open \\\\?\\C:\\Ann\\a.tif", "Cannot open <path .tif>");
        row("posix", "stat(/home/ann/Fotos/ä.webp) failed", "stat(<path .webp>");
        row("after a colon", "error:/home/ann/x", "error:<path>");
        row("colon in name", "open /home/ann/Trip: Paris/x.jpg", "open <path .jpg>");
        row("home", "open ~/Ann/x", "open <path>");
        row("file url", "file:///C:/Users/Ann/My%20Photos/a.jpg: no", "<path .jpg>: no");
        row("file url posix", "at file:///home/ann/a.png", "at <path .png>");
        row("web address", "see https://example.com/ann", "see https:<path>");
        row("thumbnail id", "QML Image: Failed image://thumb/12/160/QzovVXNlcnMvQW5u", "QML Image: Failed <path>");
        row("bare name", "Failed: my cat.jpg", "Failed: <path .jpg>");
        row("bare quoted name", "Failed \"my cat.jpg\" and \"b.png\"", "Failed \"<path .jpg>\" and \"<path .png>\"");
        row("bare name, start unclear", "Failed my cat.jpg twice", "<path .jpg> twice");
        row("only an extension", "no reader for .jpg files", "no reader for .jpg files");
        row("own interface file", "qrc:/qt/qml/Glancelot/ui/Main.qml:12:5: TypeError", "qrc:/qt/qml/Glancelot/ui/Main.qml:12:5: TypeError");
        row("own file then a path", "qrc:/a/Main.qml:12: C:/Users/Ann/x", "qrc:/a/Main.qml:12: <path>");
        row("own plugin", "Cannot load C:/Program Files/Glancelot/plugins/qjpeg.dll: broken", "Cannot load <app>/plugins/qjpeg.dll: broken");
        row("own file url", "file:///C:/Program Files/Glancelot/qml/Quick/Button.qml:3: x", "<app>/qml/Quick/Button.qml:3: x");
        row("photo in the app folder", "open C:/Program Files/Glancelot/Ann/a.jpg", "open <path .jpg>");
        row("app folder as a prefix", "open C:/Program Files/Glancelot2/a.dll", "open <path>");
        row("lines", "first\n  C:/Ann/b\r\nlast\n", "first | <path> | last");
        row("control characters", "a\tb\x1b[31mc", "a b [31mc");
    }
    void pathsAreReduced() {
        QFETCH(QString, text);
        QFETCH(QString, expected);
        QCOMPARE(reducePaths(text, "C:/Program Files/Glancelot"), expected);
    }
    void aPathForNewCode() {
        QCOMPARE(forLog("C:/Users/Ann/My cat.JPG"), QString("<path .jpg>"));
        QCOMPARE(forLog("/home/ann/x.jpg/notes"), QString("<path>"));
        QCOMPARE(forLog("/home/ann/secret.ann"), QString("<path>"));
        QCOMPARE(forLog({}), QString("<path>"));
    }

    void theLogKeepsItsLimits() {
        QTemporaryDir dir;
        const LogLimits limits{8 * 1024, 3};
        LogFile log(dir.path() + "/diagnostics", limits);
        for (int i = 0; i < 10000; i += 10) {
            QList<QByteArray> lines;
            for (int j = i; j < i + 10; ++j) lines.append("line " + QByteArray::number(j) + ' ' + QByteArray(j % 90, 'x') + '\n');
            QVERIFY(log.append(lines));
            for (const char* name : {"glancelot.log", "glancelot.1.log", "glancelot.2.log"})
                QVERIFY(QFileInfo(dir.path() + "/diagnostics/" + name).size() <= limits.fileBytes);
        }
        QCOMPARE(tree(dir.path()), QStringList({"diagnostics", "diagnostics/glancelot.1.log", "diagnostics/glancelot.2.log", "diagnostics/glancelot.log", "diagnostics/glancelot.log.lock"}));
        // The newest lines are there, in order and without a gap across the files.
        const QByteArray all = content(dir.path() + "/diagnostics/glancelot.2.log") + content(dir.path() + "/diagnostics/glancelot.1.log") + content(dir.path() + "/diagnostics/glancelot.log");
        const auto lines = all.trimmed().split('\n');
        for (qsizetype i = 0; i < lines.size(); ++i) QCOMPARE(lines[i].split(' ').value(1).toInt(), 10000 - int(lines.size()) + int(i));
    }
    void tenThousandMessagesStayWithinTheLimit() {
        QTemporaryDir dir;
        const auto result = runChild(dir.path(), "flood");
        QVERIFY(result.finished);
        QCOMPARE(result.code, 0u);
        qint64 total = 0;
        for (const auto& name : {"glancelot.log", "glancelot.1.log", "glancelot.2.log"}) {
            const qint64 size = QFileInfo(dir.path() + "/diagnostics/" + name).size();
            QVERIFY(size <= LogLimits{}.fileBytes);
            total += size;
        }
        QVERIFY(total > 0);
    }
    void processesShareOneLog() {
        QTemporaryDir dir;
        QList<Result> results(3);
        std::vector<std::thread> threads; // each starts and waits for its own child
        for (int i = 0; i < 3; ++i) threads.emplace_back([&, i] { results[i] = runChild(dir.path(), "lines", QString("p%1").arg(i)); });
        for (auto& thread : threads) thread.join();
        for (const auto& result : results) { QVERIFY(result.finished); QCOMPARE(result.code, 0u); }
        int next[3]{}, headings = 0;
        static const QRegularExpression shape("^\\d{4}-\\d\\d-\\d\\dT\\d\\d:\\d\\d:\\d\\d\\.\\d{3}Z app \\d+ W glancelot\\.files: p(\\d) line (\\d+) end$");
        for (const auto& line : content(dir.path() + "/diagnostics/glancelot.log").trimmed().split('\n')) {
            if (line.contains(" I glancelot.diagnostics: Glancelot ")) { ++headings; continue; }
            const auto match = shape.match(QString::fromUtf8(line));
            QVERIFY2(match.hasMatch(), line.constData());
            QCOMPARE(match.captured(2).toInt(), next[match.captured(1).toInt()]++);
        }
        QCOMPARE(headings, 3);
        for (const int count : next) QCOMPARE(count, 1000);
    }
    void processesRotateTogether() {
        QTemporaryDir dir;
        QList<Result> results(3);
        std::vector<std::thread> threads;
        for (int i = 0; i < 3; ++i) threads.emplace_back([&, i] { results[i] = runChild(dir.path(), "log-file", QString("p%1").arg(i)); });
        for (auto& thread : threads) thread.join();
        for (const auto& result : results) { QVERIFY(result.finished); QCOMPARE(result.code, 0u); }
        QCOMPARE(tree(dir.path()).size(), 5); // the folder, three files and the lock
        for (const char* name : {"glancelot.log", "glancelot.1.log", "glancelot.2.log"}) {
            const auto bytes = content(dir.path() + "/diagnostics/" + name);
            QVERIFY(!bytes.isEmpty() && bytes.size() <= 16 * 1024);
            for (const auto& line : bytes.trimmed().split('\n')) QVERIFY2(line.startsWith('p') && line.endsWith(" end"), line.constData());
        }
    }

    void aQuietRunCreatesNothing() {
        QTemporaryDir dir;
        const auto result = runChild(dir.path(), "quiet");
        QCOMPARE(result.code, 0u);
        QCOMPARE(tree(dir.path()), QStringList());
    }
    void moreDetailOnRequest() {
        QTemporaryDir dir;
        QCOMPARE(runChild(dir.path(), "quiet", {}, {{"QT_LOGGING_RULES", "glancelot.*=true"}}).code, 0u);
        const auto log = content(dir.path() + "/diagnostics/glancelot.log");
        QVERIFY(log.contains(" D default: debug\n"));
        QVERIFY(log.contains(" I glancelot.viewer: info\n"));
    }
    void theConsoleShowsWhatItDid() {
        QTemporaryDir dir;
        const auto before = runChild(dir.path(), "console-plain"), after = runChild(dir.path(), "console");
        QVERIFY(before.errors.contains("C:/Photos/a.jpg"));
        QCOMPARE(after.errors, before.errors);
        const auto log = content(dir.path() + "/diagnostics/glancelot.log");
        QVERIFY2(log.contains(" W default: a warning\n"), log.constData());
        QVERIFY2(log.contains(" W glancelot.decoder: in \"<path .jpg>\"\n"), log.constData());
        QVERIFY2(!log.contains("some information") && !log.contains("quiet") && !log.contains("Photos"), log.constData());
    }

    void anUnusableFolderIsIgnored_data() {
        QTest::addColumn<QString>("mode");
        QTest::newRow("one line") << "warn";
        QTest::newRow("many lines") << "warn-many";
    }
    void anUnusableFolderIsIgnored() {
        QFETCH(QString, mode);
        QTemporaryDir dir;
        QFile block(dir.path() + "/diagnostics"); // a file where the folder should be
        QVERIFY(block.open(QIODevice::WriteOnly) && block.write("mine") == 4);
        block.close();
        const auto result = runChild(dir.path(), mode);
        QVERIFY(result.finished);
        QVERIFY(!result.crashed);
        QCOMPARE(result.code, 0u);
        QCOMPARE(tree(dir.path()), QStringList("diagnostics"));
        QCOMPARE(content(block.fileName()), QByteArray("mine"));
        // A crash there still ends as a crash.
        QVERIFY(sameCrash(runChild(dir.path(), "crash", "access"), "access"));
        QCOMPARE(tree(dir.path()), QStringList("diagnostics"));
    }
    void aFullDiskIsIgnored() {
        class FullDisk final : public LogFile {
        public:
            using LogFile::LogFile;
            int writes{};
        protected:
            bool write(const QByteArray&) override { ++writes; return false; }
        };
        QTemporaryDir dir;
        FullDisk log(dir.path() + "/diagnostics");
        QVERIFY(!log.append({"line\n"}));
        QCOMPARE(log.writes, 1);
        // The whole process, with a log file that takes no bytes: on Linux a real "no space left on device".
        QTemporaryDir other;
        QVERIFY(QDir(other.path()).mkpath("diagnostics"));
#ifdef Q_OS_LINUX
        QVERIFY(QFile::link("/dev/full", other.path() + "/diagnostics/glancelot.log"));
#else
        QVERIFY(QDir(other.path()).mkpath("diagnostics/glancelot.log"));
#endif
        const auto result = runChild(other.path(), "warn-many");
        QVERIFY(result.finished);
        QVERIFY(!result.crashed);
        QCOMPARE(result.code, 0u);
    }
    void aLockedLogIsSkipped() {
#ifdef Q_OS_WIN
        QTemporaryDir dir;
        LogFile log(dir.path() + "/diagnostics");
        QVERIFY(log.append({"first\n"}));
        const auto path = QDir::toNativeSeparators(dir.path() + "/diagnostics/glancelot.log").toStdWString();
        const HANDLE held = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        QVERIFY(held != INVALID_HANDLE_VALUE);
        QVERIFY(!log.append({"second\n"}));
        const auto result = runChild(dir.path(), "warn-many");
        QVERIFY(result.finished);
        QCOMPARE(result.code, 0u);
        CloseHandle(held);
        QVERIFY(log.append({"third\n"}));
        QCOMPARE(content(dir.path() + "/diagnostics/glancelot.log"), QByteArray("first\nthird\n"));
#else
        QSKIP("Only Windows programs lock a file against writing.");
#endif
    }

    void crashesAreRecorded_data() {
        QTest::addColumn<QString>("kind");
        for (const char* kind : {"access", "abort", "fatal", "throw", "overflow"}) QTest::newRow(kind) << kind;
    }
    void crashesAreRecorded() {
        QFETCH(QString, kind);
        QTemporaryDir dir;
        const auto plain = runChild(dir.path(), "crash-plain", kind);
        QCOMPARE(tree(dir.path()), QStringList());
        QVERIFY(sameCrash(plain, kind));
        const auto result = runChild(dir.path(), "crash-logged", kind);
        QVERIFY(sameCrash(result, kind));
        QCOMPARE(result.code, plain.code);
        QVERIFY2(result.milliseconds < 20000, qPrintable(QString::number(result.milliseconds)));
        QCOMPARE(crashFileProblem(crashFile(dir.path(), "app", 1), kind), QString());
        const auto log = content(dir.path() + "/diagnostics/glancelot.log");
        QVERIFY2(log.contains("glancelot.folders: before the crash\n"), log.constData());
        const auto last = lastLine(dir.path());
        QVERIFY2(last.contains(" F glancelot.crash: ") && last.contains("; details in app-crash-1."), last.constData());
    }
    void theAppAndTheDecoderAreCovered_data() {
        QTest::addColumn<QString>("process");
        QTest::addColumn<QString>("kind");
        for (const char* process : {"app", "decoder"})
            for (const char* kind : {"access", "abort", "fatal", "throw", "overflow"})
                QTest::addRow("%s %s", process, kind) << process << kind;
    }
    void theAppAndTheDecoderAreCovered() {
        QFETCH(QString, process);
        QFETCH(QString, kind);
        QTemporaryDir root;
        const QString config = root.path() + QString::fromUtf8("/Ann's 配置");
        QVERIFY(QDir().mkpath(root.path() + "/work"));
        const Variables variables{{"GLANCELOT_CONFIG_DIR", config}, {"GLANCELOT_DIAGNOSTICS_DIR", config + "/diagnostics"}, {"GLANCELOT_TEST_CRASH", process + ':' + kind}};
        const auto result = process == "app"
            ? run(GLANCELOT_APP_PATH, {"--no-resume", "--quit-after", "100"}, variables)
            : run(GLANCELOT_DECODER_PATH, {config + "/PrivateName.jpg"}, variables);
        QVERIFY(sameCrash(result, kind));
        QCOMPARE(crashFileProblem(crashFile(config, process, 1), kind), QString());
        const auto last = lastLine(config);
        QVERIFY2(last.contains((' ' + process + ' ').toUtf8()) && last.contains(" F glancelot.crash: ") && !last.contains("Private") && !last.contains("Ann"), last.constData());
        // Nothing outside the diagnostics folder.
        for (const auto& path : tree(root.path()))
            QVERIFY2(path == "work" || path == QString::fromUtf8("Ann's 配置") || path.startsWith(QString::fromUtf8("Ann's 配置/diagnostics")), qPrintable(path));
    }
    void aDecoderWithoutAnAppWritesNothing() {
        QTemporaryDir dir;
        const auto result = run(GLANCELOT_DECODER_PATH, {dir.path() + "/a.jpg"}, {{"GLANCELOT_CONFIG_DIR", dir.path()}, {"GLANCELOT_TEST_CRASH", "decoder:access"}});
        QVERIFY(result.finished && !result.crashed);
        QCOMPARE(result.code, 1u); // no such photo; without a folder even the test switch is off
        QCOMPARE(tree(dir.path()), QStringList());
    }
    void theAppOutlivesACrashedDecoder() {
        QTemporaryDir root;
        const QString config = root.path() + "/config", photo = root.path() + "/PrivateName.png", report = root.path() + "/report.json";
        QImage image(64, 48, QImage::Format_RGB32);
        image.fill(Qt::darkGreen);
        QVERIFY(image.save(photo));
        // The app hands its folder to the decoder; the test does not name it.
        const auto result = run(GLANCELOT_APP_PATH, {"--no-resume", "--quit-after", "4000", "--report", report, photo},
            {{"GLANCELOT_CONFIG_DIR", config}, {"GLANCELOT_TEST_CRASH", "decoder:access"}});
        QVERIFY(result.finished);
        QVERIFY2(!result.crashed, result.errors.constData());
        QCOMPARE(result.code, 0u);
        QCOMPARE(crashFileProblem(crashFile(config, "decoder", 1), "access"), QString());
        const auto log = content(config + "/diagnostics/glancelot.log");
        QVERIFY2(log.contains(" decoder ") && !log.contains("PrivateName"), log.constData());
        QVERIFY2(log.contains(", version " + QByteArray(GLANCELOT_TEST_VERSION) + "; details in decoder-crash-1"), log.constData()); // the app may add lines
    }
#ifdef Q_OS_LINUX
    void theDefaultFolderIsTheSettingsFolder() {
        QTemporaryDir home;
        const auto result = run(GLANCELOT_APP_PATH, {"--no-resume", "--quit-after", "100"},
            {{"GLANCELOT_CONFIG_DIR", ""}, {"HOME", home.path()}, {"XDG_CONFIG_HOME", home.path() + "/config"}, {"GLANCELOT_TEST_CRASH", "app:access"}});
        QVERIFY(sameCrash(result, "access"));
        QCOMPARE(crashFileProblem(crashFile(home.path() + "/config/Glancelot/Glancelot", "app", 1), "access"), QString());
    }
#endif

    void crashFilesHoldNoPrivateData_data() { crashesAreRecorded_data(); }
    void crashFilesHoldNoPrivateData() {
        QFETCH(QString, kind);
        QTemporaryDir root;
        const QString secret = QString::fromLatin1(kSecret), config = root.path() + '/' + secret;
        QVERIFY(sameCrash(runChild(config, "crash", kind, {{"DIAG_TEST_OTHER", secret}}), kind));
        const auto bytes = content(crashFile(config, "app", 1));
        QCOMPARE(crashFileProblem(crashFile(config, "app", 1), kind), QString());
        const auto holds = [&bytes](const QString& text) {
            return bytes.contains(text.toUtf8()) || bytes.contains(QByteArray(reinterpret_cast<const char*>(text.utf16()), text.size() * 2));
        };
        // Any eight characters of the marker, since a filter may leave parts.
        for (qsizetype i = 0; i + 8 <= secret.size(); ++i) QVERIFY2(!holds(secret.mid(i, 8)), qPrintable(secret.mid(i, 8)));
        const QString home = QDir::home().dirName();
        if (home.size() >= 4) QVERIFY2(!holds('\\' + home + '\\') && !holds('/' + home + '/'), "the crash file names the home folder");
    }
    // Damaged pointers can be made of text.
    void anAddressMadeOfTextIsLeftOut() {
        QTemporaryDir dir;
        QVERIFY(sameCrash(runChild(dir.path(), "crash-address", kAddress), "access"));
        const auto bytes = content(crashFile(dir.path(), "app", 1));
        QCOMPARE(crashFileProblem(crashFile(dir.path(), "app", 1), "access"), QString());
        QVERIFY(!bytes.contains("rekraM") && !bytes.contains(kAddress)); // as a number in memory, and as text
#ifdef Q_OS_LINUX
        QVERIFY(bytes.contains("fault address elsewhere"));
#endif
    }
    void onlyTheNewestCrashFilesAreKept() {
        QTemporaryDir dir;
        const Variables variables{{"GLANCELOT_DIAGNOSTICS_DIR", dir.path() + "/diagnostics"}, {"GLANCELOT_TEST_CRASH", "decoder:access"}};
        const auto crash = [&] { return sameCrash(run(GLANCELOT_DECODER_PATH, {"a.jpg"}, variables), "access"); };
        for (int i = 0; i < kDecoderCrashFiles; ++i) QVERIFY(crash());
        // Make the second one the oldest. The next crash replaces it and leaves the others.
        QFile second(crashFile(dir.path(), "decoder", 2));
        QVERIFY(second.open(QIODevice::ReadWrite));
        QVERIFY(second.setFileTime(QDateTime::currentDateTimeUtc().addDays(-2), QFileDevice::FileModificationTime));
        second.close();
        const auto first = QFileInfo(crashFile(dir.path(), "decoder", 1)).lastModified();
        QVERIFY(crash());
        QCOMPARE(QDir(dir.path() + "/diagnostics").entryList({"*-crash-*"}, QDir::Files).size(), kDecoderCrashFiles);
        QCOMPARE(QFileInfo(crashFile(dir.path(), "decoder", 1)).lastModified(), first);
        QVERIFY(QFileInfo(second.fileName()).lastModified() > first);
        QCOMPARE(crashFileProblem(second.fileName(), "access"), QString());
    }
    void aCrashOrHangInTheHandlerStillEndsTheProcess_data() {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<QString>("kind");
        for (const char* mode : {"writer-faults", "writer-hangs"})
            for (const char* kind : {"access", "abort"}) QTest::addRow("%s %s", mode, kind) << mode << kind;
    }
    void aCrashOrHangInTheHandlerStillEndsTheProcess() {
        QFETCH(QString, mode);
        QFETCH(QString, kind);
        QTemporaryDir dir;
        const auto result = runChild(dir.path(), mode, kind);
        QVERIFY(result.finished);
        QVERIFY(result.crashed);
        QVERIFY2(result.milliseconds < 20000, qPrintable(QString::number(result.milliseconds)));
#ifdef Q_OS_LINUX
        // A fault inside the handler ends the process as that fault.
        if (mode == "writer-faults") { QCOMPARE(result.code, quint32(SIGSEGV)); return; }
#endif
        QCOMPARE(result.code, expectedCode(kind));
        // The fault is caught at once; otherwise the process only ends when the 5 s for the file are over.
        if (mode == "writer-faults") QVERIFY2(result.milliseconds < 5000, qPrintable(QString::number(result.milliseconds)));
    }
    void twoThreadsCrashAtOnce() {
        QTemporaryDir dir;
        for (int i = 0; i < 5; ++i) QVERIFY(sameCrash(runChild(dir.path(), "crash-threads", "access"), "access"));
        const auto files = QDir(dir.path() + "/diagnostics").entryList({"*-crash-*"}, QDir::Files);
        QCOMPARE(files.size(), 5); // one file per process, each complete
        for (const auto& file : files) QCOMPARE(crashFileProblem(dir.path() + "/diagnostics/" + file, "access"), QString());
    }
};

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--child") == 0) return child(argc, argv);
    QCoreApplication app(argc, argv);
    DiagnosticsTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "diagnostics_tests.moc"
