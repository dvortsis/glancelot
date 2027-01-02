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
#include <thread>
#include <tuple>
#include "../src/core/same_file.hpp"
#include "asset_group_internal.hpp"
#include "copy_safety.hpp"
#include "copy_safety_test_support.hpp"
#include "culling_controller.hpp"
#include "directory_scan.hpp"
#include "file_grid_wiring.hpp"
#include "glancelot/filmstrip_model.hpp"
#include "fs_monitor.hpp"
#include "fs_revision.hpp"
#include "fs_source_token.hpp"
#include "mutation_journal.hpp"
#include "operation_journal_internal.hpp"
#include "selection_export_service.hpp"
#include "sidecar_service.hpp"
#include "system_path_test_support.hpp"
#include "glancelot/copy_move_service.hpp"
#include "glancelot/directory_entry_model.hpp"
#include "glancelot/file_operation_service.hpp"
#include "glancelot/mutation_service.hpp"
#include "glancelot/seen_files.hpp"
#include "glancelot/thumbnail_service.hpp"
#include "glancelot/viewer_controller.hpp"
#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

using namespace glancelot;
using copy_safety::FaultPoint;
using cstest::entriesIn;
using cstest::writeBytes;
using detail::Numbers;
using detail::SeenMatch;
using Mode = CopyMoveService::TransferMode;
Q_DECLARE_METATYPE(glancelot::SeenFile)
Q_DECLARE_METATYPE(glancelot::detail::Numbers)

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

