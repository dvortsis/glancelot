// SHOWN-FILE-IDENTITY: a file command names the files that were shown. If a name belongs to another one by now, that one is left alone
// and named, and the others go on. Generated files in a folder of the test's own only, and a fake trash.
#include "../src/core/link_policy.hpp" // first: it sets NOMINMAX before windows.h
#include <QtTest>
#include <QColor>
#include <QElapsedTimer>
#include <QImage>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <atomic>
#include <functional>
#include <limits>
#include <memory>
#include "../src/core/same_file.hpp"
#include "asset_group_internal.hpp"
#include "copy_safety.hpp"
#include "copy_safety_test_support.hpp"
#include "directory_scan.hpp"
#include "fs_monitor.hpp"
#include "fs_revision.hpp"
#include "fs_source_token.hpp"
#include "mutation_journal.hpp"
#include "operation_journal_internal.hpp"
#include "selection_export_service.hpp"
#include "glancelot/copy_move_service.hpp"
#include "glancelot/directory_entry_model.hpp"
#include "glancelot/file_operation_service.hpp"
#include "glancelot/mutation_service.hpp"
#include "glancelot/seen_files.hpp"
#include "glancelot/viewer_controller.hpp"

using namespace glancelot;
using copy_safety::FaultPoint;
using cstest::entriesIn;
using cstest::writeBytes;
using detail::Numbers;
using detail::SeenMatch;
using Mode = CopyMoveService::TransferMode;
Q_DECLARE_METATYPE(glancelot::SeenFile)

namespace {
constexpr int kWait = 20000;
const QString kNotConfirmed = QStringLiteral("Changed: it isn't the file you confirmed.");

QByteArray bytesOf(const QString& path) { QFile file(path); return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<missing>"); }
SeenFile nowAt(const QString& path) {
    std::error_code error;
    const auto target = snapshotTarget(assets::detail::nativePath(path), error);
    return target ? detail::seenOf(*target) : SeenFile{};
}
// What a pane that shows these files hands to a command.
QVariant shownNow(const QStringList& paths) {
    QHash<QString, SeenFile> files;
    for (const auto& path : paths) files.insert(QDir::cleanPath(path), nowAt(path));
    return QVariant::fromValue(SeenFiles([files](const QString& path) { return files.value(QDir::cleanPath(path)); }));
}

struct FakeTrash final : TrashBackend {
    QString bin;
    explicit FakeTrash(QString folder) : bin(std::move(folder)) { QDir().mkpath(bin); }
    DeleteResult moveToTrash(const MutationTarget& target) override {
        const QString path = assets::detail::displayPath(target.path), to = bin + '/' + QFileInfo(path).fileName();
        return {target.path, QFile::rename(path, to) ? DeleteOutcome::Trashed : DeleteOutcome::Failed, {}, {}};
    }
};

// Photos, another file beside them, and what can happen to b.jpg after it was shown.
struct Place {
    QTemporaryDir root;
    QString from{root.filePath("photos")}, to{root.filePath("to")}, bin{root.filePath("bin")}, away{root.filePath("away")};
    QString file(const QString& name) const { return from + '/' + name; }
    bool make(const QStringList& names = {"a.jpg", "b.jpg", "c.jpg"}) const {
        bool made = root.isValid() && QDir().mkpath(from) && QDir().mkpath(to) && QDir().mkpath(away) && writeBytes(away + "/other.jpg", "another photo");
        for (const auto& name : names) made = made && writeBytes(file(name), "photo " + name.toUtf8());
        return made;
    }
    bool happen(const QString& what) const {
        const QString b = file("b.jpg");
        if (what == "another photo") return QFile::rename(b, away + "/b.jpg") && QFile::rename(away + "/other.jpg", b);
        if (what == "written anew") { // again while it got the number of the old one within the same tick of the clock: nothing could tell them apart
            const SeenFile was = nowAt(b);
            QElapsedTimer timer;
            timer.start();
            do if (!QFile::remove(b) || !writeBytes(b, "a new photo of another length")) return false;
            while (was.born != 0 && nowAt(b).identity == was.identity && nowAt(b).born == was.born && timer.elapsed() < kWait);
            return true;
        }
        if (what == "a folder") return QFile::rename(b, away + "/b.jpg") && QDir().mkdir(b);
        if (what == "edited") { QFile out(b); return out.open(QIODevice::Append) && out.write(" and an edit") == 12; }
        return what == "nothing";
    }
};
struct Said { QStringList planned; QMap<QString, QString> refused; }; // names, and the reason of each refusal
Said said(const QVariantMap& summary) {
    Said result;
    for (const auto& row : summary["targets"].toList()) result.planned << row.toMap()["name"].toString();
    for (const auto& row : summary["rejected"].toList()) result.refused.insert(row.toMap()["name"].toString(), row.toMap()["reason"].toString());
    result.planned.sort();
    return result;
}
template <class Signal, class Start> QVariantMap awaitMap(const typename QtPrivate::FunctionPointer<Signal>::Object* sender, Signal signal, Start start) {
    QSignalSpy spy(sender, signal);
    const quint64 id = start();
    if (id == 0 || !QTest::qWaitFor([&] { return !spy.isEmpty() && spy.last().at(0).toULongLong() == id; }, kWait)) return {};
    return spy.last().at(1).toMap();
}
struct HookScope {
    const fs_watch::ControllerTestHooks* previous{fs_watch::controllerTestHooks};
    explicit HookScope(const fs_watch::ControllerTestHooks& hooks) { fs_watch::controllerTestHooks = &hooks; }
    ~HookScope() { fs_watch::controllerTestHooks = previous; }
};
bool picture(const QString& path, Qt::GlobalColor colour) {
    QImage image(64, 48, QImage::Format_RGB32);
    image.fill(colour);
    return image.save(path, "PNG");
}
bool showing(const ViewerController& viewer, const QString& path) { return viewer.isCurrentImage(path) && viewer.imageReady() && !viewer.loading(); }
}

class ShownFileIdentityTests final : public QObject {
    Q_OBJECT
private slots:
    void cleanup() {
        detail::numbersForTesting = nullptr;
        copy_safety::setFaultHookForTesting({});
        journal::detail::setHookForTesting({});
        mutation_journal::install(nullptr);
    }

