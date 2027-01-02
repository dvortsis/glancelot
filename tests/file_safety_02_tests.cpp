// FILE-SAFETY-02, part a: a copy leaves a link inside a folder alone and names it, as a move does, and a copy or a move compares its
// source at the end. Generated files under a QTemporaryDir only; a volume without a change time is a test hook, never a drive.
#include "../src/core/link_policy.hpp" // first: it sets NOMINMAX before windows.h
#include <QtTest>
#include <QElapsedTimer>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimeZone>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <optional>
#include <utility>
#include "copy_safety.hpp"
#include "copy_safety_test_support.hpp"
#include "system_path_test_support.hpp"
#include "glancelot/copy_move_service.hpp"

using namespace glancelot;
using copy_safety::FaultPoint;
using cstest::entriesIn;
using Mode = CopyMoveService::TransferMode;
using Policy = CopyMoveService::CollisionPolicy;

namespace {
constexpr int kWait = 10000;
const QString kCopyChanged = QStringLiteral("p.bin: Changed: it changed while it was being copied, so it was not copied.");
const QString kMoveChanged = QStringLiteral("p.bin: Changed: it changed while it was being moved, so it was left in place.");
const QString kMoveChangedCopyLeft = QStringLiteral("p.bin: ChangedCopyLeft: it changed while it was being moved, so it was left in place. An older copy may be in the destination.");
const QString kNotComparable = QStringLiteral("p.bin: CopyNotCompared: source and copy could not be compared. The copy stays.");
const QString kLinkInACopy = QStringLiteral("link: LinkKept: a link inside a copied folder is not followed.");
const QString kIncomplete = QStringLiteral("Album: Incomplete: not everything in this folder was transferred.");

QByteArray contents(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<unreadable>");
}
const QDateTime kOld(QDate(2019, 5, 4), QTime(3, 2, 2), QTimeZone::UTC); // whole seconds, so that it can be put back exactly
bool age(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadWrite) && file.setFileTime(kOld, QFileDevice::FileModificationTime);
}
// Several chunks long, so that some of it is read before the first chunk is written and some after.
const QByteArray kBytes = cstest::makeData(200 * 1024, 7);
QByteArray edited() {
    QByteArray bytes = kBytes;
    for (const int at : {10, 150 * 1024}) bytes.replace(at, 6, "edited");
    return bytes;
}
bool writeEdit(QFile& file) { // as long as before, near the start and near the end
    for (const int at : {10, 150 * 1024}) if (!file.seek(at) || file.write("edited") != 6) return false;
    return file.flush();
}
qint64 changeTime(const QString& path) {
#ifdef Q_OS_WIN
    const HANDLE handle = CreateFileW(cstest::nativeW(path).c_str(), FILE_READ_ATTRIBUTES, 7, nullptr, OPEN_EXISTING, 0, nullptr);
    FILE_BASIC_INFO info{};
    GetFileInformationByHandleEx(handle, FileBasicInfo, &info, sizeof(info));
    CloseHandle(handle);
    return info.ChangeTime.QuadPart;
#else
    struct stat info {};
    ::stat(QFile::encodeName(path).constData(), &info);
    return qint64(info.st_ctim.tv_sec) * 1000000000 + info.st_ctim.tv_nsec;
#endif
}
// Does `what` until the file's change time has moved: the system's clock moves in steps, and all of this can fall in one.
template <typename What> void untilItShows(const QString& path, What what) {
    const qint64 before = changeTime(path);
    QElapsedTimer timer;
    timer.start();
    do what(); while (changeTime(path) == before && timer.elapsed() < kWait);
}
bool edit(const QString& path, bool keepTime) { // false when it can't be opened for writing
    QFile file(path);
    if (!file.open(QIODevice::ReadWrite)) return false;
    const bool written = writeEdit(file);
    file.close();
    return written && (!keepTime || age(path));
}
void touchAttributes(const QString& path) { // leaves the contents and the modified time as they are
#ifdef Q_OS_WIN
    if (cstest::attributesOf(path) & FILE_ATTRIBUTE_HIDDEN) cstest::clearAttributes(path);
    else cstest::addAttributes(path, FILE_ATTRIBUTE_HIDDEN);
#else
    ::chmod(QFile::encodeName(path).constData(), 0640);
#endif
}

struct Ran {
    QStringList failures, warnings;
    int failed{-1}, total{-1};
    int again{0};     // reads of a comparison with the copy
    int named{0};     // copies that were about to get their name
    int copied{0};    // parts that were written to a copy
};
// One transfer, file by file, with `at` called at every point. Between two drives nothing can be renamed or replaced in one step: a first
// rename fails, and so does an Overwrite's replace before anything was copied. The one that puts the finished copy in place goes through.
QString faultPath; // what the point is about, for `at`
Ran transfer(const QString& source, const QString& target, Mode mode, const std::function<bool(FaultPoint, CopyMoveService&)>& at = {}, Policy policy = Policy::RenameBoth) {
    std::atomic<int> again{0}, named{0}, copied{0};
    CopyMoveService service;
    copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
        if (point == FaultPoint::Replace && copied == 0) return true;
        faultPath = path;
        copied += point == FaultPoint::AfterChunk;
        again += point == FaultPoint::ReadAgain;
        named += point == FaultPoint::Place || point == FaultPoint::Replace;
        const bool asked = at && at(point, service);
        return asked || point == FaultPoint::BeforeRename;
    });
    const auto clear = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
    QSignalSpy batch(&service, &CopyMoveService::batchFinished), items(&service, &CopyMoveService::itemFinished);
    service.enqueueTransfer({source}, target, mode, policy);
    if (!QTest::qWaitFor([&] { return batch.count() == 1; }, 3 * kWait)) return {};
    Ran ran{{}, {}, batch[0][2].toInt(), service.totalItems(), again.load(), named.load(), copied.load()};
    for (const auto& item : items) {
        const QString message = item[3].toString();
        if (!item[2].toBool()) ran.failures << QFileInfo(item[0].toString()).fileName() + ": " + message;
        else if (!message.isEmpty()) ran.warnings << QFileInfo(item[0].toString()).fileName() + ": " + message;
    }
    return ran;
}

