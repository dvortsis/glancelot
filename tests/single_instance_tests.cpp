// B8A (F068): files that are opened while the app runs go to the window that was used last. The router between processes, and the real
// app. What a window does with the files, and the setting, is in file_opening_ui_tests.cpp.
// Every test has a folder of its own, and so an endpoint of its own, and ends only the processes that it started.
#include "instance_router.hpp"
#include "instance_router_line.hpp"
#include <QtTest>
#include <QDirIterator>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QtEndian>
#include <algorithm>
#include <atomic>
#include <barrier>
#include <cstdio>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#else
#include <csignal>
#include <sys/stat.h>
#include <unistd.h>
#endif

using glancelot::InstanceRouter;
using namespace glancelot::instance;

namespace {
constexpr int kWait = 30000;       // other tests may run at the same time
constexpr int kLongStart = 120000; // nobody waits this long here: a test that did would fail by its own limit

void say(const QString& line) {
    std::printf("%s\n", qPrintable(line));
    std::fflush(stdout);
}
bool hear() { // the next line from the test; false when it has closed the channel
    std::string line;
    return bool(std::getline(std::cin, line));
}
// A window without the interface: this program as its own child. Each step waits for a line from the test.
//   ready > (line) > "handed" and the end, or "own" > (line: its interface is there) > "open <files>" and "more <files>", or "kept", for each arrival
// The mode: "used" or "new" for the setting, both with much patience, or "app" for the times of the app.
int window(const QStringList& arguments) {
    say("ready");
    if (!hear()) return 1;
    InstanceRouter::Options options{.settingsDirectory = arguments[0], .answerMs = kLongStart, .startMs = kLongStart,
                                                 .togetherMs = arguments[2].toInt(), .mostTogetherMs = arguments[2].toInt(), .messageMs = kLongStart, .lockMs = kLongStart};
    if (arguments[1] == "app") options = InstanceRouter::Options{.settingsDirectory = arguments[0]};
    InstanceRouter router(options);
    const QStringList files = arguments.mid(3);
    if (!files.isEmpty() && router.handOver(files, arguments[1] == "new")) { say("handed"); return 0; }
    if (files.isEmpty()) router.listen(false);
    say("own");
    if (!hear()) return 1;
    QObject receiver;
    const auto take = [&] {
        const auto arrivals = router.take(true);
        if (!arrivals.open.isEmpty()) say("open " + arrivals.open.join('|'));
        if (!arrivals.more.isEmpty()) say("more " + arrivals.more.join('|'));
        if (arrivals.open.isEmpty() && arrivals.more.isEmpty()) say("kept");
    };
    take();
    router.started([&] { QMetaObject::invokeMethod(&receiver, take, Qt::QueuedConnection); });
    say("running");
    std::thread([] { while (hear()) {} QMetaObject::invokeMethod(qApp, &QCoreApplication::quit, Qt::QueuedConnection); }).detach();
    const int code = QCoreApplication::exec();
    router.stop();
    return code;
}

struct Place { // the settings folder, and on Linux the runtime folder
    QTemporaryDir dir{QDir::tempPath() + "/gsi-XXXXXX"}; // short: a socket's path may have about 100 characters
    Place() {
        QDir().mkpath(settings());
        QDir().mkpath(path("photos"));
        qputenv("XDG_RUNTIME_DIR", QFile::encodeName(dir.path()));
    }
    QString path(const QString& name) const { return dir.filePath(name); }
    QString settings() const { return path("settings"); }
    QString folder() const { return glancelot::instance::folder(settings()); }
    QString photo(const QString& name) const {
        const QString file = path("photos/" + name);
        if (!QFileInfo::exists(file)) {
            QImage image(64, 48, QImage::Format_RGB32);
            image.fill(Qt::darkGreen);
            image.save(file, "PNG");
        }
        return file;
    }
    InstanceRouter::Options options(QList<int>* waits = nullptr) const {
        InstanceRouter::Options options{.settingsDirectory = settings(), .startMs = kLongStart, .togetherMs = -1, .mostTogetherMs = -1, .messageMs = kLongStart, .lockMs = kLongStart};
        if (waits) options.waits = [waits](int ms) { waits->append(ms); };
        return options;
    }
};

struct Child { // ended by its own handle
    QProcess process;
    QString text;
    ~Child() {
        if (process.state() == QProcess::NotRunning) return;
        process.kill();
        process.waitForFinished(kWait);
    }
    void start(const Place& place, const QString& mode, int togetherMs, const QStringList& files) {
        process.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        process.start(QCoreApplication::applicationFilePath(), QStringList{"--window", place.settings(), mode, QString::number(togetherMs)} + files);
    }
    void startApp(const Place& place, const QStringList& arguments, const QString& folder = {}) {
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("GLANCELOT_CONFIG_DIR", place.settings());
        environment.remove("GLANCELOT_DIAGNOSTICS_DIR");
        process.setProcessEnvironment(environment);
        process.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        process.setStandardOutputFile(QProcess::nullDevice());
        if (!folder.isEmpty()) process.setWorkingDirectory(folder);
        process.start(GLANCELOT_APP_PATH, arguments);
    }
    void go() { process.write("go\n"); }
    bool says(const QString& line) { // as its next line
        QString next;
        const bool came = QTest::qWaitFor([&] {
            text += QString::fromUtf8(process.readAllStandardOutput()).remove('\r');
            const qsizetype end = text.indexOf('\n');
            if (end < 0) return false;
            next = text.left(end);
            text.remove(0, end + 1);
            return true;
        }, kWait);
        if (!came || next != line) qWarning().noquote() << "expected" << line << "but got" << (came ? next : "nothing");
        return came && next == line;
    }
    bool finished() { return QTest::qWaitFor([&] { return process.state() == QProcess::NotRunning; }, kWait) && process.exitStatus() == QProcess::NormalExit; }
    bool ended() { return finished() && process.exitCode() == 0; }
    bool running() const { return process.state() == QProcess::Running; }
    QString story() { // for the message of a failed test: what it does, and what it has said that no test has read yet
        text += QString::fromUtf8(process.readAllStandardOutput()).remove('\r');
        const QString does = running() ? QString("runs") : QStringLiteral("ended with %1%2").arg(process.exitCode()).arg(QString(process.exitStatus() == QProcess::CrashExit ? " (crashed)" : ""));
        return does + (text.isEmpty() ? QString(" and said nothing") : QStringLiteral(" and said \"%1\"").arg(text.trimmed().split('\n').join(", ")));
    }
};

constexpr int kFileClockMs = 30; // two file times that are further apart than this differ
bool pass(int ms) { // lets time go by where time itself is what the code under test looks at
    QElapsedTimer timer;
    timer.start();
    return QTest::qWaitFor([&] { return timer.elapsed() > ms; }, kWait); // sleep-ok: the end of an opening and the order of file times depend on the clock alone
}
QByteArray framed(const QByteArray& message) {
    QByteArray size(sizeof(quint32), Qt::Uninitialized);
    qToLittleEndian(quint32(message.size()), size.data());
    return size + message;
}
QByteArray message(const QJsonValue& paths, const QJsonObject& more = {}) {
    QJsonObject root{{"version", 1}, {"paths", paths}};
    for (auto it = more.begin(); it != more.end(); ++it) root[it.key()] = it.value();
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}
QMap<QString, QByteArray> contents(const QString& folder) {
    QMap<QString, QByteArray> found;
    QDirIterator it(folder, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QFile file(it.next());
        if (file.fileName().contains("/open-windows/")) continue; // the router's own entries
        found.insert(file.fileName().mid(folder.size()), file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("unreadable"));
    }
    return found;
}
QJsonObject json(const QString& file) {
    QFile from(file);
    return from.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(from.readAll()).object() : QJsonObject();
}
}