    // ---- The rule
    void whatCountsAsTheSameFile_data() {
        QTest::addColumn<SeenFile>("then");
        QTest::addColumn<SeenFile>("now");
        QTest::addColumn<bool>("lasting");
        QTest::addColumn<bool>("bornTravels");
        QTest::addColumn<int>("expected");
        const SeenFile photo{{1, 10}, 100, 200, 300, 400, false, false, true};
        const auto with = [photo](const std::function<void(SeenFile&)>& change) { SeenFile other = photo; change(other); return other; };
        const auto row = [&](const char* name, const SeenFile& then, const SeenFile& now, SeenMatch expected, int lasting = -1, int travels = -1) {
            for (const bool l : {true, false}) for (const bool t : {true, false}) {
                if ((lasting >= 0 && lasting != int(l)) || (travels >= 0 && travels != int(t))) continue;
                QTest::addRow("%s%s%s", name, l ? "" : ", numbers made up", t ? ", creation time travels" : "") << then << now << l << t << int(expected);
            }
        };
        const auto edited = with([](SeenFile& f) { f.changed = 201; f.modified = 301; f.bytes = 401; });
        row("untouched", photo, photo, SeenMatch::Same);
        row("edited", photo, edited, SeenMatch::Same);
        row("renamed and back", photo, with([](SeenFile& f) { f.changed = 201; }), SeenMatch::Same);
        const auto number = with([](SeenFile& f) { f.identity.file = 11; f.changed = 201; });
        row("another number, equal contents", photo, number, SeenMatch::Other, 1);
        row("another number, equal contents", photo, number, SeenMatch::Same, 0);
        row("only another number", photo, with([](SeenFile& f) { f.identity.file = 11; }), SeenMatch::Other, 1);
        row("another number and contents", photo, with([](SeenFile& f) { f.identity.file = 11; f.changed = 201; f.bytes = 401; }), SeenMatch::Other, 1);
        row("another number and contents", photo, with([](SeenFile& f) { f.identity.file = 11; f.changed = 201; f.bytes = 401; }), SeenMatch::Changed, 0);
        row("the drive was plugged in again", photo, with([](SeenFile& f) { f.identity.volume = 2; }), SeenMatch::Same);
        row("another drive", photo, with([](SeenFile& f) { f.identity.volume = 2; f.changed = 201; }), SeenMatch::Other, 1);
        const auto born = with([](SeenFile& f) { f.born = 101; f.changed = 201; }), bornEdited = with([](SeenFile& f) { f.born = 101; f.changed = 201; f.modified = 301; });
        row("the number of a file that is gone", photo, born, SeenMatch::Other, 1, 0);
        row("the number of a file that is gone", photo, born, SeenMatch::Same, 0, 0);
        row("another creation time, equal contents", photo, born, SeenMatch::Same, -1, 1);
        row("another creation time and contents", photo, bornEdited, SeenMatch::Changed, -1, 1);
        const auto fat = with([](SeenFile& f) { f.changed = 0; });
        row("no change time, untouched", fat, fat, SeenMatch::Same);
        row("no change time, another place in the folder", fat, with([](SeenFile& f) { f.changed = 0; f.identity.file = 11; }), SeenMatch::Same);
        row("no change time, another creation time", fat, with([](SeenFile& f) { f.changed = 0; f.born = 101; }), SeenMatch::Other);
        row("no change time, other contents", fat, with([](SeenFile& f) { f.changed = 0; f.bytes = 401; }), SeenMatch::Changed);
        const auto none = with([](SeenFile& f) { f.identity.file = 0; f.born = 0; });
        row("no number, equal contents", none, with([](SeenFile& f) { f.identity.file = 0; f.born = 0; f.changed = 201; }), SeenMatch::Same);
        row("no number, other contents", none, with([](SeenFile& f) { f.identity.file = 0; f.born = 0; f.modified = 299; }), SeenMatch::Changed);
        row("a folder now", photo, with([](SeenFile& f) { f.folder = true; }), SeenMatch::Other);
        row("a link now", photo, with([](SeenFile& f) { f.link = true; }), SeenMatch::Other);
        const auto folder = with([](SeenFile& f) { f.folder = true; f.bytes = 0; });
        row("a folder with other contents", folder, with([](SeenFile& f) { f.folder = true; f.bytes = 0; f.changed = 201; f.modified = 301; }), SeenMatch::Same);
        row("another folder", folder, with([](SeenFile& f) { f.folder = true; f.bytes = 0; f.identity.file = 11; f.changed = 201; }), SeenMatch::Other, 1);
        row("nothing known then", SeenFile{}, photo, SeenMatch::Same);
    }
    void whatCountsAsTheSameFile() {
        QFETCH(SeenFile, then);
        QFETCH(SeenFile, now);
        QFETCH(bool, lasting);
        QFETCH(bool, bornTravels);
        QFETCH(int, expected);
        QCOMPARE(int(detail::matchSeen(then, now, [&] { return lasting ? Numbers::Lasting : Numbers::Unsure; }, bornTravels)), expected);
    }
    void whatTheDecoderSaysComesBackWhole() {
        constexpr auto most = std::numeric_limits<std::uint64_t>::max();
        fs_watch::Revision revision;
        revision.volume = most; revision.object = most - 1; revision.size = 5; revision.modified = most / 2; revision.changed = most - 3; revision.born = most - 4; revision.links = 1;
        QVERIFY(fs_watch::seenMessage(revision).isEmpty()); // it couldn't be looked at
        revision.known = true;
        const QJsonObject message = fs_watch::seenMessage(revision);
        QVERIFY(fs_watch::seenFrom(message) == fs_watch::seenFile(revision));
        QVERIFY(!fs_watch::seenFrom({}).known); // as from a decoder that doesn't say
        for (const QString& name : message.keys()) {
            if (name == "link") continue;
            QJsonObject without = message, odd = message;
            without.remove(name);
            odd[name] = "-1";
            QVERIFY2(!fs_watch::seenFrom(without).known && !fs_watch::seenFrom(odd).known, qPrintable(name));
        }
    }