// A source folder whose drive keeps no change time, until this is gone. `rested`: as if the source had gone unread for long.
QString withoutChangeTime;
struct NoChangeTime {
    explicit NoChangeTime(const QString& folder, bool rested = false) {
        withoutChangeTime = folder + '/';
        if (rested) copy_safety::heldRestLimitForTesting = -1;
        copy_safety::noChangeTimeHookForTesting = [](const QString& path) { return path.startsWith(withoutChangeTime); };
    }
    ~NoChangeTime() { copy_safety::noChangeTimeHookForTesting = nullptr; copy_safety::heldRestLimitForTesting = 10000; }
};
#ifdef Q_OS_WIN
constexpr bool kHeld = true;  // nobody can write to such a source while it is moved, so it is read once
#else
constexpr bool kHeld = false; // it is compared with its copy instead
#endif
// Paths in the destination of `length` characters or more are too long, on every system, until this is gone.
struct TargetLimit {
    explicit TargetLimit(qsizetype length) { copy_safety::targetLimitForTesting = length; }
    ~TargetLimit() { copy_safety::targetLimitForTesting = 0; }
};
constexpr int kNever = -1, kPaused = -2;
enum When { BeforeListing, WhileListed, BeforeItsFolder, DuringAFile, BetweenFiles }; // a folder is replaced
struct Place {
    QTemporaryDir root;
    QString from{root.filePath("from")}, to{root.filePath("to")};
    bool make(const QString& photo = QStringLiteral("p.bin")) const {
        const QString path = from + '/' + photo;
        return root.isValid() && QDir().mkpath(QFileInfo(path).path()) && QDir().mkpath(to) && cstest::writeBytes(path, kBytes) && age(path);
    }
};
}