class SingleInstanceTests final : public QObject {
    Q_OBJECT
    // The next line of a raw connection to a router in this process, for messages that the app itself never sends.
    static Line connected(const Place& place) {
        const auto known = entries(place.folder());
        bool dead = false;
        return known.isEmpty() ? Line() : connectTo(place.folder(), known.first().name, QDeadlineTimer(kWait), &dead);
    }
private slots:
    void cleanup() { testStranger = false; }

    // Acceptance: the endpoint is reachable by the same user only.
    void onlyThisUserReachesIt() {
        const Place place;
        InstanceRouter router(place.options());
        router.listen(false);
        QCOMPARE(entries(place.folder()).size(), 1);
        { // the same call as below, by this user
            Line line = connected(place);
            QVERIFY(line && line.trusted());
            QCOMPARE(line.read(1, QDeadlineTimer(kWait)), QByteArray("s"));
        }
        testStranger = true; // from here on, both ends take the other one for another user's process
        {
            Line line = connected(place);
            QVERIFY(line);
            const QDeadlineTimer until(kWait);
            QCOMPARE(line.read(1, until), QByteArray()); // closed without a word
            QVERIFY(!until.hasExpired());
        }
        QList<int> waits;
        InstanceRouter sender(place.options(&waits));
        QVERIFY(!sender.handOver({place.photo("a.png")}, false)); // and a stranger's window gets no files
        QCOMPARE(waits, QList<int>{300});
#ifdef Q_OS_WIN
        // The access list of the pipe itself: one entry, which allows this user.
        const std::wstring name = QStringLiteral("\\\\.\\pipe\\glancelot-%1-%2").arg(QFileInfo(place.folder()).fileName(), entries(place.folder()).last().name).toStdWString();
        HANDLE pipe = INVALID_HANDLE_VALUE;
        QVERIFY(QTest::qWaitFor([&] { // it may be making the next place just now
            pipe = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            return pipe != INVALID_HANDLE_VALUE;
        }, kWait));
        const auto closes = qScopeGuard([pipe] { CloseHandle(pipe); });
        PACL list = nullptr;
        PSECURITY_DESCRIPTOR descriptor = nullptr;
        QCOMPARE(GetSecurityInfo(pipe, SE_KERNEL_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &list, nullptr, &descriptor), DWORD(ERROR_SUCCESS));
        const auto frees = qScopeGuard([descriptor] { LocalFree(descriptor); });
        QVERIFY(list);
        QCOMPARE(int(list->AceCount), 1);
        LPVOID entry = nullptr;
        QVERIFY(GetAce(list, 0, &entry));
        QCOMPARE(int(static_cast<ACE_HEADER*>(entry)->AceType), int(ACCESS_ALLOWED_ACE_TYPE));
        HANDLE token = nullptr;
        QVERIFY(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token));
        const auto closesToken = qScopeGuard([token] { CloseHandle(token); });
        DWORD size = 0;
        GetTokenInformation(token, TokenUser, nullptr, 0, &size);
        QByteArray user(qsizetype(size), Qt::Uninitialized);
        QVERIFY(GetTokenInformation(token, TokenUser, user.data(), size, &size));
        QVERIFY(EqualSid(&static_cast<ACCESS_ALLOWED_ACE*>(entry)->SidStart, reinterpret_cast<TOKEN_USER*>(user.data())->User.Sid));
#endif
    }
    void aStrangersWindowHearsNothing() { // not even what would have been opened
        const Place place;
        Listener stranger; // it answers like a window, and looks at nobody
        QVERIFY(stranger.open(place.folder()));
        testStranger = true;
        QByteArray heard("nothing yet");
        std::thread serves([&] {
            Line line;
            if (stranger.wait(line) != Listener::Event::Connected) return;
            const QDeadlineTimer until(kWait);
            line.write("s", until);
            heard = line.read(1, until);
        });
        InstanceRouter sender(place.options());
        const bool taken = sender.handOver({place.photo("a.png")}, false);
        serves.join();
        QVERIFY(!taken);
        QCOMPARE(heard, QByteArray());
    }
