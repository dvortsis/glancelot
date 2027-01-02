// DIAG: the local log and crash file. The rules under test are in docs/DIAGNOSTICS.md.
#include "diagnostics.hpp"
#include "glancelot/navigation.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QQuickWindow>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <atomic>
#include <cstring>
#include <functional>
#include <string>
#include <thread>
#include <vector>
#ifdef Q_OS_WIN
#include <windows.h>
#include <tlhelp32.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

using namespace glancelot::diagnostics;

namespace {
constexpr int kChildLimitMs = 60000;
const char kSecret[] = "PrivateMarkerInMemory";
#ifdef Q_OS_WIN
const char *const kSegmentName = " in diagnostics_tests.exe+0x", *const kAbortName = " F glancelot.crash: ";
#else
const char *const kSegmentName = " F glancelot.crash: SIGSEGV in diagnostics_tests+0x", *const kAbortName = " F glancelot.crash: SIGABRT in ";
#endif
#ifdef Q_OS_WIN
constexpr DWORD kOwnCode = 0xE0001234;
#endif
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
    // And on the stack of a second thread, which waits.
    std::atomic<bool> ready{};
    std::thread([&ready] {
        volatile char text[256];
        for (size_t i = 0; i < 256; ++i) text[i] = kSecret[i % (sizeof(kSecret) - 1)];
        ready = true;
        ready.notify_one();
        for (;;) hangInWriter();
        std::exit(text[3]);
    }).detach();
    ready.wait(false);
    detail::crash(kind);
    std::exit(int(narrow[3]) + int(wide[4]) + int(heap.size()));
}

// Holds the log's thread from outside, as a stuck disk would. It is the thread that appears with the first message.
QSet<quint32> threadIds() {
    QSet<quint32> ids;
#ifdef Q_OS_WIN
    const HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Thread32First(list, &entry); more; more = Thread32Next(list, &entry))
        if (entry.th32OwnerProcessID == GetCurrentProcessId()) ids.insert(entry.th32ThreadID);
    CloseHandle(list);
#else
    for (const auto& name : QDir("/proc/self/task").entryList(QDir::Dirs | QDir::NoDotAndDotDot)) ids.insert(name.toUInt());
#endif
    return ids;
}
#ifndef Q_OS_WIN
int gate[2];
std::atomic<int> atGate{};
void waitAtGate(int) {
    const int before = errno;
    ++atGate;
    char byte;
    [[maybe_unused]] const auto got = ::read(gate[0], &byte, 1); // until releaseThreads()
    errno = before;
}
#endif
QSet<quint32> holdLogThread() {
    const auto before = threadIds();
    qCWarning(lcFiles, "the first line");
    // When this returns, the thread waits for messages and holds no lock.
    if (!detail::flush(30000)) return {};
    const auto held = threadIds() - before;
#ifdef Q_OS_WIN
    for (const auto id : held) {
        const HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, id);
        CONTEXT context{};
        context.ContextFlags = CONTEXT_CONTROL;
        // SuspendThread() returns early; reading the context waits until the thread has stopped.
        if (!thread || SuspendThread(thread) == DWORD(-1) || !GetThreadContext(thread, &context)) return {};
        CloseHandle(thread);
    }
#else
    struct sigaction action{};
    action.sa_handler = waitAtGate;
    if (pipe(gate) != 0 || sigaction(SIGUSR1, &action, nullptr) != 0) return {};
    for (const auto id : held) if (syscall(SYS_tgkill, getpid(), pid_t(id), SIGUSR1) != 0) return {};
    while (atGate < held.size()) std::this_thread::yield(); // the test ends a child that takes too long
#endif
    return held;
}
void releaseThreads(const QSet<quint32>& held) {
    for ([[maybe_unused]] const auto id : held) {
#ifdef Q_OS_WIN
        const HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME, FALSE, id);
        ResumeThread(thread);
        CloseHandle(thread);
#else
        [[maybe_unused]] const auto put = ::write(gate[1], "x", 1);
#endif
    }
}