class FileSafety02Tests final : public QObject {
    Q_OBJECT
private slots:
    // ---- Links
    void whichMarksAreLinks_data() {
        QTest::addColumn<uint>("tag");
        QTest::addColumn<bool>("link");
        QTest::newRow("symbolic link") << 0xA000000Cu << true;
        QTest::newRow("junction or mounted folder") << 0xA0000003u << true;
        QTest::newRow("link of Linux on Windows") << 0xA000001Du << true;
        QTest::newRow("folder of a DFS namespace") << 0x8000000Au << true;
        QTest::newRow("the same, DFSR") << 0x80000012u << true;
        QTest::newRow("link of an NFS client") << 0x80000014u << true;
        QTest::newRow("OneDrive") << 0x9000001Au << false;
        QTest::newRow("OneDrive, another root") << 0x9000601Au << false;
        QTest::newRow("cloud, the last of its tags") << 0x9000F01Au << false;
        QTest::newRow("older OneDrive") << 0x80000021u << false;
        QTest::newRow("deduplicated") << 0x80000013u << false;
        QTest::newRow("compressed by Windows") << 0x80000017u << false;
        QTest::newRow("projected") << 0x9000001Cu << false;
    }
    void whichMarksAreLinks() {
        QFETCH(uint, tag);
        QFETCH(bool, link);
        QCOMPARE(detail::tagLeadsElsewhere(tag), link);
        QCOMPARE(detail::tagOfServer(tag), link && !(tag & 0x20000000u));
    }
    void aCopyLeavesALinkInAFolder_data() {
        QTest::addColumn<QString>("where");
        QTest::addColumn<bool>("dangling");
        QTest::newRow("in a folder") << "Album" << false;
        QTest::newRow("deeper") << "Album/Sub" << false;
#ifdef Q_OS_WIN // elsewhere a dangling link doesn't say that it named a folder
        QTest::newRow("dangling") << "Album" << true;
#endif
    }
    void aCopyLeavesALinkInAFolder() {
        QFETCH(QString, where);
        QFETCH(bool, dangling);
        Place place;
        QVERIFY(place.make("Album/p.bin") && QDir().mkpath(place.from + "/Album/Sub") && QDir().mkpath(place.from + "/Elsewhere"));
        const QString theirs = place.from + "/Elsewhere/theirs.txt", link = place.from + '/' + where + "/link";
        QVERIFY(dangling || cstest::writeBytes(theirs, "theirs"));
        QVERIFY(cstest::makeFolderAlias(place.from + "/Elsewhere", link));
        const auto removeLink = qScopeGuard([&] { cstest::removeFolderAlias(link); });
        if (dangling) QVERIFY(QDir().rmdir(place.from + "/Elsewhere"));
        const Ran ran = transfer(place.from + "/Album", place.to, Mode::Copy);
        QCOMPARE(ran.failures, QStringList{kLinkInACopy}); // named, and the folders around it are done
        QCOMPARE(ran.warnings, QStringList{});
        QCOMPARE(ran.failed, 1);
        QCOMPARE(ran.total, 4); // what is behind the link isn't counted as work
        QCOMPARE(entriesIn(place.to + "/Album"), (QStringList{"Sub", "p.bin"}));
        QCOMPARE(entriesIn(place.to + "/Album/Sub"), QStringList{});
        QCOMPARE(contents(place.to + "/Album/p.bin"), kBytes);
        if (!dangling) QCOMPARE(contents(theirs), QByteArray("theirs"));
    }
    // A link that was picked itself is treated as before, but a link behind it isn't followed.
    void aLinkThatWasPicked() {
        Place place;
        QVERIFY(place.make("Elsewhere/p.bin") && QDir().mkpath(place.from + "/Further"));
        QVERIFY(cstest::writeBytes(place.from + "/Further/theirs.txt", "theirs"));
        const QString picked = place.from + "/picked", link = place.from + "/Elsewhere/link";
        QVERIFY(cstest::makeFolderAlias(place.from + "/Elsewhere", picked) && cstest::makeFolderAlias(place.from + "/Further", link));
        const auto removeLinks = qScopeGuard([&] { cstest::removeFolderAlias(picked); cstest::removeFolderAlias(link); });
        const Ran ran = transfer(picked, place.to, Mode::Copy);
#ifdef Q_OS_WIN
        QCOMPARE(ran.failures, QStringList{kLinkInACopy});
        QCOMPARE(ran.total, 3);
        QCOMPARE(entriesIn(place.to + "/picked"), QStringList{"p.bin"});
        QCOMPARE(contents(place.to + "/picked/p.bin"), kBytes);
#else
        QCOMPARE(ran.failures, QStringList{"picked: Cannot open source file."});
        QCOMPARE(entriesIn(place.to), QStringList{});
#endif
    }
    void aLinkToAFileIsStillCopiedAsAFile() {
        Place place;
        QVERIFY(place.make("Album/p.bin") && cstest::writeBytes(place.from + "/theirs.txt", "theirs"));
        if (!cstest::makeFileSymlink(place.from + "/theirs.txt", place.from + "/Album/q.txt")) QSKIP("This account can't make symbolic links.");
        const Ran ran = transfer(place.from + "/Album", place.to, Mode::Copy);
        QCOMPARE(ran.failures, QStringList{});
        QCOMPARE(contents(place.to + "/Album/q.txt"), QByteArray("theirs"));
        QVERIFY(!QFileInfo(place.to + "/Album/q.txt").isSymLink());
    }
    // Nobody could say whether it is a link, at once or only after it was listed. A move leaves it, and a copy only reads.
    void aFolderThatMayBeALink_data() {
        QTest::addColumn<QString>("where");
        QTest::addColumn<bool>("late");
        for (const char* where : {"Album", "Album/Sub"})
            for (const bool late : {false, true}) QTest::addRow("%s, %s", where, late ? "after it was listed" : "at once") << QString(where) << late;
    }
    void aFolderThatMayBeALink() {
        QFETCH(QString, where);
        QFETCH(bool, late);
        for (const Mode mode : {Mode::Move, Mode::Copy}) {
            Place place;
            QVERIFY(place.make("Album/Sub/p.bin") && cstest::writeBytes(place.from + "/Album/q.bin", "q"));
            const bool inside = where != "Album", move = mode == Mode::Move;
            bool tried = false, listed = false, asked = false;
            const Ran ran = transfer(place.from + "/Album", place.to, mode, [&](FaultPoint point, CopyMoveService&) {
                const bool here = faultPath == place.from + '/' + where;
                tried |= point == FaultPoint::BeforeRename && faultPath == place.to + '/' + where;
                listed |= point == FaultPoint::ListFolder && here && tried;
                const bool unknown = point == FaultPoint::CheckLink && here && (!late || listed);
                asked |= unknown;
                return unknown;
            });
            QCOMPARE(contents(place.to + "/Album/Sub/p.bin") == kBytes, !move);
            if (!move) { QCOMPARE(ran.failures, QStringList{}); continue; }
            QVERIFY(asked);
            QCOMPARE(ran.failures, QStringList{QFileInfo(where).fileName() + ": LinkUnknown: it couldn't be checked whether this folder is a link."});
            QCOMPARE(contents(place.from + "/Album/Sub/p.bin"), kBytes);
            QCOMPARE(ran.warnings, inside ? QStringList{"Album: SourceKept: the original folder could not be removed."} : QStringList{});
            QCOMPARE(entriesIn(place.to), inside ? QStringList{"Album"} : QStringList{});
            if (inside) QCOMPARE(entriesIn(place.to + "/Album"), QStringList{"q.bin"});
        }
    }
    // One that a server marked may be copied when it was picked itself. It is never moved, not even in one step.
    void aFolderThatAServerMarked() {
        for (const Mode mode : {Mode::Move, Mode::Copy}) {
            Place place;
            QVERIFY(place.make("Album/p.bin"));
            bool tried = false;
            const Ran ran = transfer(place.from + "/Album", place.to, mode, [&](FaultPoint point, CopyMoveService&) {
                tried |= point == FaultPoint::BeforeRename;
                return point == FaultPoint::ServerFolder;
            });
            const bool move = mode == Mode::Move;
            QCOMPARE(ran.failures, move ? QStringList{"Album: LinkKept: a link to a folder is not moved file by file."} : QStringList{});
            QCOMPARE(entriesIn(place.to), move ? QStringList{} : QStringList{"Album"});
            QCOMPARE(contents((move ? place.from : place.to) + "/Album/p.bin"), kBytes);
            if (move) QVERIFY(!tried);
        }
    }
    // A move looks at the folder again once it knows what is in it, and before each thing that it takes out.
    void aFolderThatIsReplacedMeanwhile_data() {
        QTest::addColumn<int>("when");
        QTest::addColumn<QString>("by"); // a link to another folder or back to itself, another folder, or nothing
        QTest::addColumn<QString>("said");
        QTest::addColumn<int>("moved");
        const QString link = "LinkKept: a link to a folder is not moved file by file.", changed = "Changed: it changed while it was being moved, so it was left in place.";
        const QString rest = "not everything in this folder was transferred.";
        QTest::newRow("by a link, before it is listed") << int(BeforeListing) << "link" << link << 0;
        QTest::newRow("by a link, before its new folder is made") << int(BeforeItsFolder) << "link" << link << 0;
        QTest::newRow("by a folder, before its new folder is made") << int(BeforeItsFolder) << "folder" << changed << 0;
        QTest::newRow("by a link, between two files") << int(BetweenFiles) << "link" << QString("Incomplete: Changed: " + rest) << 1;
        QTest::newRow("by a folder, between two files") << int(BetweenFiles) << "folder" << QString("Incomplete: Changed: " + rest) << 1;
#ifndef Q_OS_WIN // where a folder that is being listed, or whose file is open, can lose its name
        QTest::newRow("by a link, while it is listed") << int(WhileListed) << "link" << link << 0;
        QTest::newRow("by nothing, while it is listed") << int(WhileListed) << "nothing" << "Missing: it no longer exists." << 0;
        QTest::newRow("by a link back to it, during a file") << int(DuringAFile) << "itself" << QString("Incomplete: LinkKept: " + rest) << 1;
#endif
    }
    void aFolderThatIsReplacedMeanwhile() {
        QFETCH(int, when);
        QFETCH(QString, by);
        QFETCH(QString, said);
        QFETCH(int, moved);
        Place place;
        const QString album = place.from + "/Album", away = place.from + "/Away", theirs = place.from + "/Theirs";
        const QStringList names{"p.bin", "q.bin"};
        QVERIFY(place.make("Album/p.bin") && cstest::writeBytes(album + "/q.bin", kBytes) && QDir().mkpath(theirs));
        for (const QString& name : names) QVERIFY(cstest::writeBytes(theirs + '/' + name, "theirs"));
        const bool link = by == "link" || by == "itself";
        const auto removeLink = qScopeGuard([&] { if (link) cstest::removeFolderAlias(album); });
        bool tried = false, removing = false, done = false;
        const Ran ran = transfer(album, place.to, Mode::Move, [&](FaultPoint point, CopyMoveService&) {
            tried |= point == FaultPoint::BeforeRename;
            removing |= point == FaultPoint::RemoveSource;
            const bool here = faultPath == album;
            const bool now = when == BeforeItsFolder ? point == FaultPoint::BeforeCreateFolder : when == DuringAFile ? point == FaultPoint::RemoveSource
                : when == WhileListed ? point == FaultPoint::ListFolder && here : point == FaultPoint::ReadState && here && (when == BeforeListing || removing);
            if (tried && !done && now)
                done = QDir().rename(album, away) && (by == "nothing" || (link ? cstest::makeFolderAlias(by == "link" ? theirs : away, album) : QDir().rename(theirs, album)));
            return false;
        });
        QVERIFY(done);
        QCOMPARE(ran.failures, QStringList{"Album: " + said});
        QCOMPARE(ran.warnings, QStringList{});
        QCOMPARE(entriesIn(place.to), moved ? QStringList{"Album"} : QStringList{});
        QCOMPARE(int(entriesIn(place.to + "/Album").size()), moved);
        QCOMPARE(int(entriesIn(away).size()), 2 - moved);
        for (const QString& name : names) {
            QCOMPARE(contents((by == "folder" ? album : theirs) + '/' + name), QByteArray("theirs"));
            QCOMPARE(contents((QFileInfo::exists(away + '/' + name) ? away : place.to + "/Album") + '/' + name), kBytes);
        }
    }
    void aFolderThatCantBeLookedAtAgain_data() { // it didn't change, as far as anyone knows
        QTest::addColumn<bool>("before");
        QTest::newRow("its drive is gone once it is listed") << false;
        QTest::newRow("nobody knows what it was before") << true;
    }
    void aFolderThatCantBeLookedAtAgain() {
        QFETCH(bool, before);
        Place place;
        QVERIFY(place.make("Album/p.bin"));
        bool tried = false, listed = false, asked = false;
        const Ran ran = transfer(place.from + "/Album", place.to, Mode::Move, [&](FaultPoint point, CopyMoveService&) {
            tried |= point == FaultPoint::BeforeRename;
            listed |= tried && point == FaultPoint::ListFolder;
            const bool unknown = tried && listed != before && point == FaultPoint::ReadState && faultPath.startsWith(place.from);
            asked |= unknown;
            return unknown;
        });
        QVERIFY(asked && listed);
        QCOMPARE(ran.failures, QStringList{"Album: Unreadable: it couldn't be checked."});
        QCOMPARE(entriesIn(place.to), QStringList{});
        QCOMPARE(contents(place.from + "/Album/p.bin"), kBytes);
    }
#ifdef Q_OS_WIN
    void whatCantBeLookedUp() { // is said to be unknown, and only a move minds
        Place place;
        QVERIFY(place.make("Album/p.bin"));
        const auto at = [&](const char* name) { return std::filesystem::path(cstest::nativeW(place.from + name)); };
        QVERIFY(detail::whereItLeads(at("/Album")) == detail::Leads::Nowhere);
        QVERIFY(detail::whereItLeads(at("/Nothing")) == detail::Leads::Unknown);
        QVERIFY(!detail::leadsElsewhere(at("/Nothing")));
    }
    // Any other name for a folder elsewhere counts as a link; a mark that isn't one doesn't. Nobody can list either here.
    void otherMarkedFolders_data() {
        QTest::addColumn<uint>("tag");
        QTest::addColumn<bool>("move");
        QTest::addColumn<bool>("link");
        QTest::newRow("copy, link") << 0x20000123u << false << true;
        QTest::newRow("copy, other mark") << 0x00000123u << false << false;
        QTest::newRow("move, link") << 0x20000123u << true << true;
        QTest::newRow("move, other mark") << 0x00000123u << true << false;
    }
    void otherMarkedFolders() {
        QFETCH(uint, tag);
        QFETCH(bool, move);
        QFETCH(bool, link);
        Place place;
        QVERIFY(place.make("Album/p.bin"));
        const QString marked = place.from + "/Album/link";
        QVERIFY(QDir().mkpath(marked));
        const pathtest::Tagged mark(marked, tag);
        if (!mark.valid()) QSKIP("This drive takes no marks.");
        const Ran ran = transfer(place.from + "/Album", place.to, move ? Mode::Move : Mode::Copy);
        QVERIFY(!ran.failures.isEmpty());
        QVERIFY2(ran.failures[0].startsWith("link: LinkKept") == link, qPrintable(ran.failures[0]));
        QCOMPARE(contents(place.to + "/Album/p.bin"), kBytes);
        QVERIFY(QFileInfo::exists(marked));
    }
#endif

