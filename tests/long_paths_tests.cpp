// LONG-PATHS: photos at paths far beyond the 260 characters of an ordinary Windows call open, list and copy like any other, and so
// do photos in a folder whose name ends in a dot or a space. The commands that change files refuse them, each with its reason. The
// form Windows needs for such a path (\\?\) never shows up in what the viewer keeps or shows.
#include <QtTest>
#include "glancelot/animation_controller.hpp"
#include "glancelot/copy_move_service.hpp"
#include "glancelot/directory_listing.hpp"
#include "glancelot/file_operation_service.hpp"
#include "glancelot/file_operations.hpp"
#include "glancelot/folder_tree_model.hpp"
#include "glancelot/mutation_service.hpp"
#include "glancelot/navigation.hpp"
#include "glancelot/raw_preview.hpp"
#include "glancelot/selection_export.hpp"
#include "glancelot/settings_file.hpp"
#include "glancelot/viewer_controller.hpp"
#include "asset_group_internal.hpp"
#include "copy_safety.hpp"
#include "directory_scan.hpp"
#include "fs_monitor.hpp"
#include "metadata_keys.hpp"
#include "metadata_payload.hpp"
#include "numbered_name.hpp"
#include "selection_export_service.hpp"
#include "shared_file_read.hpp"
#include "../src/core/read_target.hpp"
#include "system_path_test_support.hpp"
#include <QBuffer>
#include <QGuiApplication>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

using namespace glancelot;
namespace fs = std::filesystem;

namespace {
#ifdef Q_OS_WIN
fs::path native(const QString& path) { return QDir::toNativeSeparators(path).toStdWString(); }
QString shown(const fs::path& path) { return QDir::fromNativeSeparators(QString::fromStdWString(path.wstring())); }
QByteArray png(int width, int height) {
    QImage image(width, height, QImage::Format_RGB32);
    image.fill(Qt::red);
    QByteArray data;
    QBuffer buffer(&data);
    return buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "PNG") ? data : QByteArray();
}
// Two frames of one pixel.
QByteArray gif() {
    const QByteArray frame = QByteArray::fromHex("21f904000a0000002c0000000001000100000202440100");
    return QByteArray::fromHex("47494638396101000100800000000000ffffff") + frame + frame + QByteArray::fromHex("3b");
}
// Folders inside `path` until it has exactly `length` characters. Empty if one couldn't be made.
QString deepen(QString path, int length) {
    while (path.size() < length) {
        int part = std::min<int>(100, length - int(path.size()) - 1);
        if (length - int(path.size()) - 1 - part == 1) --part; // or no room is left for the last separator and a name
        path += '/' + QString(part, 'n');
        if (part < 1 || !pathtest::makeFolder(path)) return {};
    }
    return path.size() == length ? path : QString();
}
// A name that makes the path in `folder` exactly `length` characters long.
QString named(const QString& folder, int length, const QString& suffix = ".png") {
    return folder + '/' + QString(length - int(folder.size()) - 1 - int(suffix.size()), 'p') + suffix;
}
struct CountingTrash final : TrashBackend {
    int* calls;
    explicit CountingTrash(int* count) : calls(count) {}
    DeleteResult moveToTrash(const MutationTarget& target) override { ++*calls; return {target.path, DeleteOutcome::Trashed, {}}; }
};
QVariantMap transferPlan(CopyMoveService& service, const QStringList& from, const QString& to, CopyMoveService::TransferMode mode, quint64* id = nullptr) {
    QSignalSpy ready(&service, &CopyMoveService::transferPlanReady);
    const quint64 planned = service.planTransfer(from, to, mode, "file");
    if (id) *id = planned;
    return QTest::qWaitFor([&] { return ready.count() == 1; }, 10000) ? ready[0][1].toMap() : QVariantMap();
}
QString reasonOf(const QVariantMap& plan) { return plan["rejected"].toList().value(0).toMap()["reason"].toString(); }
#endif
enum Change { Rewritten, RewrittenLate, Swapped, EditedLate }; // what happens to a confirmed photo
}

