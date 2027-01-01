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
#include <cstdio>
#include <iostream>
#include <string>
#include <thread>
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
//   ready > (line) > "handed" and the end, or "own" > (line: its interface is there) > "open <files>" or "kept" for each arrival
int window(const QStringList& arguments) {
    say("ready");
    if (!hear()) return 1;
    InstanceRouter router(InstanceRouter::Options{.settingsDirectory = arguments[0], .answerMs = kLongStart, .startMs = kLongStart,
                                                 .togetherMs = arguments[2].toInt(), .mostTogetherMs = arguments[2].toInt(), .messageMs = kLongStart});
    const QStringList files = arguments.mid(3);
    if (!files.isEmpty() && router.handOver(files, arguments[1] == "new")) { say("handed"); return 0; }
    if (files.isEmpty()) router.listen(false);
    say("own");
    if (!hear()) return 1;
    QObject receiver;
    const auto take = [&] {
        const QStringList open = router.take(true);
        say(open.isEmpty() ? QStringLiteral("kept") : "open " + open.join('|'));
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
        InstanceRouter::Options options{.settingsDirectory = settings(), .startMs = kLongStart, .togetherMs = -1, .mostTogetherMs = -1, .messageMs = kLongStart};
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
    bool ended() { return QTest::qWaitFor([&] { return process.state() == QProcess::NotRunning; }, kWait) && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0; }
    bool running() const { return process.state() == QProcess::Running; }
};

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
        QCOMPARE(router.take(true), QStringList());
        // One that is exactly as long as allowed gets through.
        Line line = connected(place);
        const QDeadlineTimer until(kWait);
        QCOMPARE(line.read(1, until), QByteArray("r"));
        QByteArray whole = message(QJsonArray{place.photo("a.png")});
        whole += QByteArray(InstanceRouter::kMostBytes - whole.size(), ' ');
        QVERIFY(line.write(framed(whole), until));
        QStringList files;
        QVERIFY(QTest::qWaitFor([&] { files = router.take(true); return !files.isEmpty(); }, kWait));
        QCOMPARE(files, QStringList{place.photo("a.png")});
        QCOMPARE(line.read(1, until), QByteArray("t"));
        QVERIFY(!InstanceRouter::pathsIn(whole + ' '));
        // The app itself never sends more. What doesn't fit are the last files, and the first one is shown.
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
            QCOMPARE(router.take(true), QStringList());
            return;
        }
        QStringList files;
        QVERIFY(QTest::qWaitFor([&] { files = router.take(true); return !files.isEmpty(); }, kWait));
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
        for (Child& child : children) if (&child != winner) QVERIFY(child.running() && child.process.bytesAvailable() == 0);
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
        QVERIFY(winner->text.contains("running") && winner->text.contains("kept"));
        QVERIFY2(!winner->text.contains("open "), qPrintable(winner->text));
    }
    void filesThatFollowLaterAreOpened() {
        const Place place;
        auto options = place.options();
        options.togetherMs = options.mostTogetherMs = 0; // every later millisecond is another opening
        InstanceRouter router(options);
        QVERIFY(!router.handOver({place.photo("a.png")}, false));
        const auto pass = [&] { QElapsedTimer timer; timer.start(); return QTest::qWaitFor([&] { return timer.elapsed() > 2; }, kWait); };
        QVERIFY(pass());
        Child child;
        child.start(place, "used", -1, {place.photo("b.png"), place.photo("c.png")});
        QVERIFY(child.says("ready"));
        child.go();
        QStringList files;
        QVERIFY(QTest::qWaitFor([&] { files = router.take(true); return !files.isEmpty(); }, kWait)); // while it is still starting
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
        QVERIFY(QTest::qWaitFor([&] { files = router.take(true); return !files.isEmpty(); }, kWait));
        QCOMPARE(files, QStringList{place.photo("a.png")});
        QVERIFY(first.says("handed"));
        second.go();
        QVERIFY(QTest::qWaitFor([&] { files += router.take(true); return arrivals == 2 && second.process.state() == QProcess::NotRunning; }, kWait));
        QVERIFY(second.says("handed"));
        QCOMPARE(files, QStringList{place.photo("a.png")}); // the other one is a neighbour, for the arrow keys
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
        QCOMPARE(busy.take(true), QStringList()); // the sender has opened it by now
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
        const QStringList files = busy.take(false);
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
        const auto tick = [&] { QElapsedTimer timer; timer.start(); return QTest::qWaitFor([&] { return timer.elapsed() > 30; }, kWait); }; // the clock of file times is coarse
        QVERIFY(tick());
        two.listen(false);
        QVERIFY(entries(place.folder()).first().name != first);
        QVERIFY(tick());
        one.used();
        QTRY_COMPARE_WITH_TIMEOUT(entries(place.folder()).first().name, first, kWait);
        two.stop();
        QCOMPARE(entries(place.folder()).size(), 1); // and nothing of it is left
    }

    // The setting "Open photos in a new window".
    void withTheSettingOnlyFilesOfTheSameMomentShareAWindow() {
        const Place place;
        InstanceRouter running(place.options());
        running.listen(false);
        running.started([] {});
        const QString name = entries(place.folder()).first().name;
        InstanceRouter fresh(place.options());
        QVERIFY(!fresh.handOver({place.photo("a.png")}, true));
        QElapsedTimer timer;
        timer.start();
        QVERIFY(QTest::qWaitFor([&] { return timer.elapsed() > 30; }, kWait)); // the clock of file times is coarse
        running.used(); // the one that doesn't count is asked first
        QTRY_COMPARE_WITH_TIMEOUT(entries(place.folder()).first().name, name, kWait);
        Child child; // finds `fresh`, which is still starting
        child.start(place, "new", -1, {place.photo("b.png")});
        QVERIFY(child.says("ready"));
        child.go();
        QVERIFY(QTest::qWaitFor([&] { fresh.take(true); return child.process.bytesAvailable() > 0; }, kWait));
        QVERIFY(child.says("handed"));
        QCOMPARE(running.take(true), QStringList());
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
        QVERIFY(QTest::qWaitFor([&] { files = router.take(true); return !files.isEmpty(); }, kWait));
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
            QVERIFY(app.ended());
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
        QElapsedTimer since;
        since.start();
        QVERIFY(QTest::qWaitFor([&] { return since.elapsed() > 1500; }, kWait)); // no longer the same opening (Options::togetherMs)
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