    // ---- A path that no command could change again is no target. That is said before anything is written.
    void aTargetPathThatWouldBeTooLong_data() {
        QTest::addColumn<bool>("move");
        QTest::addColumn<bool>("folder");
        QTest::addColumn<QString>("taken"); // when something takes the name: before, or while it runs
        QTest::addColumn<QString>("longest"); // where the photo gets
        for (const bool move : {false, true}) {
            const char* mode = move ? "move" : "copy";
            QTest::addRow("%s, a file", mode) << move << false << "" << "p.bin";
            QTest::addRow("%s, a file with a number", mode) << move << false << "before" << "p (2).bin";
            QTest::addRow("%s, a file whose name is taken late", mode) << move << false << "late" << "p (2).bin";
            QTest::addRow("%s, something in a folder", mode) << move << true << "" << "Album/Sub/p.bin";
            QTest::addRow("%s, in a folder with a number", mode) << move << true << "before" << "Album (2)/Sub/p.bin";
            QTest::addRow("%s, in a folder whose name is taken late", mode) << move << true << "late" << "Album (2)/Sub/p.bin";
        }
    }
    void aTargetPathThatWouldBeTooLong() {
        QFETCH(bool, move);
        QFETCH(bool, folder);
        QFETCH(QString, taken);
        QFETCH(QString, longest);
        for (const bool fits : {false, true}) {
            Place place;
            const QString photo = place.from + (folder ? "/Album/Sub/p.bin" : "/p.bin"), name = folder ? "Album" : "p.bin", first = place.to + '/' + name;
            QVERIFY(place.make(folder ? "Album/Sub/p.bin" : "p.bin"));
            const auto take = [&] { return folder ? QDir().mkpath(first) : cstest::writeBytes(first, "theirs"); };
            if (taken == "before") QVERIFY(take());
            const TargetLimit limit((place.to + '/' + longest).size() + (fits ? 1 : 0));
            bool late = taken == "late", renamed = false;
            const Ran ran = transfer(place.from + '/' + name, place.to, move ? Mode::Move : Mode::Copy, [&](FaultPoint point, CopyMoveService&) {
                renamed |= point == FaultPoint::BeforeRename;
                if (late && point == (folder ? FaultPoint::BeforeCreateFolder : FaultPoint::BeforeOpen)) late = !take();
                return false;
            });
            QVERIFY(!late);
            if (fits) {
                QCOMPARE(ran.failures, QStringList{});
                QCOMPARE(contents(place.to + '/' + longest), kBytes);
                QCOMPARE(QFileInfo::exists(photo), !move);
            } else {
                QCOMPARE(ran.failures, QStringList{name + (folder ? ": TargetInsideTooLong: the path of something in it would be too long there."
                                                                  : ": TargetTooLong: its path would be too long there.")});
                QCOMPARE(contents(photo), kBytes);
                QCOMPARE(ran.copied, 0);
                QCOMPARE(entriesIn(place.to), taken.isEmpty() ? QStringList{} : QStringList{name});
                if (folder) QCOMPARE(entriesIn(first), QStringList{});
                QCOMPARE(renamed, move && taken == "late"); // not even tried, because that would take all of a folder along
            }
            if (!folder && !taken.isEmpty()) QCOMPARE(contents(first), QByteArray("theirs"));
        }
    }

