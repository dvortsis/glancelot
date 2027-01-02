// LONG-PATHS: "trip." and "trip" are two folders, and so are "trip " and "trip". Windows and Qt drop such an ending from an
// ordinary path, so a call for the one can reach the other. No command may change either of them through such a path, each says
// why, and reading never shows the neighbour's content.
#include <QtTest>
#include "glancelot/copy_move_service.hpp"
#include "glancelot/directory_listing.hpp"
#include "glancelot/file_operation_service.hpp"
#include "glancelot/file_operations.hpp"
#include "glancelot/mutation_service.hpp"
#include "glancelot/navigation.hpp"
#include "glancelot/operation_journal.hpp"
#include "glancelot/raw_preview.hpp"
#include "glancelot/selection_export.hpp"
#include "copy_safety.hpp"
#include "metadata_payload.hpp"
#include "name_guard.hpp"
#include "platform_trash.hpp"
#include "selection_export_service.hpp"
#include "shared_file_read.hpp"
#include "system_path_test_support.hpp"
#include <QBuffer>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#ifdef Q_OS_WIN
#include <shobjidl.h>
#endif

using namespace glancelot;
namespace fs = std::filesystem;

namespace {
#ifdef Q_OS_WIN
fs::path native(const QString& path) { return QDir::toNativeSeparators(path).toStdWString(); }
QByteArray png(int width, int height) {
    QImage image(width, height, QImage::Format_RGB32);
    image.fill(Qt::red);
    QByteArray data;
    QBuffer buffer(&data);
    return buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "PNG") ? data : QByteArray();
}
// Never touches a file; it only counts what would have reached the Recycle Bin.
struct CountingTrash final : TrashBackend {
    int* calls;
    explicit CountingTrash(int* count) : calls(count) {}
    DeleteResult moveToTrash(const MutationTarget& target) override { ++*calls; return {target.path, DeleteOutcome::Trashed, {}}; }
};
// The two neighbours, each with its own a.png of the same size, and an empty target folder.
struct Neighbours {
    pathtest::Folder folder;
    QString odd, plain, target;
    const QByteArray mine = "the photo that was chosen", other = "a photo of the neighbour!";
    explicit Neighbours(const QString& ending) : odd(folder.path("trip" + ending)), plain(folder.path("trip")), target(folder.path("target")) {}
    bool make() const {
        return folder.valid() && pathtest::makeFolder(odd) && pathtest::makeFolder(plain) && pathtest::makeFolder(target)
            && pathtest::write(odd + "/a.png", mine) && pathtest::write(plain + "/a.png", other);
    }
    static QStringList names(const QString& of) {
        QStringList found;
        std::error_code error;
        for (const auto& entry : fs::directory_iterator(pathtest::raw(of), error)) found << QString::fromStdWString(entry.path().filename().wstring());
        found.sort();
        return found;
    }
    // Nothing was added, removed, renamed or written anywhere.
    bool untouched() const {
        return pathtest::read(odd + "/a.png") == mine && pathtest::read(plain + "/a.png") == other && names(odd) == QStringList{"a.png"}
            && names(plain) == QStringList{"a.png"} && names(target).isEmpty() && names(folder.path()).size() == 3;
    }
};
const char* const kEndings[] = {".", " "};
void endings() {
    QTest::addColumn<QString>("ending");
    for (const char* ending : kEndings) QTest::addRow("'%s'", ending) << QString(ending);
}
#endif
}