    // ---- The commands
    void theOthersGoOn_data() {
        QTest::addColumn<QString>("command");
        QTest::addColumn<QString>("what");
        QTest::addColumn<bool>("told"); // whether the command says which files were shown
        QTest::addColumn<QString>("reason");
        for (const char* command : {"delete", "copy", "move", "export"}) {
            QTest::addRow("%s, nothing happened", command) << command << "nothing" << true << "";
            QTest::addRow("%s, another photo", command) << command << "another photo" << true << "anotherFile";
            QTest::addRow("%s, written anew", command) << command << "written anew" << true << "anotherFile";
            QTest::addRow("%s, a folder", command) << command << "a folder" << true << (qstrcmp(command, "export") == 0 ? "anotherFile" : "anotherFolder");
            QTest::addRow("%s, edited", command) << command << "edited" << true << "";
            QTest::addRow("%s, another photo, by name only", command) << command << "another photo" << false << "";
        }
    }
    void theOthersGoOn() {
        QFETCH(QString, command);
        QFETCH(QString, what);
        QFETCH(bool, told);
        QFETCH(QString, reason);
        Place place;
        QVERIFY(place.make());
        const QStringList paths{place.file("a.jpg"), place.file("b.jpg"), place.file("c.jpg")};
        const QVariant seen = told ? shownNow(paths) : QVariant();
        const SeenFile was = nowAt(paths[1]);
        QVERIFY(place.happen(what));
        // Where no creation time is kept, a new file can have the number of the one before it. Size and time then tell that it changed.
        if (what == "written anew" && was.born == 0 && nowAt(paths[1]).identity == was.identity) reason = "changedSinceSeen";
        const QByteArray there = bytesOf(paths[1]);
        const QStringList all{"a.jpg", "b.jpg", "c.jpg"}, others{"a.jpg", "c.jpg"}, expected = reason.isEmpty() ? all : others;
        const QMap<QString, QString> refused = reason.isEmpty() ? QMap<QString, QString>{} : QMap<QString, QString>{{"b.jpg", reason}};
        if (command == "export") {
            SelectionExportService service;
            const auto summary = awaitMap(&service, &SelectionExportService::prepared, [&] { return service.prepare(paths, seen); });
            QCOMPARE(summary["files"].toInt(), int(expected.size()));
            QCOMPARE(summary["notSeen"].toInt(), int(refused.size()));
            QCOMPARE(summary["unavailable"].toInt(), 0); // that count is for what can't be read
            const QString list = place.root.filePath("list.txt");
            const auto result = awaitMap(&service, &SelectionExportService::finished, [&] { return service.start({{"destination", list}, {"format", "paths"}}); });
            QCOMPARE(result["status"].toString(), QString("written"));
            QCOMPARE(bytesOf(list).contains("b.jpg"), reason.isEmpty());
            const auto skipped = result["skipped"].toList();
            QCOMPARE(int(skipped.size()), int(refused.size()));
            if (!skipped.isEmpty()) QCOMPARE(skipped[0].toMap()["reason"].toString(), reason);
            return;
        }
        if (command == "delete") {
            FileOperationService service(std::make_unique<FakeTrash>(place.bin));
            quint64 id = 0;
            const auto summary = awaitMap(&service, &FileOperationService::planReady, [&] { return id = service.planScoped(paths, "grid", "file", seen); });
            QCOMPARE(said(summary).planned, expected);
            QCOMPARE(said(summary).refused, refused);
            QSignalSpy done(&service, &FileOperationService::finished);
            QVERIFY(service.confirm(id));
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, kWait);
            QCOMPARE(entriesIn(place.bin), expected);
        } else {
            CopyMoveService service;
            const auto mode = command == "move" ? Mode::Move : Mode::Copy;
            quint64 id = 0;
            const auto summary = awaitMap(&service, &CopyMoveService::transferPlanReady, [&] { return id = service.planTransfer(paths, place.to, mode, "file", seen); });
            QCOMPARE(said(summary).planned, expected);
            QCOMPARE(said(summary).refused, refused);
            QSignalSpy done(&service, &CopyMoveService::batchFinished);
            QVERIFY(service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth, false));
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, kWait);
            QCOMPARE(done[0][2].toInt(), 0);
            QCOMPARE(entriesIn(place.to), expected);
        }
        if (!reason.isEmpty()) { // the other one is where it was
            QVERIFY(QFileInfo::exists(paths[1]));
            QCOMPARE(bytesOf(paths[1]), there);
        }
    }
    void aRename_data() {
        QTest::addColumn<QString>("what");
        QTest::addColumn<bool>("told");
        QTest::addColumn<QString>("error");
        QTest::newRow("nothing happened") << "nothing" << true << "";
        QTest::newRow("another photo") << "another photo" << true << "It's another photo by now";
        QTest::newRow("a folder") << "a folder" << true << "It's another folder by now";
        QTest::newRow("edited") << "edited" << true << "";
        QTest::newRow("another photo, by name only") << "another photo" << false << "";
    }
    void aRename() {
        QFETCH(QString, what);
        QFETCH(bool, told);
        QFETCH(QString, error);
        Place place;
        QVERIFY(place.make());
        const QString b = place.file("b.jpg");
        const QVariant seen = told ? shownNow({b}) : QVariant();
        QVERIFY(place.happen(what));
        MutationService service;
        quint64 id = 0;
        const auto summary = awaitMap(&service, &MutationService::renamePlanReady, [&] { return id = service.planRename(b, "new.jpg", "file", seen); });
        QVERIFY2(!summary.isEmpty(), "no preview");
        const QString found = summary["error"].toString();
        QVERIFY2(error.isEmpty() ? found.isEmpty() : found.startsWith(error), qPrintable(found));
        QCOMPARE(service.confirmRename(id), error.isEmpty());
        if (error.isEmpty()) QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(place.file("new.jpg")), kWait);
        else QVERIFY(QFileInfo::exists(b) && !QFileInfo::exists(place.file("new.jpg")));
    }
    // A companion belongs to the photo that was meant. It stays with a refused one, unless another photo of the selection has it too.
    void companionsOfARefusedFile_data() {
        QTest::addColumn<QString>("command");
        QTest::addColumn<QStringList>("picked");
        QTest::addColumn<QStringList>("planned");
        for (const char* command : {"delete", "copy"}) {
            QTest::addRow("%s, its own", command) << command << QStringList{"b.jpg", "c.jpg"} << QStringList{"c.jpg", "c.xmp"};
            QTest::addRow("%s, shared", command) << command << QStringList{"b.cr2", "b.jpg"} << QStringList{"b.cr2", "b.xmp"};
        }
    }
    void companionsOfARefusedFile() {
        QFETCH(QString, command);
        QFETCH(QStringList, picked);
        QFETCH(QStringList, planned);
        Place place;
        QStringList names = picked + planned, paths;
        names.removeDuplicates();
        if (!names.contains("b.xmp")) names << "b.xmp";
        QVERIFY(place.make(names));
        for (const auto& name : picked) paths << place.file(name);
        const QVariant seen = shownNow(paths);
        QVERIFY(place.happen("another photo"));
        QVariantMap summary;
        if (command == "delete") {
            FileOperationService service(std::make_unique<FakeTrash>(place.bin));
            summary = awaitMap(&service, &FileOperationService::planReady, [&] { return service.planScoped(paths, "grid", "asset", seen); });
        } else {
            CopyMoveService service;
            summary = awaitMap(&service, &CopyMoveService::transferPlanReady, [&] { return service.planTransfer(paths, place.to, Mode::Copy, "asset", seen); });
        }
        QCOMPARE(said(summary).planned, planned);
        QCOMPARE(said(summary).refused, (QMap<QString, QString>{{"b.jpg", "anotherFile"}}));
        QCOMPARE(int(summary["rejected"].toList().size()), 1); // named once
    }

    // ---- The last look, right before the file is moved
    void theLastLook_data() {
        QTest::addColumn<bool>("move");
        QTest::addColumn<bool>("folder");
        QTest::addColumn<int>("at");
        QTest::addColumn<int>("nth"); // the name in the target folder is looked up once before the item is compared with the plan, and again after it
        QTest::newRow("copy") << false << false << int(FaultPoint::ReadState) << 2;
        QTest::newRow("move") << true << false << int(FaultPoint::ReadState) << 2;
        QTest::newRow("move, to another drive") << true << false << int(FaultPoint::BeforeRename) << 1;
        QTest::newRow("move, a folder") << true << true << int(FaultPoint::ReadState) << 2;
    }
    void theLastLook() {
        QFETCH(bool, move);
        QFETCH(bool, folder);
        QFETCH(int, at);
        QFETCH(int, nth);
        Place place;
        QVERIFY(place.make());
        const QString b = place.file("b.jpg"), target = place.to + "/b.jpg";
        if (folder) QVERIFY(QFile::remove(b) && QDir().mkdir(b) && QFile::remove(place.away + "/other.jpg") && QDir().mkdir(place.away + "/other.jpg"));
        CopyMoveService service;
        quint64 id = 0;
        const auto summary = awaitMap(&service, &CopyMoveService::transferPlanReady, [&] { return id = service.planTransfer({b}, place.to, move ? Mode::Move : Mode::Copy, "file", shownNow({b})); });
        QCOMPARE(said(summary).planned, QStringList{"b.jpg"});
        std::atomic<int> looked{0};
        std::atomic<bool> happened{false};
        const auto clear = qScopeGuard([] { copy_safety::setFaultHookForTesting({}); });
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString& path, qint64) {
            if (int(point) == at && QDir::cleanPath(path) == target && ++looked == nth) happened = place.happen("another photo");
            return point == FaultPoint::BeforeRename && at == int(FaultPoint::BeforeRename); // between two drives nothing is renamed
        });
        QSignalSpy done(&service, &CopyMoveService::batchFinished), items(&service, &CopyMoveService::itemFinished);
        QVERIFY(service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth, false));
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, kWait);
        QVERIFY(happened.load());
        QTRY_COMPARE_WITH_TIMEOUT(copy_safety::sweepsPendingForTesting.load(), 0, kWait); // it uses the hook as well
        QCOMPARE(items.last()[3].toString(), kNotConfirmed);
        QVERIFY(QFileInfo::exists(b));
        if (!folder) QCOMPARE(bytesOf(b), QByteArray("another photo"));
        QCOMPARE(entriesIn(place.to), QStringList{});
    }
    void theLastLookOfARename() {
        Place place;
        QVERIFY(place.make());
        const QString b = place.file("b.jpg"), journals = place.root.filePath("profile/journal");
        const auto close = qScopeGuard([] { journal::detail::setHookForTesting({}); mutation_journal::install(nullptr); }); // before its folder goes
        mutation_journal::install(mutation_journal::adapt(journal::OperationJournal::open(journals, nullptr), journals));
        MutationService service;
        quint64 id = 0;
        const auto summary = awaitMap(&service, &MutationService::renamePlanReady, [&] { return id = service.planRename(b, "new.jpg", "file", shownNow({b})); });
        QCOMPARE(summary["error"].toString(), QString());
        std::atomic<int> recorded{0};
        std::atomic<bool> happened{false};
        journal::detail::setHookForTesting([&](journal::detail::Point point, const QString&) {
            if (point == journal::detail::Point::IntentsDurable && ++recorded == 1) happened = place.happen("another photo");
            return false;
        });
        QSignalSpy done(&service, &MutationService::renameFinished);
        QVERIFY(service.confirmRename(id));
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, kWait);
        QVERIFY(happened.load());
        const auto result = done[0][1].toList().value(0).toMap();
        QVERIFY(!result["success"].toBool());
        QVERIFY2(result["error"].toString().startsWith("Changed:"), qPrintable(result["error"].toString()));
        QCOMPARE(bytesOf(b), QByteArray("another photo"));
        QVERIFY(!QFileInfo::exists(place.file("new.jpg")));
    }

    // ---- Where it comes from
    void theListingSaysWhichFilesItFound() {
        Place place;
        QVERIFY(place.make() && QDir().mkdir(place.file("folder")));
        // While it is held, the folder changes during each listing, so that one can't be used to follow names.
        auto changing = std::make_shared<std::atomic<bool>>(false);
        auto changes = std::make_shared<std::atomic<int>>(0);
        directory_scan::testSeam.beforeProbes = [changing, changes, folder = place.from](std::stop_token) {
            if (*changing) writeBytes(folder + QString("/late%1.txt").arg(++*changes), "late");
        };
        const auto clear = qScopeGuard([] { directory_scan::testSeam = {}; });
        DirectoryEntryModel grid;
        QVERIFY(!grid.seenFiles().isValid());
        grid.setDirectory(place.from);
        grid.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading() && grid.count() == 4, kWait);
        const QVariant before = grid.seenFiles();
        const auto at = [](const QVariant& seen, const QString& path) { return SeenFiles::from(seen).find(path); };
        for (const auto* name : {"a.jpg", "b.jpg", "c.jpg", "folder"}) {
            const SeenFile found = at(before, place.file(name));
            QVERIFY2(found.known && found == nowAt(place.file(name)), name); // in the same units as what it is compared with
        }
        QVERIFY(!at(before, place.file("none.jpg")).known);