int child(int argc, char** argv) {
    const QByteArray mode = argc > 2 ? argv[2] : "", argument = argc > 3 ? argv[3] : "";
    const QString config = qEnvironmentVariable("DIAG_TEST_CONFIG");
    if (mode == "console-plain" || mode == "crash-plain") {
        if (mode == "crash-plain") detail::crash(argument);
        qWarning("a warning"); qInfo("some information"); qCWarning(lcDecoder) << "in" << QString("/Photos/a.jpg"); qCInfo(lcDecoder) << "quiet";
        return 0;
    }
    if (mode == "log-file") {
        // Straight to the file, with small limits, so that several processes rotate all the time.
        LogFile log(config + "/diagnostics", {16 * 1024, 3});
        for (int i = 0; i < 400; ++i)
            if (!log.append({argument + " begin " + QByteArray::number(i) + QByteArray(100, 'x') + " end\n"})) return 9;
        return 0;
    }
    if (mode == "ended") {
        { Session session(Process::App, config); qWarning("a warning"); }
        if (!QDir(config + "/diagnostics").removeRecursively()) return 7; // as safe mode does
        qWarning("too late");
        return detail::flush(30000) ? 0 : 9;
    }
    Session session(argument == "decoder" ? Process::Decoder : Process::App, config);
    if (mode == "quiet") { 
        static const QLoggingCategory window("qt.quick.window", QtWarningMsg);
        qDebug("debug"); qInfo("info"); qCInfo(lcViewer) << "info"; qCDebug(lcViewer) << "detail";
        qCDebug(window, "Updating Main(title=\"Secret trip\")");
        if (window.isDebugEnabled()) qCWarning(window, "a warning of Qt");
        return 0;
    }
    if (mode == "console") {
        qWarning("a warning"); qInfo("some information"); qCWarning(lcDecoder) << "in" << QString("/Photos/a.jpg"); qCInfo(lcDecoder) << "quiet";
        return 0;
    }
    if (mode == "lines") { // few enough that nothing is left out
        for (int i = 0; i < 80; ++i) {
            qCWarning(lcFiles, "%s line %d end", argument.constData(), i);
            if (i % 10 == 9 && !detail::flush(30000)) return 9;
        }
        return 0;
    }
    if (mode == "flood") {
        for (int i = 0; i < 10000; ++i) qCWarning(lcFiles, "line %d %s", i, QByteArray(300, 'x').constData());
        return detail::flush(30000) ? 0 : 9;
    }
    if (mode == "repeat") {
        for (int i = 0; i < 50; ++i) qCWarning(lcFiles, "the same");
        qCWarning(lcFiles, "another");
        return detail::flush(30000) ? 0 : 9;
    }
    if (mode == "window") {
        int count = 1;
        char name[] = "diagnostics_tests";
        char* arguments[] = {name, nullptr};
        QGuiApplication app(count, arguments);
        QQuickWindow window;
        window.setTitle("SecretFolder");
        QWindow child(&window);
        qCWarning(lcViewer, "the end");
        return 0;
    }
    if (mode == "flood-errors") {
        // Less than the 2 million characters that may wait, more than the log holds.
        for (int i = 0; i < 6000; ++i) qCCritical(lcFiles, "error %d %s", i, QByteArray(300, 'x').constData());
        return detail::flush(30000) ? 0 : 9;
    }
    if (mode == "held-crash") {
        if (holdLogThread().isEmpty()) return 7;
        qCWarning(lcFiles, "never written");
        detail::crash(argument);
    }
    if (mode == "held-errors") { // 3 million characters while nothing can be written
        const auto held = holdLogThread();
        if (held.isEmpty()) return 7;
        for (int i = 0; i < 10000; ++i) qCCritical(lcFiles, "error %d %s", i, QByteArray(300, 'x').constData());
        releaseThreads(held);
        return detail::flush(30000) ? 0 : 9;
    }
    if (mode == "flood-then") { // and then a crash, or a normal end
        for (int i = 0; i < 300; ++i) qCWarning(lcFiles, "warning %d", i);
        qCCritical(lcFiles, "an error");
        qCWarning(lcFiles, "the last warning");
        if (argument != "exit") detail::crash(argument);
        return 0;
    }
    if (mode == "warn-text") { qCWarning(lcFolders, "%s", argument.constData()); return 0; }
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
    if (mode == "jump-address") reinterpret_cast<void (*)()>(std::uintptr_t(argument.toULongLong(nullptr, 16)))();
    if (mode == "crash-module") { // with a program file loaded from the folder in the argument
#ifdef Q_OS_WIN
        if (!LoadLibraryExW(QString::fromLatin1(argument).toStdWString().c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES)) return 7;
#else
        const int file = open(argument.constData(), O_RDONLY);
        if (file < 0 || mmap(nullptr, 4096, PROT_READ | PROT_EXEC, MAP_PRIVATE, file, 0) == MAP_FAILED) return 7;
#endif
        detail::crash("access");
    }
#ifdef Q_OS_WIN
    if (mode == "crash-registers") {
        // Another thread with the text in its registers and on its stack. It is never started.
        std::uint64_t marker = 0;
        std::memcpy(&marker, argument.constData(), std::min<size_t>(8, size_t(argument.size())));
        const HANDLE thread = CreateThread(nullptr, 0, [](void*) -> DWORD { return 0; }, nullptr, CREATE_SUSPENDED, nullptr);
        CONTEXT context{};
        context.ContextFlags = CONTEXT_FULL | CONTEXT_FLOATING_POINT;
        if (!thread || !GetThreadContext(thread, &context)) return 7;
        for (DWORD64 CONTEXT::* reg : {&CONTEXT::Rax, &CONTEXT::Rcx, &CONTEXT::Rdx, &CONTEXT::Rbx, &CONTEXT::Rbp, &CONTEXT::Rsi, &CONTEXT::Rdi,
                 &CONTEXT::R8, &CONTEXT::R9, &CONTEXT::R10, &CONTEXT::R11, &CONTEXT::R12, &CONTEXT::R13, &CONTEXT::R14, &CONTEXT::R15}) context.*reg = marker;
        for (auto& value : context.FltSave.XmmRegisters) { value.Low = marker; value.High = LONGLONG(marker); }
        if (!SetThreadContext(thread, &context)) return 7;
        std::uint64_t* top = reinterpret_cast<std::uint64_t*>(context.Rsp);
        MEMORY_BASIC_INFORMATION memory{};
        VirtualQuery(top, &memory, sizeof(memory));
        const auto end = reinterpret_cast<std::uint64_t*>(static_cast<char*>(memory.BaseAddress) + memory.RegionSize);
        for (auto* slot = top; slot < end; ++slot) if (!*slot) *slot = marker;
        detail::crash("access");
    }
    if (mode == "crash-parameters") {
        ULONG_PTR values[EXCEPTION_MAXIMUM_PARAMETERS];
        for (auto& value : values) std::memcpy(&value, argument.constData(), 8);
        RaiseException(kOwnCode, 0, EXCEPTION_MAXIMUM_PARAMETERS, values);
    }
    if (mode == "crash-nested") {
        static EXCEPTION_RECORD inner{kOwnCode, 0, nullptr, nullptr, 0, {}};
        EXCEPTION_RECORD outer{kOwnCode, EXCEPTION_NONCONTINUABLE, &inner, nullptr, 0, {}};
        RtlRaiseException(&outer);
    }
    if (mode == "crash-large") { // more used stack than a crash file may hold
        std::atomic<int> ready{};
        for (int i = 0; i < 4; ++i) std::thread([&ready] {
            volatile char block[800 * 1024];
            for (size_t at = sizeof(block); at > 0; at -= 1024) block[at - 1024] = 1; // downwards, page by page
            ++ready;
            ready.notify_one();
            for (;;) hangInWriter();
            std::exit(block[0]);
        }).detach();
        for (int seen = ready; seen < 4; seen = ready) ready.wait(seen);
        detail::crash("access");
    }
#endif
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

#ifdef Q_OS_WIN
// Eight bytes of the exception stream: at 8 the code, at 16 the nested record, at 32 the number of parameters.
quint64 exceptionField(const QByteArray& bytes, quint32 field) {
    const auto word = [&bytes](quint32 at) { return qsizetype(at) + 4 <= bytes.size() ? qFromLittleEndian<quint32>(bytes.constData() + at) : 0u; };
    for (quint32 i = 0, directory = word(12); i < word(8); ++i)
        if (word(directory + i * 12) == 6) {
            const quint32 at = word(directory + i * 12 + 8) + field;
            return field == 32 ? word(at) : word(at) | quint64(word(at + 4)) << 32;
        }
    return ~quint64(0);
}
#endif

// As UTF-8 or as UTF-16.
bool holds(const QByteArray& bytes, const QString& text) {
    return bytes.contains(text.toUtf8()) || bytes.contains(QByteArray(reinterpret_cast<const char*>(text.utf16()), text.size() * 2));
}

// The last line of the log, which a crash writes.
QByteArray lastLine(const QString& config, const QString& log = "glancelot") {
    const auto lines = content(config + "/diagnostics/" + log + ".log").trimmed().split('\n');
    return lines.last();
}
}

