// SIDECARS: which .xmp files a move takes along, for the plan and while it runs, and what the operation journal says of them. Generated files
// in a temporary folder only.
#include <QtTest>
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
#include "copy_safety.hpp"
#include "copy_safety_test_support.hpp"
#include "mutation_journal.hpp"
#include "glancelot/copy_move_service.hpp"

using namespace glancelot;
using copy_safety::FaultPoint;
using cstest::entriesIn;
using cstest::writeBytes;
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
    QString file(const QString& name) const { return from + "/" + name; }
    bool make(const QStringList& names) const {
        return std::all_of(names.begin(), names.end(), [this](const QString& name) { return writeBytes(file(name), name.toUtf8()); });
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
    bool go() {
        QSignalSpy done(&service, &CopyMoveService::batchFinished);
        return service.confirmTransfer(plan["id"].toULongLong(), CopyMoveService::CollisionPolicy::RenameBoth)
            && QTest::qWaitFor([&] { return done.size() == 1 && copy_safety::sweepsPendingForTesting == 0; }, 60000);
    }
    QVariantMap companion(const QString& name) const {
        for (const QVariant& row : plan["companions"].toList()) if (row.toMap()["name"].toString() == name) return row.toMap();
        return {};
    }
};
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
    // The record of each item says what was done with it, so that undoing it, and the check after a crash, do the right thing.
    void theJournalTellsACopyFromAMove() {
        Place place;
        QVERIFY(place.make({"IMG.CR2", "IMG.xmp", "IMG.psd", "b.jpg", "b.xmp"}));
        QVERIFY(place.ask({"IMG.CR2", "b.jpg"}, "asset"));
        QVERIFY(place.make({"b.psd"}));               // so b.xmp was recorded as a move, and is then copied
        QVERIFY(place.go());
        QCOMPARE(entriesIn(place.from), (QStringList{"IMG.psd", "IMG.xmp", "b.psd", "b.xmp"}));
        const auto operations = place.journal->list(10);
        QCOMPARE(operations.size(), std::size_t(1));
        QCOMPARE(operations[0].header.kind, journal::Kind::Move);
        QCOMPARE(operations[0].state, journal::State::Completed);
        QCOMPARE(operations[0].unknown, 0u);
        QMap<QString, QStringList> done;
        for (const auto& item : place.journal->items(operations[0].id, 0, journal::kMaxIntentBatch, nullptr)) {
            QVERIFY(item.outcome);
            if (item.outcome->outcome != journal::Outcome::Done) continue;
            const bool copy = item.intent.kind == journal::Kind::Copy;
            QCOMPARE(item.outcome->undo, std::uint32_t(copy ? journal::UndoCapability::TrashCopy : journal::UndoCapability::ReverseMove));
            done[copy ? "copied" : "moved"] << QFileInfo(item.intent.source.path).fileName();
        }
        for (QStringList& names : done) names.sort();
        QCOMPARE(done["copied"], (QStringList{"IMG.xmp", "b.xmp"}));
        QCOMPARE(done["moved"], (QStringList{"IMG.CR2", "b.jpg"}));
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