    // ---- A copy compares its source at the end
    void aCopyComparesItsSourceAtTheEnd_data() {
        QTest::addColumn<QString>("what");
        QTest::addColumn<bool>("good"); // the copy is as good as the source was
        QTest::addColumn<bool>("overwrite");
        QTest::addColumn<bool>("inAFolder");
        for (const auto& [what, good] : {std::pair{"edited", false}, {"edited, time put back", false}, {"attribute", true}}) {
            QTest::newRow(what) << QString(what) << good << false << false;
            QTest::addRow("%s, overwrite", what) << QString(what) << good << true << false;
            QTest::addRow("%s, in a folder", what) << QString(what) << good << false << true;
        }
#ifndef Q_OS_WIN // where a file that is being read can lose its name
        for (const char* what : {"renamed", "removed", "replaced"}) QTest::newRow(what) << QString(what) << true << false << false;
#endif
        QTest::newRow("nothing") << "nothing" << true << false << false;
    }
    void aCopyComparesItsSourceAtTheEnd() {
        QFETCH(QString, what);
        QFETCH(bool, good);
        QFETCH(bool, overwrite);
        QFETCH(bool, inAFolder);
        Place place;
        const QString name = inAFolder ? "Album/p.bin" : "p.bin", photo = place.from + '/' + name, copy = place.to + '/' + name;
        QVERIFY(place.make(name));
        if (overwrite) QVERIFY(cstest::writeBytes(copy, "older"));
        bool done = false;
        QString status;
        const Ran ran = transfer(place.from + (inAFolder ? "/Album" : "/p.bin"), place.to, Mode::Copy, [&](FaultPoint point, CopyMoveService& service) {
            if (point == FaultPoint::ReadAgain) status = service.statusMessage();
            if (point != FaultPoint::AfterChunk || std::exchange(done, true)) return false;
            if (what.startsWith("edited")) untilItShows(photo, [&] { edit(photo, what != "edited"); });
            if (what == "attribute") untilItShows(photo, [&] { touchAttributes(photo); });
            if (what == "renamed") QFile::rename(photo, place.from + "/q.bin");
            if (what == "removed") QFile::remove(photo);
            if (what == "replaced" && cstest::writeBytes(place.from + "/new", edited())) std::rename(QFile::encodeName(place.from + "/new").constData(), QFile::encodeName(photo).constData());
            return false;
        }, overwrite ? Policy::Overwrite : Policy::RenameBoth);
        QVERIFY(done);
        QVERIFY(ran.copied > 1);
        QCOMPARE(ran.failures, good ? QStringList{} : inAFolder ? (QStringList{kCopyChanged, kIncomplete}) : QStringList{kCopyChanged});
        QCOMPARE(ran.warnings, QStringList{});
        QCOMPARE(ran.named > 0, good); // what isn't good never gets near a name
        if (good) {
            QCOMPARE(contents(copy), kBytes);
            QCOMPARE(QFileInfo(copy).lastModified().toUTC(), kOld);
            QCOMPARE(entriesIn(QFileInfo(copy).path()), QStringList{"p.bin"});
        } else {
            QCOMPARE(entriesIn(QFileInfo(copy).path()), overwrite ? QStringList{"p.bin"} : QStringList{});
            if (overwrite) QCOMPARE(contents(copy), QByteArray("older"));
            QCOMPARE(contents(photo), edited());
        }
        if (what == "nothing") QCOMPARE(ran.again, 0); // and costs no second read
        if (what == "attribute") QCOMPARE(status, QString("Checking p.bin..."));
    }
    // A program that keeps the source open: on Windows its times may not say yet what was written.
    void aSourceThatIsOpenForWriting_data() {
        QTest::addColumn<bool>("edits");
        QTest::addColumn<bool>("move");
        QTest::addColumn<bool>("overwrite");
        QTest::newRow("copy, edited") << true << false << false;
        QTest::newRow("copy, edited, overwrite") << true << false << true;
        QTest::newRow("copy, not edited") << false << false << false;
        QTest::newRow("move, edited") << true << true << false;
        QTest::newRow("move, edited, overwrite") << true << true << true;
    }
    void aSourceThatIsOpenForWriting() {
        QFETCH(bool, edits);
        QFETCH(bool, move);
        QFETCH(bool, overwrite);
        Place place;
        QVERIFY(place.make());
        if (overwrite) QVERIFY(cstest::writeBytes(place.to + "/p.bin", "older"));
        QFile writer(place.from + "/p.bin");
        QVERIFY(writer.open(QIODevice::ReadWrite));
        bool done = false;
        const Ran ran = transfer(place.from + "/p.bin", place.to, move ? Mode::Move : Mode::Copy, [&](FaultPoint point, CopyMoveService&) {
            if (point == FaultPoint::AfterChunk && !std::exchange(done, true) && edits) writeEdit(writer);
            return false;
        }, overwrite ? Policy::Overwrite : Policy::RenameBoth);
        QVERIFY(done);
        QVERIFY(ran.copied > 1);
        QCOMPARE(ran.failures, !edits ? QStringList{} : QStringList{move ? kMoveChanged : kCopyChanged});
        QCOMPARE(entriesIn(place.to), edits && !overwrite ? QStringList{} : QStringList{"p.bin"});
        if (!edits || overwrite) QCOMPARE(contents(place.to + "/p.bin"), edits ? QByteArray("older") : kBytes);
        writer.close();
        QCOMPARE(contents(place.from + "/p.bin"), edits ? edited() : kBytes);
    }
    void aCopyWhoseSourceCannotBeLookedAtAgain() {
        Place place;
        QVERIFY(place.make());
        const Ran ran = transfer(place.from + "/p.bin", place.to, Mode::Copy, [](FaultPoint point, CopyMoveService&) { return point == FaultPoint::LastLook; });
        QCOMPARE(ran.failures, QStringList{kNotComparable}); // not "changed": nobody knows, so the copy stays
        QCOMPARE(entriesIn(place.to), QStringList{"p.bin"});
        QCOMPARE(contents(place.to + "/p.bin"), kBytes);
        QCOMPARE(contents(place.from + "/p.bin"), kBytes);
    }

