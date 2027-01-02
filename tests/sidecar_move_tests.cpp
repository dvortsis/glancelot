// SIDECARS: which .xmp files a move and a rename take along, for the plan and while it runs, and what the operation journal says of them. Generated files
// in a temporary folder only.
#include <QtTest>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include "operation_journal_internal.hpp"   // first: it sets NOMINMAX before windows.h
#include "asset_group_internal.hpp"
#include "../src/core/link_policy.hpp"
#include "copy_safety.hpp"
#include "copy_safety_test_support.hpp"
#include "mutation_journal.hpp"
#include "glancelot/copy_move_service.hpp"
#include "glancelot/mutation_service.hpp"

using namespace glancelot;
using copy_safety::FaultPoint;
using cstest::entriesIn;
using cstest::writeBytes;
using journal::OperationJournal;
using Mode = CopyMoveService::TransferMode;

namespace {
constexpr int kWait = 20000;
// The real file system, with the reads of the folder "from" counted. From `failFrom` on it can't be read.
struct Volume final : assets::detail::LookupBackend {
    assets::detail::LookupBackend& real = assets::detail::activeLookupBackend();
    std::atomic_int reads{0};
    std::atomic_int failFrom{-1};
    Volume() { assets::detail::setLookupBackendForTests(this); }
    ~Volume() override { assets::detail::setLookupBackendForTests(nullptr); }
    bool readDirectory(const std::filesystem::path& directory, const std::function<bool(const assets::ListingInput&)>& visit) override {
        if (directory.filename() != "from") return real.readDirectory(directory, visit);
        const int at = reads++;
        return !(failFrom >= 0 && at >= failFrom) && real.readDirectory(directory, visit);
    }
    std::optional<MutationTarget> snapshot(const std::filesystem::path& path) override { return real.snapshot(path); }
    bool caseSensitive(const std::filesystem::path& directory, const std::filesystem::path& sample) override { return real.caseSensitive(directory, sample); }
    std::chrono::steady_clock::time_point now() override { return real.now(); }
};
struct Place {
    QTemporaryDir root;
    QString from = root.filePath("from"), to = root.filePath("to");
    Volume volume;
    std::shared_ptr<OperationJournal> journal;
    CopyMoveService service;
    QVariantMap plan;
    QStringList order, moved;                        // the items as they finished, and what the program is told has moved
    QMap<QString, QString> warnings, errors;
    Place() {
        QDir().mkpath(from);
        QDir().mkpath(to);
        journal = OperationJournal::open(root.filePath("profile/journal"), nullptr);
        mutation_journal::install(mutation_journal::adapt(journal, root.filePath("profile/journal")));
        QObject::connect(&service, &CopyMoveService::itemFinished, &service, [this](const QString& source, const QString&, bool ok, const QString& message) {
            const QString name = QFileInfo(source).fileName();
            order << name;
            if (!message.isEmpty()) (ok ? warnings : errors).insert(name, message);
        });
        QObject::connect(&service, &CopyMoveService::pathsMutated, &service, [this](const QStringList& sources, const QStringList&, bool) {
            for (const QString& path : sources) moved << QFileInfo(path).fileName();
        });
    }
    ~Place() {
        copy_safety::setFaultHookForTesting({});
        mutation_journal::install(nullptr);
    }
    QString file(const QString& name) const { return QDir::cleanPath(from + "/" + name); } // "../other/a.jpg" is in another folder
    bool make(const QStringList& names) const {
        return std::all_of(names.begin(), names.end(), [this](const QString& name) { return QDir().mkpath(QFileInfo(file(name)).path()) && writeBytes(file(name), name.toUtf8()); });
    }
    // In the folder that they go to.
    bool put(const QStringList& names) const {
        return std::all_of(names.begin(), names.end(), [this](const QString& name) { return writeBytes(to + "/" + name, name.toUtf8()); });
    }
    // These can't be moved: neither renamed nor read.
    void refuse(const QStringList& names) const {
        copy_safety::setFaultHookForTesting([names](FaultPoint point, const QString& path, qint64) {
            return (point == FaultPoint::BeforeRename || point == FaultPoint::Read) && names.contains(QFileInfo(path).fileName());
        });
    }
    bool ask(const QStringList& names, const QString& scope) {
        QStringList paths;
        for (const QString& name : names) paths << file(name);
        QSignalSpy ready(&service, &CopyMoveService::transferPlanReady);
        service.planTransfer(paths, to, Mode::Move, scope);
        if (!QTest::qWaitFor([&] { return ready.size() == 1; }, kWait)) return false;
        plan = ready.at(0).at(1).toMap();
        return true;
    }
    bool go(CopyMoveService::CollisionPolicy collision = CopyMoveService::CollisionPolicy::RenameBoth) {
        QSignalSpy done(&service, &CopyMoveService::batchFinished);
        return service.confirmTransfer(plan["id"].toULongLong(), collision)
            && QTest::qWaitFor([&] { return done.size() == 1 && copy_safety::sweepsPendingForTesting == 0; }, 60000);
    }
    QVariantMap companion(const QString& name) const {
        for (const QVariant& row : plan["companions"].toList()) if (row.toMap()["name"].toString() == name) return row.toMap();
        return {};
    }
};
// A rename of one file in the folder of `place`, as the dialog asks for it.
struct Renaming {
    Place& place;
    MutationService service;
    QVariantMap plan, result;
    QStringList told;                               // what the program is told has a new name
    explicit Renaming(Place& at) : place(at) {
        QObject::connect(&service, &MutationService::pathRenamed, &service, [this](const QString& from, const QString& to) {
            told << QFileInfo(from).fileName() + " -> " + QFileInfo(to).fileName();
        });
    }
    bool ask(const QString& name, const QString& newName, const QString& scope = "sidecars") {
        QSignalSpy ready(&service, &MutationService::renamePlanReady);
        service.planRename(place.file(name), newName, scope);
        if (!QTest::qWaitFor([&] { return ready.size() == 1; }, kWait)) return false;
        plan = ready.at(0).at(1).toMap();
        return true;
    }
    bool go() {
        QSignalSpy done(&service, &MutationService::renameFinished);
        if (!service.confirmRename(plan["id"].toULongLong()) || !QTest::qWaitFor([&] { return done.size() == 1; }, kWait)) return false;
        result = done.at(0).at(1).toList().value(0).toMap();
        return true;
    }
    QVariantMap companion(const QString& name) const {
        for (const QVariant& row : plan["companions"].toList()) if (row.toMap()["name"].toString() == name) return row.toMap();
        return {};
    }
};
// The files of the folder, each with the name that it had at first, which is what make() writes into it.
QMap<QString, QString> filesIn(const QString& folder) {
    QMap<QString, QString> files;
    for (const QString& name : entriesIn(folder)) {
        QFile file(folder + "/" + name);
        files.insert(name, file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString("unreadable"));
    }
    return files;
}
using Names = QMap<QString, QString>;
}

