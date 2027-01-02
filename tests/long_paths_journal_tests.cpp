// LONG-PATHS: what the operation journal keeps about photos that Qt and ordinary calls can't name, in a folder whose name ends in a
// dot or at a path far beyond 260 characters. The copy may be killed at any step: the original and its neighbour stay as they are,
// and the journal tells the two apart. Generated files only, in a folder of the test's own.
#include <QtTest>
#ifdef Q_OS_WIN
#include "operation_journal_internal.hpp" // first: it sets NOMINMAX before windows.h
#include "copy_safety.hpp"
#include "mutation_journal.hpp"
#include "glancelot/copy_move_service.hpp"
#include "glancelot/mutation_service.hpp"
#include "../src/core/read_target.hpp"
#include "../src/core/revalidation.hpp"
#include "system_path_test_support.hpp"
#include <QProcess>
#include <atomic>
#include <optional>

using namespace glancelot;
using namespace glancelot::journal;
using copy_safety::FaultPoint;

namespace {
constexpr int kKilled = 97, kCopied = 5;
[[noreturn]] void die() { TerminateProcess(GetCurrentProcess(), kKilled); std::abort(); }
glancelot::FileIdentity identityOf(const QString& path) {
    std::error_code error;
    const auto found = glancelot::detail::readTarget(assets::detail::nativePath(path), error);
    return found ? found->identity : glancelot::FileIdentity{};
}
std::shared_ptr<OperationJournal> install(const QString& folder) {
    const std::shared_ptr<OperationJournal> made = OperationJournal::open(folder, nullptr);
    mutation_journal::install(mutation_journal::adapt(made, folder));
    return made;
}
struct Clean { // nothing of one test reaches the next. Made after the folder, so that the journal is closed when the folder goes.
    ~Clean() {
        mutation_journal::install(nullptr);
        copy_safety::setFaultHookForTesting({});
        glancelot::detail::noFileIndexForTesting = nullptr;
    }
};
struct Transfer {
    CopyMoveService service;
    QSignalSpy ready{&service, &CopyMoveService::transferPlanReady}, items{&service, &CopyMoveService::itemFinished}, done{&service, &CopyMoveService::batchFinished};
    bool plan(const QStringList& files, const QString& to) {
        service.planTransfer(files, to, CopyMoveService::TransferMode::Copy, "file");
        return QTest::qWaitFor([&] { return !ready.isEmpty(); }, 20000);
    }
    QVariantMap planned() const { return ready.value(0).value(1).toMap(); }
    bool run() {
        return service.confirmTransfer(ready.at(0).at(0).toULongLong(), CopyMoveService::CollisionPolicy::RenameBoth) && QTest::qWaitFor([&] { return !done.isEmpty(); }, 20000)
            && QTest::qWaitFor([] { return copy_safety::sweepsPendingForTesting == 0; }, 20000);
    }
    // What was said about the item of that name; "copied" if it was.
    QString said(const QString& name) const {
        for (const auto& item : items) if (item[0].toString().endsWith('/' + name)) return item[2].toBool() ? QString("copied") : item[3].toString();
        return "nothing";
    }
};
// Copies one photo and ends itself at the given step of the copy, counting the journal's steps too; -1: once some of it is written.
int childMain(const QStringList& args) {
    static const int last = args.value(5).toInt();
    static std::atomic<int> steps{0};
    install(args.value(2));
    Transfer copy;
    if (!copy.plan({args.value(3)}, args.value(4))) return 3;
    journal::detail::setHookForTesting([](journal::detail::Point, const QString&) { if (++steps == last) die(); return false; });
    copy_safety::setFaultHookForTesting([](FaultPoint point, const QString&, qint64) { if (++steps == last || (last < 0 && point == FaultPoint::AfterChunk)) die(); return false; });
    return copy.run() && copy.said("a.png") == "copied" ? kCopied : 4;
}
bool noFileNumber(const std::filesystem::path&) { return true; }
int runChild(const QStringList& args) {
    QProcess child;
    child.start(QCoreApplication::applicationFilePath(), QStringList{"--copy"} + args);
    if (!child.waitForFinished(60000)) { child.kill(); child.waitForFinished(); return -1; }
    return child.exitCode();
}
const QByteArray kPhoto(5000, 'p'), kNeighbour(5000, 'n');
// The photo a.png where only the \\?\ form reaches it, a photo of the same name and size beside it, and an empty folder to copy to.
struct Place {
    pathtest::Folder root;
    QString photo, neighbour, to{root.path("to")}, records{root.path("records")};
    bool make(const QString& kind) {
        QString folder = root.path(kind == "long" ? "trip" : "trip.");
        if (!root.valid() || !pathtest::makeFolder(to) || !pathtest::makeFolder(folder)) return false;
        while (kind == "long" && folder.size() < 300) if (!pathtest::makeFolder(folder += '/' + QString(90, 'n'))) return false;
        photo = folder + "/a.png";
        if (kind == "dot, neighbour") neighbour = root.path("trip/a.png");
        return pathtest::write(photo, kPhoto) && (neighbour.isEmpty() || (pathtest::makeFolder(root.path("trip")) && pathtest::write(neighbour, kNeighbour)));
    }
    bool untouched() const { return pathtest::read(photo) == std::optional(kPhoto) && (neighbour.isEmpty() || pathtest::read(neighbour) == std::optional(kNeighbour)); }
    QStringList copies() const { return QDir(to).entryList(QDir::Files | QDir::Hidden | QDir::System); }
};
void places() {
    QTest::addColumn<QString>("kind");
    for (const char* kind : {"dot", "dot, neighbour", "long"}) QTest::newRow(kind) << QString(kind);
}
}
#endif