// What the grid says of files without a picture: kind, size and modified time.
QVariant listedNow(const QStringList& paths) {
    QHash<QString, SeenFile> files;
    for (const auto& path : paths) {
        SeenFile file = nowAt(path);
        file.identity = {};
        file.born = file.changed = 0;
        files.insert(QDir::cleanPath(path), file);
    }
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
// Each colour with a modified time of its own: two flat pictures can be equally long, and made within one tick of the clock.
bool picture(const QString& path, Qt::GlobalColor colour) {
    QImage image(64, 48, QImage::Format_RGB32);
    image.fill(colour);
    if (!image.save(path, "PNG")) return false;
    QFile file(path);
    return file.open(QIODevice::ReadWrite) && file.setFileTime(QDateTime::currentDateTime().addSecs(-3600 * (1 + int(colour))), QFileDevice::FileModificationTime);
}
SeenFile at(const QVariant& seen, const QString& path) { return SeenFiles::from(seen).find(path); }
constexpr detail::NumbersHook kLasting = [](const std::filesystem::path&) { return Numbers::Lasting; };
constexpr detail::NumbersHook kPlaces = [](const std::filesystem::path&) { return Numbers::Places; };
constexpr detail::NumbersHook kUnsure = [](const std::filesystem::path&) { return Numbers::Unsure; };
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
        QTest::addColumn<Numbers>("numbers");
        QTest::addColumn<bool>("bornTravels");
        QTest::addColumn<int>("expected");
        const SeenFile photo{{1, 10}, 100, 200, 300, 400, false, false, true};
        const auto with = [photo](const std::function<void(SeenFile&)>& change) { SeenFile other = photo; change(other); return other; };
        constexpr int L = 1, P = 2, U = 4; // what the numbers are worth: lasting, places, unsure
        const auto row = [&](const char* name, const SeenFile& then, const SeenFile& now, SeenMatch expected, int numbers = 7, int travels = -1) {
            for (const auto& [bit, worth, text] : {std::tuple{L, Numbers::Lasting, ""}, std::tuple{P, Numbers::Places, ", places"}, std::tuple{U, Numbers::Unsure, ", numbers made up"}}) for (const bool t : {true, false}) {
                if (!(numbers & bit) || (travels >= 0 && travels != int(t))) continue;
                QTest::addRow("%s%s%s", name, text, t ? ", creation time travels" : "") << then << now << worth << t << int(expected);
            }
        };
        const auto edited = with([](SeenFile& f) { f.changed = 201; f.modified = 301; f.bytes = 401; });
        row("untouched", photo, photo, SeenMatch::Same);
        row("edited", photo, edited, SeenMatch::Same, L);
        row("edited", photo, edited, SeenMatch::Changed, P | U); // the same number and creation time prove nothing there
        row("renamed and back", photo, with([](SeenFile& f) { f.changed = 201; }), SeenMatch::Same);
        const auto number = with([](SeenFile& f) { f.identity.file = 11; f.changed = 201; });
        row("another number, equal contents", photo, number, SeenMatch::Other, L);
        row("another number, equal contents", photo, number, SeenMatch::Same, P | U);
        const auto both = with([](SeenFile& f) { f.identity.file = 11; f.born = 101; }); // FAT under Linux: no change time of its own
        row("another number and creation time, equal contents", photo, both, SeenMatch::Other, P, 0);
        row("another number and creation time, equal contents", photo, both, SeenMatch::Same, P, 1);
        row("another number and creation time, equal contents", photo, both, SeenMatch::Same, U);
        row("another number and creation time, equal contents", photo, both, SeenMatch::Other, L);
        row("another number, no creation time then", with([](SeenFile& f) { f.born = 0; }), both, SeenMatch::Same, P | U);
        row("only another number", photo, with([](SeenFile& f) { f.identity.file = 11; }), SeenMatch::Other, L);
        row("another number and contents", photo, with([](SeenFile& f) { f.identity.file = 11; f.changed = 201; f.bytes = 401; }), SeenMatch::Other, L);
        row("another number and contents", photo, with([](SeenFile& f) { f.identity.file = 11; f.changed = 201; f.bytes = 401; }), SeenMatch::Changed, P | U);
        row("the drive was plugged in again", photo, with([](SeenFile& f) { f.identity.volume = 2; }), SeenMatch::Same);
        row("another drive", photo, with([](SeenFile& f) { f.identity.volume = 2; f.changed = 201; }), SeenMatch::Other, L);
        const auto born = with([](SeenFile& f) { f.born = 101; f.changed = 201; }), bornEdited = with([](SeenFile& f) { f.born = 101; f.changed = 201; f.modified = 301; });
        row("the number of a file that is gone", photo, born, SeenMatch::Other, L | P, 0);
        row("the number of a file that is gone", photo, born, SeenMatch::Same, U, 0);
        row("another creation time, equal contents", photo, born, SeenMatch::Same, L | P | U, 1);
        row("another creation time and contents", photo, bornEdited, SeenMatch::Changed, L | P | U, 1);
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
        row("another folder", folder, with([](SeenFile& f) { f.folder = true; f.bytes = 0; f.identity.file = 11; f.changed = 201; }), SeenMatch::Other, L);
        row("nothing known then", SeenFile{}, photo, SeenMatch::Same);
        // What a folder's listing says
        const auto listed = [&](const SeenFile& file) { SeenFile only = file; only.identity = {}; only.born = only.changed = 0; return only; };
        row("listed, untouched", listed(photo), photo, SeenMatch::Same);
        row("listed, edited", listed(photo), edited, SeenMatch::Changed);
        row("listed, another one alike in size and time", listed(photo), both, SeenMatch::Same);
        row("listed, a folder now", listed(photo), folder, SeenMatch::Other);
        row("listed, a folder with other contents", listed(folder), with([](SeenFile& f) { f.folder = true; f.bytes = 0; f.modified = 301; }), SeenMatch::Same);
        const auto link = with([](SeenFile& f) { f.link = true; });
        row("listed, a link", with([](SeenFile& f) { f = {}; f.link = f.known = true; }), link, SeenMatch::Same);
        row("listed, a link that is a photo now", listed(link), photo, SeenMatch::Other);
    }
    void whatCountsAsTheSameFile() {
        QFETCH(SeenFile, then);
        QFETCH(SeenFile, now);
        QFETCH(Numbers, numbers);
        QFETCH(bool, bornTravels);
        QFETCH(int, expected);
        QCOMPARE(int(detail::matchSeen(then, now, [&] { return numbers; }, bornTravels)), expected);
    }
    // A sync program can mark a file while nothing happens to it. Windows then says "link", though the file holds its contents itself.
    void aMark() {
        const SeenFile photo{{1, 10}, 100, 200, 300, 400, false, false, true};
        const auto match = [&](bool onlyMarked, Numbers numbers, const std::function<void(SeenFile&)>& change, bool gone = false) {
            SeenFile marked = photo;
            marked.link = true; marked.changed = 201;
            change(marked);
            const auto ask = [numbers] { return numbers; };
            return gone ? detail::matchSeen(marked, photo, ask, true, onlyMarked) : detail::matchSeen(photo, marked, ask, true, onlyMarked);
        };
        const auto nothing = [](SeenFile&) {};
        QVERIFY(match(true, Numbers::Lasting, nothing) == SeenMatch::Same);
        QVERIFY(match(true, Numbers::Lasting, nothing, true) == SeenMatch::Same);
        QVERIFY(match(false, Numbers::Lasting, nothing) == SeenMatch::Other); // it leads to another file now
        QVERIFY(match(true, Numbers::Unsure, nothing) == SeenMatch::Other);
        QVERIFY(match(true, Numbers::Lasting, [](SeenFile& f) { f.identity.file = 11; }) == SeenMatch::Other);
        QVERIFY(match(true, Numbers::Lasting, [](SeenFile& f) { f.born = 101; }) == SeenMatch::Other);
        QVERIFY(match(true, Numbers::Lasting, [](SeenFile& f) { f.folder = true; }) == SeenMatch::Other);
        SeenFile listed = photo, marked = photo; // a listing has no number: size and time decide
        listed.identity = {}; listed.born = listed.changed = 0;
        marked.link = true;
        const auto lasting = [] { return Numbers::Lasting; };
        QVERIFY(detail::matchSeen(listed, marked, lasting, true, true) == SeenMatch::Same);
        QVERIFY(detail::matchSeen(listed, marked, lasting, true, false) == SeenMatch::Other);
        marked.modified = 301;
        QVERIFY(detail::matchSeen(listed, marked, lasting, true, true) == SeenMatch::Changed);
    }
    void aMarkOnWindows_data() {
        QTest::addColumn<uint>("tag");
        QTest::addColumn<QString>("reason");
        QTest::addColumn<QString>("name");
        QTest::newRow("only a mark") << 0x00000123u << "" << "b.jpg";
        QTest::newRow("leads elsewhere") << 0x20000123u << "anotherFile" << "b.jpg";
        QTest::newRow("only a mark, a sidecar written since") << 0x00000123u << "" << "b.xmp";
        QTest::newRow("leads elsewhere, a sidecar written since") << 0x20000123u << "anotherFile" << "b.xmp";
    }
    void aMarkOnWindows() {
#ifdef Q_OS_WIN
        QFETCH(uint, tag);
        QFETCH(QString, reason);
        QFETCH(QString, name);
        Place place;
        QVERIFY(place.make({name}));
        const QString b = place.file(name);
        const bool sidecar = name == "b.xmp";
        const QVariant seen = sidecar ? listedNow({b}) : shownNow({b});
        if (sidecar) QVERIFY(writeBytes(b, "a sidecar of another length"));
        const pathtest::Tagged mark(b, tag);
        if (!nowAt(b).link) QSKIP("This drive takes no marks.");
        FileOperationService service(std::make_unique<FakeTrash>(place.bin));
        const auto summary = awaitMap(&service, &FileOperationService::planReady, [&] { return service.planScoped({b}, "grid", "file", seen); });
        QCOMPARE(said(summary).planned, reason.isEmpty() ? QStringList{name} : QStringList());
        QCOMPARE(said(summary).refused.value(name), reason);
#else
        QSKIP("Only Windows marks files.");
#endif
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
        if (told && (what == "written anew" || what == "edited") && was.born == 0 && nowAt(paths[1]).identity == was.identity) reason = "changedSinceSeen";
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
        QTest::newRow("another photo") << "another photo" << true << "It's another file by now";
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
        if (what == "edited" && nowAt(b).born == 0) error = "It changed after"; // as in theOthersGoOn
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
    // A companion belongs to the photo that was meant. It stays with a refused one, unless another photo of the selection has it too. A
    // sidecar stays even then, and the question names it with the photo.
    void companionsOfARefusedFile_data() {
        QTest::addColumn<QString>("command");
        QTest::addColumn<QStringList>("picked");
        QTest::addColumn<QStringList>("planned");
        for (const char* command : {"delete", "move", "copy"}) {
            QTest::addRow("%s, its own", command) << command << QStringList{"b.jpg", "c.jpg"} << QStringList{"c.jpg", "c.xmp"};
            // Only a copy may take the sidecar along, because it doesn't part it from the photo that stays.
            QTest::addRow("%s, shared", command) << command << QStringList{"b.cr2", "b.jpg"} << (qstrcmp(command, "copy") == 0 ? QStringList{"b.cr2", "b.xmp"} : QStringList{"b.cr2"});
        }
    }
    void companionsOfARefusedFile() {
        QFETCH(QString, command);
        QFETCH(QStringList, picked);
        QFETCH(QStringList, planned);
        Place place;
        QStringList names = picked + planned + QStringList{"b.cr2", "b.xmp"}, paths;
        names.removeDuplicates();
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
            summary = awaitMap(&service, &CopyMoveService::transferPlanReady, [&] { return service.planTransfer(paths, place.to, command == "move" ? Mode::Move : Mode::Copy, "asset", seen); });
        }
        QCOMPARE(said(summary).planned, planned);
        QCOMPARE(said(summary).refused, (QMap<QString, QString>{{"b.jpg", "anotherFile"}}));
        QCOMPARE(int(summary["rejected"].toList().size()), 1); // named once
        QCOMPARE(summary["rejected"].toList()[0].toMap()["sidecars"].toString(), command == "copy" ? QString() : QString("b.xmp"));
    }
    // b.jpg and b.cr2 are a pair, and another file has the name b.cr2 by now. A sidecar that may belong to it stays with it, unless
    // the command is a copy. The one that belongs to b.jpg alone goes along.
    void aPairWithARefusedHalf_data() {
        QTest::addColumn<QString>("command");
        QTest::addColumn<bool>("both"); // the selection, or b.jpg alone
        for (const char* command : {"delete", "move", "copy"}) for (const bool both : {false, true})
            QTest::addRow("%s, %s", command, both ? "both selected" : "one selected") << command << both;
        QTest::newRow("rename, one selected") << "rename" << false;
    }
    void aPairWithARefusedHalf() {
        QFETCH(QString, command);
        QFETCH(bool, both);
        Place place;
        const QStringList all{"b.cr2", "b.cr2.xmp", "b.jpg", "b.jpg.xmp", "b.xmp"};
        QVERIFY(place.make(all));
        const QString jpg = place.file("b.jpg"), raw = place.file("b.cr2");
        const QStringList paths = both ? QStringList{jpg, raw} : QStringList{jpg};
        const QVariant seen = shownNow({jpg, raw});
        QVERIFY(QFile::rename(raw, place.away + "/b.cr2") && QFile::rename(place.away + "/other.jpg", raw));
        if (command == "rename") { // nothing of the pair
            MutationService service;
            quint64 id = 0;
            const auto summary = awaitMap(&service, &MutationService::renamePlanReady, [&] { return id = service.planRename(jpg, "new.jpg", "asset", seen); });
            QVERIFY2(!summary.isEmpty(), "no preview");
            QVERIFY(!service.confirmRename(id));
            QCOMPARE(entriesIn(place.from), all);
            return;
        }
        const bool copy = command == "copy";
        const QStringList planned = copy ? QStringList{"b.cr2.xmp", "b.jpg", "b.jpg.xmp", "b.xmp"} : QStringList{"b.jpg", "b.jpg.xmp"};
        const auto check = [&](const QVariantMap& summary) {
            QCOMPARE(said(summary).planned, planned);
            QCOMPARE(said(summary).refused, (QMap<QString, QString>{{"b.cr2", "anotherFile"}}));
            QCOMPARE(int(summary["rejected"].toList().size()), 1);
            QCOMPARE(summary["rejected"].toList()[0].toMap()["sidecars"].toString(), copy ? QString() : QString("b.cr2.xmp, b.xmp"));
            QStringList left; // what the list of companions says of them
            for (const auto& row : summary["companions"].toList())
                if (!row.toMap()["included"].toBool() && row.toMap()["name"].toString() != "b.cr2") left << row.toMap()["name"].toString();
                else if (row.toMap()["name"].toString() == "b.cr2") QVERIFY(!row.toMap()["included"].toBool());
            left.sort();
            QCOMPARE(left, copy ? QStringList() : (QStringList{"b.cr2.xmp", "b.xmp"}));
        };
        quint64 id = 0;
        if (command == "delete") {
            FileOperationService service(std::make_unique<FakeTrash>(place.bin));
            check(awaitMap(&service, &FileOperationService::planReady, [&] { return id = service.planScoped(paths, "grid", "asset", seen); }));
            if (QTest::currentTestFailed()) return;
            QSignalSpy done(&service, &FileOperationService::finished);
            QVERIFY(service.confirm(id));
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, kWait);
        } else {
            CopyMoveService service;
            check(awaitMap(&service, &CopyMoveService::transferPlanReady, [&] { return id = service.planTransfer(paths, place.to, copy ? Mode::Copy : Mode::Move, "asset", seen); }));
            if (QTest::currentTestFailed()) return;
            QSignalSpy done(&service, &CopyMoveService::batchFinished);
            QVERIFY(service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth, false));
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, kWait);
            QCOMPARE(done[0][2].toInt(), 0);
        }
        QCOMPARE(entriesIn(command == "delete" ? place.bin : place.to), planned);
        QCOMPARE(entriesIn(place.from), copy ? all : (QStringList{"b.cr2", "b.cr2.xmp", "b.xmp"}));
        QCOMPARE(bytesOf(raw), QByteArray("another photo"));
    }
    // A sidecar goes with its photo by name, whatever another program has written into it. The other photo of a pair has to be the
    // one that was seen itself.
    void companionsOfAProvenFile_data() {
        QTest::addColumn<QString>("command");
        QTest::addColumn<QString>("companion");
        QTest::addColumn<bool>("replaced"); // saved by writing a new file and giving it the name
        QTest::addColumn<bool>("listed");   // size and time are all that was seen of it
        QTest::addColumn<QString>("reason");
        for (const char* command : {"delete", "copy"}) for (const bool replaced : {false, true}) for (const bool listed : {false, true}) {
            const char* how = replaced ? "saved by replacing" : "edited";
            const char* seen = listed ? "from the listing" : "from its picture";
            QTest::addRow("%s, a sidecar, %s, %s", command, how, seen) << command << "b.xmp" << replaced << listed << "";
            QTest::addRow("%s, a photo, %s, %s", command, how, seen) << command << "b.cr2" << replaced << listed << (listed ? "changedSinceSeen" : replaced ? "anotherFile" : "");
        }
    }
    void companionsOfAProvenFile() {
        QFETCH(QString, command);
        QFETCH(QString, companion);
        QFETCH(bool, replaced);
        QFETCH(bool, listed);
        QFETCH(QString, reason);
        Place place;
        QVERIFY(place.make({"b.jpg", companion}));
        const QString b = place.file("b.jpg"), other = place.file(companion);
        if (!replaced && companion == "b.cr2" && nowAt(other).born == 0) reason = "changedSinceSeen"; // without a creation time a number proves nothing
        const SeenFile photo = nowAt(b);
        SeenFile file = nowAt(other);
        if (listed) { file.identity = {}; file.born = file.changed = 0; }
        const QVariant seen = QVariant::fromValue(SeenFiles([=](const QString& path) { return QDir::cleanPath(path) == b ? photo : QDir::cleanPath(path) == other ? file : SeenFile{}; }));
        if (replaced) QVERIFY(writeBytes(place.away + "/new", "written by another program") && QFile::rename(other, place.away + "/old") && QFile::rename(place.away + "/new", other));
        else { QFile out(other); QVERIFY(out.open(QIODevice::Append) && out.write(" and an edit") > 0); }
        QVariantMap summary;
        if (command == "delete") {
            FileOperationService service(std::make_unique<FakeTrash>(place.bin));
            summary = awaitMap(&service, &FileOperationService::planReady, [&] { return service.planScoped({b}, "grid", "asset", seen); });
        } else {
            CopyMoveService service;
            summary = awaitMap(&service, &CopyMoveService::transferPlanReady, [&] { return service.planTransfer({b}, place.to, Mode::Copy, "asset", seen); });
        }
        QStringList planned{"b.jpg"};
        if (reason.isEmpty()) planned << companion;
        planned.sort();
        QCOMPARE(said(summary).planned, planned);
        QCOMPARE(said(summary).refused.value(companion), reason);
    }
    // A mark writes the sidecar, and the folder isn't listed again for it. Who then selects everything takes the new marks along, and
    // also who had selected it before.
    void aMarkBesideTheSelection_data() {
        QTest::addColumn<QString>("command");
        QTest::addColumn<QString>("scope");
        QTest::addColumn<QString>("order");
        for (const char* command : {"delete", "move", "copy", "export", "rename"}) for (const char* scope : {"file", "asset"}) {
            if (qstrcmp(scope, "asset") == 0 && (qstrcmp(command, "export") == 0 || qstrcmp(command, "rename") == 0)) continue; // they go file by file
            for (const char* order : {"marked, then selected", "selected, then marked", "selected, marked, listed again"})
                QTest::addRow("%s, %s, %s", command, scope, order) << command << scope << order;
        }
    }
    void aMarkBesideTheSelection() {
        QFETCH(QString, command);
        QFETCH(QString, scope);
        QFETCH(QString, order);
        Place place;
        QVERIFY(place.make({}));
        const QString a = place.file("a.png"), b = place.file("b.png"), sidecar = place.file("a.xmp"), journals = place.root.filePath("profile/journal");
        const QByteArray before = "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
                                  "<rdf:Description rdf:about=\"\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\" dc:format=\"image/png\"/></rdf:RDF></x:xmpmeta>";
        QVERIFY(picture(a, Qt::red) && picture(b, Qt::blue) && writeBytes(sidecar, before));
        {
            QFile file(sidecar); // older than the mark by more than any clock's tick
            QVERIFY(file.open(QIODevice::ReadWrite) && file.setFileTime(QDateTime::currentDateTime().addSecs(-3600), QFileDevice::FileModificationTime));
        }
        qputenv("GLANCELOT_CONFIG_DIR", place.root.filePath("profile/config").toUtf8());
        const auto close = qScopeGuard([] { mutation_journal::install(nullptr); setHiddenItemsListed(false); qunsetenv("GLANCELOT_CONFIG_DIR"); }); // before its folder goes
        QVERIFY(QDir().mkpath(place.root.filePath("profile/config")));
        mutation_journal::install(mutation_journal::adapt(journal::OperationJournal::open(journals, nullptr), journals));
        DirectoryEntryModel grid;
        auto viewer = std::make_unique<ViewerController>();
        file_grid_wiring::followViewer(*viewer, grid);
        viewer->setHiddenItemsShown(true); // the grid lists the sidecar too
        grid.setActive(true);
        viewer->open(a);
        const auto listed = [&] { return !grid.loading() && grid.count() == 3; };
        QTRY_VERIFY_WITH_TIMEOUT(showing(*viewer, a) && listed() && at(viewer->seenFiles(), b) == nowAt(b), kWait); // it has looked at the folder
        auto* culling = qobject_cast<CullingController*>(viewer->culling());
        QVERIFY(culling);

        if (order != "marked, then selected") grid.selectAll();
        QVERIFY(culling->mark("rate-5", {a}) > 0);
        QTRY_VERIFY_WITH_TIMEOUT(!viewer->sidecarService()->pendingEdit(a) && bytesOf(sidecar).contains("Rating"), kWait);
        if (order == "marked, then selected") grid.selectAll();
        if (order == "selected, marked, listed again") {
            grid.refresh();
            QTRY_VERIFY_WITH_TIMEOUT(listed() && grid.ticksBehind() != 0, kWait);
        }
        const QByteArray written = bytesOf(sidecar);
        QVERIFY(written != before);
        QStringList paths = grid.selectedPaths(), all{"a.png", "a.xmp", "b.png"};
        QCOMPARE(int(paths.size()), 3);
        const QVariant seen = grid.seenFiles();
        // Else this says nothing: what the grid knows of the sidecar is from before the mark.
        QVERIFY(detail::matchSeen(at(seen, sidecar), nowAt(sidecar), [] { return Numbers::Lasting; }) == SeenMatch::Changed);
        viewer.reset(); // it would follow the files that go

        const QMap<QString, QString> none;
        quint64 id = 0;
        if (command == "export") {
            SelectionExportService service;
            const auto summary = awaitMap(&service, &SelectionExportService::prepared, [&] { return service.prepare(paths, seen); });
            QCOMPARE(summary["files"].toInt(), 3);
            QCOMPARE(summary["notSeen"].toInt(), 0);
            const QString list = place.root.filePath("list.txt");
            const auto result = awaitMap(&service, &SelectionExportService::finished, [&] { return service.start({{"destination", list}, {"format", "paths"}}); });
            QCOMPARE(result["status"].toString(), QString("written"));
            QVERIFY(bytesOf(list).contains("a.xmp"));
        } else if (command == "rename") {
            MutationService service;
            const auto summary = awaitMap(&service, &MutationService::renamePlanReady, [&] { return id = service.planRename(sidecar, "new.xmp", scope, seen); });
            QVERIFY2(!summary.isEmpty(), "no preview");
            QCOMPARE(summary["error"].toString(), QString());
            QVERIFY(service.confirmRename(id));
            QTRY_COMPARE_WITH_TIMEOUT(bytesOf(place.file("new.xmp")), written, kWait);
        } else if (command == "delete") {
            FileOperationService service(std::make_unique<FakeTrash>(place.bin));
            const auto summary = awaitMap(&service, &FileOperationService::planReady, [&] { return id = service.planScoped(paths, "grid", scope, seen); });
            QCOMPARE(said(summary).refused, none);
            QCOMPARE(said(summary).planned, all);
            QSignalSpy done(&service, &FileOperationService::finished);
            QVERIFY(service.confirm(id));
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, kWait);
            QCOMPARE(entriesIn(place.bin), all);
            QCOMPARE(bytesOf(place.bin + "/a.xmp"), written);
        } else {
            CopyMoveService service;
            const auto mode = command == "move" ? Mode::Move : Mode::Copy;
            const auto summary = awaitMap(&service, &CopyMoveService::transferPlanReady, [&] { return id = service.planTransfer(paths, place.to, mode, scope, seen); });
            QCOMPARE(said(summary).refused, none);
            QCOMPARE(said(summary).planned, all);
            QSignalSpy done(&service, &CopyMoveService::batchFinished);
            QVERIFY(service.confirmTransfer(id, CopyMoveService::CollisionPolicy::RenameBoth, false));
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, kWait);
            QCOMPARE(done[0][2].toInt(), 0);
            QCOMPARE(entriesIn(place.to), all);
            QCOMPARE(bytesOf(place.to + "/a.xmp"), written);
        }
    }
    // The .xmp file stays with the file that was meant, and is named with it. So for a file that is in no set, too.
    void aRefusedFileOfNoSetKeepsItsSidecar_data() { QTest::addColumn<bool>("move"); QTest::newRow("delete") << false; QTest::newRow("move") << true; }
    void aRefusedFileOfNoSetKeepsItsSidecar() {
        QFETCH(bool, move);
        Place place;
        QVERIFY(place.make({"a.jpg", "b.psd", "b.xmp"}));
        const QString b = place.file("b.psd");
        const QVariant seen = shownNow({place.file("a.jpg"), b});
        QVERIFY(QFile::rename(b, place.away + "/b.psd") && QFile::rename(place.away + "/other.jpg", b));
        const QStringList paths{place.file("a.jpg"), b};
        FileOperationService bin(std::make_unique<FakeTrash>(place.bin));
        CopyMoveService transfer;
        const auto summary = move ? awaitMap(&transfer, &CopyMoveService::transferPlanReady, [&] { return transfer.planTransfer(paths, place.to, Mode::Move, "sidecars", seen); })
                                  : awaitMap(&bin, &FileOperationService::planReady, [&] { return bin.planScoped(paths, "grid", "sidecars", seen); });
        QCOMPARE(said(summary).planned, QStringList{"a.jpg"});
        QCOMPARE(said(summary).refused, (QMap<QString, QString>{{"b.psd", "anotherFile"}}));
        QCOMPARE(summary["rejected"].toList().at(0).toMap()["sidecars"].toString(), QString("b.xmp"));
    }
    // Only a sidecar goes by its name, and only while that is a file. Everything else has to be what was shown.
    void onlyASidecarGoesByItsName_data() {
        QTest::addColumn<QString>("command");
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("what");
        QTest::addColumn<QString>("reason");
        for (const char* command : {"delete", "move", "copy", "export", "rename"}) {
            const bool list = qstrcmp(command, "export") == 0;
            QTest::addRow("%s, a sidecar, edited", command) << command << "b.xmp" << "edited" << "";
            QTest::addRow("%s, a sidecar, replaced", command) << command << "b.xmp" << "replaced" << "";
            QTest::addRow("%s, a sidecar in capitals, edited", command) << command << "b.XMP" << "edited" << "";
            QTest::addRow("%s, a sidecar, a folder now", command) << command << "b.xmp" << "a folder" << (list ? "anotherFile" : "anotherFolder");
            QTest::addRow("%s, a folder, a file now", command) << command << "b.xmp" << "a folder before" << "anotherFile";
            QTest::addRow("%s, a photo, edited", command) << command << "b.jpg" << "edited" << "changedSinceSeen";
            QTest::addRow("%s, a photo with such a name, edited", command) << command << "b.xmp.jpg" << "edited" << "changedSinceSeen";
            QTest::addRow("%s, a copy with such a name, edited", command) << command << "b.xmp.bak" << "edited" << "changedSinceSeen";
#ifdef Q_OS_UNIX
            QTest::addRow("%s, a sidecar, a link now", command) << command << "b.xmp" << "a link" << "anotherFile";
            QTest::addRow("%s, a link, a sidecar now", command) << command << "b.xmp" << "a link before" << "anotherFile";
            QTest::addRow("%s, a sidecar, a pipe now", command) << command << "b.xmp" << "a pipe" << (qstrcmp(command, "delete") == 0 ? "special" : "changedSinceSeen");
#endif
        }
    }
    void onlyASidecarGoesByItsName() {
        QFETCH(QString, command);
        QFETCH(QString, name);
        QFETCH(QString, what);
        QFETCH(QString, reason);
        Place place;
        QVERIFY(place.make({"a.jpg"}));
        const QString a = place.file("a.jpg"), file = place.file(name), other = place.away + "/other.jpg";
        if (what == "a folder before") QVERIFY(QDir().mkdir(file));
        else if (what == "a link before") QVERIFY(QFile::link(other, file));
        else QVERIFY(writeBytes(file, "as it was listed"));
        const QVariant seen = listedNow({a, file});
        QVERIFY(at(seen, file).known);
        if (what == "a folder before") QVERIFY(QDir().rmdir(file) && writeBytes(file, "a file by now"));
        else if (what == "edited") { QFile out(file); QVERIFY(out.open(QIODevice::Append) && out.write(" and an edit") == 12); }
        else QVERIFY(QFile::remove(file));
        if (what == "replaced" || what == "a link before") QVERIFY(writeBytes(file, "written anew, and longer"));
        if (what == "a folder") QVERIFY(QDir().mkdir(file));
        if (what == "a link") QVERIFY(QFile::link(other, file));
#ifdef Q_OS_UNIX
        if (what == "a pipe") QVERIFY(::mkfifo(QFile::encodeName(file).constData(), 0600) == 0);
#endif
        const QStringList paths{a, file};
        QStringList planned{"a.jpg"};
        if (reason.isEmpty()) planned << name;
        const QMap<QString, QString> refused = reason.isEmpty() ? QMap<QString, QString>{} : QMap<QString, QString>{{name, reason}};
        if (command == "export") {
            SelectionExportService service;
            const auto summary = awaitMap(&service, &SelectionExportService::prepared, [&] { return service.prepare(paths, seen); });
            QCOMPARE(summary["files"].toInt(), int(planned.size()));
            QCOMPARE(summary["notSeen"].toInt(), int(refused.size()));
            const auto result = awaitMap(&service, &SelectionExportService::finished, [&] { return service.start({{"destination", place.root.filePath("list.txt")}, {"format", "paths"}}); });
            const auto skipped = result["skipped"].toList();
            QCOMPARE(int(skipped.size()), int(refused.size()));
            if (!skipped.isEmpty()) QCOMPARE(skipped[0].toMap()["reason"].toString(), reason);
        } else if (command == "rename") {
            MutationService service;
            const auto summary = awaitMap(&service, &MutationService::renamePlanReady, [&] { return service.planRename(file, "new" + QFileInfo(name).suffix().prepend('.'), "file", seen); });
            QVERIFY2(!summary.isEmpty(), "no preview");
            const QString found = summary["error"].toString();
            const QString text = reason == "anotherFile" ? "It's another file by now" : reason == "anotherFolder" ? "It's another folder by now" : "It changed after";
            QVERIFY2(reason.isEmpty() ? found.isEmpty() : found.startsWith(text), qPrintable(found));
        } else for (const QString& scope : {QString("file"), QString("asset")}) {
            QVariantMap summary;
            if (command == "delete") {
                FileOperationService service(std::make_unique<FakeTrash>(place.bin));
                summary = awaitMap(&service, &FileOperationService::planReady, [&] { return service.planScoped(paths, "grid", scope, seen); });
            } else {
                CopyMoveService service;
                summary = awaitMap(&service, &CopyMoveService::transferPlanReady, [&] { return service.planTransfer(paths, place.to, command == "move" ? Mode::Move : Mode::Copy, scope, seen); });
            }
            QCOMPARE(said(summary).planned, planned);
            QCOMPARE(said(summary).refused, refused);
        }
    }
    // A delete or a move leaves the sidecar of a refused photo where it is and names it with the photo, also if the sidecar was selected
    // itself. Only a photo that the same command refuses holds it back. A copy parts nothing and takes it.
    void aSelectedSidecarOfAPhotoThatStays_data() {
        QTest::addColumn<QString>("command");
        QTest::addColumn<QString>("scope");
        QTest::addColumn<QString>("what");
        for (const char* command : {"delete", "move", "copy"}) for (const char* scope : {"file", "asset"})
            for (const char* what : {"both selected", "both selected, in another spelling", "alone", "its photo is gone", "a folder with such a name"})
                QTest::addRow("%s, %s, %s", command, scope, what) << command << scope << what;
    }
    void aSelectedSidecarOfAPhotoThatStays() {
        QFETCH(QString, command);
        QFETCH(QString, scope);
        QFETCH(QString, what);
        Place place;
        QVERIFY(place.make({"b.jpg"}));
        const QString photo = place.file("b.jpg"), sidecar = place.file("b.xmp");
        QVERIFY(what == "a folder with such a name" ? QDir().mkdir(sidecar) : writeBytes(sidecar, "as it was listed"));
        const QVariant seen = listedNow({photo, sidecar});
        const bool gone = what == "its photo is gone", alone = what == "alone", folder = what == "a folder with such a name";
        QVERIFY(gone ? QFile::remove(photo) : place.happen("another photo"));
        if (!folder) QVERIFY(writeBytes(sidecar, "written since then"));
        QStringList paths{sidecar};
        if (!alone) paths.prepend(photo);
        if (what.endsWith("spelling")) for (QString& path : paths) path.replace("/photos/", "/photos/../photos/");
        // Alone, the scope "asset" brings the photo along, and then the command refuses it as well.
        const bool refused = !gone && (!alone || scope == "asset"), stays = refused && !folder && command != "copy";
        QVariantMap summary;
        if (command == "delete") {
            FileOperationService service(std::make_unique<FakeTrash>(place.bin));
            summary = awaitMap(&service, &FileOperationService::planReady, [&] { return service.planScoped(paths, "grid", scope, seen); });
        } else {
            CopyMoveService service;
            summary = awaitMap(&service, &CopyMoveService::transferPlanReady, [&] { return service.planTransfer(paths, place.to, command == "move" ? Mode::Move : Mode::Copy, scope, seen); });
        }
        QCOMPARE(said(summary).planned, stays ? QStringList() : QStringList{"b.xmp"});
        QCOMPARE(said(summary).refused, refused || gone ? (QMap<QString, QString>{{"b.jpg", gone ? "missing" : "changedSinceSeen"}}) : (QMap<QString, QString>()));
        QCOMPARE(int(summary["rejected"].toList().size()), refused || gone ? 1 : 0); // named once
        QCOMPARE(summary["rejected"].toList().value(0).toMap()["sidecars"].toString(), stays ? QString("b.xmp") : QString());
    }
    // A newer question ends the one that is still being prepared, also while it asks what was seen.
    void aPlanThatIsStopped() {
        Place place;
        QVERIFY(place.make());
        std::atomic<int> asked{0};
        std::atomic<bool> go{false};
        {
            FileOperationService service(std::make_unique<FakeTrash>(place.bin));
            const auto end = qScopeGuard([&] { go = true; }); // before the service, which waits for its workers
            const QVariant seen = QVariant::fromValue(SeenFiles([&](const QString&) {
                ++asked;
                while (!go) std::this_thread::yield();
                return SeenFile{};
            }));
            QVERIFY(service.planScoped({place.file("a.jpg"), place.file("b.jpg"), place.file("c.jpg")}, "grid", "file", seen) != 0);
            QTRY_COMPARE_WITH_TIMEOUT(asked.load(), 1, kWait);
            QVERIFY(service.planScoped({place.file("a.jpg")}, "grid", "file") != 0);
        }
        QCOMPARE(asked.load(), 1);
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
    // Without a picture: kind, size and modified time, in the units of what they are compared with. No file is opened for it.
    void theListingSaysWhatItFound() {
        Place place;
        QVERIFY(place.make() && QDir().mkdir(place.file("folder")));
        QStringList names{"a.jpg", "b.jpg", "c.jpg", "folder"};
#ifdef Q_OS_UNIX
        QVERIFY(QFile::link(place.away + "/other.jpg", place.file("link.jpg")));
        names << "link.jpg";
#endif
        DirectoryEntryModel grid;
        grid.setDirectory(place.from);
        grid.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading() && grid.count() == int(names.size()), kWait);
        const QVariant before = grid.seenFiles();
        const auto match = [](const SeenFile& then, const SeenFile& now) { return detail::matchSeen(then, now, [] { return Numbers::Lasting; }); };
        for (const auto& name : names) {
            const SeenFile found = at(before, place.file(name)), now = nowAt(place.file(name));
            QVERIFY2(found.known && found.identity.file == 0 && match(found, now) == SeenMatch::Same, qPrintable(name));
            if (!found.folder && !found.link) QVERIFY2(found.modified == now.modified && found.bytes == now.bytes, qPrintable(name));
        }
        QVERIFY(!at(before, place.file("none.jpg")).known);
#ifdef Q_OS_LINUX
        QVERIFY(!at(before, place.file("A.JPG")).known);
#endif
        const QString b = place.file("b.jpg");
        QVERIFY(place.happen("another photo"));
        QVERIFY(match(at(grid.seenFiles(), b), nowAt(b)) == SeenMatch::Changed);
        grid.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(match(at(grid.seenFiles(), b), nowAt(b)) == SeenMatch::Same, kWait);
        QVERIFY(match(at(before, b), nowAt(b)) == SeenMatch::Changed); // a question that is open keeps its own
        QVERIFY(QFile::remove(b) && QDir().mkdir(b));
        QVERIFY(match(at(grid.seenFiles(), b), nowAt(b)) == SeenMatch::Other);
        grid.setDirectory(place.to);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading() && grid.count() == 0, kWait);
        QVERIFY(!at(grid.seenFiles(), b).known);
    }
    void everyRowOfALargeFolder() {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        constexpr int kRows = 100000;
        directory_scan::Request request;
        request.directory = root.path();
        request.limit = kRows;
        int edited = -1;
        request.enumerator = [&](const std::filesystem::path& folder, bool, std::stop_token, std::size_t, const directory_scan::Sink& sink) {
            for (int i = 0; i < kRows; ++i) sink({folder / ("n" + std::to_string(i) + ".jpg"), EntryKind::Image, false, false, {1000, std::uintmax_t(i == edited ? 0 : i + 1), true}});
            return directory_scan::Outcome{};
        };
        const auto first = directory_scan::scan(request, nullptr, {});
        QVERIFY(first.facts && !first.identities.complete && first.changed.empty()); // too many to follow names
        const auto key = [&](int i) { return directory_scan::keyFor(root.path() + QString("/n%1.jpg").arg(i)); };
        for (const int i : {0, 50000, kRows - 1}) QCOMPARE(first.facts->find(key(i)).bytes, std::uintmax_t(i + 1));
        request.shown = first.facts;
        edited = 70000;
        const auto second = directory_scan::scan(request, nullptr, {});
        QCOMPARE(int(second.changed.size()), 1);
        QCOMPARE(second.changed[0].first, key(edited));
        QCOMPARE(second.changed[0].second.bytes, std::uintmax_t(edited + 1)); // what was shown
    }
    // More files than are listed, so the rows on screen stay as they are. So does what they stand for.
    void moreFilesThanAreListed() {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        std::atomic<int> looks{0};
        const auto restore = qScopeGuard([] { directory_scan::testSeam = {}; });
        directory_scan::testSeam.enumerator = [&](const std::filesystem::path& folder, bool, std::stop_token, std::size_t, const directory_scan::Sink& sink) {
            sink({folder / "b.jpg", EntryKind::Image, false, false, {1000, std::uintmax_t(++looks), true}});
            directory_scan::Outcome cut;
            cut.truncated = true;
            return cut;
        };
        DirectoryEntryModel grid;
        grid.setDirectory(root.path());
        grid.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading() && grid.count() == 1, kWait);
        grid.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading() && looks == 2, kWait);
        QCOMPARE(at(grid.seenFiles(), root.path() + "/b.jpg").bytes, std::uintmax_t(1));
    }
    // The record of a tile belongs to its picture. Through the shipped wiring, with the real decoder.
    void aTileStandsForTheFileOfItsPicture() {
        Place place;
        QVERIFY(place.make({"a.jpg", "c.jpg"}) && picture(place.file("b.png"), Qt::red) && picture(place.away + "/other.png", Qt::blue));
        const QString b = place.file("b.png");
        QString decoder = QCoreApplication::applicationDirPath() + "/glancelot-decoder";
#ifdef Q_OS_WIN
        decoder += ".exe";
#endif
        ThumbnailService thumbnails(decoder);
        const auto stop = qScopeGuard([&] { thumbnails.shutdown(); });
        FilmstripModel filmstrip;
        DirectoryEntryModel grid;
        file_grid_wiring::followThumbnails(thumbnails, filmstrip, grid);
        grid.setDirectory(place.from);
        grid.setActive(true);
        const auto listed = [&] { return !grid.loading() && grid.count() == 3; };
        QTRY_VERIFY_WITH_TIMEOUT(listed(), kWait);
        // The file changes between the listing and the thumbnail: what the picture was read from counts.
        QVERIFY(QFile::rename(b, place.away + "/first.png") && QFile::rename(place.away + "/other.png", b));
        QStringList order;
        connect(&thumbnails, &ThumbnailService::pictureRead, &grid, [&](const QString& path) { order << "read " + QFileInfo(path).fileName(); });
        connect(&thumbnails, &ThumbnailService::ready, &grid, [&] { order << "ready"; });
        const auto epoch = grid.epoch();
        QVERIFY(thumbnails.request(b, 64, epoch) != 0);
        QTRY_COMPARE_WITH_TIMEOUT(order, (QStringList{"read b.png", "ready"}), kWait);
        const SeenFile shown = nowAt(b);
        QVERIFY(shown.known && at(grid.seenFiles(), b) == shown);
        // Another order, and the listing finds the same file as the picture: nothing is asked for again.
        grid.setSort("name", true);
        QTRY_VERIFY_WITH_TIMEOUT(listed(), kWait);
        QCOMPARE(grid.epoch(), epoch);
        QVERIFY(at(grid.seenFiles(), b) == shown);
        QVERIFY(QFile::rename(b, place.away + "/second.png") && QFile::rename(place.away + "/first.png", b));
        QVERIFY(at(grid.seenFiles(), b) == shown);
        // Nobody has reported that, but the listing finds another file than the one on the tile: a new picture.
        grid.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(listed(), kWait);
        QCOMPARE(grid.epoch(), epoch + 1);
        QVERIFY(detail::sameContents(at(grid.seenFiles(), b), nowAt(b)));
        grid.pictureRead(b, epoch, shown); // too late
        QVERIFY(detail::sameContents(at(grid.seenFiles(), b), nowAt(b)));
        QVERIFY(thumbnails.request(b, 64, grid.epoch()) != 0);
        QTRY_VERIFY_WITH_TIMEOUT(at(grid.seenFiles(), b) == nowAt(b), kWait);
    }
    void twoSizesOfOnePicture() {
        Place place;
        QVERIFY(place.make());
        const QString b = place.file("b.jpg");
        DirectoryEntryModel grid;
        const SeenFile first = nowAt(b);
        SeenFile edited = first;
        edited.modified += 1; edited.changed += 1;
        grid.pictureRead(b, grid.epoch(), first);
        grid.pictureRead(b, grid.epoch(), edited);
        QVERIFY(at(grid.seenFiles(), b) == first);
        QVERIFY(place.happen("another photo"));
        const SeenFile other = nowAt(b);
        grid.pictureRead(b, grid.epoch(), other); // the tile can show either
        for (const auto& file : {first, other}) QVERIFY(detail::matchSeen(at(grid.seenFiles(), b), file, [] { return Numbers::Lasting; }) == SeenMatch::Other);
        grid.invalidate();
        grid.pictureRead(b, grid.epoch(), other);
        QVERIFY(at(grid.seenFiles(), b) == other);
    }
    // A selected row stays selected when another file takes its name. It means the file that was selected, until its tile has shown the other.
    void aTickMeansTheFileThatWasTicked_data() {
        QTest::addColumn<bool>("byPicture");
        QTest::addColumn<bool>("hidden");
        for (const bool byPicture : {false, true}) for (const bool hidden : {false, true})
            QTest::addRow("%s, %s", byPicture ? "with a picture" : "without one", hidden ? "hidden and shown" : "listed again") << byPicture << hidden;
    }
    void aTickMeansTheFileThatWasTicked() {
        QFETCH(bool, byPicture);
        QFETCH(bool, hidden);
        Place place;
        QVERIFY(place.make());
        const QString b = place.file("b.jpg");
        DirectoryEntryModel grid;
        grid.setDirectory(place.from);
        grid.setActive(true);
        const auto listed = [&] { return !grid.loading() && grid.count() == 3; };
        QTRY_VERIFY_WITH_TIMEOUT(listed(), kWait);
        if (byPicture) grid.pictureRead(b, grid.epoch(), nowAt(b));
        grid.selectAll();
        QVERIFY(place.happen("another photo"));
        if (byPicture) grid.invalidate();
        if (hidden) { grid.setActive(false); grid.setActive(true); } else grid.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(listed(), kWait);
        QCOMPARE(grid.selectedCount(), 3);
        QVERIFY(grid.ticksBehind() != 0);
        FileOperationService service(std::make_unique<FakeTrash>(place.bin));
        const auto plan = [&] { return said(awaitMap(&service, &FileOperationService::planReady, [&] { return service.planScoped(grid.selectedPaths(), "grid", "file", grid.seenFiles()); })); };
        const QStringList all{"a.jpg", "b.jpg", "c.jpg"}, others{"a.jpg", "c.jpg"};
        const Said first = plan();
        QCOMPARE(first.planned, others);
        QCOMPARE(first.refused, (QMap<QString, QString>{{"b.jpg", byPicture ? "anotherFile" : "changedSinceSeen"}}));
        grid.tileShown(b); // still with the earlier picture
        QCOMPARE(plan().planned, others);
        grid.pictureRead(b, grid.epoch(), nowAt(b)); // the new one is there, and not on screen yet
        QCOMPARE(plan().planned, others);
        grid.tileShown(b);
        QCOMPARE(grid.ticksBehind(), 0);
        QCOMPARE(plan().planned, all);
    }
    void tickedAgain_data() {
        QTest::addColumn<QString>("how");
        for (const char* how : {"alone", "off and on", "all of them", "a range"}) QTest::newRow(how) << how;
    }
    void tickedAgain() {
        QFETCH(QString, how);
        Place place;
        QVERIFY(place.make());
        const QString b = place.file("b.jpg");
        DirectoryEntryModel grid;
        grid.setDirectory(place.from);
        grid.setActive(true);
        const auto listed = [&] { return !grid.loading() && grid.count() == 3; };
        QTRY_VERIFY_WITH_TIMEOUT(listed(), kWait);
        const int row = grid.rowOf(b);
        grid.select(row);
        QVERIFY(place.happen("another photo"));
        grid.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(listed(), kWait);
        QVERIFY(!detail::sameContents(at(grid.seenFiles(), b), nowAt(b)));
        if (how == "alone") grid.select(row);
        if (how == "off and on") { grid.select(row, DirectoryEntryModel::Toggle); grid.select(row, DirectoryEntryModel::Toggle); }
        if (how == "all of them") { grid.clearSelection(); grid.selectAll(); }
        if (how == "a range") grid.select(row + 1, DirectoryEntryModel::Range);
        QVERIFY(grid.selectedPaths().contains(b));
        QVERIFY(detail::sameContents(at(grid.seenFiles(), b), nowAt(b)));
        QCOMPARE(grid.ticksBehind(), 0);
    }
    // And it isn't taken over by a file of the folder that wasn't ticked and has the name now.
    void aTickStaysWithItsName() {
        Place place;
        QVERIFY(place.make() && writeBytes(place.file("c.jpg"), "a photo of another length"));
        const QString b = place.file("b.jpg");
        DirectoryEntryModel grid;
        grid.setDirectory(place.from);
        grid.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading() && grid.count() == 3, kWait);
        grid.select(grid.rowOf(b));
        QVERIFY(QFile::rename(b, place.away + "/b.jpg") && QFile::rename(place.file("c.jpg"), b));
        grid.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading() && grid.count() == 2, kWait);
        QCOMPARE(grid.selectedPaths(), QStringList{b});
        QVERIFY(grid.ticksBehind() != 0);
        QVERIFY(detail::sameContents(at(grid.seenFiles(), b), nowAt(place.away + "/b.jpg")));
    }
    void aTickGoesAlongWithItsFile() {
        Place place;
        QVERIFY(place.make());
        const QString b = place.file("b.jpg"), d = place.file("d.jpg");
        if (nowAt(b).born == 0) QSKIP("This drive keeps no creation time, so no name is followed.");
        DirectoryEntryModel grid;
        grid.setDirectory(place.from);
        grid.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading() && grid.count() == 3, kWait);
        grid.select(grid.rowOf(b));
        grid.pictureRead(b, grid.epoch(), nowAt(b));
        grid.invalidate(); // something has happened in the folder
        QVERIFY(QFile::rename(b, d) && QFile::rename(place.away + "/other.jpg", b));
        grid.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading() && grid.count() == 4, kWait);
        QCOMPARE(grid.selectedPaths(), QStringList{d});
        QVERIFY(at(grid.seenFiles(), d).identity == nowAt(d).identity);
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
        const SeenFile other = nowAt(b);
        QVERIFY(read.known && other.known);
        QTRY_VERIFY_WITH_TIMEOUT(at(viewer.seenFiles(), b) == other, kWait); // for the others the last look at the folder
        QVERIFY(at(viewer.seenFiles(), a) == read);
        SeenFile told = other;
        told.born += 1;
        const QVariant grid = QVariant::fromValue(SeenFiles([told, a, b](const QString& path) { return path == a || path == b ? told : SeenFile{}; }));
        QVERIFY(at(viewer.seenFiles(grid), b) == told); // or what the grid says
        QVERIFY(at(viewer.seenFiles(grid), a) == read); // but not for the photo on screen
        QVERIFY(QFile::rename(a, root.filePath("away.png")) && QFile::rename(b, a) && writeBytes(photos + "/broken.png", "no picture"));
        const SeenFile later = nowAt(a);
        QVERIFY(!(later == read));
        // The folder has been looked at again, and the picture is still the old one.
        QTRY_VERIFY_WITH_TIMEOUT(at(viewer.seenFiles(), photos + "/broken.png") == nowAt(photos + "/broken.png"), kWait);
        QVERIFY(at(viewer.seenFiles(), a) == read);
        viewer.open(photos + "/broken.png"); // it has no picture, and no other file's record
        QTRY_VERIFY_WITH_TIMEOUT(!viewer.loading() && !viewer.imageReady(), kWait);
        QVERIFY(at(viewer.seenFiles(), photos + "/broken.png") == nowAt(photos + "/broken.png"));
        QTRY_VERIFY_WITH_TIMEOUT(at(viewer.seenFiles(), a) == later, kWait);
    }
    // The photo on screen is replaced by something that can't be shown. Until the person is told, its picture counts; from then on the
    // file that is there, or a second try would be refused as well.
    void theNewVersionCantBeShown_data() {
        QTest::addColumn<bool>("tooLarge"); // the folder has more files than one look takes in, and this one isn't among them
        QTest::newRow("in a small folder") << false;
        QTest::newRow("in a large folder") << true;
    }
    void theNewVersionCantBeShown() {
        QFETCH(bool, tooLarge);
        QTemporaryDir root;
        const QString photos = root.filePath("photos"), a = photos + "/a.png";
        QVERIFY(root.isValid() && QDir().mkpath(photos) && picture(a, Qt::red) && writeBytes(root.filePath("broken.png"), "no picture"));
        const SeenFile read = nowAt(a);
        int told = 0;
        bool before = true;
        fs_watch::ControllerTestHooks hooks;
        if (tooLarge) hooks.options.read = [photos, a](const QString& path, std::stop_token stop) {
            auto found = fs_watch::snapshot(path, stop);
            if (path == photos) { found.complete = false; found.entries.remove(fs_watch::key(a)); }
            return found;
        };
        HookScope scope(hooks);
        ViewerController viewer;
        viewer.open(a);
        QTRY_VERIFY_WITH_TIMEOUT(showing(viewer, a), kWait);
        connect(&viewer, &ViewerController::stateChanged, &viewer, [&] { if (!told) before = before && at(viewer.seenFiles(), a) == read; });
        connect(&viewer, &ViewerController::viewCommand, &viewer, [&](const QString& id) { told += id == "reload-failed"; });
        // At once, or the folder could be looked at while there is no a.png. Not in a QTRY_VERIFY, which does it once more.
        const auto replaced = [&] { std::error_code error; std::filesystem::rename(assets::detail::nativePath(root.filePath("broken.png")), assets::detail::nativePath(a), error); return !error; };
        QVERIFY(QTest::qWaitFor(replaced, kWait));
        QVERIFY(at(viewer.seenFiles(), a) == read);
        QTRY_VERIFY_WITH_TIMEOUT(told > 0, kWait);
        QVERIFY(before);
        QVERIFY(!viewer.image().isNull()); // the picture stays
        QTRY_VERIFY_WITH_TIMEOUT(at(viewer.seenFiles(), a) == nowAt(a), kWait);
    }

    // ---- The photo on screen is followed
    void oneItemUnderTwoNames() {
        fs_watch::Snapshot before, after;
        before.complete = after.complete = true;
        fs_watch::Revision revision;
        revision.known = revision.regular = true;
        revision.volume = 1; revision.object = 2; revision.born = 3; revision.changed = 4; revision.modified = 5; revision.size = 6; revision.links = 1;
        before.entries.insert("a", {"a", revision});
        detail::numbersForTesting = kLasting;
        const auto moved = [&](bool bornTravels) { return fs_watch::renames(before, after, bornTravels).value("a"); };
        revision.changed = 7;
        after.entries["b"] = {"b", revision};
        for (const auto worth : {kUnsure, kPlaces, kLasting}) {
            detail::numbersForTesting = worth;
            QCOMPARE(moved(true), QString("b"));
            QCOMPARE(moved(false), QString("b"));
        }
        after.entries["b"].revision.born = 8; // it took a name that was just given up, or its number was given to a new file
        QCOMPARE(moved(true), QString("b"));
        QCOMPARE(moved(false), QString());
        for (const auto unsure : {kUnsure, kPlaces}) { // such a number can be given out again
            detail::numbersForTesting = unsure;
            QCOMPARE(moved(true), QString());
        }
        detail::numbersForTesting = kLasting;
        after.entries["b"].revision.born = before.entries["a"].revision.born;
        QCOMPARE(moved(false), QString("b"));
        after.entries["b"].revision.size = 9; // renamed and edited: only a number that lasts proves it
        QCOMPARE(moved(false), QString("b"));
        for (const auto unsure : {kUnsure, kPlaces}) { // also FAT under Windows, where the number is a place in the folder
            detail::numbersForTesting = unsure;
            QCOMPARE(moved(true), QString());
            QCOMPARE(moved(false), QString());
        }
        detail::numbersForTesting = kLasting;
        after.entries["b"].revision.born = before.entries["a"].revision.born + 1;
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
        QVERIFY(QTest::qWaitFor([&] { return QFile::rename(a, b); }, kWait)); // the name is free once nobody reads that photo any more
        QTRY_VERIFY_WITH_TIMEOUT(showing(viewer, b), kWait);
        QCOMPARE(viewer.image().pixelColor(0, 0), QColor(Qt::red));
    }
    // A drive that makes its numbers up and changes them at every look.
    void numbersThatChangeByThemselves_data() {
        QTest::addColumn<QString>("how");
        for (const char* how : {"all of them", "where a number lasts", "one stays", "two are exchanged"}) QTest::newRow(how) << how;
    }
    void numbersThatChangeByThemselves() {
        QFETCH(QString, how);
        detail::numbersForTesting = how == "where a number lasts" ? kLasting : kUnsure;
        QTemporaryDir root;
        const QString photos = root.filePath("photos"), a = photos + "/a.png";
        QVERIFY(root.isValid() && QDir().mkpath(photos) && picture(a, Qt::red) && picture(photos + "/b.png", Qt::blue));
        std::atomic<int> looks{0};
        int reads = 0;
        fs_watch::ControllerTestHooks hooks;
        hooks.baselineDeadlineMs = kWait; // or a slow first look has the photo read once more, whatever the numbers say
        hooks.options.read = [&, photos](const QString& path, std::stop_token stop) {
            auto found = fs_watch::snapshot(path, stop);
            if (path != photos) return found;
            const int look = ++looks;
            auto one = found.entries.find(fs_watch::key(photos + "/a.png")), other = found.entries.find(fs_watch::key(photos + "/b.png"));
            if (how == "two are exchanged") {
                if (look % 2 == 0 && one != found.entries.end() && other != found.entries.end()) std::swap(one->revision.object, other->revision.object);
                return found;
            }
            for (auto entry = found.entries.begin(); entry != found.entries.end(); ++entry) entry->revision.object += std::uint64_t(how == "one stays" && entry == other ? 1 : look) << 40;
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
        if (how == "all of them") QCOMPARE(reads, before);
        else QTRY_VERIFY_WITH_TIMEOUT(reads > before, kWait); // the numbers mean something there, and another one is another file
    }
    // What is told of such a drive has the look as it was with it, for whoever compares two looks by itself (C3).
    void theLookAsItWasComesAlong_data() { QTest::addColumn<bool>("lasting"); QTest::newRow("numbers that last") << true; QTest::newRow("made up at each look") << false; }
    void theLookAsItWasComesAlong() {
        QFETCH(bool, lasting);
        detail::numbersForTesting = lasting ? kLasting : kUnsure;
        QTemporaryDir root;
        const QString photos = root.filePath("photos"), a = photos + "/a.png";
        QVERIFY(root.isValid() && QDir().mkpath(photos) && picture(a, Qt::red));
        std::atomic<int> looks{0};
        int heard = 0, wrong = 0, other = 0;
        fs_watch::ControllerTestHooks hooks;
        hooks.options.read = [&, photos](const QString& path, std::stop_token stop) {
            auto found = fs_watch::snapshot(path, stop);
            if (path != photos || lasting) return found;
            const int look = ++looks;
            for (auto entry = found.entries.begin(); entry != found.entries.end(); ++entry) entry->revision.object += std::uint64_t(look) << 40;
            return found;
        };
        hooks.pending = [&](const fs_watch::Observation& seen) {
            if (!seen.after || !seen.after->complete) return;
            ++heard;
            const auto was = fs_watch::asItWas(seen.after);
            wrong += seen.after->numbersLast != lasting || was->numbersLast != lasting || was->really || was->entries.size() != seen.after->entries.size();
            other += was != seen.after && was->entries[fs_watch::key(a)].revision.object != seen.after->entries[fs_watch::key(a)].revision.object;
        };
        HookScope scope(hooks);
        ViewerController viewer;
        viewer.open(a);
        QTRY_VERIFY_WITH_TIMEOUT(showing(viewer, a) && heard > 0, kWait);
        for (int i = 0; i < 2; ++i) {
            const int already = heard;
            QVERIFY(writeBytes(photos + QString("/note%1.txt").arg(i), "a note"));
            QTRY_VERIFY_WITH_TIMEOUT(heard > already, kWait);
        }
        QCOMPARE(wrong, 0);
        if (lasting) QCOMPARE(other, 0); else QTRY_VERIFY_WITH_TIMEOUT(other > 0, kWait);
    }
    void aNumberThatAnotherFileHadCounts() {
        fs_watch::Revision file;
        file.known = file.regular = true;
        file.volume = 1; file.born = 3; file.changed = 4; file.modified = 4; file.size = 6; file.links = 1; // alike in everything else
        const auto look = [&](std::uint64_t a, std::uint64_t b) {
            fs_watch::Snapshot folder;
            folder.complete = true;
            file.object = a; folder.entries["a"] = {"a", file};
            file.object = b; folder.entries["b"] = {"b", file};
            return folder;
        };
        const auto first = look(1, 2), second = look(11, 12);
        detail::numbersForTesting = kLasting;
        QVERIFY(!fs_watch::withNumbersTold(first, first, second));
        detail::numbersForTesting = kPlaces;
        QVERIFY(!fs_watch::withNumbersTold(first, first, look(2, 1)));
        QVERIFY(!fs_watch::withNumbersTold(first, first, look(1, 12)));
        const auto told = fs_watch::withNumbersTold(first, first, second);
        QVERIFY(told && told->entries["a"].revision.object == 1 && told->entries["b"].revision.object == 2);
        QVERIFY(!fs_watch::withNumbersTold(second, *told, look(12, 11))); // exchanged, by the numbers that they really had
        const auto third = fs_watch::withNumbersTold(second, *told, look(21, 22));
        QVERIFY(third && third->entries["a"].revision.object == 1);
        // The photo's own look comes after the folder's.
        const auto photo = [&](std::uint64_t number, Numbers worth, const QString& name = "a", std::uint64_t own = 0) {
            fs_watch::Revision now = file, last = file;
            now.object = number; last.object = own; last.known = own != 0;
            fs_watch::tellNumber(now, name, second, *told, last, [worth] { return worth; });
            return int(now.object);
        };
        QCOMPARE(photo(11, Numbers::Lasting), 1);
        QCOMPARE(photo(31, Numbers::Unsure), 1);
        QCOMPARE(photo(31, Numbers::Places), 1);
        QCOMPARE(photo(31, Numbers::Lasting), 31);
        QCOMPARE(photo(12, Numbers::Unsure), 12); // b's
        QCOMPARE(photo(31, Numbers::Unsure, "c", 7), 7); // the folder is too large to have all of its files in the look
        QCOMPARE(photo(31, Numbers::Places, "c", 7), 31);
        QCOMPARE(photo(31, Numbers::Unsure, "c"), 31);
    }
};
QTEST_MAIN(ShownFileIdentityTests)
#include "shown_file_identity_tests.moc"