class DiagnosticsTests final : public QObject {
    Q_OBJECT
private slots:
    void namesAndFoldersAreRemoved_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("expected");
        QTest::addColumn<QString>("elsewhere"); // than on Windows
        const auto rows = [](const char* name, const char* text, const char* expected, const char* elsewhere) {
            QTest::newRow(name) << QString::fromUtf8(text) << QString::fromUtf8(expected) << QString::fromUtf8(elsewhere);
        };
        const auto row = [&rows](const char* name, const char* text, const char* expected) { rows(name, text, expected, expected); };
        const char* all = "[text removed]";
        row("no path", "Unable to assign [undefined] to int", "Unable to assign [undefined] to int");
        row("version", "Glancelot 0.1.0 with Qt 6.8.3. Ready", "Glancelot 0.1.0 with Qt 6.8.3. Ready");
        row("times", "at 12:30:05 in 3 steps", "at 12:30:05 in 3 steps");
        row("own marker", "Cannot open <path jpg>: denied", "Cannot open <path jpg>: denied");
        // A drive and a backslash are certain only on Windows. Elsewhere a name can hold them.
        const char* rest = "Cannot open [rest removed]";
        rows("windows", "Cannot open C:\\Users\\Ann\\a.jpg: denied", rest, all);
        rows("forward slashes", "Cannot open C:/Users/Ann/a", rest, all);
        row("drive only", "Cannot open D:Ann", all);
        row("drive and folder", "Cannot open D:Ann\\x", all);
        row("drive after a sign", "path=C:Secret", all);
        row("drive after a bracket", "open(D:Secret)", all);
        row("drive in a name", "Failed: Secret plan B:final.jpg", all);
        row("drive in a name, no extension", "Failed: Secret plan B:final", all);
        row("drive first in a name", "Failed: B:final Secret.jpg", all);
        row("other scheme", "Cannot open Secret trip:/x", all);
        row("no drive", "T::x and QObject::connect", "T::x and QObject::connect");
        rows("backslash in a name", "Failed: Secret \\x.jpg", "Failed: Secret [rest removed]", all);
        rows("drive and separator in a name", "Failed: Secret plan B:\\final", "Failed: Secret plan [rest removed]", all);
        rows("quoted", "Cannot open \"C:\\\\Users\\\\Ann\\\\x y\" now", rest, all);
        row("apostrophe in folder", "Cannot open '/home/ann/Ben's trip/x' now", "Cannot open [rest removed]");
        rows("unc", "Cannot open \\\\server\\Ann\\a", rest, all);
        rows("long form", "Cannot open \\\\?\\C:\\Ann\\a", rest, all);
        rows("one backslash", "Cannot open \\Users\\Ann\\x", rest, all);
        rows("device", "Cannot open \\Device\\HarddiskVolume3\\Ann", rest, all);
        row("posix", "open (/home/ann/x) failed", "open [rest removed]");
        row("home", "open ~/Ann/x", "open [rest removed]");
        row("file url", "at file:///C:/Users/Ann/My%20Photos: no", "at [rest removed]");
        row("web address", "see https://example/ann", "see [rest removed]");
        row("thumbnail address", "QML Image: Failed image://thumb/12/160/QzovVXNlcnMvQW5u", "QML Image: Failed [rest removed]");
        row("path first", "/home/ann/x is missing", all);
        row("path after a line break", "first\n  /home/Ann/b\r\nlast\n", "first [rest removed]");
        row("line break in a folder", "Cannot open /home/Ann/First\nSecret half", "Cannot open [rest removed]");
        // The start of the name is unclear, so nothing stays.
        row("relative", "Cannot open Ben's trip/x", all);
        row("relative, parent", "Cannot open ..\\Ann\\x", all);
        row("after a word", "stat(/home/ann) failed", all);
        row("apostrophe before a separator", "Cannot open Ben'/x", all);
        row("name", "Failed: my cat.jpg", all);
        row("name with an apostrophe", "Failed: Ben's cat.jpg", all);
        row("quoted name with an apostrophe", "\"Ann's cat.jpg\" could not be read", all);
        row("name with a colon", "Failed: Trip: Paris.jpg", all);
        row("longer extension", "Failed: IMG Ann.jpg_original", all);
        row("other extension", "Failed: Ann.heic", all);
        row("percent-encoded", "Failed: C%3A%2FUsers%2FAnn", all);
        row("line break in a name", "Failed: First\nSecret half.jpg", all);
        row("name before a path", "copy Ann.jpg to C:/x", all);
        // Files built into the program. This one is built into the test.
        row("built in", "qrc:/diagnostics/Built.qml:12:5: TypeError: no x", "qrc:/diagnostics/Built.qml:12:5: TypeError: no x");
        row("built in, second line", "failed\nqrc:/diagnostics/Built.qml:12: no x", "failed qrc:/diagnostics/Built.qml:12: no x");
        row("built in, then a path", "qrc:/diagnostics/Built.qml:12: open /home/Ann", "qrc:/diagnostics/Built.qml:12: open [rest removed]");
        row("built in, then a name", "qrc:/diagnostics/Built.qml:12: open Ann.jpg", "qrc:/diagnostics/Built.qml:12 [rest removed]");
        row("not built in", "open qrc:/diagnostics/Ann.qml", "open [rest removed]");
        row("built in, with a detour", "open qrc:/Ann/../diagnostics/Built.qml", "open [rest removed]");
        row("control characters", "a\tb\x1b[31mc", "a b [31mc");
    }
    void namesAndFoldersAreRemoved() {
        QFETCH(QString, text);
        QFETCH(QString, expected);
        QFETCH(QString, elsewhere);
        QCOMPARE(detail::reducePaths(text, true), expected);
        QCOMPARE(detail::reducePaths(text, false), elsewhere);
        QCOMPARE(detail::reducePaths(expected, true), expected);
        QCOMPARE(detail::reducePaths(elsewhere, false), elsewhere);
#ifdef Q_OS_WIN
        QCOMPARE(reducePaths(text), expected);
#else
        QCOMPARE(reducePaths(text), elsewhere);
#endif
    }
    // Every format the app opens, from its own list: each extension of up to four letters and digits, and "x.<extension>".
    void everyFormatIsRecognised() {
        QStringList formats, different;
        const QString characters = "abcdefghijklmnopqrstuvwxyz0123456789";
        std::function<void(const std::string&)> visit = [&](const std::string& start) {
            const bool supported = !start.empty() && glancelot::isSupportedImage("x." + start);
            if (supported) formats.append(QString::fromStdString(start));
            if (supported != (forLog("x." + QString::fromStdString(start)) != "<path>")) different.append(QString::fromStdString(start));
            if (start.size() < 4) for (const QChar c : characters) visit(start + c.toLatin1());
        };
        visit({});
        QCOMPARE(different, QStringList()); // forLog() has a list of its own
        for (const char* known : {"jpg", "apng", "webp", "tiff", "cr3", "sr2"}) QVERIFY2(formats.contains(known), known);
        const QStringList names{"Secret", "Ben's cat", "Secret plan B:final", "my Secret holiday", "Secret.trip.2024", "Trip: Secret", QString::fromUtf8("Käthe 配置 Жук"),
            "Secret 'n' roll", "First\nSecret half", "Secret " + QString(5000, 'x'), "Secret (1)", "100% Secret"};
        for (const auto& format : formats)
            for (const auto& name : names)
                for (const auto& extension : {format, format.toUpper()}) {
                    const QString file = name + '.' + extension;
                    for (const char* text : {"Failed: %1", "%1", "\"%1\" could not be read", "Cannot open '%1': denied", "copy %1 to x"})
                        for (const bool windows : {true, false}) QCOMPARE(detail::reducePaths(QString(text).arg(file), windows), QString("[text removed]"));
                    for (const char* text : {"Cannot open /home/Ann/%1: denied", "Cannot open \"/home/Ann/%1\"", "Cannot open file:///home/%1"})
                        for (const bool windows : {true, false}) QCOMPARE(detail::reducePaths(QString(text).arg(file), windows), QString("Cannot open [rest removed]"));
                    QCOMPARE(forLog("/home/Ann/" + file), QString("<path %1>").arg(format));
                }
    }
    void aLongMessageIsCheckedBeforeItIsCut() {
        QTemporaryDir dir;
        QCOMPARE(runChild(dir.path(), "warn-text", "Failed: SecretName " + QString(5000, 'x') + ".jpg").code, 0u);
        const auto log = content(dir.path() + "/diagnostics/glancelot.log");
        QVERIFY2(log.contains(" W glancelot.folders: [text removed]\n") && !log.contains("Secret"), log.constData());
    }
    void aPathForNewCode() {
        QCOMPARE(forLog("C:/Users/Ann/My cat.JPG"), QString("<path jpg>"));
        QCOMPARE(forLog("/home/ann/x.jpg/notes"), QString("<path>"));
        QCOMPARE(forLog("/home/ann/secret.ann"), QString("<path>"));
        QCOMPARE(forLog("jpg"), QString("<path>"));
        QCOMPARE(forLog({}), QString("<path>"));
    }

    void theLogKeepsItsLimits() {
        QTemporaryDir dir;
        const LogLimits limits{8 * 1024, 3}; // one more file than the real logs, to see all of them move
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
    // 10,000 different messages: the first ones are written, the rest are counted.
    void aFloodIsCountedNotWritten() {
        QTemporaryDir dir;
        const auto result = runChild(dir.path(), "flood");
        QVERIFY(result.finished);
        QCOMPARE(result.code, 0u);
        int written = 0, leftOut = 0, counts = 0;
        static const QRegularExpression count(" I glancelot\\.diagnostics: (\\d+) lines left out$");
        for (const auto& line : content(dir.path() + "/diagnostics/glancelot.log").trimmed().split('\n')) {
            const auto match = count.match(QString::fromUtf8(line));
            if (match.hasMatch()) { leftOut += match.captured(1).toInt(); ++counts; }
            else written += line.contains(" W glancelot.files: line ");
        }
        QCOMPARE(written + leftOut, 10000);
        QVERIFY2(written >= 150 && written <= 160 + result.milliseconds / 100, qPrintable(QString::number(written)));
        QVERIFY2(counts >= 1 && counts <= 2 + result.milliseconds / 1000, qPrintable(QString::number(counts)));
    }
    void theLimitRecovers() {
        detail::LineLimit limit;
        const auto taken = [&limit](qint64 now) { int count = 0; while (limit.take(now)) ++count; return count; };
        QCOMPARE(taken(5000), 100);
        QCOMPARE(taken(5000), 0);
        QCOMPARE(taken(6000), 10);
        QCOMPARE(taken(3600000), 100);
    }
    // The newest lines matter most: those before a crash, and the crash's own text.
    void theLastLinesSurviveAFlood_data() {
        QTest::addColumn<QString>("kind");
        for (const char* kind : {"access", "abort", "fatal", "throw", "overflow", "exit"}) QTest::newRow(kind) << kind;
    }
    void theLastLinesSurviveAFlood() {
        QFETCH(QString, kind);
        QTemporaryDir dir;
        const auto result = runChild(dir.path(), "flood-then", kind);
        if (kind == "exit") QCOMPARE(result.code, 0u); else QVERIFY(sameCrash(result, kind));
        const auto log = content(dir.path() + "/diagnostics/glancelot.log");
        QStringList warnings, others;
        static const QRegularExpression shape("^\\S+ app \\d+ (\\w) (\\S+): (.*)$");
        int leftOut = 0;
        bool fatalSeen = false;
        for (const auto& line : log.trimmed().split('\n')) {
            const auto match = shape.match(QString::fromUtf8(line));
            QVERIFY2(match.hasMatch(), line.constData());
            const auto text = match.captured(3);
            if (text.endsWith(" lines left out")) leftOut += text.section(' ', 0, 0).toInt();
            else if (match.captured(1) == "W") { QVERIFY2(!fatalSeen, "after the fatal message"); warnings.append(text); }
            else others.append(text);
            fatalSeen = fatalSeen || text == "deliberate test crash";
        }
        QVERIFY(others.contains("an error"));
        QCOMPARE(others.contains("deliberate test crash"), kind == "fatal");
        // The newest 50 in order. Together with the number of those left out, none is missing.
        QCOMPARE(warnings.takeLast(), QString("the last warning"));
        for (int i = 0; i < 49; ++i) QCOMPARE(warnings.value(warnings.size() - 1 - i), QString("warning %1").arg(299 - i));
        QCOMPARE(warnings.value(0), QString("warning 0"));
        QCOMPARE(int(warnings.size()) + leftOut, 300);
        QVERIFY2(leftOut > 100, qPrintable(QString::number(leftOut)));
    }
    void errorsHaveNoLimit() {
        QTemporaryDir dir;
        QCOMPARE(runChild(dir.path(), "flood-errors").code, 0u);
        const auto lines = (content(dir.path() + "/diagnostics/glancelot.1.log") + content(dir.path() + "/diagnostics/glancelot.log")).trimmed().split('\n');
        // None is missing among those the two files hold.
        for (qsizetype i = 0; i < lines.size(); ++i)
            QVERIFY2(lines[i].contains(" E glancelot.files: error " + QByteArray::number(6000 - lines.size() + i) + " x"), lines[i].constData());
        QVERIFY(lines.size() > 1000);
    }
    // Only 2 million characters may wait. After that the newest 50 stay and the others are counted.
    void waitingErrorsHaveAMemoryLimit() {
        QTemporaryDir dir;
        QCOMPARE(runChild(dir.path(), "held-errors").code, 0u);
        const auto lines = content(dir.path() + "/diagnostics/glancelot.log").trimmed().split('\n');
        QVERIFY(lines.size() > 51);
        for (int i = 0; i < 50; ++i) QVERIFY2(lines[lines.size() - 50 + i].contains(" error " + QByteArray::number(9950 + i) + " x"), lines[lines.size() - 50 + i].constData());
        const auto count = lines[lines.size() - 51];
        QVERIFY2(count.endsWith(" lines left out"), count.constData());
        const int waiting = 9950 - count.split(' ').value(5).toInt();
        QVERIFY2(waiting * 311 > 2000000 && waiting * 311 < 2200000, count.constData());
    }
    // The code of the performance trace costs 3 ms at each start of the decoder, so it must not come in through any library. If this
    // fails, a file that the decoder links now calls one that it doesn't need: put that function into a file of its own.
    void theDecoderStaysSmall() {
        const auto bytes = content(GLANCELOT_DECODER_PATH);
        QVERIFY(bytes.contains("GLANCELOT_DIAGNOSTICS_DIR"));
        QVERIFY(!bytes.contains("GLANCELOT_PERF_TRACE"));
    }
    void theDecodersLogIsSmaller() {
        QTemporaryDir dir;
        QCOMPARE(runChild(dir.path(), "flood-errors", "decoder", {{"GLANCELOT_DIAGNOSTICS_DIR", dir.path() + "/diagnostics"}}).code, 0u);
        for (const char* name : {"decoder.log", "decoder.1.log"}) {
            const auto size = QFileInfo(dir.path() + "/diagnostics/" + name).size();
            QVERIFY2(size > 0 && size <= 512 * 1024, qPrintable(QString::number(size)));
        }
        QCOMPARE(tree(dir.path()).size(), 4); // the folder, two files and the lock
    }
    void repeatsAreCounted() {
        QTemporaryDir dir;
        QCOMPARE(runChild(dir.path(), "repeat").code, 0u);
        const auto log = content(dir.path() + "/diagnostics/glancelot.log");
        QCOMPARE(log.count(" W glancelot.files: the same\n"), 1);
        QCOMPARE(log.count(" W glancelot.files: another\n"), 1);
        QCOMPARE(log.count(" 49 lines left out\n"), 1);
    }
    void aDecoderCannotPushOutTheAppsLines() {
        QTemporaryDir dir;
        QCOMPARE(runChild(dir.path(), "warn").code, 0u);
        const auto before = content(dir.path() + "/diagnostics/glancelot.log");
        QVERIFY(before.contains("one line"));
        QCOMPARE(runChild(dir.path(), "flood", "decoder", {{"GLANCELOT_DIAGNOSTICS_DIR", dir.path() + "/diagnostics"}}).code, 0u);
        QCOMPARE(content(dir.path() + "/diagnostics/glancelot.log"), before);
        QVERIFY(content(dir.path() + "/diagnostics/decoder.log").contains(" decoder "));
    }
    void nothingIsWrittenAfterTheSession() {
        QTemporaryDir dir;
        QCOMPARE(runChild(dir.path(), "ended").code, 0u);
        QCOMPARE(tree(dir.path()), QStringList());
    }
    void aFullLogHasRoomForTheCrash() {
        QTemporaryDir dir;
        LogFile log(dir.path() + "/diagnostics");
        const QString path = dir.path() + "/diagnostics/glancelot.log";
        const QString full = dir.path() + "/diagnostics/glancelot.1.log";
        // Fill it with lines until it moves on, one by one near the end, and put the full file back in its place.
        const QByteArray line = QByteArray(99, 'x') + '\n';
        while (!QFileInfo::exists(full)) QVERIFY(log.append(QList<QByteArray>(QFileInfo(path).size() < LogLimits{}.fileBytes - 8192 ? 40 : 1, line)));
        QVERIFY(QFile::remove(path) && QFile::rename(full, path));
        QVERIFY(QFileInfo(path).size() > LogLimits{}.fileBytes - 8192);
        QVERIFY(sameCrash(runChild(dir.path(), "crash-address", kAddress), "access"));
        QVERIFY2(lastLine(dir.path()).contains(": details in app-crash-1."), lastLine(dir.path()).constData());
        QVERIFY(QFileInfo(path).size() <= LogLimits{}.fileBytes);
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
        for (const int count : next) QCOMPARE(count, 80);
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
        const auto result = runChild(dir.path(), "quiet", {}, {{"QT_LOGGING_RULES", "*=true"}});
        QCOMPARE(result.code, 0u);
        const auto log = content(dir.path() + "/diagnostics/glancelot.log");
        QVERIFY(log.contains(" I glancelot.viewer: info\n"));
        QVERIFY(log.contains(" D glancelot.viewer: detail\n"));
        QVERIFY(log.contains(" W qt.quick.window: a warning of Qt\n"));
        // Details from anywhere else stay on the console.
        QVERIFY(result.errors.contains("title=\"Secret trip\""));
        QVERIFY2(!log.contains("Secret") && !log.contains(" default: "), log.constData());
    }
    // With this rule Qt itself prints the title of a window that gets a child window. In the app it has the folder's name.
    void theWindowTitleStaysOutOfTheLog() {
        QTemporaryDir dir;
        const auto result = runChild(dir.path(), "window", {}, {{"QT_LOGGING_RULES", "qt.quick.window=true"}});
        QCOMPARE(result.code, 0u);
        QVERIFY2(result.errors.contains("SecretFolder"), "Qt didn't print the title, so this shows nothing");
        const auto log = content(dir.path() + "/diagnostics/glancelot.log");
        QVERIFY(log.contains(" W glancelot.viewer: the end\n"));
        QVERIFY2(!log.contains("SecretFolder"), log.constData());
    }
    void theConsoleShowsWhatItDid() {
        QTemporaryDir dir;
        const auto before = runChild(dir.path(), "console-plain"), after = runChild(dir.path(), "console");
        QVERIFY(before.errors.contains("/Photos/a.jpg"));
        QCOMPARE(after.errors, before.errors);
        const auto log = content(dir.path() + "/diagnostics/glancelot.log");
        QVERIFY2(log.contains(" W default: a warning\n"), log.constData());
        QVERIFY2(log.contains(" W glancelot.decoder: in [rest removed]\n"), log.constData());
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
        // Without the stack that the log reserves, Windows may have no room to report an overflow. It then ends the process
        // with an access violation instead (seen on a hosted machine).
        const bool noRoom = kind == "overflow" && plain.finished && plain.crashed && plain.code == 0xC0000005u;
        QVERIFY(noRoom || sameCrash(plain, kind));
        const auto result = runChild(dir.path(), "crash-logged", kind);
        QVERIFY(sameCrash(result, kind));
        if (!noRoom) QCOMPARE(result.code, plain.code);
        QVERIFY2(result.milliseconds < 20000, qPrintable(QString::number(result.milliseconds)));
        QCOMPARE(crashFileProblem(crashFile(dir.path(), "app", 1), kind), QString());
        const auto log = content(dir.path() + "/diagnostics/glancelot.log");
        QVERIFY2(log.contains("glancelot.folders: before the crash\n"), log.constData());
        QVERIFY2(log.contains(kind == "access" || kind == "overflow" ? kSegmentName : kAbortName), log.constData());
        const auto last = lastLine(dir.path());
        QVERIFY2(last.contains(" F glancelot.crash: details in app-crash-1."), last.constData());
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
        const auto last = lastLine(config, process == "app" ? "glancelot" : "decoder");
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
        const auto log = content(config + "/diagnostics/decoder.log");
        QVERIFY2(log.contains(", version " + QByteArray(GLANCELOT_TEST_VERSION) + '\n') && log.contains(": details in decoder-crash-1"), log.constData());
        for (const auto& text : {log, content(config + "/diagnostics/glancelot.log")}) QVERIFY2(!text.contains("PrivateName"), text.constData());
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
        // Any eight characters of the marker, since a filter may leave parts.
        for (qsizetype i = 0; i + 8 <= secret.size(); ++i) QVERIFY2(!holds(bytes, secret.mid(i, 8)), qPrintable(secret.mid(i, 8)));
        const QString home = QDir::home().dirName();
        if (home.size() >= 4) QVERIFY2(!holds(bytes, '\\' + home + '\\') && !holds(bytes, '/' + home + '/'), "the crash file names the home folder");
    }
    // Damaged pointers can be made of text: one that is written to, and one that is jumped to.
    void anAddressMadeOfTextIsLeftOut_data() {
        QTest::addColumn<QString>("mode");
        for (const char* mode : {"crash-address", "jump-address"}) QTest::newRow(mode) << mode;
    }
    void anAddressMadeOfTextIsLeftOut() {
        QFETCH(QString, mode);
        QTemporaryDir dir;
        QVERIFY(sameCrash(runChild(dir.path(), mode, kAddress), "access"));
        const auto bytes = content(crashFile(dir.path(), "app", 1)) + content(dir.path() + "/diagnostics/glancelot.log");
        QCOMPARE(crashFileProblem(crashFile(dir.path(), "app", 1), "access"), QString());
        QVERIFY(!bytes.contains("rekraM") && !bytes.contains(kAddress)); // as a number in memory, and as text
#ifdef Q_OS_LINUX
        QVERIFY(bytes.contains("fault address elsewhere"));
#endif
    }
    void programFilesAreNamedWithoutTheirFolder_data() {
        QTest::addColumn<int>("folders");
        QTest::newRow("short path") << 1;
#ifdef Q_OS_LINUX
        QTest::newRow("longer than a line of the memory map") << 4;
#endif
    }
    void programFilesAreNamedWithoutTheirFolder() {
        QFETCH(int, folders);
        QTemporaryDir root;
        QString folder = root.path();
        const QString secret = QString::fromLatin1(kSecret);
        for (int i = 0; i < folders; ++i) folder += '/' + (folders > 1 ? secret.repeated(9) : secret);
        QVERIFY(QDir().mkpath(folder));
        const QString file = folder + "/loaded-module.dll";
        QVERIFY(QFile::copy(GLANCELOT_DECODER_PATH, file));
        QVERIFY(sameCrash(runChild(root.path(), "crash-module", file), "access"));
        const auto bytes = content(crashFile(root.path(), "app", 1)) + content(root.path() + "/diagnostics/glancelot.log");
        if (folders == 1) QVERIFY(holds(bytes, "loaded-module.dll"));
        for (qsizetype i = 0; i + 8 <= secret.size(); ++i) QVERIFY2(!holds(bytes, secret.mid(i, 8)), qPrintable(secret.mid(i, 8)));
    }
    // A crash file that can't be finished costs none of the older ones, and leaves nothing half done.
    void aFailedCrashFileCostsNoOlderOne_data() {
        QTest::addColumn<QString>("mode");
        QTest::newRow("writer faults") << "writer-faults";
        QTest::newRow("writer hangs") << "writer-hangs";
#ifdef Q_OS_WIN
        QTest::newRow("too large") << "crash-large";
#endif
    }
    void aFailedCrashFileCostsNoOlderOne() {
        QFETCH(QString, mode);
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("diagnostics"));
        for (int i = 1; i <= kAppCrashFiles; ++i) {
            QFile file(crashFile(dir.path(), "app", i));
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write("older " + QByteArray::number(i)) > 0);
        }
        const auto result = runChild(dir.path(), mode, "access");
        QVERIFY(result.finished && result.crashed);
        for (int i = 1; i <= kAppCrashFiles; ++i) QCOMPARE(content(crashFile(dir.path(), "app", i)), "older " + QByteArray::number(i));
        const auto log = content(dir.path() + "/diagnostics/glancelot.log");
        QVERIFY2(log.contains(" F glancelot.crash: ") && !log.contains("details in"), log.constData());