class SidecarMoveTests final : public QObject {
    Q_OBJECT
private slots:
    void whoKeepsIt_data() {
        QTest::addColumn<QStringList>("picked");
        QTest::addColumn<QStringList>("others");   // beside IMG.CR2, IMG.JPG, IMG.xmp and IMG.CR2.xmp
        QTest::addColumn<QStringList>("late");     // comes after the plan
        QTest::addColumn<QStringList>("refused");  // can't be moved
        QTest::addColumn<bool>("unread");          // the folder can't be read again
        QTest::addColumn<QString>("copied");       // what the plan says that IMG.xmp also stays for
        QTest::addColumn<QStringList>("left");
        QTest::addColumn<QStringList>("there");
        QTest::addColumn<QString>("said");         // of IMG.xmp, when it ran
        const QStringList raw{"IMG.CR2"}, both{"IMG.CR2", "IMG.tiff"}, none{}, all{"IMG.CR2", "IMG.CR2.xmp", "IMG.JPG", "IMG.xmp"};
        QTest::newRow("nobody") << raw << none << none << none << false << "" << none << all << "";
        QTest::newRow("a file that never has one") << raw << QStringList{"IMG.pp3"} << none << none << false << "" << QStringList{"IMG.pp3"} << all << "";
        QTest::newRow("a file of another program") << raw << QStringList{"IMG.psd"} << none << none << false << "IMG.psd" << QStringList{"IMG.psd", "IMG.xmp"} << all << "";
        QTest::newRow("one that came later") << raw << none << QStringList{"IMG.psd"} << none << false << "" << QStringList{"IMG.psd", "IMG.xmp"} << all << "SidecarCopied: IMG.psd";
        QTest::newRow("a photo that couldn't go") << raw << none << none << QStringList{"IMG.JPG"} << false << "" << QStringList{"IMG.JPG", "IMG.xmp"}
            << QStringList{"IMG.CR2", "IMG.CR2.xmp", "IMG.xmp"} << "SidecarCopied: IMG.JPG";
        QTest::newRow("both photos, which couldn't go") << raw << none << none << QStringList{"IMG.CR2", "IMG.JPG"} << false << "" << all << none << "SidecarKept: IMG.CR2";
        QTest::newRow("nobody, and another set goes too") << both << QStringList{"IMG.tiff"} << none << none << false << "" << none << QStringList{"IMG.CR2", "IMG.CR2.xmp", "IMG.JPG", "IMG.tiff", "IMG.xmp"} << "";
        QTest::newRow("a photo of another set, which couldn't go") << both << QStringList{"IMG.tiff"} << none << QStringList{"IMG.tiff"} << false << ""
            << QStringList{"IMG.tiff", "IMG.xmp"} << all << "SidecarCopied: IMG.tiff";
        QTest::newRow("nobody knows") << raw << none << none << none << true << "" << QStringList{"IMG.CR2.xmp", "IMG.xmp"} << all << "SidecarCopied: ";
    }
    void whoKeepsIt() {
        QFETCH(QStringList, picked);
        QFETCH(QStringList, others);
        QFETCH(QStringList, late);
        QFETCH(QStringList, refused);
        QFETCH(bool, unread);
        QFETCH(QString, copied);
        QFETCH(QStringList, left);
        QFETCH(QStringList, there);
        QFETCH(QString, said);
        Place place;
        QVERIFY(place.make(QStringList{"IMG.CR2", "IMG.JPG", "IMG.xmp", "IMG.CR2.xmp"} + others));
        QVERIFY(place.ask(picked, "asset"));
        QVERIFY(place.plan["rejected"].toList().isEmpty());
        QVERIFY(place.companion("IMG.xmp")["included"].toBool());
        QCOMPARE(place.companion("IMG.xmp")["exclusion"].toString(), QString(copied.isEmpty() ? "" : "copied"));
        QCOMPARE(place.companion("IMG.xmp")["neededBy"].toString(), copied);
        QVERIFY(place.make(late));
        if (unread) place.volume.failFrom = place.volume.reads.load();
        place.refuse(refused);
        QVERIFY(place.go());
        QCOMPARE(entriesIn(place.from), left);
        QCOMPARE(entriesIn(place.to), there);
        for (const QString& name : left + there) for (const QString& folder : {place.from, place.to})
            if (QFile file(folder + "/" + name); file.exists()) QVERIFY2(file.open(QIODevice::ReadOnly) && file.readAll() == name.toUtf8(), qPrintable(file.fileName()));
        QCOMPARE(said.startsWith("SidecarKept") ? place.errors["IMG.xmp"] : place.warnings["IMG.xmp"], said);
        QCOMPARE(place.errors.size(), refused.size() + (said.startsWith("SidecarKept") ? 2 : 0)); // IMG.CR2.xmp as well
        // Only what is gone from the folder counts as moved.
        QCOMPARE(place.moved.contains("IMG.xmp"), !left.contains("IMG.xmp"));
    }
    // A video alone and a .psd are in no set. Their .xmp files follow the same rule, without another look at the folder.
    void filesOfNoSet_data() {
        QTest::addColumn<QStringList>("refused");
        QTest::addColumn<QStringList>("left");
        QTest::newRow("all go") << QStringList{} << QStringList{"art.psd.xmp.bak", "other.txt", "other.xmp"};
        QTest::newRow("one couldn't go") << QStringList{"clip.mov"} << QStringList{"art.psd.xmp.bak", "clip.mov", "clip.xmp", "other.txt", "other.xmp"};
    }
    void filesOfNoSet() {
        QFETCH(QStringList, refused);
        QFETCH(QStringList, left);
        Place place;
        const QStringList all{"art.psd", "art.psd.xmp", "art.psd.xmp.bak", "clip.mov", "clip.xmp", "other.gif", "other.txt", "other.xmp"};
        QVERIFY(place.make(all));
        QVERIFY(place.ask({"art.psd", "clip.mov", "other.gif"}, "sidecars"));
        QCOMPARE(place.volume.reads.load(), 2);       // what belongs to the files, and what stays: as for photos
        QVERIFY(!place.plan.contains("otherCompanions"));
        QCOMPARE(place.companion("other.xmp")["exclusion"].toString(), QString("copied"));
        QCOMPARE(place.companion("other.xmp")["neededBy"].toString(), QString("other.txt"));
        place.refuse(refused);
        QVERIFY(place.go());
        QCOMPARE(entriesIn(place.from), left);
        QStringList there{"art.psd", "art.psd.xmp", "clip.mov", "clip.xmp", "other.gif", "other.xmp"};
        if (!refused.isEmpty()) for (const char* stayed : {"clip.mov", "clip.xmp"}) there.removeAll(stayed);
        QCOMPARE(entriesIn(place.to), there);
        QCOMPARE(place.errors.value("clip.xmp"), QString(refused.isEmpty() ? "" : "SidecarKept: clip.mov"));
    }
    // The record of each item says what was done with it, so that undoing it, and the check after a crash, do the right thing. An item that turns out
    // to need another record than the one it was announced with gets a new one. It is one more than was announced, so it is in an operation of its own.
    void theJournalTellsACopyFromAMove() {
        Place place;
        QVERIFY(place.make({"IMG.CR2", "IMG.xmp", "IMG.psd", "b.jpg", "b.xmp"}));
        QVERIFY(place.ask({"IMG.CR2", "b.jpg"}, "asset"));
        QVERIFY(place.make({"b.psd"}));               // so b.xmp was recorded as a move, and is then copied
        QVERIFY(place.go());
        QCOMPARE(entriesIn(place.from), (QStringList{"IMG.psd", "IMG.xmp", "b.psd", "b.xmp"}));
        const auto operations = place.journal->list(10);
        QCOMPARE(operations.size(), std::size_t(2));
        QMap<QString, QStringList> done;
        QStringList without;                          // recorded, and closed without a change
        for (const auto& operation : operations) {
            QCOMPARE(operation.header.kind, journal::Kind::Move);
            QCOMPARE(operation.header.scope, QString("asset"));
            QCOMPARE(operation.state, journal::State::Completed);
            QCOMPARE(operation.unknown, 0u);
            QVERIFY(!operation.needsAttention);
            for (const auto& item : place.journal->items(operation.id, 0, journal::kMaxIntentBatch, nullptr)) {
                QVERIFY(item.outcome);
                const bool copy = item.intent.kind == journal::Kind::Copy;
                const QString name = QFileInfo(item.intent.source.path).fileName();
                if (item.outcome->outcome != journal::Outcome::Done) { without << (copy ? "copy " : "move ") + name; continue; }
                QCOMPARE(item.outcome->undo, std::uint32_t(copy ? journal::UndoCapability::TrashCopy : journal::UndoCapability::ReverseMove));
                done[copy ? "copied" : "moved"] << name;
            }
        }
        QCOMPARE(without, QStringList("move b.xmp"));
        for (QStringList& names : done) names.sort();
        QCOMPARE(done["copied"], (QStringList{"IMG.xmp", "b.xmp"}));
        QCOMPARE(done["moved"], (QStringList{"IMG.CR2", "b.jpg"}));
    }
    // An IMG.xmp would be read for an IMG.CR2 that is there as well, although no name is taken. It asks, and each answer does what it says.
    void aPhotoOfTheSameNameIsThere_data() {
        QTest::addColumn<QStringList>("files");    // all but the .xmp files are picked
        QTest::addColumn<QStringList>("there");
        QTest::addColumn<QStringList>("with");     // the files there that would share the ratings, as the plan names them. Empty: it doesn't ask that
        QTest::addColumn<int>("policy");
        QTest::addColumn<QStringList>("come");     // what is new there
        QTest::addColumn<QStringList>("left");
        const int skip = int(CopyMoveService::CollisionPolicy::Skip), number = int(CopyMoveService::CollisionPolicy::RenameBoth), share = int(CopyMoveService::CollisionPolicy::KeepNames);
        const QStringList rated{"a.jpg", "a.xmp"}, raw{"a.CR2"}, none{}, numbered{"a (2).jpg", "a (2).xmp"};
        QTest::newRow("the same photo") << rated << raw << raw << share << rated << none;
        QTest::newRow("different photos") << rated << raw << raw << number << numbered << none;
        QTest::newRow("skip") << rated << raw << raw << skip << none << rated;
        QTest::newRow("another photo has the number") << rated << QStringList{"a (2).CR2", "a.CR2"} << raw << number << QStringList{"a (3).jpg", "a (3).xmp"} << none;
        QTest::newRow("a file of another program") << rated << QStringList{"a.psd"} << QStringList{"a.psd"} << number << numbered << none;
        QTest::newRow("both styles") << QStringList{"a.jpg", "a.jpg.xmp", "a.xmp"} << raw << raw << number << QStringList{"a (2).jpg", "a (2).jpg.xmp", "a (2).xmp"} << none;
        QTest::newRow("ratings with its whole name are there too") << rated << QStringList{"a.CR2", "a.jpg.xmp"} << raw << number << numbered << none;
        QTest::newRow("one name is taken as well") << QStringList{"a.jpg", "a.xmp", "b.jpg"} << QStringList{"a.CR2", "b.jpg"} << raw << share << QStringList{"a.jpg", "a.xmp", "b (2).jpg"} << none;
        QTest::newRow("its name is taken") << rated << QStringList{"a.CR2", "a.jpg"} << none << number << numbered << none;
        QTest::newRow("only its whole name") << QStringList{"a.jpg", "a.jpg.xmp"} << raw << none << number << QStringList{"a.jpg", "a.jpg.xmp"} << none;
        QTest::newRow("no .xmp file") << QStringList{"a.jpg"} << raw << none << number << QStringList{"a.jpg"} << none;
        QTest::newRow("a video has its own") << rated << QStringList{"a.mov"} << none << number << rated << none;
        QTest::newRow("a file that never has one") << rated << QStringList{"a.pp3"} << none << number << rated << none;
        QTest::newRow("another name") << rated << QStringList{"ab.CR2", "b.CR2"} << none << number << rated << none;
    }
    void aPhotoOfTheSameNameIsThere() {
        QFETCH(QStringList, files);
        QFETCH(QStringList, there);
        QFETCH(QStringList, with);
        QFETCH(int, policy);
        QFETCH(QStringList, come);
        QFETCH(QStringList, left);
        Place place;
        QVERIFY(place.make(files) && place.put(there));
        QStringList picked;
        for (const QString& name : files) if (!name.endsWith(".xmp")) picked << name;
        QVERIFY(place.ask(picked, "sidecars"));
        QStringList named;
        for (const QVariant& row : place.plan["collisions"].toList()) named << row.toMap()["sharedWith"].toStringList();
        QCOMPARE(named, with);
        QVERIFY(place.go(CopyMoveService::CollisionPolicy(policy)));
        QVERIFY2(place.errors.isEmpty(), qPrintable(place.errors.values().join(", ")));
        QStringList now = there + come;
        now.sort();
        QCOMPARE(entriesIn(place.to), now);
        QCOMPARE(entriesIn(place.from), left);
        for (const QString& name : there) QCOMPARE(filesIn(place.to)[name], name);
    }
    // The same, the other way round: the .xmp file is there, and a photo that brings none would show those ratings.
    void ratingsOfTheSameNameAreThere_data() {
        QTest::addColumn<QStringList>("files");    // all but the .xmp files are picked
        QTest::addColumn<QStringList>("there");
        QTest::addColumn<QString>("ratings");      // what it would read there. Empty: it doesn't ask that
        QTest::addColumn<QStringList>("with");     // the files there that read it
        QTest::addColumn<int>("policy");
        QTest::addColumn<QStringList>("come");
        const int skip = int(CopyMoveService::CollisionPolicy::Skip), number = int(CopyMoveService::CollisionPolicy::RenameBoth), share = int(CopyMoveService::CollisionPolicy::KeepNames);
        const QStringList photo{"a.jpg"}, rated{"a.CR2", "a.xmp"}, raw{"a.CR2"}, none{}, numbered{"a (2).jpg"};
        QTest::newRow("the same photo") << photo << rated << "a.xmp" << raw << share << photo;
        QTest::newRow("different photos") << photo << rated << "a.xmp" << raw << number << numbered;
        QTest::newRow("skip") << photo << rated << "a.xmp" << raw << skip << none;
        QTest::newRow("no photo uses them") << photo << QStringList{"a.xmp"} << "a.xmp" << none << number << numbered;
        QTest::newRow("its whole name") << photo << QStringList{"a.jpg.xmp"} << "a.jpg.xmp" << none << number << numbered;
        QTest::newRow("both kinds are there") << photo << QStringList{"a.CR2", "a.jpg.xmp", "a.xmp"} << "a.xmp" << raw << number << numbered;
        QTest::newRow("the number has ratings too") << photo << QStringList{"a (2).xmp", "a.CR2", "a.xmp"} << "a.xmp" << raw << number << QStringList{"a (3).jpg"};
        QTest::newRow("a RAW file and its JPEG") << QStringList{"a.CR2", "a.jpg"} << QStringList{"a.xmp"} << "a.xmp" << none << number << QStringList{"a (2).CR2", "a (2).jpg"};
        QTest::newRow("a video, and no photo") << QStringList{"a.mov"} << QStringList{"a.xmp"} << "a.xmp" << none << number << QStringList{"a (2).mov"};
        QTest::newRow("a video beside a photo") << QStringList{"a.mov"} << QStringList{"a.jpg", "a.xmp"} << "" << none << number << QStringList{"a.mov"};
        // It is marked in every .xmp file that it reads, so one of its own doesn't make the other kind less shared.
        QTest::newRow("it brings its own of the other kind") << QStringList{"a.jpg", "a.jpg.xmp"} << rated << "a.xmp" << raw << number << QStringList{"a (2).jpg", "a (2).jpg.xmp"};
        QTest::newRow("it brings its own of the other kind, the same photo") << QStringList{"a.jpg", "a.jpg.xmp"} << rated << "a.xmp" << raw << share << QStringList{"a.jpg", "a.jpg.xmp"};
        QTest::newRow("it brings a.xmp, and its whole name is there") << QStringList{"a.jpg", "a.xmp"} << QStringList{"a.jpg.xmp"} << "a.jpg.xmp" << none << number << QStringList{"a (2).jpg", "a (2).xmp"};
        QTest::newRow("the number has ratings of the other kind") << photo << QStringList{"a (2).jpg.xmp", "a.CR2", "a.xmp"} << "a.xmp" << raw << number << QStringList{"a (3).jpg"};
        QTest::newRow("its name is taken") << photo << QStringList{"a.jpg", "a.xmp"} << "" << none << number << numbered;
        QTest::newRow("a file that never has one") << QStringList{"a.pp3"} << rated << "" << none << number << QStringList{"a.pp3"};
        QTest::newRow("another photo's whole name") << photo << QStringList{"a.CR2", "a.CR2.xmp", "b.xmp"} << "" << none << number << photo;
    }
    void ratingsOfTheSameNameAreThere() {
        QFETCH(QStringList, files);
        QFETCH(QStringList, there);
        QFETCH(QString, ratings);
        QFETCH(QStringList, with);
        QFETCH(int, policy);
        QFETCH(QStringList, come);
        Place place;
        QVERIFY(place.make(files) && place.put(there));
        QStringList picked;
        for (const QString& name : files) if (!name.endsWith(".xmp")) picked << name;
        QVERIFY(place.ask(picked, "sidecars"));
        QVariantList asks;
        for (const QVariant& row : place.plan["collisions"].toList()) if (row.toMap().contains("sharedWith")) asks << row;
        QCOMPARE(asks.size(), ratings.isEmpty() ? 0 : 1); // one for the files of a set
        if (!asks.isEmpty()) {
            QCOMPARE(asks[0].toMap()["ratings"].toString(), ratings);
            QCOMPARE(asks[0].toMap()["sharedWith"].toStringList(), with);
            QVERIFY(!asks[0].toMap().contains("arriving"));
        }
        QVERIFY(place.go(CopyMoveService::CollisionPolicy(policy)));
        QVERIFY2(place.errors.isEmpty(), qPrintable(place.errors.values().join(", ")));
        QStringList now = there + come;
        now.sort();
        QCOMPARE(entriesIn(place.to), now);
        for (const QString& name : there) QCOMPARE(filesIn(place.to)[name], name);
    }
    // Two folders, such as two memory cards, can have the same numbers. What shared its ratings in one folder already is no question.
    void filesOfTwoFolders_data() {
        QTest::addColumn<QStringList>("files");    // in this order, all but the .xmp files are picked
        QTest::addColumn<QString>("arriving");     // the file that the question is about. Empty: it doesn't ask that
        QTest::addColumn<QStringList>("with");
        QTest::addColumn<int>("policy");
        QTest::addColumn<QStringList>("come");
        const int skip = int(CopyMoveService::CollisionPolicy::Skip), number = int(CopyMoveService::CollisionPolicy::RenameBoth), share = int(CopyMoveService::CollisionPolicy::KeepNames);
        const QStringList second{"a.jpg", "a.xmp", "../other/a.CR2"}, first{"../other/a.CR2", "a.jpg", "a.xmp"}, photo{"a.jpg"}, raw{"a.CR2"}, none{}, together{"a.CR2", "a.jpg", "a.xmp"};
        QTest::newRow("the second has none, the same photo") << second << "a.CR2" << photo << share << together;
        QTest::newRow("the second has none, different photos") << second << "a.CR2" << photo << number << QStringList{"a (2).CR2", "a.jpg", "a.xmp"};
        QTest::newRow("the second has none, skip") << second << "a.CR2" << photo << skip << QStringList{"a.jpg", "a.xmp"};
        QTest::newRow("the first has none, the same photo") << first << "a.jpg" << raw << share << together;
        QTest::newRow("the first has none, different photos") << first << "a.jpg" << raw << number << QStringList{"a (2).jpg", "a (2).xmp", "a.CR2"};
        QTest::newRow("both have their own") << QStringList{"a.jpg", "a.xmp", "../other/a.CR2", "../other/a.xmp"} << "" << none << number << QStringList{"a (2).CR2", "a (2).xmp", "a.jpg", "a.xmp"};
        QTest::newRow("neither has one") << QStringList{"a.jpg", "../other/a.CR2"} << "" << none << number << QStringList{"a.CR2", "a.jpg"};
        QTest::newRow("whole names") << QStringList{"a.jpg", "a.jpg.xmp", "../other/a.CR2"} << "" << none << number << QStringList{"a.CR2", "a.jpg", "a.jpg.xmp"};
        const QStringList other{"../other/a.CR2", "../other/a.CR2.xmp"};
        QTest::newRow("the second has the other kind") << QStringList{"a.jpg", "a.xmp"} + other << "a.CR2" << photo << number << QStringList{"a (2).CR2", "a (2).CR2.xmp", "a.jpg", "a.xmp"};
        QTest::newRow("the first has the other kind") << other + QStringList{"a.jpg", "a.xmp"} << "a.jpg" << raw << number << QStringList{"a (2).jpg", "a (2).xmp", "a.CR2", "a.CR2.xmp"};
        QTest::newRow("one folder, a RAW file and its JPEG") << together << "" << none << number << together;
        QTest::newRow("one folder, files of no set") << QStringList{"a.jpg", "a.psd", "a.tif", "a.xmp"} << "" << none << number << QStringList{"a.jpg", "a.psd", "a.tif", "a.xmp"};
    }
    void filesOfTwoFolders() {
        QFETCH(QStringList, files);
        QFETCH(QString, arriving);
        QFETCH(QStringList, with);
        QFETCH(int, policy);
        QFETCH(QStringList, come);
        Place place;
        QVERIFY(place.make(files));
        QStringList picked;
        for (const QString& name : files) if (!name.endsWith(".xmp")) picked << name;
        QVERIFY(place.ask(picked, "sidecars"));
        QVariantList asks;
        for (const QVariant& row : place.plan["collisions"].toList()) if (row.toMap().contains("sharedWith")) asks << row;
        QCOMPARE(asks.size(), arriving.isEmpty() ? 0 : 1);
        if (!asks.isEmpty()) {
            QCOMPARE(asks[0].toMap()["arriving"].toString(), arriving);
            QCOMPARE(asks[0].toMap()["sharedWith"].toStringList(), with);
        }
        QVERIFY(place.go(CopyMoveService::CollisionPolicy(policy)));
        QVERIFY2(place.errors.isEmpty(), qPrintable(place.errors.values().join(", ")));
        QCOMPARE(entriesIn(place.to), come);
    }
    // "Same photo" is the answer about the file that is there. A third file, from another folder, gets a number.
    void theAnswerIsForWhatWasAsked() {
        Place place;
        QVERIFY(place.make({"a.jpg", "a.xmp", "../other/a.CR2"}) && place.put({"a.tif"}));
        QVERIFY(place.ask({"a.jpg", "../other/a.CR2"}, "sidecars"));
        QCOMPARE(place.plan["collisions"].toList().size(), 1);
        QCOMPARE(place.plan["collisions"].toList()[0].toMap()["sharedWith"].toStringList(), QStringList{"a.tif"});
        QVERIFY(place.go(CopyMoveService::CollisionPolicy::KeepNames));
        QVERIFY2(place.errors.isEmpty(), qPrintable(place.errors.values().join(", ")));
        QCOMPARE(entriesIn(place.to), (QStringList{"a (2).CR2", "a.jpg", "a.tif", "a.xmp"}));
    }
    // An .xmp file that was picked itself, without its photo.
    void anXmpFileComesByItself_data() {
        QTest::addColumn<QString>("file");
        QTest::addColumn<QString>("there");
        QTest::addColumn<bool>("asks");
        QTest::addColumn<int>("policy");
        QTest::addColumn<QString>("becomes");
        const int number = int(CopyMoveService::CollisionPolicy::RenameBoth), share = int(CopyMoveService::CollisionPolicy::KeepNames);
        QTest::newRow("a photo of that name") << "a.xmp" << "a.CR2" << true << number << "a (2).xmp";
        QTest::newRow("the photo of that whole name") << "a.jpg.xmp" << "a.jpg" << true << share << "a.jpg.xmp";
        QTest::newRow("another photo's whole name") << "a.jpg.xmp" << "a.CR2" << false << number << "a.jpg.xmp";
    }
    void anXmpFileComesByItself() {
        QFETCH(QString, file);
        QFETCH(QString, there);
        QFETCH(bool, asks);
        QFETCH(int, policy);
        QFETCH(QString, becomes);
        Place place;
        QVERIFY(place.make({file}) && place.put({there}));
        QVERIFY(place.ask({file}, "sidecars"));
        const QVariantList rows = place.plan["collisions"].toList();
        QCOMPARE(rows.size(), asks ? 1 : 0);
        if (asks) QCOMPARE(rows[0].toMap()["sharedWith"].toStringList(), QStringList{there});
        QVERIFY(place.go(CopyMoveService::CollisionPolicy(policy)));
        QVERIFY2(place.errors.isEmpty(), qPrintable(place.errors.values().join(", ")));
        QStringList now{becomes, there};
        now.sort();
        QCOMPARE(entriesIn(place.to), now);
    }
    // A whole card, with all that cameras put side by side, comes to an empty folder without a question.
    void aCardToAnEmptyFolderAsksNothing() {
        Place place;
        QStringList files;
        for (int i = 0; i < 40; ++i) {
            const QString photo = QString("../DCIM/%1CANON/IMG_%2").arg(100 + i / 20).arg(i, 4, 10, QLatin1Char('0'));
            files << photo + ".CR2" << photo + ".JPG" << photo + ".xmp";
            if (i % 2) files << photo + ".MOV" << photo + ".THM" << photo + ".JPG.xmp";
            if (i % 3 == 0) files << photo + ".tif" << photo + ".WAV";
        }
        QVERIFY(place.make(files));
        QStringList picked, names;
        for (const QString& name : files) {
            names << QFileInfo(name).fileName();
            if (!name.endsWith(".xmp")) picked << name;
        }
        names.sort();
        QVERIFY(place.ask(picked, "sidecars"));
        QVERIFY(place.plan["collisions"].toList().isEmpty());
        QVERIFY(place.go());
        QVERIFY2(place.errors.isEmpty(), qPrintable(place.errors.values().join(", ")));
        QCOMPARE(entriesIn(place.to), names);
    }
    // Ratings that came after the question: the photo that would show them stays, and the others go.
    void ratingsOfTheSameNameComeLater_data() {
        QTest::addColumn<QStringList>("files");    // of the photo that stays
        QTest::addColumn<QString>("late");
        QTest::newRow("a.xmp") << QStringList{"a.jpg"} << "a.xmp";
        QTest::newRow("its whole name") << QStringList{"a.jpg"} << "a.jpg.xmp";
        QTest::newRow("a.xmp, and it brings its own of the other kind") << QStringList{"a.jpg", "a.jpg.xmp"} << "a.xmp";
        QTest::newRow("its whole name, and it brings a.xmp") << QStringList{"a.jpg", "a.xmp"} << "a.jpg.xmp";
    }
    void ratingsOfTheSameNameComeLater() {
        QFETCH(QStringList, files);
        QFETCH(QString, late);
        Place place;
        QVERIFY(place.make(files) && place.make({"b.jpg"}));
        QVERIFY(place.ask({"a.jpg", "b.jpg"}, "sidecars"));
        QVERIFY(place.plan["collisions"].toList().isEmpty());
        QVERIFY(place.put({late}));
        QVERIFY(place.go());
        QMap<QString, QString> why;
        for (const QString& name : files) why.insert(name, "DestinationShares: " + late);
        QCOMPARE(place.errors, why);
        QCOMPARE(entriesIn(place.from), files);
        QCOMPARE(entriesIn(place.to), (QStringList{late, "b.jpg"}));
    }
    // It is looked at again right before the photo goes. Nobody was asked about one that came after the question, so the photo stays.
    void aPhotoOfTheSameNameComesLater_data() {
        QTest::addColumn<QStringList>("there");
        QTest::addColumn<bool>("share");           // the answer to the question about it
        QTest::addColumn<QString>("late");
        QTest::addColumn<QString>("says");
        QTest::newRow("nothing was asked") << QStringList{} << false << "a.CR2" << "DestinationShares: a.CR2";
        QTest::newRow("another one was asked about") << QStringList{"a.CR2"} << true << "a.psd" << "DestinationShares: a.psd";
        QTest::newRow("it has the new name") << QStringList{"a.CR2"} << false << "a (2).CR2" << "DestinationShares: a (2).CR2";
    }
    void aPhotoOfTheSameNameComesLater() {
        QFETCH(QStringList, there);
        QFETCH(bool, share);
        QFETCH(QString, late);
        QFETCH(QString, says);
        Place place;
        QVERIFY(place.make({"a.jpg", "a.xmp", "b.jpg", "b.xmp"}) && place.put(there));
        QVERIFY(place.ask({"a.jpg", "b.jpg"}, "sidecars"));
        QVERIFY(place.put({late}));
        QVERIFY(place.go(share ? CopyMoveService::CollisionPolicy::KeepNames : CopyMoveService::CollisionPolicy::RenameBoth));
        QCOMPARE(place.errors, (QMap<QString, QString>{{"a.jpg", says}, {"a.xmp", says}}));
        QCOMPARE(entriesIn(place.from), (QStringList{"a.jpg", "a.xmp"}));
        QStringList now = there + QStringList{late, "b.jpg", "b.xmp"};
        now.sort();
        QCOMPARE(entriesIn(place.to), now);
    }
    // What the command itself put there is no other photo.
    void twoFilesThatShareOneGoTogether() {
        Place place;
        QVERIFY(place.make({"a.jpg", "a.psd", "a.xmp"}));
        QVERIFY(place.ask({"a.psd", "a.jpg"}, "sidecars"));
        QVERIFY(place.plan["collisions"].toList().isEmpty());
        QVERIFY(place.go());
        QVERIFY(place.errors.isEmpty());
        QCOMPARE(entriesIn(place.to), (QStringList{"a.jpg", "a.psd", "a.xmp"}));
    }
    // The .xmp files get the photo's new name with it. One that another file needs stays, and the photo gets a copy.
    void aRenameTakesThem_data() {
        QTest::addColumn<QStringList>("files");    // the first one is renamed
        QTest::addColumn<QString>("newName");
        QTest::addColumn<QStringList>("late");     // comes after the plan
        QTest::addColumn<bool>("unread");          // the folder can't be read again
        QTest::addColumn<QString>("neededBy");     // what the plan says that an .xmp file also stays for
        QTest::addColumn<QStringList>("copied");
        QTest::addColumn<Names>("after");
        const QStringList none{};
        QTest::newRow("no .xmp file") << QStringList{"a.jpg", "b.xmp"} << "c.jpg" << none << false << "" << none << Names{{"b.xmp", "b.xmp"}, {"c.jpg", "a.jpg"}};
        QTest::newRow("both styles") << QStringList{"IMG.CR2", "IMG.CR2.xmp", "IMG.xmp"} << "Trip.CR2" << none << false << "" << none
            << Names{{"Trip.CR2", "IMG.CR2"}, {"Trip.CR2.xmp", "IMG.CR2.xmp"}, {"Trip.xmp", "IMG.xmp"}};
        QTest::newRow("a name with more dots") << QStringList{"a.jpg", "a.jpg.xmp", "a.xmp"} << "b.1.jpg" << none << false << "" << none
            << Names{{"b.1.jpg", "a.jpg"}, {"b.1.jpg.xmp", "a.jpg.xmp"}, {"b.1.xmp", "a.xmp"}};
        QTest::newRow("another ending") << QStringList{"a.jpg", "a.jpg.xmp", "a.xmp"} << "a.jpeg" << none << false << "" << none
            << Names{{"a.jpeg", "a.jpg"}, {"a.jpeg.xmp", "a.jpg.xmp"}, {"a.xmp", "a.xmp"}};
        QTest::newRow("only other letters") << QStringList{"a.jpg", "a.jpg.xmp", "a.xmp"} << "A.jpg" << none << false << "" << none
            << Names{{"A.jpg", "a.jpg"}, {"A.jpg.xmp", "a.jpg.xmp"}, {"A.xmp", "a.xmp"}};
        QTest::newRow("an ending in capitals stays so") << QStringList{"IMG.CR2", "IMG.XMP"} << "Trip.CR2" << none << false << "" << none << Names{{"Trip.CR2", "IMG.CR2"}, {"Trip.XMP", "IMG.XMP"}};
        QTest::newRow("a video alone") << QStringList{"a.mov", "a.xmp"} << "b.mov" << none << false << "" << none << Names{{"b.mov", "a.mov"}, {"b.xmp", "a.xmp"}};
        QTest::newRow("its JPEG needs one") << QStringList{"IMG.CR2", "IMG.CR2.xmp", "IMG.JPG", "IMG.xmp"} << "Trip.CR2" << none << false << "IMG.JPG" << QStringList{"IMG.xmp"}
            << Names{{"IMG.JPG", "IMG.JPG"}, {"IMG.xmp", "IMG.xmp"}, {"Trip.CR2", "IMG.CR2"}, {"Trip.CR2.xmp", "IMG.CR2.xmp"}, {"Trip.xmp", "IMG.xmp"}};
        QTest::newRow("a file of another program needs it") << QStringList{"a.jpg", "a.psd", "a.xmp"} << "b.jpg" << none << false << "a.psd" << QStringList{"a.xmp"}
            << Names{{"a.psd", "a.psd"}, {"a.xmp", "a.xmp"}, {"b.jpg", "a.jpg"}, {"b.xmp", "a.xmp"}};
        QTest::newRow("a file that never has one") << QStringList{"a.jpg", "a.pp3", "a.xmp"} << "b.jpg" << none << false << "" << none
            << Names{{"a.pp3", "a.pp3"}, {"b.jpg", "a.jpg"}, {"b.xmp", "a.xmp"}};
        QTest::newRow("one that came later needs it") << QStringList{"a.jpg", "a.xmp"} << "b.jpg" << QStringList{"a.psd"} << false << "" << QStringList{"a.xmp"}
            << Names{{"a.psd", "a.psd"}, {"a.xmp", "a.xmp"}, {"b.jpg", "a.jpg"}, {"b.xmp", "a.xmp"}};
        QTest::newRow("nobody knows") << QStringList{"a.jpg", "a.xmp"} << "b.jpg" << none << true << "" << QStringList{"a.xmp"}
            << Names{{"a.xmp", "a.xmp"}, {"b.jpg", "a.jpg"}, {"b.xmp", "a.xmp"}};
    }
    void aRenameTakesThem() {
        QFETCH(QStringList, files);
        QFETCH(QString, newName);
        QFETCH(QStringList, late);
        QFETCH(bool, unread);
        QFETCH(QString, neededBy);
        QFETCH(QStringList, copied);
        QFETCH(Names, after);
        Place place;
        Renaming rename(place);
        QVERIFY(place.make(files));
        QVERIFY(rename.ask(files[0], newName));
        QCOMPARE(filesIn(place.from).size(), files.size()); // the plan only looks
        QCOMPARE(place.volume.reads.load(), 2);       // what belongs to the file, and who else needs it or has the new name
        QVERIFY2(rename.plan["valid"].toBool(), qPrintable(rename.plan["error"].toString()));
        QCOMPARE(rename.plan["scope"].toString(), QString("sidecars"));
        QVERIFY(!rename.plan.contains("sidecarProblem"));
        QStringList marked;
        for (const QString& name : files) if (const QVariantMap row = rename.companion(name); row["exclusion"].toString() == "copied") {
            marked << name;
            QVERIFY(row["included"].toBool());
            QCOMPARE(row["neededBy"].toString(), neededBy);
        }
        QCOMPARE(marked, neededBy.isEmpty() ? QStringList{} : copied);
        QVERIFY(place.make(late));
        if (unread) place.volume.failFrom = place.volume.reads.load();
        QVERIFY(rename.go());
        QVERIFY2(rename.result["success"].toBool(), qPrintable(rename.result["error"].toString()));
        QCOMPARE(filesIn(place.from), after);         // with what was in them, and no temporary file
        QCOMPARE(rename.told, QStringList{files[0] + " -> " + newName});

        const auto operations = place.journal->list(10);
        QCOMPARE(operations.size(), std::size_t(1));
        QCOMPARE(operations[0].header.kind, journal::Kind::Rename);
        QCOMPARE(operations[0].state, journal::State::Completed);
        QStringList copies;
        Names recorded;
        for (const auto& item : place.journal->items(operations[0].id, 0, journal::kMaxIntentBatch, nullptr)) {
            QVERIFY(item.outcome);
            QCOMPARE(item.outcome->outcome, journal::Outcome::Done);
            const QString name = QFileInfo(item.intent.source.path).fileName();
            const bool copy = item.intent.kind == journal::Kind::Copy;
            if (!copy) QCOMPARE(item.intent.kind, journal::Kind::Rename);
            QCOMPARE(item.outcome->undo, std::uint32_t(copy ? journal::UndoCapability::TrashCopy : journal::UndoCapability::ReverseRename));
            QCOMPARE(item.intent.requestedBy, name == files[0] ? QString() : place.file(files[0]));
            if (copy) copies << name;
            recorded.insert(QFileInfo(item.intent.target).fileName(), name);
        }
        QCOMPARE(copies, copied);
        Names changed;                                // each file that is new here
        for (auto one = after.begin(); one != after.end(); ++one) if (one.key() != one.value()) changed.insert(one.key(), one.value());
        QCOMPARE(recorded, changed);
    }
    // As every copy does, it takes the write protection over. So a mark of the renamed photo says the same as before.
    void aCopyForARenameIsAsProtected() {
        Place place;
        Renaming rename(place);
        QVERIFY(place.make({"a.jpg", "a.psd", "a.xmp"}));
        const auto isProtected = [&](const char* name) { return QFile::exists(place.file(name)) && !(QFile::permissions(place.file(name)) & QFileDevice::WriteOwner); };
        QVERIFY(QFile::setPermissions(place.file("a.xmp"), QFileDevice::ReadOwner));
        const auto writable = qScopeGuard([&] { for (const char* name : {"a.xmp", "b.xmp"}) QFile::setPermissions(place.file(name), QFileDevice::ReadOwner | QFileDevice::WriteOwner); });
        QVERIFY(rename.ask("a.jpg", "b.jpg"));
        QVERIFY(rename.go() && rename.result["success"].toBool());
        QVERIFY(isProtected("a.xmp") && isProtected("b.xmp") && !isProtected("b.jpg"));
    }
    // A copy of ratings that are only online would download them. The reason for the copy is the true one.
    void aRenameSaysWhyItNeedsACopy_data() {
        QTest::addColumn<bool>("unread");
        QTest::newRow("another file needs them") << false;
        QTest::newRow("the folder couldn't be read") << true;
    }
    void aRenameSaysWhyItNeedsACopy() {
        QFETCH(bool, unread);
        Place place;
        Renaming rename(place);
        QVERIFY(place.make(unread ? QStringList{"a.jpg", "a.xmp"} : QStringList{"a.jpg", "a.psd", "a.xmp"}));
        const QStringList before = entriesIn(place.from);
        glancelot::detail::contentHookForTesting = [](const std::filesystem::path& file) { return file.extension() == ".xmp" ? std::optional(glancelot::detail::Content::Online) : std::nullopt; };
        const auto here = qScopeGuard([] { glancelot::detail::contentHookForTesting = nullptr; });
        if (unread) place.volume.failFrom = 1;        // it was read once, for what belongs to the file
        QVERIFY(rename.ask("a.jpg", "b.jpg"));
        QCOMPARE(place.volume.reads.load(), 2);
        const QString said = rename.plan["sidecarProblem"].toString();
        QVERIFY2(said.contains("is only online") && said.contains("a.xmp"), qPrintable(said));
        QVERIFY2(said.contains("folder couldn't be read") == unread && said.contains("also belong to another file") != unread, qPrintable(said));
        QCOMPARE(entriesIn(place.from), before);
    }
    // Nothing is overwritten. It is said before the rename, and the photo can still be renamed without its .xmp files.
    void aRenameSaysThatANameIsTaken_data() {
        QTest::addColumn<QStringList>("files");    // the first one is renamed
        QTest::addColumn<QString>("newName");
        QTest::addColumn<QString>("says");
        const QString taken = QStringLiteral("The .xmp file with the ratings would be called “%1”, and that name is taken. Choose another name.");
        QTest::newRow("one of another photo") << QStringList{"a.jpg", "a.xmp", "b.xmp"} << "b.jpg" << taken.arg(QString("b.xmp"));
        QTest::newRow("the other style") << QStringList{"a.jpg", "a.jpg.xmp", "b.jpg.xmp"} << "b.jpg" << taken.arg(QString("b.jpg.xmp"));
        QTest::newRow("the name for a copy") << QStringList{"a.jpg", "a.psd", "a.xmp", "b.xmp"} << "b.jpg" << taken.arg(QString("b.xmp"));
        QTest::newRow("one name for both") << QStringList{"a.jpg", "a.jpg.xmp", "a.xmp"} << "b" << taken.arg(QString("b.xmp"));
#ifndef Q_OS_WIN // there such a name makes the path too long for the photo as well
        const QString longest = QString(251, QLatin1Char('b')) + ".jpg";
        QTest::newRow("too long") << QStringList{"a.jpg", "a.jpg.xmp"} << longest << "This name is too long for the .xmp file with the ratings. Choose a shorter one.";
#endif
    }
    void aRenameSaysThatANameIsTaken() {
        QFETCH(QStringList, files);
        QFETCH(QString, newName);
        QFETCH(QString, says);
        Place place;
        Renaming rename(place);
        QVERIFY(place.make(files));
        QVERIFY(rename.ask(files[0], newName));
        QCOMPARE(rename.plan["sidecarProblem"].toString(), says);
        QCOMPARE(rename.plan["error"].toString(), says);
        QVERIFY(!rename.plan["valid"].toBool());
        QCOMPARE(rename.plan["collisions"].toList().size(), says.contains("taken") ? 1 : 0);
        QVERIFY(!rename.service.confirmRename(rename.plan["id"].toULongLong()));
        QStringList still = files;
        still.sort();
        QCOMPARE(entriesIn(place.from), still);
        QVERIFY(rename.ask(files[0], newName, "file"));
        QVERIFY(!rename.plan.contains("sidecarProblem"));
        QVERIFY(rename.go() && rename.result["success"].toBool());
        Names after{{newName, files[0]}};
        for (const QString& name : files.mid(1)) after.insert(name, name);
        QCOMPARE(filesIn(place.from), after);
    }
    // Who shares ratings under the new name is said before, and nothing is asked.
    void aRenameSaysWhoSharesTheRatings_data() {
        QTest::addColumn<QStringList>("files");    // the first one is renamed
        QTest::addColumn<QString>("newName");
        QTest::addColumn<QString>("scope");
        QTest::addColumn<QString>("says");
        const QString takes = QStringLiteral("“b.jpg” will show the ratings of “b.xmp”.");
        QTest::newRow("a photo has the name") << QStringList{"a.jpg", "a.xmp", "b.CR2"} << "b.jpg" << "sidecars" << QStringLiteral("“b.CR2” will share these ratings.");
        QTest::newRow("more than one") << QStringList{"a.jpg", "a.xmp", "b.CR2", "b.psd"} << "b.jpg" << "sidecars" << QStringLiteral("“b.CR2” and other files with this name will share these ratings.");
        QTest::newRow("a copy goes along") << QStringList{"a.jpg", "a.psd", "a.xmp", "b.CR2"} << "b.jpg" << "sidecars" << QStringLiteral("“b.CR2” will share these ratings.");
        QTest::newRow("it has none, and there is one") << QStringList{"a.jpg", "b.xmp"} << "b.jpg" << "sidecars" << takes;
        QTest::newRow("its own stays, and there is one") << QStringList{"a.jpg", "a.xmp", "b.xmp"} << "b.jpg" << "file" << takes;
        QTest::newRow("its own has the whole name") << QStringList{"a.jpg", "a.jpg.xmp", "b.CR2"} << "b.jpg" << "sidecars" << "";
        const QString whole = QStringLiteral("“b.jpg” will show the ratings of “b.jpg.xmp”.");
        QTest::newRow("its own is of the other kind") << QStringList{"a.jpg", "a.jpg.xmp", "b.xmp"} << "b.jpg" << "sidecars" << takes;
        QTest::newRow("it has none, and there is one with its whole name") << QStringList{"a.jpg", "b.jpg.xmp"} << "b.jpg" << "sidecars" << whole;
        QTest::newRow("a.xmp goes along, and there is one with its whole name") << QStringList{"a.jpg", "a.xmp", "b.jpg.xmp"} << "b.jpg" << "sidecars" << whole;
        QTest::newRow("only another ending, and there is one with its whole name") << QStringList{"a.jpg", "a.tif.xmp", "a.xmp"} << "a.tif" << "sidecars" << QStringLiteral("“a.tif” will show the ratings of “a.tif.xmp”.");
        QTest::newRow("an .xmp file by itself") << QStringList{"a.xmp", "b.CR2"} << "b.xmp" << "sidecars" << QStringLiteral("“b.CR2” will share these ratings.");
        QTest::newRow("an .xmp file by itself, with a whole name") << QStringList{"a.jpg.xmp", "b.jpg"} << "b.jpg.xmp" << "sidecars" << QStringLiteral("“b.jpg” will share these ratings.");
        QTest::newRow("both ways at once") << QStringList{"a.jpg", "a.xmp", "b.CR2", "b.jpg.xmp"} << "b.jpg" << "sidecars" << QStringLiteral("“b.CR2” will share these ratings. ") + whole;
        QTest::newRow("there are two") << QStringList{"a.jpg", "b.jpg.xmp", "b.xmp"} << "b.jpg" << "sidecars" << QStringLiteral("“b.jpg” will show the ratings of “b.jpg.xmp”, “b.xmp”.");
        QTest::newRow("they share it already") << QStringList{"a.jpg", "a.psd", "a.xmp"} << "a.jpeg" << "sidecars" << "";
        QTest::newRow("a video has its own") << QStringList{"a.jpg", "a.xmp", "b.mov"} << "b.jpg" << "sidecars" << "";
        QTest::newRow("nobody") << QStringList{"a.jpg", "a.xmp", "c.CR2"} << "b.jpg" << "sidecars" << "";
    }
    void aRenameSaysWhoSharesTheRatings() {
        QFETCH(QStringList, files);
        QFETCH(QString, newName);
        QFETCH(QString, scope);
        QFETCH(QString, says);
        Place place;
        Renaming rename(place);
        QVERIFY(place.make(files));
        QVERIFY(rename.ask(files[0], newName, scope));
        QCOMPARE(rename.plan["sharing"].toString(), says);
        QVERIFY(rename.plan["valid"].toBool());
        QVERIFY(rename.go());
        QVERIFY2(rename.result["success"].toBool(), qPrintable(rename.result["error"].toString()));
        QVERIFY(filesIn(place.from).value(newName) == files[0]);
    }
    // What came after that was said isn't shared without a word. The next try says it.
    void aRenameStaysWhenTheyWouldShareUnsaid_data() {
        QTest::addColumn<QStringList>("files");
        QTest::addColumn<QString>("late");
        QTest::addColumn<QString>("says");
        QTest::addColumn<QString>("then");
        QTest::newRow("a photo") << QStringList{"a.jpg", "a.xmp"} << "b.CR2"
            << QStringLiteral("It wasn't renamed, because “b.CR2” has come into this folder and would share these ratings. Press Rename again if that is right.") << QStringLiteral("“b.CR2” will share these ratings.");
        QTest::newRow("ratings") << QStringList{"a.jpg"} << "b.xmp"
            << QStringLiteral("It wasn't renamed, because “b.xmp” has come into this folder and it would show those ratings. Press Rename again if that is right.") << QStringLiteral("“b.jpg” will show the ratings of “b.xmp”.");
        QTest::newRow("ratings with its whole name") << QStringList{"a.jpg"} << "b.jpg.xmp"
            << QStringLiteral("It wasn't renamed, because “b.jpg.xmp” has come into this folder and it would show those ratings. Press Rename again if that is right.") << QStringLiteral("“b.jpg” will show the ratings of “b.jpg.xmp”.");
        QTest::newRow("a photo, and an .xmp file gets its name by itself") << QStringList{"a.xmp"} << "b.CR2"
            << QStringLiteral("It wasn't renamed, because “b.CR2” has come into this folder and would share these ratings. Press Rename again if that is right.") << QStringLiteral("“b.CR2” will share these ratings.");
        QTest::newRow("ratings with its whole name, and a.xmp goes along") << QStringList{"a.jpg", "a.xmp"} << "b.jpg.xmp"
            << QStringLiteral("It wasn't renamed, because “b.jpg.xmp” has come into this folder and it would show those ratings. Press Rename again if that is right.") << QStringLiteral("“b.jpg” will show the ratings of “b.jpg.xmp”.");
        QTest::newRow("ratings, and its own is of the other kind") << QStringList{"a.jpg", "a.jpg.xmp"} << "b.xmp"
            << QStringLiteral("It wasn't renamed, because “b.xmp” has come into this folder and it would show those ratings. Press Rename again if that is right.") << QStringLiteral("“b.jpg” will show the ratings of “b.xmp”.");
    }
    void aRenameStaysWhenTheyWouldShareUnsaid() {
        QFETCH(QStringList, files);
        QFETCH(QString, late);
        QFETCH(QString, says);
        QFETCH(QString, then);
        const QString old = files[0], now = "b" + old.mid(1);
        Place place;
        Renaming rename(place);
        QVERIFY(place.make(files));
        QVERIFY(rename.ask(old, now));
        QVERIFY(!rename.plan.contains("sharing"));
        QVERIFY(place.make({late}));
        QVERIFY(rename.go());
        QVERIFY(!rename.result["success"].toBool() && !rename.result["stranded"].toBool());
        QCOMPARE(rename.result["error"].toString(), says);
        QCOMPARE(entriesIn(place.from), files + QStringList{late});
        QVERIFY(rename.told.isEmpty());
        QVERIFY(rename.ask(old, now));
        QCOMPARE(rename.plan["sharing"].toString(), then);
        QVERIFY(rename.go() && rename.result["success"].toBool());
    }
    // An .xmp file that comes while the dialog is open belongs to the photo like one that was there.
    void aRenameTakesOneThatCameLater_data() {
        QTest::addColumn<QStringList>("files");    // the first one is renamed
        QTest::addColumn<QStringList>("late");
        QTest::addColumn<QString>("newName");
        QTest::addColumn<Names>("after");
        QTest::newRow("the first one") << QStringList{"a.jpg"} << QStringList{"a.xmp"} << "b.jpg" << Names{{"b.jpg", "a.jpg"}, {"b.xmp", "a.xmp"}};
        QTest::newRow("the other style") << QStringList{"a.jpg", "a.xmp"} << QStringList{"a.jpg.xmp"} << "b.jpg" << Names{{"b.jpg", "a.jpg"}, {"b.jpg.xmp", "a.jpg.xmp"}, {"b.xmp", "a.xmp"}};
        QTest::newRow("another file needs it") << QStringList{"a.jpg", "a.psd"} << QStringList{"a.xmp"} << "b.jpg" << Names{{"a.psd", "a.psd"}, {"a.xmp", "a.xmp"}, {"b.jpg", "a.jpg"}, {"b.xmp", "a.xmp"}};
        QTest::newRow("it is a photo's, not the video's") << QStringList{"a.mov", "a.jpg"} << QStringList{"a.xmp"} << "b.mov" << Names{{"a.jpg", "a.jpg"}, {"a.xmp", "a.xmp"}, {"b.mov", "a.mov"}};
    }
    void aRenameTakesOneThatCameLater() {
        QFETCH(QStringList, files);
        QFETCH(QStringList, late);
        QFETCH(QString, newName);
        QFETCH(Names, after);
        Place place;
        Renaming rename(place);
        QVERIFY(place.make(files));
        QVERIFY(rename.ask(files[0], newName));
        QVERIFY(place.make(late));
        QVERIFY(rename.go());
        QVERIFY2(rename.result["success"].toBool(), qPrintable(rename.result["error"].toString()));
        QCOMPARE(filesIn(place.from), after);
    }
    // A copy that got its name and can't be removed again has that name, so the text says so.
    void aCopyThatStaysIsNamed() {
        Place place;
        Renaming rename(place);
        QVERIFY(place.make({"a.jpg", "a.jpg.xmp", "a.xmp"}));
        QVERIFY(rename.ask("a.jpg", "b.jpg"));
        place.volume.failFrom = place.volume.reads.load(); // nobody knows who needs them, so both are copied
        copy_safety::setFaultHookForTesting([](FaultPoint point, const QString& path, qint64) {
            const QString name = QFileInfo(path).fileName();
            return (point == FaultPoint::Replace && name == "b.xmp") || (point == FaultPoint::BeforeRename && copy_safety::isTemporaryName(name));
        });
        QVERIFY(rename.go());
        QVERIFY(!rename.result["success"].toBool() && !rename.result["stranded"].toBool());
        const QString error = rename.result["error"].toString();
        QVERIFY2(error.startsWith(QStringLiteral("The file keeps its name, because its .xmp file “a.xmp” couldn't be renamed with it. "))
                 && error.endsWith(QStringLiteral("The copy “b.jpg.xmp” couldn't be removed from this folder. Delete it if you don't need it.")), qPrintable(error));
        QCOMPARE(filesIn(place.from), (Names{{"a.jpg", "a.jpg"}, {"a.jpg.xmp", "a.jpg.xmp"}, {"a.xmp", "a.xmp"}, {"b.jpg.xmp", "a.jpg.xmp"}}));
    }
    // All of them or none: a photo whose .xmp file has another name has lost its ratings.
    void aRenameThatFailsPutsAllBack_data() {
        QTest::addColumn<QStringList>("files");
        QTest::addColumn<QString>("late");         // takes a name after the plan
        QTest::addColumn<int>("point");            // what fails, and where
        QTest::addColumn<QString>("at");
        QTest::addColumn<QString>("about");        // the .xmp file that the text names
        QTest::addColumn<bool>("begun");           // whether the photo had its new name for a moment
        const QStringList rated{"a.jpg", "a.xmp"}, shared{"a.jpg", "a.psd", "a.xmp"}, both{"a.jpg", "a.jpg.xmp", "a.xmp"};
        const int none = -1, name = int(FaultPoint::BeforeRename);
        QTest::newRow("the name is taken by then") << rated << "b.xmp" << none << "" << "a.xmp" << true;
        QTest::newRow("it can't be renamed") << rated << "" << name << "b.xmp" << "a.xmp" << true;
        QTest::newRow("the first of two can't") << both << "" << name << "b.jpg.xmp" << "a.jpg.xmp" << true;
        QTest::newRow("the second of two can't") << both << "" << name << "b.xmp" << "a.xmp" << true;
        QTest::newRow("it can't be read for a copy") << shared << "" << int(FaultPoint::Read) << "a.xmp" << "a.xmp" << false;
        QTest::newRow("the copy can't get its name") << shared << "" << int(FaultPoint::Replace) << "b.xmp" << "a.xmp" << true;
        QTest::newRow("the name for the copy is taken by then") << shared << "b.xmp" << none << "" << "a.xmp" << true;
    }
    void aRenameThatFailsPutsAllBack() {
        QFETCH(QStringList, files);
        QFETCH(QString, late);
        QFETCH(int, point);
        QFETCH(QString, at);
        QFETCH(QString, about);
        QFETCH(bool, begun);
        Place place;
        Renaming rename(place);
        QVERIFY(place.make(files));
        QVERIFY(rename.ask("a.jpg", "b.jpg"));
        if (!late.isEmpty()) QVERIFY(place.make({late}));
        bool photoWent = false;                       // used by the worker, read after it is done
        copy_safety::setFaultHookForTesting([&](FaultPoint now, const QString& path, qint64) {
            const QString name = QFileInfo(path).fileName();
            if (now == FaultPoint::BeforeRename && name == "b.jpg") photoWent = true;
            return int(now) == point && name == at;
        });
        QVERIFY(rename.go());
        QVERIFY(!rename.result["success"].toBool() && !rename.result["stranded"].toBool());
        const QString error = rename.result["error"].toString();
        QVERIFY2(error.startsWith(QString("The file keeps its name, because its .xmp file “%1” couldn't be renamed with it. ").arg(about)), qPrintable(error));
        QCOMPARE(photoWent, begun);
        Names before;
        for (const QString& name : files) before.insert(name, name);
        if (!late.isEmpty()) before.insert(late, late);
        QCOMPARE(filesIn(place.from), before);
        QVERIFY(rename.told.isEmpty());
        const auto operations = place.journal->list(10);
        QCOMPARE(operations.size(), std::size_t(1));
        QCOMPARE(operations[0].state, journal::State::Completed);
        for (const auto& item : place.journal->items(operations[0].id, 0, journal::kMaxIntentBatch, nullptr)) {
            QVERIFY(item.outcome);
            const bool failed = QFileInfo(item.intent.source.path).fileName() == about;
            if (failed) QVERIFY(item.outcome->outcome != journal::Outcome::Done && item.outcome->outcome != journal::Outcome::Cancelled);
            else QCOMPARE(item.outcome->outcome, journal::Outcome::Cancelled);
        }
        // And the same name can be tried again.
        copy_safety::setFaultHookForTesting({});
        if (!late.isEmpty()) QVERIFY(QFile::remove(place.file(late)));
        QVERIFY(rename.ask("a.jpg", "b.jpg"));
        QVERIFY(rename.go() && rename.result["success"].toBool());
    }
    // When something can't get its old name back either, the text says what has which name, and the program follows the photo.
    void aRenameThatStopsHalfwaySaysWhatIsWhere_data() {
        QTest::addColumn<bool>("photoStays");      // it can't go back. Else one of its .xmp files can't
        QTest::addColumn<Names>("after");
        QTest::addColumn<QString>("says");
        const QString text = QStringLiteral("The rename stopped halfway, and not every old name could be put back. The file is now called “%1”, and its ratings are in “%2”. Nothing in them was changed.");
        QTest::newRow("the photo") << true << Names{{"a.xmp", "a.xmp"}, {"b.jpg", "a.jpg"}, {"b.jpg.xmp", "a.jpg.xmp"}} << text.arg(QString("b.jpg"), QStringLiteral("b.jpg.xmp”, “a.xmp"));
        QTest::newRow("an .xmp file") << false << Names{{"a.jpg", "a.jpg"}, {"a.xmp", "a.xmp"}, {"b.jpg.xmp", "a.jpg.xmp"}} << text.arg(QString("a.jpg"), QStringLiteral("b.jpg.xmp”, “a.xmp"));
    }
    void aRenameThatStopsHalfwaySaysWhatIsWhere() {
        QFETCH(bool, photoStays);
        QFETCH(Names, after);
        QFETCH(QString, says);
        Place place;
        Renaming rename(place);
        QVERIFY(place.make({"a.jpg", "a.jpg.xmp", "a.xmp"}));
        QVERIFY(rename.ask("a.jpg", "b.jpg"));
        place.refuse({"b.xmp", photoStays ? "a.jpg" : "a.jpg.xmp"});
        QVERIFY(rename.go());
        QVERIFY(!rename.result["success"].toBool() && rename.result["stranded"].toBool());
        QCOMPARE(rename.result["error"].toString(), says);
        QCOMPARE(filesIn(place.from), after);
        QCOMPARE(rename.told, photoStays ? QStringList{"a.jpg -> b.jpg"} : QStringList{});
        for (const auto& item : place.journal->items(place.journal->list(10).at(0).id, 0, journal::kMaxIntentBatch, nullptr)) {
            QVERIFY(item.outcome);
            QCOMPARE(item.outcome->outcome == journal::Outcome::Done, after.contains(QFileInfo(item.intent.target).fileName()));
        }
    }
    // Who picked the files one by one means these. An .xmp file stays then only for a photo that was picked too.
    void filesThatWerePickedThemselves() {
        for (const bool refused : {false, true}) {
            Place place;
            QVERIFY(place.make({"IMG.CR2", "IMG.xmp", "IMG.psd"}));
            QVERIFY(place.ask({"IMG.CR2", "IMG.xmp"}, "file"));
            QCOMPARE(place.plan["targets"].toList().size(), 2);
            if (refused) place.refuse({"IMG.CR2"});
            QVERIFY(place.go());
            QCOMPARE(entriesIn(place.from), refused ? (QStringList{"IMG.CR2", "IMG.psd", "IMG.xmp"}) : QStringList{"IMG.psd"});
            QCOMPARE(place.errors.value("IMG.xmp"), QString(refused ? "SidecarKept: IMG.CR2" : ""));
        }
    }
    // Each .xmp file goes right after its photo, so that somebody who stops halfway doesn't part the two. And the folder isn't read for each.
    void manyPhotos() {
        constexpr int count = 300;
        Place place;
        QStringList photos, expected;
        for (int i = 0; i < count; ++i) {
            const QString stem = QStringLiteral("p%1").arg(i, 3, 10, QLatin1Char('0'));
            photos << stem + ".jpg";
            expected << stem + ".jpg" << stem + ".xmp";
        }
        QVERIFY(place.make(expected));
        QVERIFY(place.ask(photos, "asset"));
        QCOMPARE(place.volume.reads.load(), 2);       // what belongs to the photos, and what stays
        QElapsedTimer timer;
        timer.start();
        QVERIFY(place.go());
        QCOMPARE(place.order, expected);
        QVERIFY(entriesIn(place.from).isEmpty());
        QVERIFY2(place.volume.reads.load() - 2 <= 1 + timer.elapsed() / 1000, qPrintable(QString::number(place.volume.reads.load())));
    }
};
QTEST_GUILESS_MAIN(SidecarMoveTests)
#include "sidecar_move_tests.moc"