class DistinctNamesTests final : public QObject {
    Q_OBJECT
private slots:
    // Plain text, so it runs on every system.
    void verbatimForm_data() {
        QTest::addColumn<QString>("path");
        QTest::addColumn<QString>("expected");
        const QString deep = QString(300, 'n');
        const auto row = [](const char* name, const QString& path, const QString& expected) { QTest::newRow(name) << path << expected; };
        row("ordinary", "C:\\trip\\a.png", "C:\\trip\\a.png");
        row("ordinary with parts to resolve", "C:/trip/../a.png", "C:/trip/../a.png");
        row("dot", "C:\\trip.\\a.png", "\\\\?\\C:\\trip.\\a.png");
        row("space", "C:/trip /a.png", "\\\\?\\C:\\trip \\a.png");
        row("three dots", "C:\\...\\a.png", "\\\\?\\C:\\...\\a.png");
        row("the item itself", "C:\\trip\\a.png.", "\\\\?\\C:\\trip\\a.png.");
        const QString upTo = QString(236, 'n'); // 239 characters with the drive
        row("just short enough", "C:\\" + upTo, "C:\\" + upTo);
        row("long", "C:\\" + upTo + "n", "\\\\?\\C:\\" + upTo + "n");
        row("very long", "C:/x/../" + deep, "\\\\?\\C:\\" + deep);
        row("long on a share", "\\\\nas\\photos\\" + deep, "\\\\?\\UNC\\nas\\photos\\" + deep);
        row("long and relative", deep, deep);
        row("resolved", "C:/x/./y/..//trip./", "\\\\?\\C:\\x\\trip.\\");
        row("never above the drive", "C:\\..\\..\\trip.", "\\\\?\\C:\\trip.");
        row("back to the drive", "C:\\trip.\\..", "\\\\?\\C:\\");
        row("share", "\\\\nas\\photos\\trip.\\a.png", "\\\\?\\UNC\\nas\\photos\\trip.\\a.png");
        row("share with slashes", "//nas/photos/trip ", "\\\\?\\UNC\\nas\\photos\\trip ");
        row("never above the share", "\\\\nas\\photos\\..\\..\\trip.", "\\\\?\\UNC\\nas\\photos\\trip.");
        row("already", "\\\\?\\C:\\trip.\\a.png", "\\\\?\\C:\\trip.\\a.png");
        row("device", "\\\\.\\NUL", "\\\\.\\NUL");
        row("relative", "trip.\\a.png", "trip.\\a.png");
        row("empty", "", "");
    }
    void verbatimForm() {
        QFETCH(QString, path); QFETCH(QString, expected);
        const std::wstring made = detail::verbatimForm(path.toStdWString());
        QCOMPARE(QString::fromStdWString(made), expected);
        QCOMPARE(detail::verbatimForm(made), made);
    }
    void otherSystemsKeepSuchNames() {
#ifdef Q_OS_WIN
        QSKIP("Windows is the system that mixes them up.");
#else
        QVERIFY(!name_guard::ambiguous({QStringLiteral("/photos/trip./a.png"), QStringLiteral("/photos/trip /a.png")}));
        QCOMPARE(detail::systemPath("/photos/trip./a.png"), fs::path("/photos/trip./a.png"));
#endif
    }
#ifdef Q_OS_WIN
    void transfer_data() {
        QTest::addColumn<QString>("ending");
        QTest::addColumn<bool>("move");
        QTest::addColumn<bool>("otherVolume");
        QTest::addColumn<bool>("into");
        for (const char* ending : kEndings) for (const bool move : {false, true}) for (const bool other : {false, true}) for (const bool into : {false, true})
            QTest::addRow("%s %s '%s', %s", move ? "move" : "copy", into ? "into" : "out of", ending, other ? "another drive letter" : "same volume")
                << QString(ending) << move << other << into;
    }
    void transfer() {
        QFETCH(QString, ending); QFETCH(bool, move); QFETCH(bool, otherVolume); QFETCH(bool, into);
        const Neighbours n(ending); QVERIFY(n.make());
        // Another drive letter: a move then copies and removes, as between two drives.
        std::optional<pathtest::Letter> letter;
        if (otherVolume) {
            letter.emplace(n.folder.path());
            if (!letter->valid()) QSKIP("No drive letter is free, so a transfer to another one can't be made.");
        }
        const QString to = (otherVolume ? letter->path() : n.folder.path() + "/") + (into ? "trip" + ending : QString("target"));
        const QString from = into ? n.plain : n.odd;
        const auto mode = move ? CopyMoveService::TransferMode::Move : CopyMoveService::TransferMode::Copy;
        for (const auto policy : {CopyMoveService::CollisionPolicy::RenameBoth, CopyMoveService::CollisionPolicy::Overwrite}) {
            CopyMoveService service;
            QSignalSpy finished(&service, &CopyMoveService::batchFinished), items(&service, &CopyMoveService::itemFinished);
            service.enqueueTransfer({from + "/a.png"}, to, mode, policy);
            QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
            QVERIFY(n.untouched());
            QCOMPARE(items.count(), 1);
            QCOMPARE(items[0][2].toBool(), false);
            QVERIFY2(items[0][3].toString().startsWith("UnsupportedPath: "), qPrintable(items[0][3].toString()));
        }
        CopyMoveService service;
        QSignalSpy ready(&service, &CopyMoveService::transferPlanReady);
        const quint64 id = service.planTransfer({from + "/a.png"}, to, mode, "file");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 10000);
        const QVariantMap plan = ready[0][1].toMap();
        if (!move && !into) { // a confirmed copy out of it: long_paths_tests has the rest
            QCOMPARE(plan["targets"].toList().size(), 1);
            QVERIFY(n.untouched());
            return;
        }
        QCOMPARE(plan["rejected"].toList().value(0).toMap()["reason"].toString(), QString(move && !into ? "copyOnly" : "unsupportedPath"));
        QVERIFY(!service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth));
        QVERIFY(n.untouched());
    }
    // A folder that holds such a folder: what can be copied is, and the rest is reported and stays.
    void folderInsideATransfer() {
        const Neighbours n("."); QVERIFY(n.make());
        const QString album = n.folder.path("album");
        QVERIFY(pathtest::makeFolder(album) && pathtest::makeFolder(album + "/day.") && pathtest::write(album + "/day./a.png", n.mine)
                && pathtest::makeFolder(album + "/day") && pathtest::write(album + "/day/a.png", n.other));
        CopyMoveService service;
        QSignalSpy finished(&service, &CopyMoveService::batchFinished), items(&service, &CopyMoveService::itemFinished);
        service.enqueueTransfer({album}, n.target, CopyMoveService::TransferMode::Copy);
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
        QCOMPARE(Neighbours::names(n.target + "/album"), QStringList{"day"});
        QCOMPARE(pathtest::read(n.target + "/album/day/a.png"), std::optional(n.other));
        QVERIFY(std::any_of(items.begin(), items.end(), [](const auto& item) { return item[3].toString().startsWith("UnsupportedPath: "); }));
        QVERIFY(!items.last()[2].toBool()); // the folder itself: incomplete
    }
    void rename_data() { endings(); }
    void rename() {
        QFETCH(QString, ending);
        const Neighbours n(ending); QVERIFY(n.make());
        MutationService service;
        QSignalSpy ready(&service, &MutationService::renamePlanReady);
        for (const QString& path : {n.odd + "/a.png", n.odd}) {
            QCOMPARE(service.renamePath(path, "b.png")["error"].toString(), name_guard::text());
            QCOMPARE(service.validateTargetName(QFileInfo(path).path(), "b.png", path)["error"].toString(), name_guard::text());
            ready.clear();
            const quint64 id = service.planRename(path, "b.png", "file");
            QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 10000);
            QCOMPARE(ready[0][1].toMap()["error"].toString(), name_guard::text());
            QVERIFY(!service.confirmRename(id));
        }
        QVERIFY(n.untouched());
        // Without the neighbour too, it says why instead of "doesn't exist".
        pathtest::removeTree(n.plain);
        QCOMPARE(service.renamePath(n.odd + "/a.png", "b.png")["error"].toString(), name_guard::text());
    }
    void newFolder_data() { endings(); }
    void newFolder() {
        QFETCH(QString, ending);
        const Neighbours n(ending); QVERIFY(n.make());
        MutationService service;
        const QVariantMap made = service.createFolder(n.odd, "New Folder");
        QCOMPARE(made["success"].toBool(), false);
        QCOMPARE(made["error"].toString(), name_guard::text());
        QVERIFY(!service.createFolder(n.folder.path(), "trip" + ending)["success"].toBool());
        QVERIFY(n.untouched());
    }
    void trash_data() { endings(); }
    void trash() {
        QFETCH(QString, ending);
        const Neighbours n(ending); QVERIFY(n.make());
        int calls = 0;
        FileOperationService service(std::make_unique<CountingTrash>(&calls));
        QSignalSpy ready(&service, &FileOperationService::planReady);
        const quint64 id = service.plan({n.odd + "/a.png", n.odd}, "grid");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 10000);
        const QVariantList rejected = ready[0][1].toMap()["rejected"].toList();
        QCOMPARE(rejected.size(), 2);
        for (const auto& row : rejected) QCOMPARE(row.toMap()["reason"].toString(), QString("unsupportedPath"));
        QVERIFY(!service.confirm(id));
        // Even a plan made in another way never reaches the shell.
        DeletionPlan plan;
        std::error_code error;
        const auto target = snapshotTarget(native(n.odd + "/a.png"), error);
        QVERIFY(target);
        plan.targets.push_back(*target);
        CountingTrash backend(&calls);
        QCOMPARE(int(executeDeletion(plan, backend).at(0).outcome), int(DeleteOutcome::Failed));
        QCOMPARE(calls, 0);
        QVERIFY(n.untouched());
    }
    // The shell may delete a very long path instead of recycling it, so one never gets that far.
    void veryLongPathsDontReachTheTrash() {
        const Neighbours n("."); QVERIFY(n.make());
        QString deep = n.target;
        while (deep.size() < 300) { deep += "/" + QString(40, 'n'); QVERIFY(pathtest::makeFolder(deep)); }
        QVERIFY(pathtest::write(deep + "/a.png", n.mine));
        int calls = 0;
        CountingTrash backend(&calls);
        const DeletionPlan plan = planDeletion({native(deep + "/a.png"), native(deep)});
        QCOMPARE(int(plan.targets.size()), 0);
        QCOMPARE(int(plan.rejected.size()), 2);
        QCOMPARE(int(executeDeletion(plan, backend).size()), 0);
        QCOMPARE(calls, 0);
        QCOMPARE(pathtest::read(deep + "/a.png"), std::optional(n.mine));
        // The decoder can show a photo at such a length. Deleting it is still refused, above.
        QVERIFY(pathtest::write(deep + "/a.png", png(30, 20)));
        QProcess decoder;
        decoder.start(QStringLiteral(GLANCELOT_DECODER_PATH), {deep + "/a.png"});
        QVERIFY(decoder.waitForStarted(10000));
        decoder.closeWriteChannel();
        QVERIFY(decoder.waitForFinished(20000));
        const QJsonObject probe = QJsonDocument::fromJson(decoder.readAllStandardOutput().split('\n').value(0)).object();
        QCOMPARE(probe["phase"].toString(), QString("probe"));
        QCOMPARE(probe["sourceWidth"].toInt(), 30);
    }
    // A short 8.3 name has no such ending itself, but the shell finds the long name behind it.
    void shortNameOfSuchAFolder() {
        const Neighbours n(" "); QVERIFY(n.make());
        const QString odd = n.folder.path("holiday trip "), plain = n.folder.path("holiday trip");
        QVERIFY(pathtest::makeFolder(odd) && pathtest::makeFolder(plain) && pathtest::write(odd + "/a.png", n.mine) && pathtest::write(plain + "/a.png", n.other));
        wchar_t name[MAX_PATH]{};
        QVERIFY(GetShortPathNameW(pathtest::raw(odd).c_str(), name, MAX_PATH));
        const QString last = QDir::fromNativeSeparators(QString::fromWCharArray(name)).section('/', -1);
        if (last.contains(' ')) QSKIP("This volume makes no short names.");
        const QString path = n.folder.path(last) + "/a.png";
        QVERIFY(!name_guard::ambiguous({path}));
        std::error_code error;
        const auto target = snapshotTarget(native(path), error);
        QVERIFY(target && target->identity == snapshotTarget(native(odd + "/a.png"), error)->identity);
        QVERIFY(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
        const auto uninitialize = qScopeGuard([] { CoUninitialize(); });
        IShellItem* item{};
        QVERIFY(SUCCEEDED(SHCreateItemFromParsingName(native(path).c_str(), nullptr, IID_PPV_ARGS(&item))));
        const auto release = qScopeGuard([item] { item->Release(); });
        PWSTR found{};
        QVERIFY(SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &found)));
        qInfo() << "the shell found" << QString::fromWCharArray(found).section('\\', -2);
        CoTaskMemFree(found);
        QVERIFY(!platform_trash::isTarget(item, *target));
    }
    // Windows resolves a path and drops the endings in one go, so such a path is resolved by our own rule.
    void absolutePath_data() {
        QTest::addColumn<QString>("path");
        QTest::addColumn<QString>("expected");
        const QString here = QDir::currentPath(), drive = here.left(2);
        const auto row = [](const QString& path, const QString& expected) { QTest::addRow("%s", qPrintable(path)) << path << expected; };
        row("C:/x/trip./a.png", "C:/x/trip./a.png");
        row("C:/x/./trip./a.png", "C:/x/trip./a.png");
        row("C:/x//trip /a.png", "C:/x/trip /a.png");
        row("C:\\x\\y\\..\\trip.", "C:/x/trip.");
        row("C:/x/trip./../a.png", "C:/x/a.png");
        row("//nas/photos/./trip./a.png", "//nas/photos/trip./a.png");
        row("\\\\?\\C:\\trip.\\a.png", "C:/trip./a.png");
        row("\\\\?\\UNC\\nas\\photos\\trip.", "//nas/photos/trip.");
        row("trip./a.png", here + "/trip./a.png");
        row(drive + "trip./a.png", here + "/trip./a.png");
        row("/trip./a.png", drive + "/trip./a.png");
        row("C:/x/./y/../a.png", "C:/x/a.png"); // Qt's own way, as before
    }
    void absolutePath() {
        QFETCH(QString, path); QFETCH(QString, expected);
        QCOMPARE(name_guard::absolutePath(path), expected);
    }
    // What the shell found is compared with what was checked, right before it is asked to delete.
    void shellItemIsTheTarget() {
        const Neighbours n("."); QVERIFY(n.make());
        QVERIFY(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
        const auto uninitialize = qScopeGuard([] { CoUninitialize(); });
        std::error_code error;
        const auto odd = snapshotTarget(native(n.odd + "/a.png"), error), plain = snapshotTarget(native(n.plain + "/a.png"), error);
        QVERIFY(odd && plain && !(odd->identity == plain->identity));
        IShellItem* item{};
        QVERIFY(SUCCEEDED(SHCreateItemFromParsingName(native(n.odd + "/a.png").c_str(), nullptr, IID_PPV_ARGS(&item))));
        const auto release = qScopeGuard([item] { item->Release(); });
        QVERIFY(!platform_trash::isTarget(item, *odd)); // the shell went to the neighbour
        QVERIFY(platform_trash::isTarget(item, *plain));
        QElapsedTimer timer; timer.start();
        for (int i = 0; i < 100; ++i) (void)platform_trash::isTarget(item, *plain);
        qInfo() << "the check takes" << timer.nsecsElapsed() / 100000 << "microseconds";
    }
    void exportTo_data() { endings(); }
    void exportTo() {
        QFETCH(QString, ending);
        const Neighbours n(ending); QVERIFY(n.make());
        ExportRequest request;
        std::error_code error;
        const auto item = snapshotTarget(native(n.plain + "/a.png"), error);
        QVERIFY(item);
        ExportItem row;
        row.path = item->path; row.kind = item->kind; row.bytes = item->bytes; row.modified = item->modified; row.identity = item->identity;
        request.items = {row};
        request.destination = native(n.odd + "/list.csv");
        QCOMPARE(int(exportSelection(request).status), int(ExportStatus::Failed));
        request.destination = native(n.target + "/list.csv" + ending);
        QCOMPARE(int(exportSelection(request).status), int(ExportStatus::Failed));
        SelectionExportService service;
        QVERIFY(service.folderUrl(n.odd).isEmpty()); // the file dialog would open the neighbour
        QCOMPARE(service.folderUrl(n.plain), QUrl::fromLocalFile(n.plain));
        QSignalSpy prepared(&service, &SelectionExportService::prepared), finished(&service, &SelectionExportService::finished);
        service.prepare({n.plain + "/a.png"});
        QTRY_COMPARE_WITH_TIMEOUT(prepared.count(), 1, 10000);
        QVERIFY(service.start({{"destination", n.odd + "/list.csv"}, {"format", "csv"}}));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
        QCOMPARE(finished[0][1].toMap()["status"].toString(), QString("unsupportedPath"));
        QVERIFY(n.untouched());
    }
    // A sidecar write goes through the journal and then through replaceFileAtomically. Undo and restore act on what the journal
    // recorded, so what it never records can't be undone into the neighbour.
    void sidecarWriteAndUndo_data() { endings(); }
    void sidecarWriteAndUndo() {
        QFETCH(QString, ending);
        const Neighbours n(ending); QVERIFY(n.make());
        QTemporaryDir records;
        int calls = 0;
        CountingTrash backend(&calls);
        journal::Status status;
        const auto journal = journal::OperationJournal::open(records.path(), &status, &backend);
        QVERIFY2(journal, qPrintable(status.detail));
        for (const auto kind : {journal::Kind::SidecarWrite, journal::Kind::Move, journal::Kind::Trash}) {
            journal::OperationHeader header;
            header.kind = kind; header.itemCount = 1;
            auto operation = journal->begin(header, &status);
            QVERIFY(operation);
            journal::ItemIntent intent;
            intent.kind = kind;
            intent.source.path = n.odd + (kind == journal::Kind::SidecarWrite ? "/a.xmp" : "/a.png");
            if (kind == journal::Kind::SidecarWrite) { intent.target = intent.source.path; intent.partialPath = n.odd + "/.~gl0000000b.tmp"; }
            if (kind == journal::Kind::Move) intent.target = n.target + "/a.png";
            QCOMPARE(int(operation->recordIntents({intent}).code), int(journal::Code::Conflict));
        }
        QCOMPARE(int(journal->saveCopy({1}, 0, n.odd + "/copy.xmp").code), int(journal::Code::Conflict));
        QCOMPARE(journal->saveCopy({1}, 0, n.odd + "/copy.xmp").detail, name_guard::text());
        QString error;
        QVERIFY(!copy_safety::replaceFileAtomically(n.plain + "/a.png", n.odd + "/a.png", &error));
        QCOMPARE(error, name_guard::text());
        QVERIFY(!copy_safety::renameNoReplace(n.odd + "/a.png", n.target + "/a.png"));
        QVERIFY(!copy_safety::createNewFolder(n.odd + "/new"));
        QCOMPARE(calls, 0);
        QVERIFY(n.untouched());
    }
    void reading_data() { endings(); }
    void reading() {
        QFETCH(QString, ending);
        const Neighbours n(ending); QVERIFY(n.make());
        const QByteArray mine = png(30, 20), other = png(50, 40);
        const QString photo = n.odd + "/a.png";
        QVERIFY(pathtest::write(photo, mine) && pathtest::write(n.plain + "/a.png", other) && pathtest::write(n.odd + "/only here.png", mine)
                && pathtest::write(n.plain + "/only there.png", other));
        QFile file;
        QVERIFY(detail::openSharedRead(file, photo));
        QCOMPARE(file.readAll(), mine);
        const MetadataRecord record = detail::readMetadata(photo, {"PNG", QSize(30, 20)}, 1);
        QCOMPARE(QSize(record.displayWidth, record.displayHeight), QSize(30, 20));
        QCOMPARE(record.fileSize, qint64(mine.size()));

        QStringList listed;
        const DirectoryListing listing = listDirectory(native(n.odd), {}, true);
        for (const auto& entry : listing.entries) listed << QString::fromStdWString(entry.path.wstring());
        const QStringList expected{QDir::toNativeSeparators(photo), QDir::toNativeSeparators(n.odd + "/only here.png")};
        QCOMPARE(listed, expected);
        Navigator navigator;
        std::error_code error;
        QVERIFY2(navigator.open(native(photo), error), error.message().c_str());
        listed.clear();
        for (const auto& path : navigator.snapshot().files) listed << QString::fromStdWString(path.wstring());
        QCOMPARE(listed, expected);
        QVERIFY(navigator.openDirectory(native(n.odd), error));
        QCOMPARE(navigator.snapshot().directory.wstring(), native(n.odd).wstring());

        QProcess decoder;
        decoder.start(QStringLiteral(GLANCELOT_DECODER_PATH), {"--thumbnail-server"});
        QVERIFY(decoder.waitForStarted(10000));
        decoder.write(QJsonDocument(QJsonObject{{"id", 1}, {"path", photo}, {"edge", 256}}).toJson(QJsonDocument::Compact) + '\n');
        decoder.closeWriteChannel();
        QVERIFY(decoder.waitForFinished(20000));
        const QJsonObject reply = QJsonDocument::fromJson(decoder.readAllStandardOutput().split('\n').value(0)).object();
        QCOMPARE(reply["phase"].toString(), QString("thumb"));
        QCOMPARE(QSize(reply["width"].toInt(), reply["height"].toInt()), QSize(30, 20));

        // Full detail: the first reply has the photo's size. Without the memory for the pixels it then stops.
        QProcess photoDecoder;
        photoDecoder.start(QStringLiteral(GLANCELOT_DECODER_PATH), {photo});
        QVERIFY(photoDecoder.waitForStarted(10000));
        photoDecoder.closeWriteChannel();
        QVERIFY(photoDecoder.waitForFinished(20000));
        const QJsonObject probe = QJsonDocument::fromJson(photoDecoder.readAllStandardOutput().split('\n').value(0)).object();
        QCOMPARE(probe["phase"].toString(), QString("probe"));
        QCOMPARE(QSize(probe["sourceWidth"].toInt(), probe["sourceHeight"].toInt()), QSize(30, 20));
    }
    // A RAW file is read by its own path, not through the image readers.
    void rawPreview() {
        const Neighbours n("."); QVERIFY(n.make());
        QVERIFY(pathtest::write(n.odd + "/b.dng", "short") && pathtest::write(n.plain + "/b.dng", QByteArray(4096, 'x')));
        const auto result = RawPreviewExtractor::extractPreview(n.odd + "/b.dng");
        QVERIFY(!result.success);
        QCOMPARE(result.error, QString("RAW file is too small or truncated.")); // its own five bytes
    }
#endif
};

QTEST_GUILESS_MAIN(DistinctNamesTests)
#include "distinct_names_tests.moc"