#ifdef Q_OS_LINUX
    void aFolderThatOthersCanEnterIsNotUsed() {
        const Place place;
        const QString folder = place.folder();
        const QByteArray name = QFile::encodeName(folder);
        struct stat about{};
        QCOMPARE(::stat(name.constData(), &about), 0);
        QCOMPARE(int(about.st_mode & 07777), 0700);
        QCOMPARE(::chmod(name.constData(), 0770), 0);
        QCOMPARE(place.folder(), QString());
        QCOMPARE(::chmod(name.constData(), 0700), 0);
        QCOMPARE(place.folder(), folder);
        // A link that somebody put there, also to a folder that would do.
        QVERIFY(QDir().rmdir(folder));
        QVERIFY(QDir().mkdir(place.path("elsewhere")));
        QCOMPARE(::chmod(QFile::encodeName(place.path("elsewhere")).constData(), 0700), 0);
        QVERIFY(QFile::link(place.path("elsewhere"), folder));
        QCOMPARE(place.folder(), QString());
        QVERIFY(QFile::remove(folder));
        // A runtime folder in which others can put things.
        QCOMPARE(::chmod(QFile::encodeName(place.dir.path()).constData(), 0777), 0);
        QCOMPARE(place.folder(), QString());
        QCOMPARE(::chmod(QFile::encodeName(place.dir.path()).constData(), 0700), 0);
        qunsetenv("XDG_RUNTIME_DIR");
        QCOMPARE(place.folder(), QString());
        // Without a safe place there is no endpoint, and the photo opens all the same.
        QList<int> waits;
        InstanceRouter router(place.options(&waits));
        QVERIFY(!router.handOver({place.photo("a.png")}, false));
        QCOMPARE(waits, QList<int>());
    }