#ifdef Q_OS_LINUX
        QVERIFY(!at(before, place.file("A.JPG")).known);
#endif
        const SeenFile old = nowAt(place.file("b.jpg"));
        QVERIFY(place.happen("another photo"));
        QVERIFY(at(grid.seenFiles(), place.file("b.jpg")) == old); // what is drawn, until the folder is listed again
        grid.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(at(grid.seenFiles(), place.file("b.jpg")) == nowAt(place.file("b.jpg")), kWait);
        QVERIFY(at(before, place.file("b.jpg")) == old); // a question that is open keeps its own
        // A listing that can't be used to follow names still says which files its rows are.
        *changing = true;
        QVERIFY(QFile::rename(place.file("b.jpg"), place.away + "/second.jpg") && QFile::rename(place.away + "/b.jpg", place.file("b.jpg")));
        grid.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(at(grid.seenFiles(), place.file("b.jpg")) == nowAt(place.file("b.jpg")), kWait);
        QVERIFY(changes->load() > 0);
        grid.setDirectory(place.to);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading() && grid.count() == 0, kWait);
        QVERIFY(!grid.seenFiles().isValid());
    }
    void theViewerSaysWhichFileItRead() {
        QTemporaryDir root;
        const QString photos = root.filePath("photos"), a = photos + "/a.png", b = photos + "/b.png";
        QVERIFY(root.isValid() && QDir().mkpath(photos) && picture(a, Qt::red) && picture(b, Qt::blue));
        fs_watch::ControllerTestHooks hooks;
        hooks.deferReconciliation = [] { return true; }; // nothing that happens in the folder is told
        HookScope scope(hooks);
        ViewerController viewer;
        QVERIFY(!viewer.seenFiles().isValid());
        viewer.open(a);
        QTRY_VERIFY_WITH_TIMEOUT(showing(viewer, a), kWait);
        const SeenFile read = nowAt(a);
        const auto seen = SeenFiles::from(viewer.seenFiles());
        QVERIFY(seen.find(a).known);
        QVERIFY(seen.find(a) == read);
        QVERIFY(!seen.find(b).known); // it speaks of the photo on screen only
        QVERIFY(QFile::rename(a, root.filePath("away.png")) && QFile::rename(b, a));
        QVERIFY(SeenFiles::from(viewer.seenFiles()).find(a) == read);
        QVERIFY(!(nowAt(a) == read));
        viewer.open(photos + "/none.png");
        QTRY_VERIFY_WITH_TIMEOUT(!viewer.seenFiles().isValid(), kWait); // nothing is shown then
    }

    // ---- The photo on screen is followed
    void oneItemUnderTwoNames() {
        fs_watch::Snapshot before, after;
        before.complete = after.complete = true;
        fs_watch::Revision revision;
        revision.known = revision.regular = true;
        revision.volume = 1; revision.object = 2; revision.born = 3; revision.changed = 4; revision.modified = 5; revision.size = 6; revision.links = 1;
        before.entries.insert("a", {"a", revision});
        const auto moved = [&](bool bornTravels) { return fs_watch::renames(before, after, bornTravels).value("a"); };
        revision.changed = 7;
        after.entries["b"] = {"b", revision};
        QCOMPARE(moved(true), QString("b"));
        QCOMPARE(moved(false), QString("b"));
        after.entries["b"].revision.born = 8; // it took a name that was just given up, or its number was given to a new file
        QCOMPARE(moved(true), QString("b"));
        QCOMPARE(moved(false), QString());
        after.entries["b"].revision.size = 9;
        QCOMPARE(moved(true), QString());
        after.entries["b"].revision.size = 6;
        after.entries["b"].revision.volume = 9;
        QCOMPARE(moved(true), QString());
    }
    void theShownPhotoTakesANameThatWasJustGivenUp() {
        QTemporaryDir root;
        const QString photos = root.filePath("photos"), a = photos + "/a.png", b = photos + "/b.png";
        QVERIFY(root.isValid() && QDir().mkpath(photos) && picture(a, Qt::red) && picture(b, Qt::blue));
        ViewerController viewer;
        viewer.open(a);
        QTRY_VERIFY_WITH_TIMEOUT(showing(viewer, a) && viewer.fileCount() == 2, kWait);
        QVERIFY(QFile::remove(b));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::rename(a, b), kWait); // the name is free once nobody reads that photo any more
        QTRY_VERIFY_WITH_TIMEOUT(showing(viewer, b), kWait);
        QCOMPARE(viewer.image().pixelColor(0, 0), QColor(Qt::red));
    }
    // A drive that makes its numbers up and changes them at every look.
    void numbersThatChangeByThemselves_data() {
        QTest::addColumn<bool>("lasting");
        QTest::newRow("made up") << false;
        QTest::newRow("as if they meant something") << true;
    }
    void numbersThatChangeByThemselves() {
        QFETCH(bool, lasting);
        detail::numbersForTesting = lasting ? +[](const std::filesystem::path&) { return Numbers::Lasting; } : +[](const std::filesystem::path&) { return Numbers::Unsure; };
        QTemporaryDir root;
        const QString photos = root.filePath("photos"), a = photos + "/a.png";
        QVERIFY(root.isValid() && QDir().mkpath(photos) && picture(a, Qt::red) && picture(photos + "/b.png", Qt::blue));
        std::atomic<int> looks{0};
        int reads = 0;
        fs_watch::ControllerTestHooks hooks;
        hooks.options.read = [&, photos](const QString& path, std::stop_token stop) {
            auto found = fs_watch::snapshot(path, stop);
            if (path != photos) return found;
            const int look = ++looks;
            for (auto& entry : found.entries) entry.revision.object += std::uint64_t(look) << 40;
            return found;
        };
        hooks.workerStarted = [&](QProcess*, const QString& purpose, const QString& file) { reads += purpose == "decode" && QFileInfo(file) == QFileInfo(a); };
        HookScope scope(hooks);
        ViewerController viewer;
        viewer.open(a);
        QTRY_VERIFY_WITH_TIMEOUT(showing(viewer, a) && viewer.fileCount() == 2, kWait);
        QSignalSpy told(&viewer, &ViewerController::filesInvalidated);
        const int before = reads;
        for (int i = 0; i < 3; ++i) { // each one has the folder looked at again
            const auto already = told.size();
            QVERIFY(writeBytes(photos + QString("/note%1.txt").arg(i), "a note"));
            QTRY_VERIFY_WITH_TIMEOUT(told.size() > already, kWait);
            QTRY_VERIFY_WITH_TIMEOUT(showing(viewer, a), kWait);
        }
        QVERIFY(looks.load() > 3);
        if (lasting) QVERIFY(reads > before); // where a number means something, another one is another file
        else QCOMPARE(reads, before);
    }
};
QTEST_MAIN(ShownFileIdentityTests)
#include "shown_file_identity_tests.moc"