class LongPathsTests final : public QObject {
    Q_OBJECT
private slots:
#ifdef Q_OS_WIN
    // The limits of the different calls lie at 248, 258 and 260 characters, so the folder and the file vary on their own.
    void reading_data() {
        QTest::addColumn<int>("folderLength");
        QTest::addColumn<int>("fileLength");
        QTest::newRow("short folder, 239") << 200 << 239;
        QTest::newRow("short folder, 240") << 200 << 240;
        QTest::newRow("short folder, 259") << 200 << 259;
        QTest::newRow("short folder, 260") << 200 << 260;
        QTest::newRow("short folder, 300") << 200 << 300;
        for (const int folder : {239, 240, 247, 248, 257, 258, 259, 260, 300, 1000, 32000}) QTest::addRow("folder %d", folder) << folder << folder + 20;
    }
    void reading() {
        QFETCH(int, folderLength); QFETCH(int, fileLength);
        pathtest::Folder root; QVERIFY(root.valid());
        const QString folder = deepen(root.path(), folderLength), photo = named(folder, fileLength);
        QVERIFY(!folder.isEmpty() && pathtest::makeFolder(folder + "/sub"));
        QCOMPARE(photo.size(), fileLength);
        QVERIFY(pathtest::write(photo, png(30, 20)));

        const DirectoryListing listing = listDirectory(native(folder), {}, true);
        QVERIFY(listing.accessible);
        QStringList listed;
        for (const auto& entry : listing.entries) listed << shown(entry.path);
        QCOMPARE(QSet<QString>(listed.begin(), listed.end()), (QSet<QString>{photo, folder + "/sub"}));
        Navigator navigator;
        std::error_code error;
        QVERIFY2(navigator.open(native(photo), error), error.message().c_str());
        QCOMPARE(navigator.snapshot().files.size(), std::size_t(1));
        QVERIFY(navigator.snapshot().files[0].native() == native(photo).native()); // in the ordinary form, also inside
        QVERIFY(navigator.snapshot().directory.native() == native(folder).native());
        const auto children = childFolders(native(folder));
        QVERIFY(children.accessible);

        const fs_watch::Snapshot snapshot = fs_watch::snapshot(folder);
        QVERIFY(snapshot.complete);
        QCOMPARE(snapshot.entries.size(), 2);
        QCOMPARE(snapshot.entries.value(fs_watch::key(photo)).path, photo);

        const MetadataRecord record = detail::readMetadata(photo, {"PNG", QSize(30, 20)}, 1);
        QVERIFY(record.valid);
        QCOMPARE(QSize(record.displayWidth, record.displayHeight), QSize(30, 20));
        QCOMPARE(record.fileName, photo.mid(folder.size() + 1));
        QCOMPARE(record.fileSize, qint64(png(30, 20).size()));
        QFile file;
        QVERIFY(detail::openSharedRead(file, photo));
        QCOMPARE(file.readAll(), png(30, 20));
        const auto target = detail::readTarget(native(photo), error);
        QVERIFY(target);
        QCOMPARE(shown(target->path), photo);
    }
    // The whole way through the viewer: its decoder reads the photo, checks that it didn't change, and hands over the pixels.
    void opening_data() {
        QTest::addColumn<QString>("name");   // of a folder that needs more than a short path
        QTest::addColumn<int>("length");     // of the photo's folder; 0 for that folder itself
        QTest::addColumn<bool>("neighbour"); // the folder without the ending is there, with another photo
        QTest::newRow("300") << QString("trip") << 300 << false;
        QTest::newRow("1000") << QString("trip") << 1000 << false;
        QTest::newRow("dot") << QString("trip.") << 0 << false;
        QTest::newRow("dot, neighbour") << QString("trip.") << 0 << true;
        QTest::newRow("space") << QString("trip ") << 0 << false;
        QTest::newRow("space, neighbour") << QString("trip ") << 0 << true;
        QTest::newRow("dot, 300") << QString("trip.") << 300 << true;
    }
    void opening() {
        QFETCH(QString, name); QFETCH(int, length); QFETCH(bool, neighbour);
        pathtest::Folder root; QVERIFY(root.valid() && pathtest::makeFolder(root.path(name)));
        const QString folder = length ? deepen(root.path(name), length) : root.path(name), photo = folder + "/a.png", moving = folder + "/b.gif";
        QVERIFY(!folder.isEmpty() && pathtest::write(photo, png(30, 20)) && pathtest::write(moving, gif()));
        if (neighbour) QVERIFY(pathtest::makeFolder(root.path("trip")) && pathtest::write(root.path("trip/a.png"), png(50, 40)));

        ViewerController viewer;
        viewer.open(photo);
        QTRY_VERIFY2_WITH_TIMEOUT(viewer.imageReady() && viewer.imageFinal(), qPrintable(viewer.status()), 20000);
        QCOMPARE(QSize(viewer.imageWidth(), viewer.imageHeight()), QSize(30, 20));
        QCOMPARE(viewer.filePath(), photo);
        QCOMPARE(viewer.directory(), folder);
        QVERIFY(!viewer.status().contains("\\\\?\\"));

        QProcess thumbnails;
        thumbnails.start(QStringLiteral(GLANCELOT_DECODER_PATH), {"--thumbnail-server"});
        QVERIFY(thumbnails.waitForStarted(10000));
        thumbnails.write(QJsonDocument(QJsonObject{{"id", 1}, {"path", photo}, {"edge", 256}}).toJson(QJsonDocument::Compact) + '\n');
        thumbnails.closeWriteChannel();
        QVERIFY(thumbnails.waitForFinished(20000));
        const QJsonObject reply = QJsonDocument::fromJson(thumbnails.readAllStandardOutput().split('\n').value(0)).object();
        QVERIFY2(reply["phase"] == "thumb", qPrintable(reply["error"].toString()));
        QCOMPARE(QSize(reply["width"].toInt(), reply["height"].toInt()), QSize(30, 20));
        QVERIFY(detail::readMetadata(photo, {}, 1).valid);
        QVERIFY(pathtest::write(folder + "/c.dng", "short"));
        QCOMPARE(RawPreviewExtractor::extractPreview(folder + "/c.dng").error, QString("RAW file is too small or truncated."));
        AnimationController animation;
        QSignalSpy loaded(&animation, &AnimationController::loaded);
        animation.load(moving);
        QTRY_VERIFY_WITH_TIMEOUT(loaded.count() > 0, 10000);
        QCOMPARE(animation.frameCount(), 2);
    }
    // Windows gives a program its arguments in at most 32,767 characters, so here the decoder can't even start.
    void openingTheLongestPath() {
        pathtest::Folder root; QVERIFY(root.valid());
        const QString folder = deepen(root.path(), 32690), photo = folder + "/a.png";
        QVERIFY(!folder.isEmpty() && pathtest::write(photo, png(30, 20)));
        ViewerController viewer;
        viewer.open(photo);
        QTRY_VERIFY2_WITH_TIMEOUT(viewer.status().startsWith("The path of this photo is too long."), qPrintable(viewer.status().left(200)), 20000);
        // The reason stays. It gave way to "timed out" when the decoder's deadline of 15 seconds had passed.
        QVERIFY2(!QTest::qWaitFor([&] { return !viewer.status().startsWith("The path of this photo is too long."); }, 17000), qPrintable(viewer.status().left(200))); // sleep-ok: nothing may change the text
    }
    // Beside the folder without the ending: what each reader reports is the chosen folder's own content.
    void ownContent_data() {
        QTest::addColumn<QString>("name");
        QTest::newRow("dot") << QString("trip.");
        QTest::newRow("space") << QString("trip ");
        QTest::newRow("only a file in it") << QString("other");
    }
    void ownContent() {
        QFETCH(QString, name);
        pathtest::Folder root; QVERIFY(root.valid());
        const QString folder = root.path(name), other = root.path("trip"), odd = name.endsWith(' ') ? "a.png " : "a.png.";
        QVERIFY(pathtest::makeFolder(folder) && pathtest::makeFolder(other));
        // In the chosen folder a file has a neighbour as well.
        QVERIFY(pathtest::write(folder + "/a.png", "1") && pathtest::write(folder + "/" + odd, "22") && pathtest::write(folder + "/b.cr3", "3") && pathtest::write(folder + "/b.xmp", "4"));
        QVERIFY(pathtest::write(other + "/b.cr3", "55555") && pathtest::write(other + "/b.jpg", "6") && pathtest::write(other + "/only.png", "7"));
        const QStringList own{"a.png", odd, "b.cr3", "b.xmp"};

        QStringList found;
        const auto scan = directory_scan::enumerate(native(folder), true, {}, 100, [&](DirectoryEntry&& entry) { found << shown(entry.path); return true; });
        QVERIFY(scan.accessible);
        found.sort();
        QStringList expected;
        for (const QString& file : own) expected << folder + "/" + file;
        expected.sort();
        QCOMPARE(found, expected);

        const auto names = assets::detail::NameSet::read(native(folder));
        QVERIFY(names.listed() && names.contains("b.xmp") && !names.contains("b.jpg"));
        const auto asset = assets::expand({native(folder + "/b.cr3")}, assets::Scope::Asset, assets::Operation::Copy, nullptr);
        QStringList members;
        for (const auto& planned : asset.included) members << shown(planned.member.path);
        QCOMPARE(members, QStringList({folder + "/b.cr3", folder + "/b.xmp"}));

        const auto snapshot = fs_watch::snapshot(folder);
        QVERIFY(snapshot.complete);
        QCOMPARE(snapshot.entries.size(), own.size());
        QVERIFY(snapshot.revision.object != fs_watch::snapshot(other).revision.object);
        for (const QString& file : own) {
            const auto entry = snapshot.entries.value(fs_watch::key(folder + "/" + file));
            QCOMPARE(entry.path, folder + "/" + file);
            QCOMPARE(entry.revision.size, std::uint64_t(pathtest::read(folder + "/" + file)->size()));
        }
    }
    // A photo that is gone isn't replaced by a neighbour: QFile, the second way to open one, would do that.
    void openingAMissingPhoto_data() {
        QTest::addColumn<QString>("ending");
        QTest::newRow("dot") << QString(".");
        QTest::newRow("space") << QString(" ");
    }
    void openingAMissingPhoto() {
        QFETCH(QString, ending);
        pathtest::Folder root; QVERIFY(root.valid());
        const QString photo = root.path("a.png") + ending;
        QVERIFY(pathtest::write(root.path("a.png"), "the neighbour"));
        QFile file;
        QVERIFY(!detail::openSharedRead(file, photo));
        QVERIFY(!detail::fileStamp(photo).file);
        QVERIFY(pathtest::write(photo, "itself"));
        QVERIFY(detail::openSharedRead(file, photo));
        QCOMPARE(file.readAll(), QByteArray("itself"));
    }
    // Qt has no way to watch these folders. They are looked at every two seconds, and that isn't reported as a fault.
    void watching_data() {
        QTest::addColumn<QString>("name");
        QTest::addColumn<int>("length");
        QTest::newRow("300") << QString("trip") << 300;
        QTest::newRow("a long photo in a short folder") << QString("trip") << 200;
        QTest::newRow("dot") << QString("trip.") << 0;
    }
    void watching() {
        QFETCH(QString, name); QFETCH(int, length);
        pathtest::Folder root; QVERIFY(root.valid() && pathtest::makeFolder(root.path(name)));
        const QString folder = length ? deepen(root.path(name), length) : root.path(name), photo = named(folder, int(folder.size()) + 100);
        QVERIFY(!folder.isEmpty() && pathtest::write(photo, "one"));
        QList<fs_watch::Observation> seen;
        fs_watch::Monitor monitor(this, [&](fs_watch::Observation value) { seen.append(std::move(value)); });
        monitor.setScope(folder, photo);
        QTRY_VERIFY_WITH_TIMEOUT(!seen.isEmpty(), 10000);
        QVERIFY(seen.last().coverage);
        QCOMPARE(seen.last().directory, folder);
        QCOMPARE(seen.last().after->entries.value(fs_watch::key(photo)).path, photo);
        QVERIFY(pathtest::write(folder + "/new.png", "two"));
        QTRY_VERIFY_WITH_TIMEOUT(seen.last().after->entries.size() == 2, 10000);
        QVERIFY(seen.last().after->entries.contains(fs_watch::key(folder + "/new.png")));
        QVERIFY(seen.last().coverage);
    }
    // A saved place in such a folder is found again, by its photo or else by its folder.
    void goingBack_data() {
        QTest::addColumn<QString>("name");
        QTest::addColumn<int>("length");
        QTest::addColumn<bool>("gone"); // the saved photo
        for (const bool gone : {false, true}) {
            QTest::addRow("300%s", gone ? ", photo gone" : "") << QString("trip") << 300 << gone;
            QTest::addRow("dot%s", gone ? ", photo gone" : "") << QString("trip.") << 0 << gone;
        }
    }
    void goingBack() {
        QFETCH(QString, name); QFETCH(int, length); QFETCH(bool, gone);
        pathtest::Folder root; QVERIFY(root.valid() && pathtest::makeFolder(root.path(name)));
        const QString folder = length ? deepen(root.path(name), length) : root.path(name), saved = folder + "/b.png";
        QVERIFY(!folder.isEmpty() && pathtest::write(folder + "/a.png", png(30, 20)) && pathtest::write(root.path("c.png"), png(30, 20)));
        if (!gone) QVERIFY(pathtest::write(saved, png(30, 20)));
        QVERIFY(updateSettings([&](QJsonObject& s) { s["windows"] = QJsonObject{{"9", QJsonObject{{"folder", folder}, {"image", saved}}}}; }).ok());
        ViewerController viewer;
        viewer.setWindowSlot(9);
        viewer.restoreWindow();
        QTRY_VERIFY2_WITH_TIMEOUT(viewer.imageReady() && viewer.filePath() == (gone ? folder + "/a.png" : saved), qPrintable(viewer.status().left(200)), 20000);
        // The same for a tab that is chosen again.
        QVERIFY(viewer.newTab());
        viewer.open(root.path("c.png"));
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady() && viewer.filePath() == root.path("c.png"), 20000);
        QVERIFY(viewer.activateTab(0));
        QTRY_VERIFY2_WITH_TIMEOUT(viewer.imageReady() && viewer.filePath() == (gone ? folder + "/a.png" : saved), qPrintable(viewer.filePath().right(60)), 20000);
    }
    // The current folder shows in the tree even if its parent has too many folders to list them all.
    void treeRowOfAnUnlistedFolder() {
        pathtest::Folder root; QVERIFY(root.valid());
        const QString parent = deepen(root.path(), 280), current = parent + "/hidden";
        QVERIFY(!parent.isEmpty() && pathtest::makeFolder(current));
        FolderTreeModel tree;
        tree.setLister([](const fs::path& folder, std::stop_token) { FolderListing found; found.folders = {folder / "another"}; found.truncated = true; return found; });
        NavigationSnapshot place;
        place.root = native(parent); place.directory = native(current);
        tree.sync(place);
        QTRY_COMPARE_WITH_TIMEOUT(tree.count(), 3, 10000);
        QCOMPARE(QDir::fromNativeSeparators(tree.rowInfo(2)["path"].toString()), current);
    }
    void companionsAndTakenNames() {
        pathtest::Folder root; QVERIFY(root.valid());
        const QString folder = deepen(root.path(), 300);
        QVERIFY(!folder.isEmpty() && pathtest::write(folder + "/b.cr3", "3") && pathtest::write(folder + "/b.xmp", "4"));
        const auto asset = assets::expand({native(folder + "/b.cr3")}, assets::Scope::Asset, assets::Operation::Copy, nullptr);
        QStringList members;
        for (const auto& planned : asset.included) members << shown(planned.member.path);
        QCOMPARE(members, QStringList({folder + "/b.cr3", folder + "/b.xmp"}));
        QVERIFY(assets::detail::activeLookupBackend().snapshot(native(folder + "/b.xmp"))); // how a companion from a listing is checked again
        QVERIFY(assets::detail::occupiedOnDisk(folder + "/b.xmp"));
        QVERIFY(!assets::detail::occupiedOnDisk(folder + "/c.xmp"));
    }
    void exportingAList() {
        pathtest::Folder root; QVERIFY(root.valid());
        const QString folder = deepen(root.path(), 230), photo = folder + '/' + QString(60, 'p') + ".png";
        QVERIFY(!folder.isEmpty() && pathtest::write(photo, "mine"));
        SelectionExportService service;
        QSignalSpy prepared(&service, &SelectionExportService::prepared), finished(&service, &SelectionExportService::finished);
        service.prepare({photo});
        QTRY_COMPARE_WITH_TIMEOUT(prepared.count(), 1, 10000);
        QCOMPARE(prepared[0][1].toMap()["files"].toInt(), 1);
        QVERIFY(service.start({{"destination", root.path("list.csv")}, {"format", "paths"}}));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
        QCOMPARE(finished[0][1].toMap()["status"].toString(), QString("written"));
        QCOMPARE(finished[0][1].toMap()["written"].toInt(), 1);
        // The photo itself, chosen as the place for the list by a shorter way.
        const pathtest::Letter letter(folder);
        if (!letter.valid()) QSKIP("No drive letter is free.");
        QTRY_VERIFY_WITH_TIMEOUT(!service.busy(), 10000);
        QVERIFY(service.start({{"destination", letter.path(QString(60, 'p') + ".png")}, {"format", "paths"}}));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 2, 10000);
        QCOMPARE(finished[1][1].toMap()["status"].toString(), QString("destinationIsItem"));
        QCOMPARE(pathtest::read(photo), std::optional<QByteArray>("mine"));
    }
    // A sort by what is in the photos reads each one and checks that it is still the one that was listed. One whose content went to
    // the cloud meanwhile isn't read, because that would fetch it.
    void sortingByContent_data() {
        QTest::addColumn<QString>("name");
        QTest::addColumn<int>("length");
        QTest::addColumn<bool>("neighbour");
        QTest::newRow("300") << QString("trip") << 300 << false;
        QTest::newRow("dot") << QString("trip.") << 0 << false;
        QTest::newRow("dot, neighbour") << QString("trip.") << 0 << true;
    }
    void sortingByContent() {
        QFETCH(QString, name); QFETCH(int, length); QFETCH(bool, neighbour);
        pathtest::Folder root; QVERIFY(root.valid() && pathtest::makeFolder(root.path(name)));
        const QString folder = length ? deepen(root.path(name), length) : root.path(name);
        const QStringList names{"a.png", "b.png", "c.png"};
        FILETIME hourAgo{};
        GetSystemTimeAsFileTime(&hourAgo);
        hourAgo.dwHighDateTime -= 8; // about
        for (int i = 0; i < 3; ++i) {
            const QString photo = folder + '/' + names[i];
            QVERIFY(!folder.isEmpty() && pathtest::write(photo, png(30 - 10 * i, 10)));
            QVERIFY(pathtest::changedAt(photo, &hourAgo) && pathtest::read(photo)); // now the folder's own copy of the time is right too
            if (neighbour) QVERIFY(pathtest::makeFolder(root.path("trip")) && pathtest::write(root.path("trip/") + names[i], "a neighbour, not a photo"));
        }
        std::atomic<int> reads = 0;
        installSortKeyReader();
        const auto clean = qScopeGuard([] { setDefaultSortKeyReader({}); detail::setMetaReadSeam({}); detail::forgetSortKeys(); });
        bool partial = true;
        QStringList sorted;
        for (const auto& file : sortedImageFiles(native(folder), SortSpec{SortKey::Dimensions}, {}, nullptr, &partial)) sorted << shown(file.filename());
        QCOMPARE(sorted, (QStringList{"c.png", "b.png", "a.png"}));
        QVERIFY(!partial);

        const QString photo = folder + "/d.png";
        QVERIFY(pathtest::write(photo, png(40, 10)));
        const auto listed = fs_watch::probe(native(photo));
        QVERIFY(SetFileAttributesW(pathtest::raw(photo).c_str(), FILE_ATTRIBUTE_OFFLINE));
        detail::MetaReadSeam seam;
        seam.beforeRead = [&](const QString&) { ++reads; };
        detail::setMetaReadSeam(seam);
        detail::forgetSortKeys();
        std::vector<FileMeta> meta(1);
        meta[0].modified = std::int64_t(listed.modified);
        meta[0].size = listed.size;
        meta[0].known = true;
        readSortKeys({native(photo)}, meta, {});
        QCOMPARE(reads.load(), 0);
        QVERIFY(!meta[0].dimensionsKnown);
    }
    // Copying out of such a folder gives the very file, and nothing else in there changes.
    void copyingOut_data() {
        QTest::addColumn<QString>("name");
        QTest::addColumn<int>("length");
        QTest::addColumn<bool>("neighbour");
        QTest::newRow("300") << QString("trip") << 300 << false;
        QTest::newRow("dot") << QString("trip.") << 0 << false;
        QTest::newRow("dot, neighbour") << QString("trip.") << 0 << true;
        QTest::newRow("space, neighbour") << QString("trip ") << 0 << true;
    }
    void copyingOut() {
        QFETCH(QString, name); QFETCH(int, length); QFETCH(bool, neighbour);
        pathtest::Folder root; QVERIFY(root.valid() && pathtest::makeFolder(root.path(name)) && pathtest::makeFolder(root.path("target")));
        const QString folder = length ? deepen(root.path(name), length) : root.path(name), photo = folder + "/a.png";
        QVERIFY(!folder.isEmpty() && pathtest::write(photo, "the photo that was chosen"));
        if (neighbour) QVERIFY(pathtest::makeFolder(root.path("trip")) && pathtest::write(root.path("trip/a.png"), "a photo of the neighbour!"));
        const auto before = fs_watch::probe(native(photo));
        CopyMoveService service;
        QSignalSpy finished(&service, &CopyMoveService::batchFinished), items(&service, &CopyMoveService::itemFinished);
        for (const QString& result : {QString("a.png"), QString("a (2).png")}) { // the second time the name is taken
            quint64 id = 0;
            const QVariantMap plan = transferPlan(service, {photo}, root.path("target"), CopyMoveService::TransferMode::Copy, &id);
            QCOMPARE(plan["targets"].toList().size(), 1);
            QCOMPARE(plan["rejected"].toList().size(), 0);
            finished.clear(); items.clear();
            QVERIFY(service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth));
            QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
            QVERIFY2(items.value(0).value(2).toBool(), qPrintable(items.value(0).value(3).toString()));
            QCOMPARE(items[0][0].toString(), photo);
            QCOMPARE(pathtest::read(root.path("target/" + result)), std::optional<QByteArray>("the photo that was chosen"));
            QCOMPARE(fs_watch::probe(native(root.path("target/" + result))).modified / 10000, before.modified / 10000); // to the millisecond, as Qt sets it
        }
        QVERIFY(fs_watch::probe(native(photo)) == before);
        if (neighbour) QCOMPARE(pathtest::read(root.path("trip/a.png")), std::optional<QByteArray>("a photo of the neighbour!"));
    }
    // Qt takes the neighbour's folder "a.png" for the photo "a.png".
    void copyingOutBesideAFolderOfThatName() {
        pathtest::Folder root;
        const QString photo = root.path("trip./a.png");
        QVERIFY(root.valid() && pathtest::makeFolder(root.path("trip.")) && pathtest::makeFolder(root.path("trip")) && pathtest::makeFolder(root.path("trip/a.png"))
                && pathtest::makeFolder(root.path("target")) && pathtest::write(photo, "mine") && pathtest::write(root.path("trip/a.png/other.png"), "other"));
        CopyMoveService service;
        QSignalSpy finished(&service, &CopyMoveService::batchFinished);
        quint64 id = 0;
        QCOMPARE(transferPlan(service, {photo}, root.path("target"), CopyMoveService::TransferMode::Copy, &id)["targets"].toList().size(), 1);
        QVERIFY(service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
        QCOMPARE(pathtest::read(root.path("target/a.png")), std::optional<QByteArray>("mine"));
    }
    // Only single files come out: no folder, no link, and nothing whose own name has such an ending.
    void copyingOutWhatIsRefused() {
        pathtest::Folder root; QVERIFY(root.valid() && pathtest::makeFolder(root.path("target")) && pathtest::makeFolder(root.path("trip.")));
        const QString folder = root.path("trip./day"), odd = root.path("a.png."), oddInside = root.path("trip./a.png."), link = root.path("trip./link.png");
        QVERIFY(pathtest::makeFolder(folder) && pathtest::write(odd, "1") && pathtest::write(oddInside, "2"));
        QStringList refused{folder, odd, oddInside};
        // Without the right to make links there is none to try.
        if (CreateSymbolicLinkW(pathtest::raw(link).c_str(), pathtest::raw(odd).c_str(), SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE)) refused << link;
        else qInfo("No link was tried.");
        for (const QString& path : refused) {
            CopyMoveService service;
            const QVariantMap plan = transferPlan(service, {path}, root.path("target"), CopyMoveService::TransferMode::Copy);
            QVERIFY2(reasonOf(plan) == "unsupportedPath" && plan["targets"].toList().isEmpty(), qPrintable(path));
        }
    }
    // The administrative share of this PC stands for a server. Qt reads such a path differently on a share.
    void copyingOutOfAShare_data() {
        QTest::addColumn<bool>("neighbour");
        QTest::newRow("alone") << false;
        QTest::newRow("neighbour") << true;
    }
    void copyingOutOfAShare() {
        QFETCH(bool, neighbour);
        pathtest::Folder root; QVERIFY(root.valid());
        const QString share = "//localhost/" + root.path().left(1) + "$" + root.path().mid(2);
        if (GetFileAttributesW(native(share).c_str()) == INVALID_FILE_ATTRIBUTES) QSKIP("This account can't reach the PC's own administrative share.");
        QVERIFY(pathtest::makeFolder(root.path("trip.")) && pathtest::makeFolder(root.path("target")) && pathtest::write(root.path("trip./a.png"), "mine"));
        if (neighbour) QVERIFY(pathtest::makeFolder(root.path("trip")) && pathtest::write(root.path("trip/a.png"), "not!"));
        CopyMoveService service;
        QSignalSpy finished(&service, &CopyMoveService::batchFinished), items(&service, &CopyMoveService::itemFinished);
        quint64 id = 0;
        QCOMPARE(transferPlan(service, {share + "/trip./a.png"}, root.path("target"), CopyMoveService::TransferMode::Copy, &id)["targets"].toList().size(), 1);
        QVERIFY(service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
        QVERIFY2(items.value(0).value(2).toBool(), qPrintable(items.value(0).value(3).toString()));
        QCOMPARE(pathtest::read(root.path("target/a.png")), std::optional<QByteArray>("mine"));
    }
    void copyingOutALockedFile() {
        pathtest::Folder root;
        const QString photo = root.path("trip./a.png");
        QVERIFY(root.valid() && pathtest::makeFolder(root.path("trip.")) && pathtest::makeFolder(root.path("target")) && pathtest::write(photo, "one"));
        CopyMoveService service;
        QSignalSpy finished(&service, &CopyMoveService::batchFinished), items(&service, &CopyMoveService::itemFinished);
        quint64 id = 0;
        QCOMPARE(transferPlan(service, {photo}, root.path("target"), CopyMoveService::TransferMode::Copy, &id)["targets"].toList().size(), 1);
        const HANDLE lock = CreateFileW(pathtest::raw(photo).c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        const auto release = qScopeGuard([&] { CloseHandle(lock); });
        QVERIFY(lock != INVALID_HANDLE_VALUE);
        QVERIFY(service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
        QCOMPARE(items.value(0).value(3).toString(), QString("Cannot open source file."));
        QVERIFY(!pathtest::exists(root.path("target/a.png")));
    }
    // What changes between the confirmation and the copy is reported, and nothing is written.
    void copyingOutAChangedFile_data() {
        QTest::addColumn<int>("what");
        QTest::newRow("before it starts") << int(Rewritten);
        QTest::newRow("before it is opened") << int(RewrittenLate);
        QTest::newRow("another file of the same size and time, before it is opened") << int(Swapped);
        QTest::newRow("after the first look, with the same size and time") << int(EditedLate);
    }
    void copyingOutAChangedFile() {
        QFETCH(int, what);
        pathtest::Folder root;
        const QString photo = root.path("trip./a.png");
        QVERIFY(root.valid() && pathtest::makeFolder(root.path("trip.")) && pathtest::makeFolder(root.path("target")) && pathtest::write(photo, "one"));
        CopyMoveService service;
        QSignalSpy finished(&service, &CopyMoveService::batchFinished), items(&service, &CopyMoveService::itemFinished);
        quint64 id = 0;
        QCOMPARE(transferPlan(service, {photo}, root.path("target"), CopyMoveService::TransferMode::Copy, &id)["targets"].toList().size(), 1);
        const auto time = pathtest::changedAt(photo);
        QVERIFY(time);
        std::atomic<bool> done = false;
        const auto change = [&] {
            if (what == Swapped && !MoveFileExW(pathtest::raw(photo).c_str(), pathtest::raw(root.path("was.png")).c_str(), 0)) return;
            const bool sameLooks = what == Swapped || what == EditedLate;
            done = pathtest::write(photo, sameLooks ? "two" : "another one") && (!sameLooks || pathtest::changedAt(photo, &*time));
        };
        if (what != Rewritten) copy_safety::setFaultHookForTesting([&](copy_safety::FaultPoint point, const QString& path, qint64) {
            // After the check at the start of the item: the file's state is read first, then its folder's.
            if (!done && point == copy_safety::FaultPoint::ReadState && path == (what == EditedLate ? root.path("trip.") : photo)) change();
            return false;
        });
        else change();
        QVERIFY(service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth));
        const bool ended = QTest::qWaitFor([&] { return finished.count() == 1; }, 10000);
        copy_safety::setFaultHookForTesting({});
        QVERIFY(ended && done);
        QVERIFY(!items.value(0).value(2).toBool());
        QVERIFY2(items[0][3].toString().startsWith("Changed: "), qPrintable(items[0][3].toString()));
        QVERIFY(!pathtest::exists(root.path("target/a.png")));
    }
    // Delete, move and rename refuse a path of 260 characters or more, and say so instead of "it no longer exists".
    void refused_data() {
        QTest::addColumn<int>("length");
        for (const int length : {260, 300, 1000}) QTest::addRow("%d", length) << length;
    }
    void refused() {
        QFETCH(int, length);
        pathtest::Folder root; QVERIFY(root.valid() && pathtest::makeFolder(root.path("target")));
        const QString folder = deepen(root.path(), length - 20), photo = named(folder, length);
        QVERIFY(!folder.isEmpty() && pathtest::write(photo, "mine"));
        std::error_code error;
        const auto target = detail::readTarget(native(photo), error);
        QVERIFY(target);
        QVERIFY(!snapshotTarget(native(photo), error)); // what the commands ask

        int calls = 0;
        FileOperationService trash(std::make_unique<CountingTrash>(&calls));
        QSignalSpy ready(&trash, &FileOperationService::planReady);
        const quint64 id = trash.plan({photo}, "grid");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 10000);
        QCOMPARE(reasonOf(ready[0][1].toMap()), QString("pathTooLong"));
        QVERIFY(!trash.confirm(id));
        DeletionPlan plan; // even one made in another way
        plan.targets.push_back(*target);
        CountingTrash backend(&calls);
        QCOMPARE(int(executeDeletion(plan, backend).at(0).outcome), int(DeleteOutcome::Failed));

        CopyMoveService transfer;
        QCOMPARE(reasonOf(transferPlan(transfer, {photo}, root.path("target"), CopyMoveService::TransferMode::Move)), QString("pathTooLong"));
        MutationService names;
        QSignalSpy renamed(&names, &MutationService::renamePlanReady);
        names.planRename(photo, "new.png", "file");
        QTRY_COMPARE_WITH_TIMEOUT(renamed.count(), 1, 10000);
        QVERIFY(!renamed[0][1].toMap()["valid"].toBool());
        const QString why = renamed[0][1].toMap()["error"].toString();
        QVERIFY(why.startsWith("The path is too long"));
        QSignalSpy done(&names, &MutationService::pathRenamed);
        QCOMPARE(names.renamePath(photo, "new.png")["error"].toString(), why); // what the dialog calls
        for (const QString& name : {QString("new.png"), photo.mid(folder.size() + 1)}) {
            QCOMPARE(names.validateTargetName(folder, name, photo)["error"].toString(), why);
            QVERIFY(!names.validateTargetName(folder, name, photo)["valid"].toBool());
        }
        QVERIFY(names.validateTargetName(QFileInfo(folder).path(), "new", folder)["error"].toString() == (length - 20 < 260 ? QString() : why));
        QCOMPARE(done.count(), 0);

        QCOMPARE(calls, 0);
        QCOMPARE(pathtest::read(photo), std::optional<QByteArray>("mine"));
    }
    // Nor does a copy or a move make a path that long, which nobody could delete there again.
    void copyingToALongPath_data() {
        QTest::addColumn<bool>("move");
        QTest::addColumn<bool>("folder");
        for (const bool move : {false, true})
            for (const bool folder : {false, true}) QTest::addRow("%s, %s", move ? "move" : "copy", folder ? "folder" : "file") << move << folder;
    }
    void copyingToALongPath() {
        QFETCH(bool, move);
        QFETCH(bool, folder);
        for (const int length : {259, 260}) {
            pathtest::Folder root; QVERIFY(root.valid());
            const QString target = deepen(root.path(), 230), photo = named(target, length).mid(target.size() + (folder ? 7 : 1)); // "/Album/", "/"
            const QString source = root.path(folder ? QString("Album") : photo), file = folder ? source + '/' + photo : source;
            QVERIFY(!target.isEmpty() && (!folder || pathtest::makeFolder(source)) && pathtest::write(file, "mine"));
            CopyMoveService service;
            QSignalSpy finished(&service, &CopyMoveService::batchFinished), items(&service, &CopyMoveService::itemFinished);
            quint64 id = 0;
            const QVariantMap plan = transferPlan(service, {source}, target, move ? CopyMoveService::TransferMode::Move : CopyMoveService::TransferMode::Copy, &id);
            const bool fits = length < 260;
            if (!folder) QCOMPARE(reasonOf(plan), fits ? QString() : QString("targetTooLong"));
            if (folder || fits) {
                QVERIFY(service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth));
                QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
                QCOMPARE(finished[0][2].toInt(), fits ? 0 : 1);
            }
            if (folder && !fits) QVERIFY2(items[0][3].toString().startsWith("TargetInsideTooLong: "), qPrintable(items[0][3].toString()));
            const QString made = target + '/' + (folder ? QString("Album") : photo);
            QCOMPARE(pathtest::exists(made), fits);
            QCOMPARE(pathtest::exists(file), !fits || !move);
            QCOMPARE(pathtest::read(fits ? target + (folder ? "/Album/" : "/") + photo : file), std::optional<QByteArray>("mine"));
        }
    }
    // A short name fits where the longer, temporary name of its copy has more than 260 characters.
    void copyingWithALongTemporaryName_data() {
        QTest::addColumn<bool>("move");
        QTest::addColumn<bool>("closedFirst"); // as on a drive that can't rename an open file
        QTest::newRow("copy") << false << false;
        QTest::newRow("move to another drive") << true << false;
        QTest::newRow("move, closed before it gets its name") << true << true;
    }
    void copyingWithALongTemporaryName() {
        QFETCH(bool, move);
        QFETCH(bool, closedFirst);
        pathtest::Folder root; QVERIFY(root.valid());
        const QString target = deepen(root.path(), 250), photo = root.path("a.png"), made = target + "/a.png";
        QVERIFY(!target.isEmpty() && pathtest::write(photo, "mine"));
        QVERIFY(copy_safety::temporaryPathFor(made).size() > 260);
        CopyMoveService service;
        QSignalSpy finished(&service, &CopyMoveService::batchFinished), items(&service, &CopyMoveService::itemFinished);
        quint64 id = 0;
        QCOMPARE(reasonOf(transferPlan(service, {photo}, target, move ? CopyMoveService::TransferMode::Move : CopyMoveService::TransferMode::Copy, &id)), QString());
        std::atomic<bool> closed{false};
        copy_safety::setFaultHookForTesting([&](copy_safety::FaultPoint point, const QString&, qint64) {
            if (point == copy_safety::FaultPoint::RenameClosed) closed = true;
            return point == copy_safety::FaultPoint::BeforeRename || (closedFirst && point == copy_safety::FaultPoint::RenameOpen); // as between two drives
        });
        const auto clear = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        QVERIFY(service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
        QVERIFY2(items.value(0).value(2).toBool(), qPrintable(items.value(0).value(3).toString()));
        QCOMPARE(items[0][3].toString(), QString());
        QCOMPARE(closed.load(), closedFirst);
        QCOMPARE(pathtest::read(made), std::optional<QByteArray>("mine"));
        QCOMPARE(pathtest::exists(photo), !move);
        QCOMPARE(QDir(target).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot), QStringList{"a.png"});
    }
    // Nor may a new name make a path that long.
    void renamingToALongPath() {
        pathtest::Folder root; QVERIFY(root.valid());
        const QString folder = deepen(root.path(), 200), photo = folder + "/a.png";
        QVERIFY(!folder.isEmpty() && pathtest::write(photo, "mine"));
        MutationService names;
        const QString tooLong = named(folder, 260).mid(folder.size() + 1), fits = named(folder, 259).mid(folder.size() + 1);
        const QString why = names.validateTargetName(folder, tooLong, photo)["error"].toString();
        QVERIFY2(why.startsWith("This name makes the path too long"), qPrintable(why));
        QCOMPARE(names.renamePath(photo, tooLong)["error"].toString(), why);
        QCOMPARE(pathtest::read(photo), std::optional<QByteArray>("mine"));
        QVERIFY(names.validateTargetName(folder, fits, photo)["valid"].toBool());
        QVERIFY(names.renamePath(photo, fits)["success"].toBool());
        QCOMPARE(pathtest::read(folder + '/' + fits), std::optional<QByteArray>("mine"));
    }
    // And no new folder is made that no command could rename or delete again.
    void newFolderWithALongPath() {
        pathtest::Folder root; QVERIFY(root.valid());
        const QString folder = deepen(root.path(), 200), full = deepen(root.path(), 259);
        QVERIFY(!folder.isEmpty() && !full.isEmpty());
        MutationService names;
        const QString tooLong(260 - 201, 'f'), fits(259 - 201, 'f');
        const QVariantMap refused = names.createFolder(folder, tooLong);
        QVERIFY(!refused["success"].toBool());
        QCOMPARE(refused["error"].toString(), QString("This name makes the path too long. Choose a shorter one."));
        QCOMPARE(names.validateTargetName(folder, tooLong)["error"].toString(), refused["error"].toString()); // what the dialog shows
        QVERIFY(!pathtest::exists(folder + '/' + tooLong));
        QVERIFY(names.createFolder(folder, fits)["success"].toBool());
        QVERIFY(pathtest::exists(folder + '/' + fits));
        // Where even one letter is too much, another name is no help.
        const QVariantMap hopeless = names.createFolder(full, "f");
        QVERIFY(!hopeless["success"].toBool());
        QCOMPARE(hopeless["error"].toString(), QString("The path is too long to add a folder here. Shorten the name of a folder above it, then try again."));
        QVERIFY(!pathtest::exists(full + "/f"));
    }
    // The Recycle Bin is asked for a whole folder at once, so a long path anywhere inside counts.
    void folderWithALongPathInside() {
        pathtest::Folder root; QVERIFY(root.valid());
        const QString album = root.path("album");
        QVERIFY(pathtest::makeFolder(album));
        const QString deep = deepen(album, 200);
        QVERIFY(!deep.isEmpty() && pathtest::write(named(deep, 259), "fits"));
        DeletionPlan plan = planDeletion({native(album)});
        QCOMPARE(plan.targets.size(), std::size_t(1));
        QCOMPARE(plan.targets[0].contentFiles, std::uint64_t(1));
        QVERIFY(pathtest::write(named(deep, 260), "too long"));
        plan = planDeletion({native(album)});
        QCOMPARE(plan.targets.size(), std::size_t(0));
        QCOMPARE(plan.rejected.size(), std::size_t(1));
        QCOMPARE(int(plan.rejected[0].reason), int(PlanRejection::UnsupportedPath));
        // The confirmation names the first such path.
        int calls = 0;
        FileOperationService trash(std::make_unique<CountingTrash>(&calls));
        QSignalSpy ready(&trash, &FileOperationService::planReady);
        trash.plan({album}, "folders");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 10000);
        QCOMPARE(reasonOf(ready[0][1].toMap()), QString("pathInsideTooLong"));
        QCOMPARE(QDir::fromNativeSeparators(ready[0][1].toMap()["rejected"].toList()[0].toMap()["message"].toString()), named(deep, 260).mid(album.size() + 1));
    }
    // The count for the confirmation has a limit. The look for such a path hasn't.
    void folderWithMoreThanIsCounted() {
        pathtest::Folder root; QVERIFY(root.valid());
        const QString first = root.path("first"), album = root.path("album");
        QVERIFY(pathtest::makeFolder(first) && pathtest::makeFolder(album));
        for (int i = 0; i < 5; ++i) QVERIFY(pathtest::write(QString("%1/%2").arg(first).arg(i), "1") && pathtest::write(QString("%1/%2").arg(album).arg(i), "1"));
        DeletionPlan plan = planDeletion({native(first), native(album)}, {}, 2);
        QCOMPARE(plan.targets.size(), std::size_t(2)); // an ordinary large folder isn't refused for its size
        QCOMPARE(plan.targets[1].contentFiles, std::uint64_t(2));
        QVERIFY(!plan.targets[1].contentCountComplete);
        const QString deep = deepen(album, 230);
        QVERIFY(!deep.isEmpty() && pathtest::write(named(deep, 300), "too long"));
        plan = planDeletion({native(first), native(album)}, {}, 2);
        QCOMPARE(plan.targets.size(), std::size_t(1));
        QCOMPARE(int(plan.rejected.at(0).reason), int(PlanRejection::UnsupportedPath));
        QCOMPARE(shown(fs::path(std::u8string(plan.rejected[0].message.begin(), plan.rejected[0].message.end()))), named(deep, 300).mid(album.size() + 1));
    }
    void folderThatCantBeRead() {
        pathtest::Folder root; QVERIFY(root.valid());
        const QString album = root.path("album"), deep = album + "/closed";
        QVERIFY(pathtest::makeFolder(album) && pathtest::makeFolder(deep) && pathtest::write(album + "/a.png", "1"));
        const DeletionPlan before = planDeletion({native(album)});
        QCOMPARE(before.targets.size(), std::size_t(1));
        const pathtest::Closed closed(deep);
        if (!closed.valid()) QSKIP("This account may read everything.");
        int calls = 0;
        CountingTrash backend(&calls);
        QCOMPARE(int(executeDeletion(before, backend).at(0).outcome), int(DeleteOutcome::Failed)); // closed after the confirmation
        FileOperationService trash(std::make_unique<CountingTrash>(&calls));
        QSignalSpy ready(&trash, &FileOperationService::planReady);
        const quint64 id = trash.plan({album}, "folders");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 10000);
        QCOMPARE(reasonOf(ready[0][1].toMap()), QString("notChecked"));
        QVERIFY(!trash.confirm(id));
        QCOMPARE(calls, 0);
    }
    // A link's target stays where it is, so nobody looks into it. A folder with another mark, as a cloud service sets, is looked into.
    void markedFolder_data() {
        QTest::addColumn<uint>("tag");
        QTest::addColumn<bool>("link");
        QTest::newRow("link") << 0x20000123u << true;
        QTest::newRow("other mark") << 0x00000123u << false;
    }
    void markedFolder() {
        QFETCH(uint, tag); QFETCH(bool, link);
        pathtest::Folder root; QVERIFY(root.valid());
        const QString album = root.path("album"), marked = album + "/marked";
        QVERIFY(pathtest::makeFolder(album) && pathtest::makeFolder(marked));
        const DeletionPlan before = planDeletion({native(album)});
        const pathtest::Tagged mark(marked, tag);
        if (!mark.valid()) QSKIP("This drive takes no marks.");
        for (const QString& chosen : {album, marked}) {
            const DeletionPlan plan = planDeletion({native(chosen)});
            QCOMPARE(plan.targets.size(), std::size_t(link ? 1 : 0));
            if (!link) QCOMPARE(QString::fromStdString(plan.rejected.at(0).message), QString(detail::kNotChecked));
        }
        int calls = 0;
        CountingTrash backend(&calls);
        QCOMPARE(int(executeDeletion(before, backend).at(0).outcome), int(link ? DeleteOutcome::Trashed : DeleteOutcome::Failed));
        QCOMPARE(calls, link ? 1 : 0);
    }
    void longPathMadeAfterTheConfirmation() {
        pathtest::Folder root; QVERIFY(root.valid());
        const QString album = root.path("album"), other = root.path("other");
        QVERIFY(pathtest::makeFolder(album) && pathtest::makeFolder(other) && pathtest::write(album + "/a.png", "1"));
        int calls = 0;
        FileOperationService trash(std::make_unique<CountingTrash>(&calls));
        QSignalSpy ready(&trash, &FileOperationService::planReady), finished(&trash, &FileOperationService::finished);
        const quint64 id = trash.plan({album, other}, "folders");
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 10000);
        const QString deep = deepen(album, 230);
        QVERIFY(!deep.isEmpty() && pathtest::write(named(deep, 300), "too long"));
        QVERIFY(trash.confirm(id));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
        QCOMPARE(finished[0][1].toList().at(0).toMap()["outcome"].toString(), QString("failed"));
        QCOMPARE(finished[0][1].toList().at(1).toMap()["outcome"].toString(), QString("trashed")); // by the stand-in, which only counts
        QCOMPARE(calls, 1);
    }
    // A short 8.3 name hides how long the path really is.
    void shortNameOfALongFolder() {
        pathtest::Folder root; QVERIFY(root.valid());
        const QString album = root.path(QString(120, 'n')), photo = named(album, 270);
        QVERIFY(pathtest::makeFolder(album) && pathtest::write(photo, "too long"));
        const QString alias = pathtest::shortName(album);
        if (alias.isEmpty()) QSKIP("This drive makes no short names.");
        QVERIFY(photo.size() - album.size() + alias.size() < 260);
        const QString file = alias + photo.mid(album.size());
        int calls = 0;
        FileOperationService trash(std::make_unique<CountingTrash>(&calls));
        QSignalSpy ready(&trash, &FileOperationService::planReady);
        for (const auto& [path, reason] : {std::pair(alias, QString("pathInsideTooLong")), std::pair(file, QString("pathTooLong"))}) {
            ready.clear();
            trash.plan({path}, "folders");
            QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 10000);
            QCOMPARE(reasonOf(ready[0][1].toMap()), reason);
            DeletionPlan plan;
            std::error_code error;
            const auto target = snapshotTarget(native(path), error);
            QVERIFY(target);
            plan.targets.push_back(*target);
            CountingTrash backend(&calls);
            QCOMPARE(int(executeDeletion(plan, backend).at(0).outcome), int(DeleteOutcome::Failed));
        }
        QCOMPARE(calls, 0);
    }
    // A short path on a drive letter can stand for a long one, and then it needs nothing special.
    void driveLetterForALongFolder() {
        pathtest::Folder root; QVERIFY(root.valid());
        const QString folder = deepen(root.path(), 230);
        QVERIFY(!folder.isEmpty() && pathtest::write(folder + '/' + QString(60, 'p') + ".png", png(30, 20)));
        const pathtest::Letter letter(folder);
        if (!letter.valid()) QSKIP("No drive letter is free.");
        Navigator navigator;
        std::error_code error;
        const QString photo = letter.path(QString(60, 'p') + ".png");
        QVERIFY2(navigator.open(native(photo), error), error.message().c_str());
        QCOMPARE(shown(navigator.snapshot().files[0]), photo);
        QCOMPARE(detail::readMetadata(photo, {}, 1).fileSize, qint64(png(30, 20).size()));
    }
#else
    void reading() { QSKIP("Only Windows has these limits."); }
#endif
};

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    const QTemporaryDir config;
    if (!config.isValid()) return 1;
    qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
    QGuiApplication app(argc, argv);
    LongPathsTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "long_paths_tests.moc"