#endif
    void otherSettingsAreAnotherApp() {
        const Place place;
        QVERIFY(QDir().mkpath(place.path("other")));
        QVERIFY(!place.folder().isEmpty());
        QVERIFY(place.folder() != glancelot::instance::folder(place.path("other")));
        QCOMPARE(glancelot::instance::folder(place.path("other/../settings")), place.folder());
    }

    // Acceptance: a message over the size limit is dropped.
    void aMessageOverTheLimitIsDropped() {
        const Place place;
        InstanceRouter router(place.options());
        router.listen(false);
        router.started([] {});
        for (const qint64 size : {qint64(InstanceRouter::kMostBytes) + 1, qint64(0xffffffff), qint64(0)}) {
            Line line = connected(place);
            const QDeadlineTimer until(kWait);
            QCOMPARE(line.read(1, until), QByteArray("r"));
            QByteArray head(sizeof(quint32), Qt::Uninitialized);
            qToLittleEndian(quint32(size), head.data());
            QVERIFY(line.write(head, until));
            QCOMPARE(line.read(1, until), QByteArray()); // it has closed the line, and didn't wait for the rest
            QVERIFY(!until.hasExpired());
        }
        QCOMPARE(router.take(true).open, QStringList());
        // One that is exactly as long as allowed gets through.
        Line line = connected(place);
        const QDeadlineTimer until(kWait);
        QCOMPARE(line.read(1, until), QByteArray("r"));
        QByteArray whole = message(QJsonArray{place.photo("a.png")});
        whole += QByteArray(InstanceRouter::kMostBytes - whole.size(), ' ');
        QVERIFY(line.write(framed(whole), until));
        QStringList files;
        QVERIFY(QTest::qWaitFor([&] { files = router.take(true).open; return !files.isEmpty(); }, kWait));
        QCOMPARE(files, QStringList{place.photo("a.png")});
        QCOMPARE(line.read(1, until), QByteArray("t"));
        QVERIFY(!InstanceRouter::pathsIn(whole + ' '));
        // messageFor() never makes more.
        QStringList many;
        for (int i = 0; i < 20000; ++i) many << QStringLiteral("/photos/\"quoted\" \u00e4 %1.png").arg(i);
#ifdef Q_OS_WIN
        for (QString& path : many) path.prepend("C:");
#endif
        const QByteArray sent = InstanceRouter::messageFor(many);
        QVERIFY(sent.size() <= InstanceRouter::kMostBytes);
        const auto read = InstanceRouter::pathsIn(sent);
        QVERIFY(read && read->size() > 1000);
        QCOMPARE(*read, many.first(read->size()));
    }

    // Acceptance: a second instance can pass file paths and nothing else.
    void onlyPathsAreRead_data() {
        QTest::addColumn<QByteArray>("sent");
        QTest::addColumn<int>("paths"); // -1: refused
#ifdef Q_OS_WIN
        const QString path = "C:/photos/a.png";
        QTest::newRow("a path without a drive") << message(QJsonArray{"/photos/a.png"}) << -1;
        QTest::newRow("a path on another drive's folder") << message(QJsonArray{"C:a.png"}) << -1;
#else
        const QString path = "/photos/a.png";
#endif
        QTest::newRow("one") << message(QJsonArray{path}) << 1;
        QTest::newRow("two") << message(QJsonArray{path, path}) << 2;
        QTest::newRow("other fields are ignored") << message(QJsonArray{path}, {{"command", "delete"}, {"settings", QJsonObject{{"theme", "x"}}}, {"url", "https://example.com"}}) << 1;
        QTest::newRow("another version") << message(QJsonArray{path}, {{"version", 2}}) << -1;
        QTest::newRow("no version") << QJsonDocument(QJsonObject{{"paths", QJsonArray{path}}}).toJson() << -1;
        QTest::newRow("a relative path") << message(QJsonArray{"a.png"}) << -1;
        QTest::newRow("one relative path of two") << message(QJsonArray{path, "../a.png"}) << -1;
        QTest::newRow("an address") << message(QJsonArray{"https://example.com/a.png"}) << -1;
        QTest::newRow("a file address") << message(QJsonArray{"file:///photos/a.png"}) << -1;
        QTest::newRow("a zero character") << message(QJsonArray{path + QChar(0) + ".png"}) << -1;
        QTest::newRow("an empty path") << message(QJsonArray{""}) << -1;
        QTest::newRow("a number") << message(QJsonArray{7}) << -1;
        QTest::newRow("a path that is too long") << message(QJsonArray{path + QString(32768, 'a')}) << -1;
        QTest::newRow("no paths") << message(QJsonArray{}) << -1;
        QTest::newRow("no list") << message(path) << -1;
        QTest::newRow("no object") << QByteArray("[1]") << -1;
        QTest::newRow("no JSON") << QByteArray("open a.png") << -1;
    }
    void onlyPathsAreRead() {
        QFETCH(QByteArray, sent);
        QFETCH(int, paths);
        const auto read = InstanceRouter::pathsIn(sent);
        QCOMPARE(read ? int(read->size()) : -1, paths);
        // And through a window: refused means that the line closes, so the sender opens its files itself.
        const Place place;
        InstanceRouter router(place.options());
        router.listen(false);
        router.started([] {});
        Line line = connected(place);
        const QDeadlineTimer until(kWait);
        QCOMPARE(line.read(1, until), QByteArray("r"));
        QVERIFY(line.write(framed(sent), until));
        if (paths < 0) {
            QCOMPARE(line.read(1, until), QByteArray());
            QVERIFY(!until.hasExpired());
            QCOMPARE(router.take(true).open, QStringList());
            return;
        }
        QStringList files;
        QVERIFY(QTest::qWaitFor([&] { files = router.take(true).open; return !files.isEmpty(); }, kWait));
        QCOMPARE(files, *read);
    }

    // Acceptance: two instances started at once produce one window with both files routed.
    void startedAtOnceMakeOneWindow() {
        const Place place;
        constexpr int kCount = 5;
        Child children[kCount];
        for (int i = 0; i < kCount; ++i) children[i].start(place, "used", -1, {place.photo(QStringLiteral("%1.png").arg(i))});
        for (Child& child : children) QVERIFY(child.says("ready"));
        for (Child& child : children) child.go();
        // One finds nobody and keeps its file. The others wait for it, because it is still starting.
        Child* winner = nullptr;
        QVERIFY(QTest::qWaitFor([&] {
            for (Child& child : children) if (child.process.bytesAvailable() > 0) winner = &child;
            return winner != nullptr;
        }, kWait));
        QVERIFY(winner->says("own"));
        QStringList others; // those that don't wait for it
        for (int i = 0; i < kCount; ++i) {
            Child& child = children[i];
            if (&child != winner && (!child.running() || child.process.bytesAvailable() > 0)) others << QStringLiteral("child %1 %2").arg(i).arg(child.story());
        }
        QVERIFY2(others.isEmpty(), qPrintable(QStringLiteral("child %1 has the window, but ").arg(winner - children) + others.join("; ")));
        winner->go(); // its interface is there
        for (Child& child : children) {
            if (&child == winner) continue;
            QVERIFY(child.says("handed"));
            QVERIFY(child.ended());
        }
        // Its own file came first, and all of them are one opening: it opens none of the others.
        QVERIFY(winner->running());
        winner->process.closeWriteChannel();
        QVERIFY(winner->ended());
        winner->text += QString::fromUtf8(winner->process.readAllStandardOutput());
        QVERIFY(winner->text.contains("running"));
        QVERIFY2(!winner->text.contains("open "), qPrintable(winner->text));
    }
    void filesThatFollowLaterAreOpened() {
        const Place place;
        auto options = place.options();
        options.togetherMs = options.mostTogetherMs = 0; // every later millisecond is another opening
        InstanceRouter router(options);
        QVERIFY(!router.handOver({place.photo("a.png")}, false));
        QVERIFY(pass(2));
        Child child;
        child.start(place, "used", -1, {place.photo("b.png"), place.photo("c.png")});
        QVERIFY(child.says("ready"));
        child.go();
        QStringList files;
        QVERIFY(QTest::qWaitFor([&] { files = router.take(true).open; return !files.isEmpty(); }, kWait)); // while it is still starting
        QCOMPARE(files, (QStringList{place.photo("b.png"), place.photo("c.png")}));
        QVERIFY(child.says("handed"));
    }
    void aRunningWindowOpensTheFirstOfEachOpening() {
        const Place place;
        InstanceRouter router(place.options()); // all arrivals belong together
        router.listen(false);
        std::atomic_int arrivals{0};
        router.started([&] { ++arrivals; });
        Child first, second;
        first.start(place, "used", -1, {place.photo("a.png")});
        second.start(place, "used", -1, {place.photo("b.png")});
        QVERIFY(first.says("ready") && second.says("ready"));
        first.go();
        QStringList files;
        QVERIFY(QTest::qWaitFor([&] { files = router.take(true).open; return !files.isEmpty(); }, kWait));
        QCOMPARE(files, QStringList{place.photo("a.png")});
        QVERIFY(first.says("handed"));
        second.go();
        QVERIFY(QTest::qWaitFor([&] { files += router.take(true).open; return arrivals == 2 && second.process.state() == QProcess::NotRunning; }, kWait));
        QVERIFY(second.says("handed"));
        QCOMPARE(files, QStringList{place.photo("a.png")}); // the window knows of the other one, and doesn't open it
    }
    void theOthersOfAnOpeningDontWaitForTheInterface() {
        const Place place;
        InstanceRouter router(place.options());
        QVERIFY(!router.handOver({place.photo("a.png")}, false));
        QCOMPARE(router.take(true).open, QStringList()); // its own file is on the way to the screen
        router.started([] {});
        auto patient = place.options();
        patient.answerMs = kWait;
        InstanceRouter sender(patient);
        QVERIFY(sender.handOver({place.photo("b.png")}, false)); // nobody takes anything meanwhile
        const auto arrivals = router.take(false); // it has an answer already, so a question on screen changes nothing
        QCOMPARE(arrivals.open, QStringList());
        QCOMPARE(arrivals.more, QStringList{place.photo("b.png")});
    }
    void twoOpeningsAtOnceShowTheLaterOne() {
        const Place place;
        auto options = place.options();
        options.togetherMs = options.mostTogetherMs = 0;
        InstanceRouter router(options);
        router.listen(false);
        Child first, second;
        first.start(place, "used", -1, {place.photo("a.png")});
        second.start(place, "used", -1, {place.photo("b.png")});
        QVERIFY(first.says("ready") && second.says("ready"));
        std::atomic_int arrivals{0};
        router.started([&] { ++arrivals; });
        first.go();
        QTRY_COMPARE_WITH_TIMEOUT(arrivals.load(), 1, kWait);
        QVERIFY(pass(2));
        second.go();
        QTRY_COMPARE_WITH_TIMEOUT(arrivals.load(), 2, kWait);
        const auto found = router.take(true);
        QCOMPARE(found.open, QStringList{place.photo("b.png")});
        QCOMPARE(found.more, QStringList{place.photo("a.png")}); // and not without a word
        QVERIFY(first.says("handed") && second.says("handed"));
    }
    void everyoneHasTheFolderWhenManyMakeIt() { // a selection that is opened before there is any
        const Place place;
        constexpr int kThreads = 8, kRounds = 200;
        std::barrier together(kThreads);
        std::atomic_int without{0};
        std::vector<std::thread> threads;
        for (int i = 0; i < kThreads; ++i) threads.emplace_back([&] {
            for (int round = 0; round < kRounds; ++round) {
                const QString settings = place.path(QStringLiteral("new/%1/settings").arg(round)); // none of these is there yet
                together.arrive_and_wait();
                if (glancelot::instance::folder(settings).isEmpty()) ++without;
            }
        });
        for (std::thread& thread : threads) thread.join();
        QVERIFY2(without == 0, qPrintable(QStringLiteral("%1 of %2 had no folder").arg(without.load()).arg(kThreads * kRounds)));
    }
    // Explorer starts one process for each file of a selection, up to a hundred.
    void aHundredFilesAtOnce_data() {
        QTest::addColumn<QString>("mode");
        QTest::newRow("one window") << "used";
        QTest::newRow("with the times of the app") << "app";
    }
    void aHundredFilesAtOnce() {
        QFETCH(QString, mode);
        constexpr int kCount = 100;
        const Place place;
        QStringList files;
        std::vector<std::unique_ptr<Child>> children;
        for (int i = 0; i < kCount; ++i) {
            files << place.path(QStringLiteral("photos/%1.png").arg(i));
            children.push_back(std::make_unique<Child>());
            children.back()->start(place, mode, -1, {files.last()});
        }
        for (auto& child : children) QVERIFY(child->says("ready"));
        QElapsedTimer timer;
        timer.start();
        for (auto& child : children) child->go();
        int windows = 0, handed = 0;
        QSet<QString> arrived;
        QVERIFY2(QTest::qWaitFor([&] {
            for (int i = 0; i < kCount; ++i) {
                Child& child = *children[std::size_t(i)];
                child.text += QString::fromUtf8(child.process.readAllStandardOutput()).remove('\r');
                for (qsizetype end = child.text.indexOf('\n'); end >= 0; end = child.text.indexOf('\n')) {
                    const QString line = child.text.left(end);
                    child.text.remove(0, end + 1);
                    if (line == "own") { ++windows; arrived.insert(files[i]); child.go(); }
                    else if (line == "handed") ++handed;
                    else if (line.startsWith("open ") || line.startsWith("more ")) for (const QString& file : line.mid(5).split('|')) arrived.insert(file);
                }
            }
            return windows + handed == kCount && arrived.size() == kCount; // none is lost
        }, 120000), qPrintable(QStringLiteral("%1 windows, %2 handed over, %3 files").arg(windows).arg(handed).arg(arrived.size())));
        qInfo("%d files in %d window(s), %d handed over, after %lld ms", kCount, windows, handed, static_cast<long long>(timer.elapsed()));
        QCOMPARE(arrived, QSet<QString>(files.begin(), files.end()));
        if (mode == "used") QCOMPARE(windows, 1);
        // The app's own waits are short, so a busy machine may need a second window. But they must find each other.
        QVERIFY2(handed > 0, qPrintable(QStringLiteral("none of the %1 processes found another one: each opened a window of its own").arg(kCount)));
    }

    // Acceptance: a recipient that died is detected and the sender opens its own window.
    void aWindowThatDiedIsNoticed() {
        const Place place;
        Child child;
        child.start(place, "used", -1, {});
        QVERIFY(child.says("ready"));
        child.go();
        QVERIFY(child.says("own"));
        QCOMPARE(entries(place.folder()).size(), 1);
        const QString name = entries(place.folder()).first().name;
        child.process.kill(); // no time to tidy up
        QVERIFY(child.process.waitForFinished(kWait));
        QList<int> waits;
        InstanceRouter sender(place.options(&waits));
        QVERIFY(!sender.handOver({place.photo("a.png")}, false));
        QCOMPARE(waits, QList<int>()); // seen at once, without waiting for an answer
        const auto left = entries(place.folder());
        QCOMPARE(left.size(), 1);
        QVERIFY(left.first().name != name);
    }
    void aWindowThatDiesMeanwhileIsNoticed() {
        const Place place;
        Child child;
        child.start(place, "used", -1, {});
        QVERIFY(child.says("ready"));
        child.go();
        QVERIFY(child.says("own")); // and is starting, so others give it a long time
        auto options = place.options();
        options.answerMs = kLongStart - 1; // tells the two waits apart
        std::atomic_bool waiting{false};
        options.waits = [&](int ms) { if (ms == kLongStart) waiting = true; };
        InstanceRouter sender(options);
        bool taken = true;
        std::thread thread([&] { taken = sender.handOver({place.photo("a.png")}, false); });
        const bool asked = QTest::qWaitFor([&] { return waiting.load(); }, kWait);
        QElapsedTimer since;
        since.start();
        child.process.kill();
        const bool died = child.process.waitForFinished(kWait);
        thread.join();
        QVERIFY(asked && died && !taken);
        QVERIFY(since.elapsed() < kLongStart / 2); // the broken line told it, not the end of the wait
    }

    // Lead's decision: a busy or hanging window never makes a photo fail to open, and costs about 300 ms.
    void aWindowThatHangsCostsOneWait() {
        const Place place;
        Listener silent; // reachable, but nobody serves it
        QVERIFY(silent.open(place.folder()));
        QList<int> waits;
        InstanceRouter first(place.options(&waits));
        QVERIFY(!first.handOver({place.photo("a.png")}, false));
        QCOMPARE(waits, QList<int>{300});
        // The next file follows to the window that came in its place.
        first.started([] {});
        Child child;
        child.start(place, "used", -1, {place.photo("b.png")});
        QVERIFY(child.says("ready"));
        child.go();
        QVERIFY(QTest::qWaitFor([&] { first.take(true); return child.process.bytesAvailable() > 0; }, kWait));
        QVERIFY(child.says("handed"));
        silent.close();
    }
    void aWindowWhoseInterfaceHangsOpensNothingLater() {
        const Place place;
        InstanceRouter busy(place.options());
        busy.listen(false);
        busy.started([] {}); // its interface doesn't get to it
        QList<int> waits;
        InstanceRouter sender(place.options(&waits));
        QVERIFY(!sender.handOver({place.photo("a.png")}, false));
        QCOMPARE(waits, QList<int>{300});
        QCOMPARE(busy.take(true).open, QStringList()); // the sender has opened it by now
    }