class LongPathsJournalTests final : public QObject {
    Q_OBJECT
private slots:
#ifdef Q_OS_WIN
    void aCopyKilledAtAnyStep_data() { places(); }
    void aCopyKilledAtAnyStep() {
        QFETCH(QString, kind);
        int partials = 0;
        for (int step = 1, ended = kKilled; ended == kKilled; ++step) {
            Place place;
            Clean clean;
            QVERIFY(place.make(kind));
            const auto identity = identityOf(place.photo);
            QVERIFY(identity.file != 0 && (place.neighbour.isEmpty() || !(identity == identityOf(place.neighbour))));
            ended = runChild({place.records, place.photo, place.to, QString::number(step)});
            QVERIFY2(ended == kKilled || (ended == kCopied && step > 10), qPrintable(QString("step %1: exit %2").arg(step).arg(ended)));
            partials += !place.copies().isEmpty() && place.copies() != QStringList{"a.png"};
            const auto journal = install(place.records);
            QVERIFY(journal);
            journal->reconcile();
            const QString where = QString("step %1: %2").arg(step).arg(place.copies().join(", "));
            QVERIFY2(place.untouched(), qPrintable(where));
            // The whole copy or nothing: what is unfinished goes, because the original is found where it was.
            QVERIFY2(place.copies().isEmpty() || (place.copies() == QStringList{"a.png"} && pathtest::read(place.to + "/a.png") == std::optional(kPhoto)), qPrintable(where));
            for (const auto& operation : journal->list(10)) for (const auto& item : journal->items(operation.id, 0, 10, nullptr)) {
                QCOMPARE(item.intent.source.path, place.photo);
                QVERIFY(item.intent.source.identity == identity);
                QVERIFY(operation.header.totalPathBytes >= mutation_journal::pathBytes(place.photo) + mutation_journal::pathBytes(item.intent.target) + mutation_journal::pathBytes(item.intent.partialPath));
            }
            if (ended == kCopied) QVERIFY(place.copies() == QStringList{"a.png"} && journal->list(10).size() == 1u && journal->list(10)[0].done == 1u);
        }
        QVERIFY(partials > 0);
    }
    // The original is gone when the viewer starts again. A neighbour of that name is not the original, so the unfinished copy stays.
    void theOriginalGoesAfterTheCrash_data() { places(); }
    void theOriginalGoesAfterTheCrash() {
        QFETCH(QString, kind);
        Place place;
        Clean clean;
        QVERIFY(place.make(kind));
        QCOMPARE(runChild({place.records, place.photo, place.to, "-1"}), kKilled);
        const QStringList left = place.copies();
        QVERIFY(left.size() == 1 && copy_safety::isTemporaryName(left[0]));
        QVERIFY(DeleteFileW(pathtest::raw(place.photo).c_str()));
        const auto journal = install(place.records);
        QVERIFY(journal);
        journal->reconcile();
        QCOMPARE(place.copies(), left);
        if (!place.neighbour.isEmpty()) QCOMPARE(pathtest::read(place.neighbour), std::optional(kNeighbour));
    }
    // The journal takes no name like "b.png.". That is a reason to refuse this one photo, not the rest of its folder.
    void aRefusedNameLeavesTheRest() {
        pathtest::Folder root;
        Clean clean;
        QVERIFY(root.valid() && pathtest::makeFolder(root.path("to")) && pathtest::makeFolder(root.path("trip")));
        for (const char* name : {"a.png", "b.png", "b.png.", "c.png"}) QVERIFY(pathtest::write(root.path("trip/") + name, name));
        const auto journal = install(root.path("records"));
        Transfer copy;
        QVERIFY(copy.plan({root.path("trip")}, root.path("to")) && copy.run());
        for (const char* name : {"a.png", "b.png", "c.png"}) {
            QCOMPARE(copy.said(name), QString("copied"));
            QCOMPARE(pathtest::read(root.path("to/trip/") + name), std::optional(QByteArray(name)));
        }
        QVERIFY2(copy.said("b.png.").startsWith("UnsupportedPath: "), qPrintable(copy.said("b.png.")));
        QVERIFY(!pathtest::exists(root.path("to/trip/b.png.")));
        QCOMPARE(journal->list(1).at(0).done, 4u); // the folder and three photos
    }
    // Without a file number nothing tells the photo from its neighbour, so the plan refuses it.
    void aPhotoWithoutAFileNumber() {
        Place place;
        Clean clean;
        QVERIFY(place.make("dot, neighbour"));
        glancelot::detail::noFileIndexForTesting = noFileNumber;
        Transfer copy;
        QVERIFY(copy.plan({place.photo}, place.to));
        QCOMPARE(copy.planned()["targets"].toList().size(), 0);
        QCOMPARE(copy.planned()["rejected"].toList().value(0).toMap()["reason"].toString(), QString("unsupportedPath"));
    }
    // At 259 characters, the longest path that the commands can handle, a new folder is made and recorded with its identity.
    void aNewFolderAtTheLongestPath() {
        pathtest::Folder root;
        Clean clean;
        QVERIFY(root.valid());
        QString parent = root.path("trip");
        QVERIFY(pathtest::makeFolder(parent));
        while (parent.size() < 200) QVERIFY(pathtest::makeFolder(parent += '/' + QString((std::min)(qsizetype(90), 205 - parent.size()), 'n')));
        const QString name(259 - parent.size() - 1, 'f'), path = parent + '/' + name;
        QCOMPARE(path.size(), 259);
        const auto journal = install(root.path("records"));
        MutationService service;
        QSignalSpy finished(&service, &MutationService::folderFinished);
        QVERIFY(service.startCreateFolder(parent, name));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 20000);
        QVERIFY2(finished[0][1].toMap()["success"].toBool() && pathtest::exists(path), qPrintable(finished[0][1].toMap()["error"].toString()));
        const auto items = journal->items(journal->list(1).at(0).id, 0, 1, nullptr);
        QVERIFY(items.size() == 1u && items[0].outcome && items[0].outcome->resultIdentity.file != 0);
        QVERIFY(items[0].outcome->resultIdentity == identityOf(path));
    }
    // A longer one is refused, and the journal has nothing about it.
    void aNewFolderAtALongPath() {
        Place place;
        Clean clean;
        QVERIFY(place.make("long"));
        const auto journal = install(place.records);
        const QString parent = QFileInfo(place.photo).path();
        MutationService service;
        QSignalSpy finished(&service, &MutationService::folderFinished);
        QVERIFY(service.startCreateFolder(parent, "new"));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 20000);
        QVERIFY(!finished[0][1].toMap()["success"].toBool());
        QCOMPARE(finished[0][1].toMap()["error"].toString(), QString("The path is too long to add a folder here. Shorten the name of a folder above it, then try again."));
        QVERIFY(!pathtest::exists(parent + "/new"));
        QVERIFY(journal->list(1).empty());
    }
#else
    void aCopyKilledAtAnyStep() { QSKIP("Only Windows has these limits."); }
#endif
};

int main(int argc, char** argv) {
#ifdef Q_OS_WIN
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX); // a crash ends the test program without a dialog or a report
#endif
    QCoreApplication app(argc, argv);
#ifdef Q_OS_WIN
    if (argc > 1 && QByteArray(argv[1]) == "--copy") return childMain(app.arguments());
#endif
    LongPathsJournalTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "long_paths_journal_tests.moc"