#ifdef Q_OS_LINUX
        if (mode == "writer-faults") return; // the second fault ends the process at once; the unfinished file is used again later
#endif
        QCOMPARE(QDir(dir.path() + "/diagnostics").entryList({"*.tmp"}, QDir::Files), QStringList());
    }
#ifdef Q_OS_WIN
    void otherThreadsAreFilteredToo_data() {
        QTest::addColumn<QString>("text");
        QTest::newRow("eight letters") << "Zq7XwKv9";
        QTest::newRow("five letters") << "Zq7Xw"; // a small number, but not small enough to keep
    }
    void otherThreadsAreFilteredToo() {
        QFETCH(QString, text);
        QTemporaryDir dir;
        QVERIFY(sameCrash(runChild(dir.path(), "crash-registers", text), "access"));
        const auto bytes = content(crashFile(dir.path(), "app", 1));
        QCOMPARE(crashFileProblem(crashFile(dir.path(), "app", 1), "access"), QString());
        QVERIFY(!holds(bytes, text));
    }
    void exceptionParametersAreFiltered() {
        QTemporaryDir dir;
        const auto result = runChild(dir.path(), "crash-parameters", "Zq7XwKv9");
        QCOMPARE(result.code, quint32(kOwnCode));
        const auto bytes = content(crashFile(dir.path(), "app", 1));
        QVERIFY(bytes.startsWith("MDMP"));
        QCOMPARE(exceptionField(bytes, 32), quint64(15)); // all of them were there
        QVERIFY(!holds(bytes, "Zq7XwKv9"));
    }
    void theNestedExceptionIsLeftOut() {
        QTemporaryDir dir;
        QCOMPARE(runChild(dir.path(), "crash-nested").code, quint32(kOwnCode));
        const auto bytes = content(crashFile(dir.path(), "app", 1));
        QVERIFY(bytes.startsWith("MDMP"));
        QCOMPARE(quint32(exceptionField(bytes, 8)), quint32(kOwnCode));
        QCOMPARE(exceptionField(bytes, 16), quint64(0));
    }