#ifdef Q_OS_LINUX
    void aStoppedProcessCostsOneWait() {
        const Place place;
        Child child;
        child.start(place, "used", -1, {});
        QVERIFY(child.says("ready"));
        child.go();
        QVERIFY(child.says("own"));
        QCOMPARE(::kill(pid_t(child.process.processId()), SIGSTOP), 0);
        QList<int> waits;
        InstanceRouter sender(place.options(&waits));
        QVERIFY(!sender.handOver({place.photo("a.png")}, false));
        QCOMPARE(waits, QList<int>{300});
    }
#endif
    void aWindowThatDeclinesLeavesTheFileToTheSender() { // as with a question on screen
        const Place place;
        InstanceRouter busy(place.options());
        busy.listen(false);
        std::atomic_bool arrived{false};
        busy.started([&] { arrived = true; });
        auto options = place.options();
        options.answerMs = kLongStart; // an answer, and not a wait that ran out
        InstanceRouter sender(options);
        bool taken = true;
        std::thread thread([&] { taken = sender.handOver({place.photo("a.png")}, false); });
        const bool came = QTest::qWaitFor([&] { return arrived.load(); }, kWait);
        const QStringList files = busy.take(false).open;
        thread.join();
        QVERIFY(came && !taken);
        QCOMPARE(files, QStringList());
        QCOMPARE(entries(place.folder()).size(), 2);
    }

    void theWindowThatWasUsedLastIsAsked() {
        const Place place;
        InstanceRouter one(place.options()), two(place.options());
        one.listen(false);
        const QString first = entries(place.folder()).first().name;
        QVERIFY(pass(kFileClockMs));
        two.listen(false);
        QVERIFY(entries(place.folder()).first().name != first);
        QVERIFY(pass(kFileClockMs));
        one.used();
        QTRY_COMPARE_WITH_TIMEOUT(entries(place.folder()).first().name, first, kWait);
        two.stop();
        QCOMPARE(entries(place.folder()).size(), 1); // and nothing of it is left
    }

    // The setting "Open photos in a new window".
    void withTheSettingOnlyFilesOfTheSameMomentShareAWindow() {
        const Place place;
        InstanceRouter running(place.options());
        running.listen(false, true);
        running.started([] {});
        const QString name = entries(place.folder()).first().name;
        InstanceRouter fresh(place.options());
        QVERIFY(!fresh.handOver({place.photo("a.png")}, true));
        QVERIFY(pass(kFileClockMs));
        running.used(); // the one that doesn't count is asked first
        QTRY_COMPARE_WITH_TIMEOUT(entries(place.folder()).first().name, name, kWait);
        Child child; // finds `fresh`, which is still starting
        child.start(place, "new", -1, {place.photo("b.png")});
        QVERIFY(child.says("ready"));
        child.go();
        QVERIFY(QTest::qWaitFor([&] { fresh.take(true); return child.process.bytesAvailable() > 0; }, kWait));
        QVERIFY(child.says("handed"));
        QCOMPARE(running.take(true).open, QStringList());
    }

    void withTheSettingASelectionStaysTogetherAfterTheStart() {
        const Place place;
        InstanceRouter window(place.options());
        QVERIFY(!window.handOver({place.photo("a.png")}, true));
        window.started([] {}); // it runs before the last files of the selection have come
        auto patient = place.options();
        patient.answerMs = kWait;
        InstanceRouter sender(patient);
        QVERIFY(sender.handOver({place.photo("b.png")}, true));
        QCOMPARE(window.take(true).more, QStringList{place.photo("b.png")});
    }
    void withTheSettingAnotherOpeningHasAWindowOfItsOwn_data() {
        QTest::addColumn<bool>("ownFiles");
        QTest::newRow("after a photo") << true;
        QTest::newRow("after a start without files") << false;
    }
    void withTheSettingAnotherOpeningHasAWindowOfItsOwn() {
        QFETCH(bool, ownFiles);
        const Place place;
        auto options = place.options();
        options.togetherMs = options.mostTogetherMs = 0;
        InstanceRouter starting(options); // and it doesn't get further here
        if (ownFiles) QVERIFY(!starting.handOver({place.photo("a.png")}, true));
        else starting.listen(false, true);
        QVERIFY(pass(2));
        Child child;
        child.start(place, "new", -1, {place.photo("b.png")});
        QVERIFY(child.says("ready"));
        child.go();
        QStringList lost;
        QVERIFY(QTest::qWaitFor([&] { lost += starting.take(true).open; return child.process.bytesAvailable() > 0; }, kWait));
        QVERIFY(child.says("own"));
        QCOMPARE(lost, QStringList());
        QCOMPARE(entries(place.folder()).size(), 2);
    }

    void withTheSettingARefusalDoesntEndTheSearch() {
        const Place place;
        InstanceRouter window(place.options());
        QVERIFY(!window.handOver({place.photo("a.png")}, true));
        window.started([] {});
        QVERIFY(pass(kFileClockMs));
        InstanceRouter empty(place.options()); // started without a file, and newer
        empty.listen(false, true);
        QCOMPARE(entries(place.folder()).size(), 2);
        auto patient = place.options();
        patient.answerMs = kWait;
        InstanceRouter sender(patient);
        QVERIFY(sender.handOver({place.photo("b.png")}, true)); // of the same selection as a.png
        QCOMPARE(window.take(true).more, QStringList{place.photo("b.png")});
        const auto arrivals = empty.take(true);
        QCOMPARE(arrivals.open + arrivals.more, QStringList());
    }

    void whatOneMessageCantCarryStaysHere() {
        const Place place;
        InstanceRouter router(place.options());
        router.listen(false);
        std::atomic_int arrivals{0};
        router.started([&] { ++arrivals; });
        QStringList many;
        for (int i = 0; i < 20000; ++i) many << place.path(QStringLiteral("photos/%1.png").arg(i));
        QVERIFY(InstanceRouter::pathsIn(InstanceRouter::messageFor(many)) != many);
        QList<int> waits;
        InstanceRouter sender(place.options(&waits));
        QVERIFY(!sender.handOver(many, false));
        QCOMPARE(waits, QList<int>()); // nobody was asked
        QCOMPARE(arrivals.load(), 0);
        // Half a character, which a file name on Windows can have: it arrives as it is, or it stays here too.
        const QStringList half{place.path("photos/") + QChar(0xd800) + ".png"};
        if (InstanceRouter::pathsIn(InstanceRouter::messageFor(half)) == half) return;
        InstanceRouter other(place.options(&waits));
        QVERIFY(!other.handOver(half, false));
        QCOMPARE(waits, QList<int>());
    }
    void aSilentSenderDoesntHoldTheEnd() {
        const Place place;
        InstanceRouter router(place.options()); // which gives a sender kLongStart
        router.listen(false);
        Line line = connected(place);
        QCOMPARE(line.read(1, QDeadlineTimer(kWait)), QByteArray("s")); // and now it waits for the files
        QElapsedTimer timer;
        timer.start();
        router.stop();
        QVERIFY2(timer.elapsed() < kLongStart / 2, qPrintable(QString::number(timer.elapsed())));
    }

    // The real app as the sender: quick, silent, and without a trace.
    void theAppHandsOverAndEnds_data() {
        QTest::addColumn<QStringList>("arguments");
        QTest::addColumn<QStringList>("names"); // in the photo folder
        QTest::newRow("a name in its own folder") << QStringList{"a.png"} << QStringList{"a.png"};
        QTest::newRow("several") << QStringList{"b.png", "a.png"} << QStringList{"b.png", "a.png"};
        QTest::newRow("a folder") << QStringList{"."} << QStringList{""};
        QTest::newRow("a file that isn't there") << QStringList{"gone.png"} << QStringList{"gone.png"};
        QTest::newRow("a name like an option") << QStringList{"--", "--safe-mode"} << QStringList{"--safe-mode"};
        QTest::newRow("a file address") << QStringList{"file:"} << QStringList{"a.png"};
    }
    void theAppHandsOverAndEnds() {
        QFETCH(QStringList, arguments);
        QFETCH(QStringList, names);
        const Place place;
        const QString photos = QFileInfo(place.photo("a.png")).absolutePath();
        place.photo("b.png");
        if (arguments.first() == "file:") arguments.first() = QUrl::fromLocalFile(place.photo("a.png")).toString();
        QFile settings(place.path("settings/settings.json"));
        QVERIFY(settings.open(QIODevice::WriteOnly) && settings.write("{\"schema\":1,\"theme\":{\"family\":\"kept\"}}") > 0);
        settings.close();
        InstanceRouter router(place.options());
        router.listen(false); // and is starting, so that the app's own short wait doesn't matter on a busy machine
        const auto before = contents(place.settings());
        QCOMPARE(before.size(), 1);
        Child app;
        app.startApp(place, arguments, photos);
        QStringList files;
        QVERIFY(QTest::qWaitFor([&] { files = router.take(true).open; return !files.isEmpty(); }, kWait));
        QVERIFY(app.ended());
        QCOMPARE(files.size(), names.size());
        for (int i = 0; i < names.size(); ++i) {
            const QFileInfo got(QDir::cleanPath(files[i])), wanted(QDir::cleanPath(photos + '/' + names[i]));
            QCOMPARE(got.fileName(), wanted.fileName());
            QCOMPARE(QFileInfo(got.path()).canonicalFilePath(), QFileInfo(wanted.path()).canonicalFilePath()); // one file, however its folder is spelled
        }
        QCOMPARE(contents(place.settings()), before); // no setting, no window's state, no log
    }
    void anOptionMeansAWindowOfItsOwn() {
        const Place place;
        InstanceRouter router(place.options());
        router.listen(false);
        std::atomic_int arrivals{0};
        router.started([&] { ++arrivals; });
        for (const QStringList& arguments : {QStringList{"--quit-after", "100", place.photo("a.png")}, QStringList{"--no-resume", "--quit-after", "100", place.photo("a.png")},
                                             QStringList{"--quit-after", "100"}}) {
            Child app;
            app.startApp(place, arguments);
            QVERIFY(app.finished()); // whether the photo was there in time (or exit code 3) isn't the question
            QVERIFY2(app.process.exitCode() == 0 || app.process.exitCode() == 3, qPrintable(QString::number(app.process.exitCode())));
        }
        QCOMPARE(arrivals.load(), 0);
    }

    // Acceptance: one window with both files, and the state of each window and the shared settings survive. Only real windows.
    void realWindows() {
        const Place place;
        const auto live = [&] { return json(place.path("settings/sessions.json")).value("live").toArray().size(); };
        const auto shown = [&](int slot) {
            return QFileInfo(json(place.path("settings/settings.json")).value("windows").toObject().value(QString::number(slot)).toObject().value("image").toString()).fileName();
        };
        QFile settings(place.path("settings/settings.json"));
        QVERIFY(settings.open(QIODevice::WriteOnly) && settings.write("{\"schema\":1,\"kept\":{\"by\":\"nobody\"}}") > 0);
        settings.close();
        // Three at once: one window.
        Child three[3];
        for (int i = 0; i < 3; ++i) three[i].startApp(place, {place.photo(QStringLiteral("%1.png").arg(i))});
        const auto running = [&] { return std::count_if(std::begin(three), std::end(three), [](const Child& child) { return child.process.state() != QProcess::NotRunning; }); };
        QTRY_COMPARE_WITH_TIMEOUT(running(), 1, 60000);
        for (Child& child : three) if (!child.running()) QCOMPARE(child.process.exitCode(), 0);
        QTRY_VERIFY_WITH_TIMEOUT(shown(1).size() == 5, 60000); // one of the three
        QCOMPARE(live(), 1);
        // A later one opens there too.
        QVERIFY(pass(1500)); // no longer the same opening (Options::togetherMs)
        {
            auto patient = place.options(); // this process hands over, with more patience than the app has on a busy machine
            patient.answerMs = kLongStart;
            InstanceRouter later(patient);
            QVERIFY(later.handOver({place.photo("later.png")}, false));
        }
        QTRY_COMPARE_WITH_TIMEOUT(shown(1), QString("later.png"), 60000);
        QCOMPARE(live(), 1);
        QCOMPARE(running(), 1);
        // With the setting, the next one has its own window, and the first keeps its place.
        for (Child& child : three) if (child.running()) { child.process.kill(); QVERIFY(child.process.waitForFinished(kWait)); }
        QJsonObject now = json(settings.fileName());
        QCOMPARE(now.value("kept").toObject().value("by").toString(), QString("nobody"));
        now["openInNewWindow"] = true;
        QVERIFY(settings.open(QIODevice::WriteOnly | QIODevice::Truncate) && settings.write(QJsonDocument(now).toJson()) > 0);
        settings.close();
        Child again, other;
        again.startApp(place, {}); // without a file: a window as always, at its last photo
        QTRY_VERIFY_WITH_TIMEOUT(live() == 1 && !entries(place.folder()).isEmpty() && settled(place), 60000);
        other.startApp(place, {place.photo("other.png")});
        QTRY_COMPARE_WITH_TIMEOUT(shown(2), QString("other.png"), 60000);
        QVERIFY(again.running() && other.running());
        QCOMPARE(live(), 2);
        QCOMPARE(shown(1), QString("later.png"));
        now = json(settings.fileName());
        QCOMPARE(now.value("kept").toObject().value("by").toString(), QString("nobody"));
        QVERIFY(now.value("openInNewWindow").toBool());
    }
private:
    static bool settled(const Place& place) { // the window says that it runs: its interface is there
        Line line = connected(place);
        return line && line.read(1, QDeadlineTimer(kWait)) == "r";
    }
};

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    const QStringList arguments = QCoreApplication::arguments();
    if (arguments.value(1) == "--window") return window(arguments.mid(2));
    SingleInstanceTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "single_instance_tests.moc"