    // ---- A move from a drive without a change time holds its source, or compares the contents
    void aMoveWithoutAChangeTime_data() {
        QTest::addColumn<int>("when");
        QTest::addColumn<bool>("overwrite");
        for (const auto& [name, point] : {std::pair{"never", kNever}, {"while it is read", int(FaultPoint::AfterChunk)}, {"sync", int(FaultPoint::Sync)}, {"delete", int(FaultPoint::RemoveSource)}, {"in a pause", kPaused}}) {
            QTest::newRow(name) << point << false;
            QTest::addRow("%s, overwrite", name) << point << true;
        }
    }
    void aMoveWithoutAChangeTime() {
        QFETCH(int, when);
        QFETCH(bool, overwrite);
        Place place;
        QVERIFY(place.make());
        if (overwrite) QVERIFY(cstest::writeBytes(place.to + "/p.bin", "older"));
        const NoChangeTime drive(place.from);
        const QString photo = place.from + "/p.bin";
        bool done = false, readable = true, written = false;
        const Ran ran = transfer(photo, place.to, Mode::Move, [&](FaultPoint point, CopyMoveService& service) {
            if (int(point) != (when == kPaused ? int(FaultPoint::AfterChunk) : when) || std::exchange(done, true)) return false;
            const auto editIt = [&] {
                readable = contents(photo) == kBytes; // other programs can go on reading it
                written = edit(photo, true);
            };
            if (when != kPaused) { editIt(); return false; }
            service.pause();
            QMetaObject::invokeMethod(&service, [&service, editIt] { editIt(); service.resume(); }, Qt::QueuedConnection);
            return false;
        }, overwrite ? Policy::Overwrite : Policy::RenameBoth);
        QCOMPARE(done, when != kNever);
        QVERIFY(ran.copied > 1);
        QVERIFY(readable);
        QCOMPARE(written, done && !kHeld);
        QCOMPARE(ran.again > 0, !kHeld);
        QCOMPARE(ran.warnings, QStringList{});
        if (!written) {
            QCOMPARE(ran.failures, QStringList{});
            QVERIFY(!QFileInfo::exists(photo));
            QCOMPARE(contents(place.to + "/p.bin"), kBytes);
            QCOMPARE(QFileInfo(place.to + "/p.bin").lastModified().toUTC(), kOld);
            return;
        }
        const bool replaced = overwrite && when == int(FaultPoint::RemoveSource); // it can't be put back then
        QCOMPARE(ran.failures, QStringList{replaced ? kMoveChangedCopyLeft : kMoveChanged});
        QCOMPARE(contents(photo), edited());
        QCOMPARE(entriesIn(place.to), overwrite ? QStringList{"p.bin"} : QStringList{});
        if (overwrite) QCOMPARE(contents(place.to + "/p.bin"), replaced ? kBytes : QByteArray("older"));
    }
    // The copy has to look for another name on the way. What was held stays held.
    void aMoveWhoseNameIsTakenMeanwhile() {
        Place place;
        QVERIFY(place.make());
        const NoChangeTime drive(place.from);
        const QString photo = place.from + "/p.bin";
        bool done = false, written = false;
        const Ran ran = transfer(photo, place.to, Mode::Move, [&](FaultPoint point, CopyMoveService&) {
            if (point != FaultPoint::Place || std::exchange(done, true)) return false;
            cstest::writeBytes(place.to + "/p.bin", "theirs");
            written = edit(photo, true);
            return true;
        });
        QVERIFY(done);
        QCOMPARE(written, !kHeld);
        QCOMPARE(contents(place.to + "/p.bin"), QByteArray("theirs"));
        QCOMPARE(ran.failures, kHeld ? QStringList{} : QStringList{kMoveChanged});
        QCOMPARE(QFileInfo::exists(photo), !kHeld);
        const QStringList names = entriesIn(place.to);
        QCOMPARE(names.size(), kHeld ? 2 : 1);
        for (const QString& name : names) if (name != "p.bin") QCOMPARE(contents(place.to + '/' + name), kBytes);
    }
    // Another program had the source open for writing first, so it can't be held. It closes it before the original would go.
    void aMoveWhoseSourceCannotBeHeld_data() {
        QTest::addColumn<bool>("edits");
        QTest::addColumn<bool>("overwrite");
        QTest::newRow("edited") << true << false;
        QTest::newRow("edited, overwrite") << true << true;
        QTest::newRow("not edited") << false << false;
    }
    void aMoveWhoseSourceCannotBeHeld() {
        QFETCH(bool, edits);
        QFETCH(bool, overwrite);
        Place place;
        QVERIFY(place.make());
        if (overwrite) QVERIFY(cstest::writeBytes(place.to + "/p.bin", "older"));
        const NoChangeTime drive(place.from);
        const QString photo = place.from + "/p.bin";
        QFile writer(photo);
        QVERIFY(writer.open(QIODevice::ReadWrite));
        bool done = false;
        const Ran ran = transfer(photo, place.to, Mode::Move, [&](FaultPoint point, CopyMoveService&) {
            if (point == FaultPoint::AfterChunk && edits && !done) done = writeEdit(writer) && writer.setFileTime(kOld, QFileDevice::FileModificationTime);
            if (point == FaultPoint::Sync) writer.close();
            return false;
        }, overwrite ? Policy::Overwrite : Policy::RenameBoth);
        QCOMPARE(done, edits);
        QVERIFY(ran.copied > 1);
        QVERIFY(ran.again > 0);
        QCOMPARE(ran.warnings, QStringList{});
        QCOMPARE(ran.failures, edits ? QStringList{kMoveChanged} : QStringList{});
        QCOMPARE(QFileInfo::exists(photo), edits);
        if (edits) QCOMPARE(contents(photo), edited());
        QCOMPARE(entriesIn(place.to), edits && !overwrite ? QStringList{} : QStringList{"p.bin"});
        if (!edits || overwrite) QCOMPARE(contents(place.to + "/p.bin"), edits ? QByteArray("older") : kBytes);
    }
    void aMoveAfterALongRestReadsAgain() {
        Place place;
        QVERIFY(place.make());
        const NoChangeTime drive(place.from, true);
        const Ran ran = transfer(place.from + "/p.bin", place.to, Mode::Move);
        QVERIFY(ran.again > 0);
        QCOMPARE(ran.failures + ran.warnings, QStringList{});
        QCOMPARE(entriesIn(place.from), QStringList{});
        QCOMPARE(contents(place.to + "/p.bin"), kBytes);
    }
    void aMoveWithAChangeTimeReadsOnce() {
        Place place;
        QVERIFY(place.make());
        const Ran ran = transfer(place.from + "/p.bin", place.to, Mode::Move);
        QCOMPARE(ran.failures + ran.warnings, QStringList{});
        QCOMPARE(ran.again, 0);
        QCOMPARE(contents(place.to + "/p.bin"), kBytes);
        QCOMPARE(entriesIn(place.from), QStringList{});
    }
    // ---- The comparison fails or is cancelled
    void theComparisonDoesNotEnd_data() {
        QTest::addColumn<bool>("move");
        QTest::addColumn<bool>("cancel");
        QTest::addColumn<bool>("overwrite");
        QTest::newRow("copy, unreadable") << false << false << false;
        QTest::newRow("copy, cancelled") << false << true << false;
        QTest::newRow("move, unreadable") << true << false << false;
        QTest::newRow("move, cancelled") << true << true << false;
        QTest::newRow("move, unreadable, overwrite") << true << false << true;
        QTest::newRow("move, cancelled, overwrite") << true << true << true;
    }
    void theComparisonDoesNotEnd() {
        QFETCH(bool, move);
        QFETCH(bool, cancel);
        QFETCH(bool, overwrite);
        Place place;
        QVERIFY(place.make());
        if (overwrite) QVERIFY(cstest::writeBytes(place.to + "/p.bin", "older"));
        std::optional<NoChangeTime> drive;
        if (move) drive.emplace(place.from, true); // so that it is compared everywhere
        const QString photo = place.from + "/p.bin";
        bool done = false;
        const Ran ran = transfer(photo, place.to, move ? Mode::Move : Mode::Copy, [&](FaultPoint point, CopyMoveService& service) {
            if (!move && point == FaultPoint::AfterChunk && !std::exchange(done, true)) untilItShows(photo, [&] { touchAttributes(photo); });
            if (point != FaultPoint::ReadAgain) return false;
            if (cancel) service.cancel();
            return !cancel;
        }, overwrite ? Policy::Overwrite : Policy::RenameBoth);
        QVERIFY(ran.copied > 1);
        QCOMPARE(ran.again, 1);
        const bool kept = move && !cancel && !overwrite; // the copy is whole, and the original stays beside it
        const QStringList names = entriesIn(place.to);
        const QString cancelled = overwrite ? "p.bin: Cancelled: stopped before it finished. Source and destination preserved." : "p.bin: Cancelled: stopped before it finished. Source preserved.";
        if (overwrite && !cancel) { // it may not replace anything, and transfer() lets no other name work
            QCOMPARE(ran.failures.size(), 1);
            QVERIFY2(ran.failures[0].startsWith(kNotComparable + " It is "), qPrintable(ran.failures[0]));
            QCOMPARE(names.size(), 2);
            const QString ours = names[0] == "p.bin" ? names[1] : names[0];
            QVERIFY(ran.failures[0].contains(ours));
            QCOMPARE(contents(place.to + '/' + ours), kBytes);
            QCOMPARE(contents(place.to + "/p.bin"), QByteArray("older"));
            QCOMPARE(contents(photo), kBytes);
            return;
        }
        QCOMPARE(ran.failures, kept ? QStringList{} : QStringList{cancel ? cancelled : kNotComparable});
        QCOMPARE(ran.warnings, kept ? QStringList{"p.bin: SourceUnknown: copied successfully, but the original source could not be checked."} : QStringList{});
        QCOMPARE(names, cancel && !overwrite ? QStringList{} : QStringList{"p.bin"});
        if (!names.isEmpty()) QCOMPARE(contents(place.to + "/p.bin"), overwrite ? QByteArray("older") : kBytes);
        QCOMPARE(contents(photo), kBytes);
    }
    // Another file takes the source's name, by a rename or written anew: what was copied is nowhere else any more. So the copy stays, and a
    // file that it was to replace stays too, unless it is replaced already.
    void aSourceWhoseNameIsTaken_data() {
        QTest::addColumn<bool>("move");
        QTest::addColumn<QString>("what");
        QTest::addColumn<bool>("anew");
        for (const bool move : {false, true}) for (const bool anew : {false, true}) for (const char* what : {"skip", "cancelled", "cancelled early", "not saved", "not replaced", "late", "replaced"}) {
            if (!move && QByteArray(what) == "replaced") continue; // a copy is done then
            QTest::addRow("%s, %s, %s", move ? "move" : "copy", what, anew ? "written anew" : "renamed to it") << move << what << anew;
        }
    }
    void aSourceWhoseNameIsTaken() {
        QFETCH(bool, move);
        QFETCH(QString, what);
        QFETCH(bool, anew);
        Place place;
        QVERIFY(place.make());
        const QString photo = place.from + "/p.bin", fresh = place.from + "/fresh.bin", taken = place.to + "/p.bin";
        const bool skip = what == "skip", replaced = what == "replaced";
        if (!skip) QVERIFY(cstest::writeBytes(taken, "older"));
        CopyMoveService service;
        bool copied = false, ended = false, swapped = false; // used by the copying thread, read after it is done
        const auto swap = [&] {
            if (std::exchange(swapped, true)) return;
            std::error_code error;
            if (anew) swapped = cstest::writeAnew(photo, "theirs");
            else {
                swapped = cstest::writeBytes(fresh, "theirs");
                std::filesystem::rename(fresh.toStdU16String(), photo.toStdU16String(), error);
                swapped = swapped && !error;
            }
        };
        const auto clear = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64 at) {
            switch (point) {
            case FaultPoint::BeforeRename: return !copied; // the move in one step fails; the kept copy gets its name by a rename, which works
            case FaultPoint::AfterChunk:
                copied = true;
                if (what == "cancelled early" && at == kBytes.size()) { ended = true; service.cancel(); }
                return false;
            case FaultPoint::Sync:
                ended = true;
                if (what == "cancelled" || what == "late") service.cancel();
                return what == "not saved";
            case FaultPoint::Place:
                if (skip && !swapped) { cstest::writeBytes(path, "older"); swap(); }
                return false;
            case FaultPoint::Replace:
                if (!copied) return true;
                if (what == "not replaced") swap();
                return what == "not replaced";
            case FaultPoint::RemovePartial:
                if (what == "late") swap();
                return false;
            case FaultPoint::RemoveSource:
                if (replaced) swap();
                return false;
            case FaultPoint::ReadState:
                // The look before the copy would go. On Windows an earlier one still has the source open, so nobody can take its name.
                if (ended && path == photo && (what.startsWith("cancelled") || what == "not saved")) swap();
                return false;
            default: return false;
            }
        });
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), items(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({photo}, place.to, move ? Mode::Move : Mode::Copy, skip ? Policy::Skip : Policy::Overwrite);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, 3 * kWait);
        QVERIFY(copied && swapped);
        QCOMPARE(contents(photo), QByteArray("theirs"));
        QCOMPARE(items.count(), 1);
        const QString ours = replaced ? taken : place.to + "/p (2).bin", said = items[0][3].toString();
        QCOMPARE(items[0][2].toBool(), false);
        QVERIFY2(said.startsWith(what == "not saved" ? "CopyDiffers: NotSaved: " : "CopyDiffers: what "), qPrintable(said));
        QCOMPARE(QDir::cleanPath(items[0][1].toString()), QDir::cleanPath(ours)); // the message is about this one
        QCOMPARE(contents(ours), kBytes);
        QCOMPARE(entriesIn(place.to), replaced ? QStringList{"p.bin"} : (QStringList{"p (2).bin", "p.bin"}));
        if (!replaced) QCOMPARE(contents(taken), QByteArray("older"));
    }
    // On a drive without a change time the new file can look like the old one in everything but its creation time.
    void aSourceWrittenAnewWithTheSameSizeAndTime() {
        Place place;
        QVERIFY(place.make());
        const NoChangeTime drive(place.from);
        const QString photo = place.from + "/p.bin";
        bool ended = false, written = false;
        const Ran ran = transfer(photo, place.to, Mode::Copy, [&](FaultPoint point, CopyMoveService& service) {
            if (point == FaultPoint::Sync) { ended = true; service.cancel(); }
            if (point == FaultPoint::ReadState && ended && !written && faultPath == photo) written = cstest::writeAnew(photo, edited()) && age(photo);
            return false;
        });
        QVERIFY(written);
        QCOMPARE(ran.failures, QStringList{"p.bin: CopyDiffers: what has the source's name now isn't what was copied. The copy stays."});
        QCOMPARE(entriesIn(place.to), QStringList{"p.bin"});
        QCOMPARE(contents(place.to + "/p.bin"), kBytes);
        QCOMPARE(contents(photo), edited());
    }
    // An edit keeps the file what it is, so our copy of the older version goes.
    void anEditedSourceIsStillThere_data() {
        QTest::addColumn<bool>("move");
        QTest::addColumn<bool>("cancel");
        for (const bool move : {false, true}) for (const bool cancel : {false, true})
            QTest::addRow("%s, %s", move ? "move" : "copy", cancel ? "cancelled" : "not saved") << move << cancel;
    }
    void anEditedSourceIsStillThere() {
        QFETCH(bool, move);
        QFETCH(bool, cancel);
        Place place;
        QVERIFY(place.make());
        const QString photo = place.from + "/p.bin";
        bool done = false, written = false;
        const Ran ran = transfer(photo, place.to, move ? Mode::Move : Mode::Copy, [&](FaultPoint point, CopyMoveService& service) {
            if (point == FaultPoint::Sync) {
                done = true;
                if (cancel) service.cancel();
                return !cancel;
            }
            if (point == FaultPoint::ReadState && done && !written && faultPath == photo) written = edit(photo, false);
            return false;
        });
        QVERIFY(written);
        QCOMPARE(ran.failures, QStringList{cancel ? "p.bin: Cancelled: stopped before it finished. Source preserved." : "p.bin: Could not save the copy to disk. Source preserved."});
        QCOMPARE(entriesIn(place.to), QStringList{});
        QCOMPARE(contents(photo), edited());
    }
    // With Overwrite, and the source can't be reached any more when it has to be compared: both files stay, each under its own name.
    void anOverwriteWhoseSourceGoesAway_data() {
        QTest::addColumn<bool>("removed");
        QTest::newRow("its drive doesn't answer") << false;
        QTest::newRow("it was removed") << true;
    }
    void anOverwriteWhoseSourceGoesAway() {
        QFETCH(bool, removed);
        Place place;
        QVERIFY(place.make());
        QVERIFY(cstest::writeBytes(place.to + "/p.bin", "older"));
        const NoChangeTime drive(place.from, true);
        const QString photo = place.from + "/p.bin";
        std::atomic<bool> gone{false};
        std::atomic<int> copied{0};
        CopyMoveService service;
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::Replace) return copied == 0; // as in transfer(); the kept copy gets its name by a rename, which works
            copied += point == FaultPoint::AfterChunk;
            if (point == FaultPoint::Sync && !gone.exchange(true) && removed) QFile::remove(photo);
            return point == FaultPoint::ReadState && gone && !removed && path.startsWith(place.from);
        });
        const auto clear = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        QSignalSpy batch(&service, &CopyMoveService::batchFinished), items(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({photo}, place.to, Mode::Move, Policy::Overwrite);
        QTRY_COMPARE_WITH_TIMEOUT(batch.count(), 1, 3 * kWait);
        QVERIFY(gone && copied > 1);
        QCOMPARE(batch[0][2].toInt(), 1);
        QCOMPARE(items.count(), 1);
        QVERIFY2(items[0][3].toString().contains("the source could not be checked. The copy is kept as "), qPrintable(items[0][3].toString()));
        QCOMPARE(contents(place.to + "/p.bin"), QByteArray("older"));
        QCOMPARE(entriesIn(place.to), (QStringList{"p (2).bin", "p.bin"})); // no temporary name, which a later sweep would remove
        QCOMPARE(contents(place.to + "/p (2).bin"), kBytes);
        QCOMPARE(QFileInfo::exists(photo), !removed);
    }
};

QTEST_GUILESS_MAIN(FileSafety02Tests)
#include "file_safety_02_tests.moc"