#endif
    void leftOverFilesAreUsedAndRemoved() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("diagnostics"));
        for (int i = 1; i <= kAppCrashFiles; ++i) {
            QFile file(dir.path() + QString("/diagnostics/app-crash-%1.tmp").arg(i));
            QVERIFY(file.open(QIODevice::ReadWrite) && file.write("half") == 4 && file.flush());
            QVERIFY(file.setFileTime(QDateTime::currentDateTimeUtc().addDays(-2), QFileDevice::FileModificationTime));
        }
        QVERIFY(sameCrash(runChild(dir.path(), "crash", "access"), "access"));
        QCOMPARE(crashFileProblem(crashFile(dir.path(), "app", 1), "access"), QString());
        QCOMPARE(QDir(dir.path() + "/diagnostics").entryList({"*.tmp"}, QDir::Files), QStringList());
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
    // A crash waits a moment for the log's thread. When that is stuck, there is still a crash line and a crash file.
    void aStuckLogCostsNoCrashFile_data() {
        QTest::addColumn<QString>("kind");
        for (const char* kind : {"access", "abort", "fatal"}) QTest::newRow(kind) << kind;
    }
    void aStuckLogCostsNoCrashFile() {
        QFETCH(QString, kind);
        QTemporaryDir dir;
        QVERIFY(sameCrash(runChild(dir.path(), "held-crash", kind), kind));
        const auto log = content(dir.path() + "/diagnostics/glancelot.log");
        QVERIFY2(log.contains("the first line") && !log.contains("never written"), log.constData());
        QVERIFY2(log.contains(" F glancelot.crash: "), log.constData());
        QCOMPARE(crashFileProblem(crashFile(dir.path(), "app", 1), kind), QString());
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
    // Before anything can crash, and inherited by every program the tests start: no dialog, and no crash report, saved dump
    // or core file from the system for a crash made on purpose. It holds for these processes only.
#ifdef Q_OS_WIN
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#else
    const rlimit none{0, 0};
    setrlimit(RLIMIT_CORE, &none);
#endif
    if (argc > 1 && std::strcmp(argv[1], "--child") == 0) return child(argc, argv);
    QCoreApplication app(argc, argv);
    DiagnosticsTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "diagnostics_tests.moc"
