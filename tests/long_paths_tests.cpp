// LONG-PATHS: photos at paths far beyond the 260 characters of an ordinary Windows call open, list and copy like any other, and so
// do photos in a folder whose name ends in a dot or a space. The commands that change files refuse them, each with its reason. The
// form Windows needs for such a path (\\?\) never shows up in what the viewer keeps or shows.
#include <QtTest>
#include "glancelot/animation_controller.hpp"
#include "glancelot/copy_move_service.hpp"
#include "glancelot/directory_listing.hpp"
#include "glancelot/file_operation_service.hpp"
#include "glancelot/file_operations.hpp"
#include "glancelot/metadata_parser.hpp"
#include "glancelot/mutation_service.hpp"
#include "glancelot/navigation.hpp"
#include "glancelot/raw_preview.hpp"
#include "glancelot/viewer_controller.hpp"
#include "asset_group_internal.hpp"
#include "copy_safety.hpp"
#include "directory_scan.hpp"
#include "fs_monitor.hpp"
#include "numbered_name.hpp"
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
        QCOMPARE(shown(navigator.snapshot().files[0]), photo);
        QCOMPARE(shown(navigator.snapshot().directory), folder);
        const auto children = childFolders(native(folder));
        QVERIFY(children.accessible);

        const fs_watch::Snapshot snapshot = fs_watch::snapshot(folder);
        QVERIFY(snapshot.complete);
        QCOMPARE(snapshot.entries.size(), 2);
        QCOMPARE(snapshot.entries.value(fs_watch::key(photo)).path, photo);

        const MetadataRecord record = MetadataParser::parse(photo, 1);
        QVERIFY(record.valid);
        QCOMPARE(QSize(record.displayWidth, record.displayHeight), QSize(30, 20));
        QCOMPARE(record.fileName, photo.mid(folder.size() + 1));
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
        QVERIFY(MetadataParser::parse(photo, 1).valid);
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
    // What changes between the confirmation and the copy is reported, and nothing is written.
    void copyingOutAChangedFile_data() {
        QTest::addColumn<bool>("inBetween"); // right before the file is opened, and not before the item starts
        QTest::newRow("before it starts") << false;
        QTest::newRow("before it is opened") << true;
    }
    void copyingOutAChangedFile() {
        QFETCH(bool, inBetween);
        pathtest::Folder root;
        const QString photo = root.path("trip./a.png");
        QVERIFY(root.valid() && pathtest::makeFolder(root.path("trip.")) && pathtest::makeFolder(root.path("target")) && pathtest::write(photo, "one"));
        CopyMoveService service;
        QSignalSpy finished(&service, &CopyMoveService::batchFinished), items(&service, &CopyMoveService::itemFinished);
        quint64 id = 0;
        QCOMPARE(transferPlan(service, {photo}, root.path("target"), CopyMoveService::TransferMode::Copy, &id)["targets"].toList().size(), 1);
        const auto change = [&] { return pathtest::write(photo, "another one"); };
        if (inBetween) copy_safety::setFaultHookForTesting([&](copy_safety::FaultPoint point, const QString& path, qint64) {
            if (point == copy_safety::FaultPoint::ReadState && path == photo) change();
            return false;
        });
        else QVERIFY(change());
        QVERIFY(service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth));
        const bool ended = QTest::qWaitFor([&] { return finished.count() == 1; }, 10000);
        copy_safety::setFaultHookForTesting({});
        QVERIFY(ended);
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
        QVERIFY(renamed[0][1].toMap()["error"].toString().startsWith("The path is too long"));

        QCOMPARE(calls, 0);
        QCOMPARE(pathtest::read(photo), std::optional<QByteArray>("mine"));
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
        QCOMPARE(shown(navigator.snapshot().files.at(0)), photo);
        QCOMPARE(MetadataParser::parse(photo, 1).displayWidth, 30);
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
