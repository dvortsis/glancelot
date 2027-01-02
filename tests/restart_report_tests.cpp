// B2-SLIM-B3: the report service on a real journal, in folders of the test's own, with a fake trash. An interrupted operation is one whose
// handle went away before the operation was finished, which is what a crash leaves too.
#include <QtTest>
#include <QProcess>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <thread>
#include "operation_journal_internal.hpp"   // first: it brings the journal's header and, on Windows, windows.h without min and max
#include "copy_safety.hpp"
#include "copy_safety_test_support.hpp"
#include "system_path_test_support.hpp"
#include "mutation_journal.hpp"
#include "restart_report.hpp"
#include "glancelot/copy_move_service.hpp"
#include "glancelot/file_operation_service.hpp"
#include "glancelot/platform_integration.hpp"

using namespace glancelot;
using namespace glancelot::journal;
using cstest::entriesIn;
using cstest::writeBytes;
using journal::detail::Point;

namespace {
QByteArray bytesOf(const QString& path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>"); }

struct FakeTrash final : TrashBackend {
    QString bin;
    std::atomic_int asked{0};
    explicit FakeTrash(QString folder) : bin(std::move(folder)) { QDir().mkpath(bin); }
    DeleteResult moveToTrash(const MutationTarget& target) override {
        ++asked;
        const QString path = assets::detail::displayPath(target.path);
        const bool ok = QFile::rename(path, bin + "/" + QFileInfo(path).fileName());
        return {target.path, ok ? DeleteOutcome::Trashed : DeleteOutcome::Failed, {}, {}};
    }
};

struct Rig {
    QTemporaryDir temp;
    QString journalDir() const { return QDir::cleanPath(temp.filePath("profile/journal")); }
    QString file(const QString& name) const { return QDir::cleanPath(temp.filePath("photos/" + name)); }
    Rig() { QDir().mkpath(temp.filePath("photos")); }
    ~Rig() {
        journal::detail::setHookForTesting({});
        journal::detail::limits() = {};
        copy_safety::setFaultHookForTesting({});
        mutation_journal::install(nullptr);
        RestartReport::maxKept = RestartReport::kMaxKept;
        RestartReport::lookAgainMs = 5000;
    }
    void unplug(const QString& folder) const { journal::detail::setHookForTesting([folder](Point p, const QString& path) { return p == Point::Look && path.startsWith(folder); }); }
    QString lockOf(const QVariantMap& row) const { return QDir(journalDir()).filePath("op-" + row["operation"].toString().rightJustified(16, QLatin1Char('0')) + ".lock"); }
    // One item that is recorded and starts, and then its program is gone.
    void interrupt(ItemIntent intent, const std::function<void(Operation&, const ItemIntent&)>& started = {}, bool backup = false) const {
        const auto journal = OperationJournal::open(journalDir(), nullptr);
        QVERIFY(journal);
        OperationHeader header;
        header.kind = intent.kind; header.itemCount = 1; header.totalPathBytes = 2000;
        auto operation = journal->begin(header, nullptr);
        QVERIFY(operation);
        if (backup) intent.preimagePath = operation->preimagePathFor(0);
        QCOMPARE(operation->recordIntents({intent}).code, Code::Ok);
        if (started) started(*operation, intent);
    }
    ItemIntent intent(Kind kind, const QString& source, const QString& target) const {
        std::error_code error;
        ItemIntent i;
        i.kind = kind;
        i.source = mutation_journal::snapshotOf(*snapshotTarget(assets::detail::nativePath(file(source)), error));
        i.target = file(target);
        return i;
    }
    // The line after the first one can't be read, and a good one follows, so it isn't a torn end.
    void damage() const {
        const QDir folder(journalDir());
        const QString record = folder.filePath(folder.entryList({"op-*.gjl"}).at(0));
        QByteArray lines = bytesOf(record);
        lines[lines.indexOf('\n') + 3] = '#';
        lines += lines.first(lines.indexOf('\n') + 1);
        QVERIFY(QFile::remove(record));
        writeBytes(record, lines);
    }
    // The recorded drive has another number than the one that is there. `damagedLater`: a line after it can't be read. `sourceToo`: the
    // original was on it as well. `numbered`: its files have numbers. `folderToo`: the folder that the change went to is on it.
    void renumber(bool samePlace, bool damagedLater = false, bool sourceToo = true, bool numbered = true, bool folderToo = true) const {
        const QDir folder(journalDir());
        const QString record = folder.filePath(folder.entryList({"op-*.gjl"}).at(0));
        QByteArrayList lines = bytesOf(record).split('\n');
        QJsonObject intent;
        QVERIFY(journal::detail::openLine(lines[1], &intent));
        intent.remove("crc");
        const auto other = [](const QJsonValue& number) { return journal::detail::hex(number.toString().toULongLong(nullptr, 16) + 1); };
        QJsonObject source = intent["source"].toObject();
        if (sourceToo) source["vol"] = other(source["vol"]);
        if (!numbered) source["file"] = journal::detail::hex(0);
        intent["source"] = source;
        if (folderToo) intent["folderVol"] = other(intent["folderVol"]);
        if (!samePlace) intent["mount"] = "/another/place";
        lines[1] = journal::detail::sealLine(intent).chopped(1);
        QByteArray all = lines.join('\n');
        if (damagedLater) all += "{\"type\":\"outc\n" + lines[0] + '\n';
        QVERIFY(QFile::remove(record));
        writeBytes(record, all);
    }
    // A photo is away under another name, and something else has its own by now.
    QString held(const QString& name) const {
        writeBytes(file(name), "the photo " + name.toUtf8());
        ItemIntent i = intent(Kind::Rename, name, name.toUpper());
        i.backupPath = file(".tmp_rename_0" + QString::number(name.size()));
        interrupt(i, [&](Operation&, const ItemIntent& intent) {
            QVERIFY(QFile::rename(file(name), intent.backupPath));
            writeBytes(file(name), "somebody else's");
        });
        return i.backupPath;
    }
    // One operation that has moved `count` photos to other names and then stopped. `taken`: something else has each photo's own name by now.
    void heldPhotos(int count, bool taken) const {
        const auto journal = OperationJournal::open(journalDir(), nullptr);
        QVERIFY(journal);
        OperationHeader header;
        header.kind = Kind::BatchRename; header.itemCount = quint32(count); header.totalPathBytes = quint64(count) * 2000;
        const auto operation = journal->begin(header, nullptr);
        QVERIFY(operation);
        std::vector<ItemIntent> batch;
        for (int n = 0; n < count; ++n) {
            const QString name = QStringLiteral("%1.jpg").arg(n);
            writeBytes(file(name), "photo " + QByteArray::number(n));
            ItemIntent i = intent(Kind::BatchRename, name, "new " + name);
            i.index = quint32(n);
            i.backupPath = file(QStringLiteral(".tmp_rename_%1").arg(n, 4, 16, QLatin1Char('0')));
            batch.push_back(i);
            if (batch.size() < kMaxIntentBatch && n + 1 < count) continue;
            QCOMPARE(operation->recordIntents(batch).code, Code::Ok);
            for (const ItemIntent& each : batch) {
                QVERIFY(QFile::rename(each.source.path, each.backupPath));
                if (taken) writeBytes(each.source.path, "somebody else's");
            }
            batch.clear();
        }
    }
    // One operation that was writing `count` sidecars. All but the last are done, and the journal keeps the earlier version of each. The last
    // one: its earlier version is kept too and the file is gone; or, without `copy`, it wasn't begun, and another program has written it.
    void sidecars(int count, bool copy) const {
        const auto journal = OperationJournal::open(journalDir(), nullptr);
        QVERIFY(journal);
        OperationHeader header;
        header.kind = Kind::SidecarWrite; header.itemCount = quint32(count); header.totalPathBytes = quint64(count) * 500;
        const auto operation = journal->begin(header, nullptr);
        QVERIFY(operation);
        for (int from = 0; from < count; from += int(kMaxIntentBatch)) {
            std::vector<ItemIntent> batch;
            std::vector<ItemOutcome> outcomes;
            for (int n = from; n < (std::min)(count, from + int(kMaxIntentBatch)); ++n) {
                const QString name = QStringLiteral("%1.xmp").arg(n);
                writeBytes(file(name), "rating=3");
                ItemIntent i = intent(Kind::SidecarWrite, name, name);
                i.index = quint32(n);
                i.partialPath = file(QStringLiteral(".~gl%1.tmp").arg(n, 8, 16, QLatin1Char('0')));
                i.backupPath = file(QStringLiteral(".~gb%1.tmp").arg(n, 8, 16, QLatin1Char('0')));
                i.preimagePath = operation->preimagePathFor(quint32(n));
                batch.push_back(i);
            }
            QCOMPARE(operation->recordIntents(batch).code, Code::Ok);
            for (const ItemIntent& i : batch) {
                const bool last = int(i.index) + 1 == count;
                if (last && !copy) { writeBytes(i.target, "rating=5 of another program"); break; }
                writeBytes(i.partialPath, "rating=4");
                QCOMPARE(operation->sealPreimage(i.index).code, Code::Ok);
                if (last) { QVERIFY(QFile::remove(i.partialPath) && QFile::remove(i.target)); break; }
                QVERIFY(QFile::remove(i.target) && QFile::rename(i.partialPath, i.target));
                ItemOutcome done{i.index, Outcome::Done};
                done.undo = std::uint32_t(UndoCapability::RestorePreimage);
                outcomes.push_back(done);
            }
            QCOMPARE(operation->recordOutcomes(outcomes).code, Code::Ok);
        }
    }
    // One operation that stopped: each step is "name > new name", and "done: " stands before those that were done. `count` is how many were planned.
    void stopped(Kind kind, const QString& scope, int count, const QStringList& steps) const {
        const auto journal = OperationJournal::open(journalDir(), nullptr);
        QVERIFY(journal);
        OperationHeader header;
        header.kind = kind; header.scope = scope; header.itemCount = quint32(count); header.totalPathBytes = quint64(count) * 2000;
        const auto operation = journal->begin(header, nullptr);
        QVERIFY(operation);
        std::vector<ItemIntent> intents;
        std::vector<ItemOutcome> outcomes;
        for (QString step : steps) {
            const bool done = step.startsWith("done: ");
            if (done) step.remove(0, 6);
            const QString from = step.section(" > ", 0, 0), to = step.section(" > ", 1);
            if (!QFile::exists(file(from))) QVERIFY(writeBytes(file(from), from.toUtf8()));
            QVERIFY(QDir().mkpath(QFileInfo(file(to)).path()));
            ItemIntent i = intent(kind, from, to);
            i.index = quint32(intents.size());
            if (done) outcomes.push_back({i.index, Outcome::Done});
            intents.push_back(i);
        }
        QCOMPARE(operation->recordIntents(intents).code, Code::Ok);
        for (const ItemOutcome& one : outcomes) {
            const ItemIntent& i = intents[one.index];
            QVERIFY(QFile::rename(i.source.path, i.target));
        }
        QCOMPARE(operation->recordOutcomes(outcomes).code, Code::Ok);
    }
    // A move of `count` items that stopped between the last photo and its .xmp file. Nothing of the photos before it is there.
    void longMove(int count) const {
        const auto journal = OperationJournal::open(journalDir(), nullptr);
        QVERIFY(journal);
        OperationHeader header;
        header.kind = Kind::Move; header.scope = "sidecars"; header.itemCount = quint32(count); header.totalPathBytes = quint64(count) * 2000;
        const auto operation = journal->begin(header, nullptr);
        QVERIFY(operation);
        for (const char* name : {"a.jpg", "a.xmp"}) QVERIFY(writeBytes(file(name), name));
        QVERIFY(QDir().mkpath(file("there")));
        const ItemIntent photo = intent(Kind::Move, "a.jpg", "there/a.jpg"), ratings = intent(Kind::Move, "a.xmp", "there/a.xmp");
        QVERIFY(QFile::rename(photo.source.path, photo.target));
        for (int from = 0; from < count; from += int(kMaxIntentBatch)) {
            std::vector<ItemIntent> batch;
            std::vector<ItemOutcome> outcomes;
            for (int n = from; n < (std::min)(count, from + int(kMaxIntentBatch)); ++n) {
                ItemIntent i = n + 1 == count ? ratings : photo;
                i.index = quint32(n);
                if (n + 2 < count) {
                    i.source.path = file(QStringLiteral("%1.jpg").arg(n));
                    i.target = file(QStringLiteral("there/%1.jpg").arg(n));
                }
                if (n + 1 < count) outcomes.push_back({i.index, Outcome::Done});
                batch.push_back(std::move(i));
            }
            QCOMPARE(operation->recordIntents(batch).code, Code::Ok);
            if (!outcomes.empty()) QCOMPARE(operation->recordOutcomes(outcomes).code, Code::Ok);
        }
    }
    // One operation of `count` moves without a clear result: the photos are at neither of their places. The first `named` had a temporary name.
    void unclearMoves(int count, int named) const {
        const auto journal = OperationJournal::open(journalDir(), nullptr);
        QVERIFY(journal);
        OperationHeader header;
        header.kind = Kind::Move; header.itemCount = quint32(count); header.totalPathBytes = quint64(count) * 1000;
        const auto operation = journal->begin(header, nullptr);
        QVERIFY(operation);
        writeBytes(file("a.jpg"), "a photo");
        const ItemIntent any = intent(Kind::Move, "a.jpg", "b.jpg");
        QVERIFY(QFile::remove(file("a.jpg")));
        std::vector<ItemIntent> batch;
        for (int n = 0; n < count; ++n) {
            ItemIntent i = any;
            i.index = quint32(n);
            i.source.path = file(QStringLiteral("%1.jpg").arg(n));
            i.target = file(QStringLiteral("new %1.jpg").arg(n));
            if (n < named) i.partialPath = file(QStringLiteral(".~gl%1.tmp").arg(n, 8, 16, QLatin1Char('0')));
            batch.push_back(i);
            if (batch.size() < kMaxIntentBatch && n + 1 < count) continue;
            QCOMPARE(operation->recordIntents(batch).code, Code::Ok);
            batch.clear();
        }
    }
    // A sidecar that somebody else changed before the new content was in place. The journal keeps the earlier one.
    void unclearSidecar() const {
        writeBytes(file("a.xmp"), "rating=3");
        ItemIntent i = intent(Kind::SidecarWrite, "a.xmp", "a.xmp");
        i.partialPath = file(".~gl0000000b.tmp");
        i.backupPath = file(".~gb0000000b.tmp");
        interrupt(i, [&](Operation& operation, const ItemIntent& intent) {
            writeBytes(intent.partialPath, "rating=4");
            QCOMPARE(operation.sealPreimage(0).code, Code::Ok);
            QVERIFY(QFile::remove(intent.partialPath));
            writeBytes(file("a.xmp"), "rating=5 of another program");
        }, true);
    }
};
// The service, and what it said.
struct Report {
    std::shared_ptr<FakeTrash> trash;
    RestartReport service;
    QSignalSpy announced{&service, &RestartReport::announced}, finished{&service, &RestartReport::finished};
    explicit Report(const Rig& rig) : trash(std::make_shared<FakeTrash>(rig.temp.filePath("bin"))) { service.install(rig.journalDir(), trash); }
    bool idle() { return QTest::qWaitFor([this] { return !service.busy(); }, 30000); }
    bool check() { service.check(); return idle(); }
    bool refresh() { service.refresh(); return idle(); }
    quint64 putBack(const QVariantMap& row) { return service.putBack(row["operation"].toString(), row["index"].toInt(), row["path"].toString(), row["state"].toString()); }
    quint64 trashIt(const QVariantMap& row) { return service.moveToTrash(row["operation"].toString(), row["index"].toInt(), row["path"].toString(), row["state"].toString()); }
    quint64 discard(const QVariantMap& row, bool accept) { return service.discard(row["operation"].toString(), row["copies"].toInt(), row["openCopies"].toInt(), accept); }
    QVariantMap unclear() const { return service.unclear().size() == 1 ? service.unclear().at(0).toMap() : QVariantMap{}; }
    QVariantMap report() const { return announced.isEmpty() ? QVariantMap{} : announced.last().at(0).toMap(); }
    QVariantMap only() const { return service.kept().size() == 1 ? service.kept().at(0).toMap() : QVariantMap{}; }
    // Waits for the answer to `id`.
    QVariantMap answer(quint64 id) {
        if (id == 0 || !QTest::qWaitFor([this] { return !finished.isEmpty(); }, 30000)) return {};
        const auto got = finished.takeFirst();
        return got.at(0).toULongLong() == id ? got.at(1).toMap() : QVariantMap{};
    }
};
}

class RestartReportTests final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { copy_safety::patienceMs = 50; }

    void installingTouchesNothing() {
        Rig rig;
        {
            RestartReport service;
            service.check();                                                // nothing to check yet
            QVERIFY(!service.busy());
            service.install(rig.journalDir());
            QVERIFY(mutation_journal::installed());
            QVERIFY(!QFile::exists(rig.journalDir()));
            QCOMPARE(service.state(), "unchecked");
        }
        QVERIFY(!mutation_journal::installed());                            // it takes its own journal back
    }
    // A stand-in takes the place of the system, so no file manager opens.
    void aFileIsShownAndTheAnswerComesLater() {
        const auto gate = std::make_shared<QSemaphore>(0);
        const auto begun = std::make_shared<QSemaphore>(0);
        PlatformIntegration::setRevealer([gate, begun](const QString& path) {
            if (path.endsWith("late.jpg")) begun->release();
            return gate->tryAcquire(1, 60000) && !path.endsWith("bad.jpg");
        });
        const auto back = qScopeGuard([&] { gate->release(100); PlatformIntegration::setRevealer({}); });
        RestartReport service;
        QSignalSpy shown(&service, &RestartReport::shown);
        const auto answers = [&](const QString& path, bool opened) {
            const int before = int(shown.size());
            const quint64 id = service.showInFolder(path);
            if (id == 0 || int(shown.size()) != before || service.busy()) return false; // it doesn't wait, and never answers before it returns
            gate->release(path.isEmpty() ? 0 : 1);
            return QTest::qWaitFor([&] { return int(shown.size()) == before + 1; }, 10000) && shown.last().at(0).toULongLong() == id && shown.last().at(1).toBool() == opened;
        };
        QVERIFY(answers("/photos/good.jpg", true));
        QVERIFY(answers("/photos/bad.jpg", false));
        QVERIFY(answers("", false));                                        // refused at once, and the answer still comes later
        // The service goes away while the system is at work. An answer that still used it would end the program here: the next one comes after it.
        auto gone = std::make_unique<RestartReport>();
        int heard = 0;
        connect(gone.get(), &RestartReport::shown, this, [&heard] { ++heard; });
        QVERIFY(gone->showInFolder("/photos/late.jpg") > 0);
        QVERIFY(begun->tryAcquire(1, 10000));
        gone.reset();
        gate->release();
        QVERIFY(answers("/photos/good.jpg", true));
        QCOMPARE(heard, 0);
    }
    void nothingIsAskedOnTheCallingThread() {
        Rig rig;
        rig.held("a.jpg");
        std::atomic<int> here{0}, elsewhere{0};
        const auto self = std::this_thread::get_id();
        Report r(rig);
        journal::detail::setHookForTesting([&](Point, const QString&) { ++(std::this_thread::get_id() == self ? here : elsewhere); return false; });
        QVERIFY(r.check());
        const QVariantMap row = r.only();
        QVERIFY(r.answer(r.trashIt(row)).value("ok").toBool());
        QVERIFY(r.refresh());
        journal::detail::setHookForTesting({});
        QCOMPARE(here.load(), 0);
        QVERIFY(elsewhere > 0);
    }
    void aQuietStartSaysNothing() {
        Rig rig;
        Report r(rig);
        QVERIFY(r.check());
        QCOMPARE(r.service.state(), "ready");
        QCOMPARE(r.announced.size(), 0);
        QVERIFY(r.service.kept().isEmpty());
        QVERIFY(r.refresh());
        QVERIFY(!QFile::exists(rig.temp.filePath("profile")));              // who only views photos gets no new files
        // What is recorded after such a check is found by the next look.
        const QString held = rig.held("a.jpg");
        QVERIFY(r.refresh());
        QCOMPARE(r.service.state(), "ready");
        QCOMPARE(r.only()["path"].toString(), QDir::toNativeSeparators(held));
    }
    // The list of files shows no .xmp files, so a photo that was parted from its own is named, and where both are.
    void aPhotoWithoutItsRatingsIsNamed_data() {
        QTest::addColumn<int>("kind");
        QTest::addColumn<QString>("scope");
        QTest::addColumn<int>("count");
        QTest::addColumn<QStringList>("steps");
        QTest::addColumn<QStringList>("others");    // files that are there as well
        QTest::addColumn<QStringList>("says");      // for each such photo: it, its folder's name, its .xmp files and the name of theirs
        const int rename = int(Kind::Rename), move = int(Kind::Move);
        const QStringList none{};
        QTest::newRow("a rename") << rename << "" << 2 << QStringList{"done: a.jpg > b.jpg", "a.xmp > b.xmp"} << none << QStringList{"b.jpg in photos: a.xmp in photos"};
        QTest::newRow("both styles") << rename << "" << 3 << QStringList{"done: a.jpg > b.jpg", "a.jpg.xmp > b.jpg.xmp", "a.xmp > b.xmp"} << none << QStringList{"b.jpg in photos: a.jpg.xmp, a.xmp in photos"};
        QTest::newRow("one of two") << rename << "" << 3 << QStringList{"done: a.jpg > b.jpg", "done: a.jpg.xmp > b.jpg.xmp", "a.xmp > b.xmp"} << none << QStringList{"b.jpg in photos: a.xmp in photos"};
        QTest::newRow("another ending, so it is still its own") << rename << "" << 3 << QStringList{"done: a.jpg > a.jpeg", "done: a.jpg.xmp > a.jpeg.xmp", "a.xmp > c.xmp"} << none << none;
        QTest::newRow("a move") << move << "sidecars" << 4 << QStringList{"done: a.jpg > there/a.jpg", "a.xmp > there/a.xmp", "c.jpg > there/c.jpg", "c.xmp > there/c.xmp"} << none << QStringList{"a.jpg in there: a.xmp in photos"};
        QTest::newRow("a move, and all is together") << move << "sidecars" << 4 << QStringList{"done: a.jpg > there/a.jpg", "done: a.xmp > there/a.xmp", "c.jpg > there/c.jpg", "c.xmp > there/c.xmp"} << none << none;
        QTest::newRow("recorded as far as the photo") << move << "sidecars" << 2 << QStringList{"done: a.jpg > there/a.jpg"} << QStringList{"a.xmp"} << QStringList{"a.jpg in there: a.xmp in photos"};
        QTest::newRow("recorded as far as the photo, which went alone") << move << "file" << 2 << QStringList{"done: a.jpg > there/a.jpg"} << QStringList{"a.xmp"} << none;
    }
    void aPhotoWithoutItsRatingsIsNamed() {
        QFETCH(int, kind); QFETCH(QString, scope); QFETCH(int, count); QFETCH(QStringList, steps); QFETCH(QStringList, others); QFETCH(QStringList, says);
        Rig rig;
        for (const QString& name : others) QVERIFY(writeBytes(rig.file(name), "ratings"));
        rig.stopped(Kind(kind), scope, count, steps);
        if (QTest::currentTestFailed()) return;
        Report r(rig);
        QVERIFY(r.check());
        QCOMPARE(r.announced.size(), 1);
        const QVariantList operations = r.announced.at(0).at(0).toMap()["operations"].toList();
        QCOMPARE(operations.size(), 1);
        QCOMPARE(operations.at(0).toMap().contains("apart"), !says.isEmpty());
        QStringList found;
        for (const QVariant& each : operations.at(0).toMap()["apart"].toList()) {
            const QVariantMap row = each.toMap();
            const auto folder = [&](const char* key) { return QFileInfo(QDir::fromNativeSeparators(row[key].toString())).fileName(); };
            const QStringList ratings = row["ratings"].toStringList();
            found << row["photo"].toString() + " in " + folder("photoFolder") + ": " + ratings.join(", ") + " in " + folder("folder");
            QCOMPARE(QDir::fromNativeSeparators(row["path"].toString()), rig.file(ratings.value(0)));
        }
        QCOMPARE(found, says);
        QCOMPARE(operations.at(0).toMap()["apartNotListed"].toInt(), 0);
    }
    // What stopped last is at the end of the record, however long that is.
    void aPhotoAtTheEndOfALongRecordIsNamed() {
        Rig rig;
        rig.longMove(4200);
        if (QTest::currentTestFailed()) return;
        Report r(rig);
        QVERIFY(r.check());
        QCOMPARE(r.announced.size(), 1);
        const QVariantList operations = r.announced.at(0).at(0).toMap()["operations"].toList();
        QCOMPARE(operations.size(), 1);
        QCOMPARE(operations.at(0).toMap()["done"].toInt(), 4199);
        const QVariantList apart = operations.at(0).toMap()["apart"].toList();
        QCOMPARE(apart.size(), 1);
        QCOMPARE(apart.at(0).toMap()["photo"].toString(), "a.jpg");
        QCOMPARE(apart.at(0).toMap()["ratings"].toStringList(), QStringList{"a.xmp"});
        QCOMPARE(QDir::fromNativeSeparators(apart.at(0).toMap()["path"].toString()), rig.file("a.xmp"));
        QCOMPARE(operations.at(0).toMap()["apartNotListed"].toInt(), 0);
    }
    // An interrupted copy: said once, and nothing of it is left.
    void anInterruptedOperationIsAnnouncedOnce() {
        Rig rig;
        writeBytes(rig.file("a.jpg"), "a photo");
        ItemIntent i = rig.intent(Kind::Copy, "a.jpg", "copy.jpg");
        i.partialPath = rig.file(".~gl0000000a.tmp");
        rig.interrupt(i, [](Operation&, const ItemIntent& intent) { writeBytes(intent.partialPath, "a ph"); });
        {
            Report r(rig);
            QVERIFY(r.refresh());
            QCOMPARE(r.service.state(), "unchecked");                       // looking isn't the check
            QVERIFY(QFile::exists(i.partialPath));
            QVERIFY(r.check());
            QCOMPARE(r.announced.size(), 1);
            const QVariantMap report = r.announced.at(0).at(0).toMap();
            const QVariantList operations = report["operations"].toList();
            QCOMPARE(operations.size(), 1);
            const QVariantMap one = operations.at(0).toMap();
            QCOMPARE(one["kind"].toString(), "copy");
            QCOMPARE(one["folder"].toString(), QDir::toNativeSeparators(QFileInfo(i.source.path).path()));
            QCOMPARE(one["done"].toInt(), 0);
            QCOMPARE(one["notStarted"].toInt(), 1);
            QCOMPARE(one["unknown"].toInt(), 0);
            QCOMPARE(report["kept"].toInt(), 0);
            QCOMPARE(entriesIn(rig.temp.filePath("photos")), QStringList{"a.jpg"});
        }
        Report next(rig);                                                   // even though nobody said that it was shown
        QVERIFY(next.check());
        QCOMPARE(next.announced.size(), 0);
    }
    // The engine tells an unclear result once. When the window closed before anybody could read it, the next start says it again.
    void anUnclearResultIsAnnouncedUntilItWasShown() {
        Rig rig;
        writeBytes(rig.file("a.jpg"), "a photo");
        rig.interrupt(rig.intent(Kind::Move, "a.jpg", "b.jpg"), [&](Operation&, const ItemIntent&) { QVERIFY(QFile::remove(rig.file("a.jpg"))); });
        for (int start = 0; start < 4; ++start) {
            Report r(rig);
            QVERIFY(r.check());
            QCOMPARE(r.announced.size(), start < 2 ? 1 : 0);
            QCOMPARE(r.service.unclear().size(), 1);
            if (start >= 2) continue;
            const QVariantList operations = r.announced.at(0).at(0).toMap()["operations"].toList();
            QCOMPARE(operations.size(), 1);
            const QVariantMap one = operations.at(0).toMap();
            QCOMPARE(one["kind"].toString(), "move");
            QCOMPARE(one["unknown"].toInt(), 1);
            QCOMPARE(one["unknownPaths"].toStringList(), QStringList{QDir::toNativeSeparators(rig.file("a.jpg"))});
            if (start == 1) { r.service.announcementShown(); QVERIFY(r.idle()); }
        }
    }
    void whatIsKeptIsAnnouncedUntilItWasShown() {
        Rig rig;
        const QString held = rig.held("a.jpg");
        for (int start = 0; start < 4; ++start) {
            Report r(rig);
            QVERIFY(r.check());
            QCOMPARE(r.announced.size(), start < 2 ? 1 : 0);                // the first two starts ended before anybody could read it
            const QVariantMap row = r.only();                               // and it can always be looked at
            QCOMPARE(row["type"].toString(), "file");
            QCOMPARE(row["state"].toString(), "occupied");
            QCOMPARE(row["name"].toString(), "a.jpg");
            QCOMPARE(row["path"].toString(), QDir::toNativeSeparators(held));
            QCOMPARE(row["canPutBack"].toBool(), false);
            QCOMPARE(row["canTrash"].toBool(), true);
            if (start == 1) { r.service.announcementShown(); QVERIFY(r.idle()); }
        }
        rig.held("other.jpg");                                              // something new is said, whatever was said before
        Report r(rig);
        QVERIFY(r.check());
        QCOMPARE(r.announced.size(), 1);
        QCOMPARE(r.announced.at(0).at(0).toMap()["kept"].toInt(), 2);
    }
    void aFileThatWasPutBackIsNamed_data() {
        QTest::addColumn<bool>("finished");
        QTest::newRow("its program was gone") << false;
        QTest::newRow("the rename had failed, and so had moving it back") << true;
    }
    void aFileThatWasPutBackIsNamed() {
        QFETCH(bool, finished);
        Rig rig;
        writeBytes(rig.file("a.jpg"), "the photo");
        ItemIntent i = rig.intent(Kind::Rename, "a.jpg", "A.jpg");
        i.backupPath = rig.file(".tmp_rename_0a");
        rig.interrupt(i, [&](Operation& operation, const ItemIntent& intent) {
            QVERIFY(QFile::rename(rig.file("a.jpg"), intent.backupPath));
            if (!finished) return;
            QCOMPARE(operation.recordOutcomes({ItemOutcome{0, Outcome::Failed}}).code, Code::Ok);
            QCOMPARE(operation.setState(State::Failed).code, Code::Ok);
        });
        Report r(rig);
        QVERIFY(r.check());
        QCOMPARE(r.announced.size(), 1);
        QCOMPARE(r.announced.at(0).at(0).toMap()["operations"].toList().size(), 1);
        const QVariantList restored = r.announced.at(0).at(0).toMap()["restored"].toList();
        QCOMPARE(restored.size(), 1);
        QCOMPARE(restored.at(0).toMap()["path"].toString(), QDir::toNativeSeparators(rig.file("a.jpg")));
        QCOMPARE(bytesOf(rig.file("a.jpg")), QByteArray("the photo"));
        QVERIFY(r.service.kept().isEmpty());
    }
    void putBackAsSoonAsTheNameIsFree() {
        Rig rig;
        const QString held = rig.held("a.jpg");
        Report r(rig);
        QVERIFY(r.check());
        QVariantMap result = r.answer(r.putBack(r.only()));
        QCOMPARE(result["code"].toString(), "conflict");
        QCOMPARE(bytesOf(rig.file("a.jpg")), QByteArray("somebody else's"));
        QVERIFY(QFile::remove(rig.file("a.jpg")));
        QVERIFY(r.refresh());
        QCOMPARE(r.only()["state"].toString(), "free");
        QCOMPARE(r.only()["canPutBack"].toBool(), true);
        const quint64 id = r.putBack(r.only());
        QCOMPARE(r.putBack(r.only()), quint64(0));              // one at a time: a second press does nothing
        result = r.answer(id);
        QCOMPARE(result["ok"].toBool(), true);
        QCOMPARE(result["action"].toString(), "putBack");
        QVERIFY(r.service.kept().isEmpty());                                // up to date when the answer comes
        QCOMPARE(bytesOf(rig.file("a.jpg")), QByteArray("the photo a.jpg"));
        QVERIFY(!QFile::exists(held));
        QCOMPARE(r.service.putBack("no number", 0, "", ""), quint64(0));
    }
    void theHeldFileGoesToTheTrash() {
        Rig rig;
        const QString held = rig.held("a.jpg");
        Report r(rig);
        QVERIFY(r.check());
        const QVariantMap result = r.answer(r.trashIt(r.only()));
        QCOMPARE(result["ok"].toBool(), true);
        QCOMPARE(entriesIn(r.trash->bin), QStringList{QFileInfo(held).fileName()});
        QCOMPARE(bytesOf(rig.file("a.jpg")), QByteArray("somebody else's"));
        QVERIFY(r.service.kept().isEmpty());
    }
    // The last copy of a photo keeps its temporary name. The report says where it is and can't remove it.
    void aCopyWithoutAName_data() {
        QTest::addColumn<QString>("then");
        QTest::newRow("the person names it") << "named";
        QTest::newRow("its folder is renamed") << "folder";
    }
    void aCopyWithoutAName() {
        QFETCH(QString, then);
        Rig rig;
        writeBytes(rig.file("a.jpg"), "a photo");
        ItemIntent i = rig.intent(Kind::Copy, "a.jpg", "copy.jpg");
        i.partialPath = rig.file(".~gl0000000a.tmp");
        rig.interrupt(i, [&](Operation&, const ItemIntent& intent) { writeBytes(intent.partialPath, "a photo"); QVERIFY(QFile::remove(rig.file("a.jpg"))); });
        Report r(rig);
        QVERIFY(r.check());
        const QVariantMap row = r.only();
        QCOMPARE(row["type"].toString(), "partial");
        QCOMPARE(row["name"].toString(), "a.jpg");
        QCOMPARE(row["path"].toString(), QDir::toNativeSeparators(i.partialPath));
        QCOMPARE(row["canTrash"].toBool(), false);
        QVariantMap result = r.answer(r.discard(row, true));
        QCOMPARE(result["refused"].toString(), "found");
        QCOMPARE(result["found"].toStringList(), QStringList{QDir::toNativeSeparators(i.partialPath)});
        QCOMPARE(bytesOf(i.partialPath), QByteArray("a photo"));
        // Now the record names a file that isn't there. From here it looks the same whether the person named it or it moved with its folder, so
        // the record stays, with the name to look for, until the person lets go of it.
        const QString now = then == "named" ? rig.file("found.jpg") : QDir::cleanPath(rig.temp.filePath("2026/.~gl0000000a.tmp"));
        if (then == "named") QVERIFY(QFile::rename(i.partialPath, now));
        else { QVERIFY(QDir().rename(rig.temp.filePath("photos"), rig.temp.filePath("2026"))); QVERIFY(QDir().mkpath(rig.temp.filePath("photos"))); }
        QVERIFY(r.refresh());
        QVERIFY(r.service.kept().isEmpty());
        QCOMPARE(r.service.unclear().size(), 1);
        const QVariantMap open = r.service.unclear().at(0).toMap();
        QCOMPARE(open["type"].toString(), "unclear");
        QCOMPARE(open["kind"].toString(), "copy");
        QCOMPARE(open["name"].toString(), "a.jpg");
        QCOMPARE(open["path"].toString(), QDir::toNativeSeparators(i.partialPath));
        result = r.answer(r.discard(open, false));
        QCOMPARE(result["ok"].toBool(), true);
        QVERIFY(r.service.unclear().isEmpty());
        QCOMPARE(bytesOf(now), QByteArray("a photo"));
    }
    void aHeldFileThatWasChangedIsNotPutBack() {
        Rig rig;
        const QString held = rig.held("a.jpg");
        QVERIFY(QFile::remove(rig.file("a.jpg")));
        Report r(rig);
        QVERIFY(QFile::remove(held));
        writeBytes(held, "another file with that name, and longer");
        QVERIFY(r.check());
        QCOMPARE(r.only()["state"].toString(), "changed");
        QCOMPARE(r.only()["canPutBack"].toBool(), false);
        QCOMPARE(r.answer(r.putBack(r.only()))["ok"].toBool(), false);
        QVERIFY(!QFile::exists(rig.file("a.jpg")));
    }
    // The photo is on a drive that isn't plugged in now. It stays in the list, nothing removes its record by accident, and it is announced as
    // soon as the drive is back.
    void aKeptFileOnADriveThatIsAway() {
        Rig rig;
        const QString held = rig.held("a.jpg"), media = QDir::cleanPath(rig.temp.filePath("photos"));
        const auto unplug = [media] { journal::detail::setHookForTesting([media](Point p, const QString& path) { return p == Point::Look && path.startsWith(media); }); };
        unplug();
        {
            Report r(rig);
            QVERIFY(r.check());
            QCOMPARE(r.only()["type"].toString(), "record");
            QCOMPARE(r.only()["state"].toString(), "away");
            QCOMPARE(r.only()["path"].toString(), QDir::toNativeSeparators(held));
            QCOMPARE(r.only()["canTrash"].toBool(), false);
            QCOMPARE(r.announced.size(), 1);
            for (const bool accept : {false, true}) {                       // no second yes helps
                const QVariantMap result = r.answer(r.discard(r.only(), accept));
                QCOMPARE(result["refused"].toString(), "away");
                QCOMPARE(result["found"].toStringList(), QStringList{QDir::toNativeSeparators(held)});
                QCOMPARE(r.service.kept().size(), 1);
            }
        }
        {
            Report r(rig);                                                  // nobody has seen it yet
            QVERIFY(r.check());
            QCOMPARE(r.announced.size(), 1);
            r.service.announcementShown();
            QVERIFY(r.idle());
        }
        {
            Report r(rig);
            QVERIFY(r.check());
            QCOMPARE(r.announced.size(), 0);
            QCOMPARE(r.only()["seen"].toBool(), true);
        }
        journal::detail::setHookForTesting({});
        Report r(rig);
        QVERIFY(r.check());
        QCOMPARE(r.announced.size(), 1);
        QCOMPARE(r.only()["type"].toString(), "file");
        r.service.announcementShown();
        QVERIFY(r.idle());
        // Once it was seen, unplugging the drive and plugging it in again says nothing new.
        for (const bool away : {true, false}) {
            if (away) unplug(); else journal::detail::setHookForTesting({});
            Report next(rig);
            QVERIFY(next.check());
            QCOMPARE(next.announced.size(), 0);
            QCOMPARE(next.only()["type"].toString(), away ? "record" : "file");
        }
    }
    // A damaged letter in the folder's name looks the same as a drive that is away, and so does what can be done about it.
    void aFolderWithADamagedNameCountsAsAway() {
        Rig rig;
        rig.held("a.jpg");
        const QDir folder(rig.journalDir());
        const QString record = folder.filePath(folder.entryList({"op-*.gjl"}).at(0));
        QByteArray lines = bytesOf(record);
        const QByteArray held = "\"backup\":\"" + QDir::cleanPath(rig.temp.filePath("photos")).toUtf8();
        QCOMPARE(lines.count(held), 1);
        lines[lines.indexOf(held) + held.size() - 1] = 'X';
        QVERIFY(QFile::remove(record));
        writeBytes(record, lines);
        Report r(rig);
        QVERIFY(r.check());
        QCOMPARE(r.only()["type"].toString(), "record");
        QCOMPARE(r.only()["state"].toString(), "away");
        QCOMPARE(r.only()["seen"].toBool(), false);
        for (const bool accept : {false, true})
            QCOMPARE(r.answer(r.discard(r.only(), accept))["refused"].toString(), "away");
        QCOMPARE(r.answer(r.service.dontShowAgain(r.only()["mark"].toString()))["ok"].toBool(), true);
        QCOMPARE(r.only()["seen"].toBool(), true);          // it stays in the list
    }
    // Safe mode doesn't check by itself. The list still shows a damaged record, changes nothing, and new operations are recorded.
    void aDamagedJournalWithoutTheCheck() {
        Rig rig;
        writeBytes(rig.file("a.jpg"), "a photo");
        rig.interrupt(rig.intent(Kind::Move, "a.jpg", "b.jpg"));
        rig.damage();
        const QStringList before = entriesIn(rig.journalDir());
        Report r(rig);
        QVERIFY(r.refresh());
        QCOMPARE(r.service.state(), "unchecked");
        QCOMPARE(r.only()["state"].toString(), "damaged");
        QCOMPARE(r.announced.size(), 0);
        QCOMPARE(entriesIn(rig.journalDir()), before);
        QString why = "not asked";
        std::thread([&] { why = mutation_journal::cannotRecord(); }).join();
        QCOMPARE(why, QString());
    }
    void aLongListOfFilesIsNotCut() {
        constexpr int kItems = RestartReport::kMaxRows + 5;
        Rig rig;
        rig.heldPhotos(kItems, true);
        Report r(rig);
        QVERIFY(r.check());
        QCOMPARE(r.service.kept().size(), kItems);                          // each may be the only copy of a photo, so all are there
        QCOMPARE(r.service.filesNotListed(), 0);
        QCOMPARE(r.announced.size(), 1);
        QCOMPARE(r.announced.at(0).at(0).toMap()["kept"].toInt(), kItems);
        for (int n = 0; n < kItems; ++n) QCOMPARE(bytesOf(rig.file(QStringLiteral(".tmp_rename_%1").arg(n, 4, 16, QLatin1Char('0')))), "photo " + QByteArray::number(n));
    }
    void namesAndFoldersForTheWindow() {
        const RestartReport service;
        const QString folder = QDir::cleanPath(QDir::homePath() + "/photos");
        QCOMPARE(service.suggestedCopy(QDir::toNativeSeparators(folder + "/a.b.jpg"), "%1 (kept copy)", "Kept").toLocalFile(), folder + "/a.b (kept copy).jpg");
        QCOMPARE(service.suggestedCopy(folder + "/a", "%1 (kept copy)", "Kept").toLocalFile(), folder + "/a (kept copy)");
        QCOMPARE(service.suggestedCopy(folder + "/50%2.jpg", "%1 (kept copy)", "Kept").toLocalFile(), folder + "/50%2 (kept copy).jpg");
        QCOMPARE(service.suggestedCopy({}, "%1 (kept copy)", "Kept").toLocalFile(), QDir::home().filePath("Kept"));
        QCOMPARE(service.folderUrl(QDir::toNativeSeparators(folder + "/a.jpg")).toLocalFile(), folder);
        QVERIFY(service.folderUrl({}).isEmpty());
    }
    // The photo couldn't be moved back, and then somebody moved it by hand. The record still says which photo it was and what it was called.
    void aHeldFileThatWasMovedByHand() {
        Rig rig;
        writeBytes(rig.file("a.jpg"), "the photo");
        ItemIntent i = rig.intent(Kind::Rename, "a.jpg", "A.jpg");
        i.backupPath = rig.file(".tmp_rename_0a");
        rig.interrupt(i, [&](Operation&, const ItemIntent& intent) { QVERIFY(QFile::rename(rig.file("a.jpg"), intent.backupPath)); });
        Report r(rig);
        journal::detail::setHookForTesting([](Point p, const QString&) { return p == Point::MoveBack; });
        QVERIFY(r.check());
        journal::detail::setHookForTesting({});
        QCOMPARE(r.only()["state"].toString(), "free");
        const QVariantList operations = r.announced.at(0).at(0).toMap()["operations"].toList();
        QCOMPARE(operations.size(), 1);
        QCOMPARE(operations.at(0).toMap()["unknown"].toInt(), 1);
        QCOMPARE(operations.at(0).toMap()["unknownPaths"].toStringList(), QStringList{QDir::toNativeSeparators(rig.file("a.jpg"))});
        QVERIFY(QFile::rename(i.backupPath, rig.file("found.jpg")));
        QVERIFY(r.refresh());
        QVERIFY(r.service.kept().isEmpty());
        QCOMPARE(r.service.unclear().size(), 1);
        QVERIFY(!r.service.empty());
        const QVariantMap open = r.service.unclear().at(0).toMap();
        QCOMPARE(open["name"].toString(), "a.jpg");
        QCOMPARE(open["path"].toString(), QDir::toNativeSeparators(i.backupPath));
    }
    // Any service may hear it, on its own thread, and also after the report is gone.
    void aFullJournalIsPassedOn() {
        Rig rig;
        std::shared_ptr<mutation_journal::Journal> journal;
        OperationHeader header;
        header.kind = Kind::Trash; header.itemCount = 1; header.totalPathBytes = 2000;
        const auto refused = [&] {
            journal::Status status;
            return journal->begin(header, &status) ? QString("recorded") : journal->reason(status);
        };
        {
            Report r(rig);
            QVERIFY(r.service.empty());
            QSignalSpy full(&r.service, &RestartReport::journalFull);
            journal = mutation_journal::installed();
            QCOMPARE(refused(), QString("recorded"));
            journal::detail::limits().operationBytes = 1000;
            QCOMPARE(refused(), QString("too-large"));
            QCoreApplication::processEvents();
            QVERIFY(full.isEmpty());
            journal::detail::limits() = {};
            journal::detail::limits().journalBytes = 1000;
            QString why;
            std::thread worker([&] { why = refused(); });
            worker.join();
            QCOMPARE(why, QString("journal-full"));
            QVERIFY(full.isEmpty());                    // it comes on the thread of the window
            QTRY_COMPARE_WITH_TIMEOUT(full.size(), 1, 20000);
        }
        QCOMPARE(refused(), QString("journal-full"));
    }
    // The rename was done and left an extra file, which is gone now. Nothing about it is unclear.
    void aLeftoverThatIsGoneIsNotUnclear() {
        Rig rig;
        writeBytes(rig.file("a.jpg"), "the photo");
        ItemIntent i = rig.intent(Kind::Rename, "a.jpg", "A.jpg");
        i.backupPath = rig.file(".tmp_rename_0a");
        rig.interrupt(i, [&](Operation& operation, const ItemIntent& intent) {
            writeBytes(intent.backupPath, "an extra file");
            QCOMPARE(operation.recordOutcomes({ItemOutcome{0, Outcome::Done}}).code, Code::Ok);
        });
        Report r(rig);
        QVERIFY(r.check());
        QCOMPARE(r.service.kept().size(), 1);
        QVERIFY(QFile::remove(i.backupPath));
        QVERIFY(r.refresh());
        QVERIFY(r.service.kept().isEmpty());
        QVERIFY(r.service.unclear().isEmpty());
    }
    void aRecordThatWasNotCheckedIsNotUnclear() {
        Rig rig;
        writeBytes(rig.file("a.jpg"), "a photo");
        rig.interrupt(rig.intent(Kind::Move, "a.jpg", "b.jpg"));
        Report r(rig);
        QVERIFY(r.refresh());                                               // as the list does in safe mode
        QVERIFY(r.service.unclear().isEmpty());
        QCOMPARE(r.service.state(), "unchecked");
    }
    void aKeptCopyOfEarlierContent() {
        Rig rig;
        rig.unclearSidecar();
        Report r(rig);
        QVERIFY(r.check());
        const QVariantMap row = r.only();
        QCOMPARE(row["type"].toString(), "copy");
        QCOMPARE(row["name"].toString(), "a.xmp");
        QCOMPARE(row["canSaveCopy"].toBool(), true);
        QCOMPARE(row["state"].toString(), "open");
        QCOMPARE(row["copies"].toInt(), 1);
        QCOMPARE(row["temporaries"].toInt(), 1);
        QCOMPARE(row["temporary"].toString(), QDir::toNativeSeparators(rig.file(".~gb0000000b.tmp")));
        const QString operation = row["operation"].toString();
        const QUrl beside = r.service.suggestedCopy(row["original"].toString(), "%1 (kept copy)", "Kept copy");
        QCOMPARE(beside.toLocalFile(), rig.file("a (kept copy).xmp"));
        QCOMPARE(r.answer(r.service.saveCopy(operation, 0, QUrl::fromLocalFile(rig.file("a.xmp"))))["code"].toString(), "taken"); // never over a file
        QVariantMap result = r.answer(r.service.saveCopy(operation, 0, beside));
        QCOMPARE(result["ok"].toBool(), true);
        QCOMPARE(result["verified"].toBool(), true);
        QCOMPARE(bytesOf(beside.toLocalFile()), QByteArray("rating=3"));
        QCOMPARE(r.service.kept().size(), 1);                               // saving it is no reason to let go of it
        const QDir folder(rig.journalDir());                                // the kept copy itself was damaged on the disk
        for (const QString& name : folder.entryList(QDir::Files)) if (bytesOf(folder.filePath(name)) == "rating=3") { QVERIFY(QFile::remove(folder.filePath(name))); writeBytes(folder.filePath(name), "rating=9"); }
        const QUrl second = QUrl::fromLocalFile(rig.file("second.xmp"));
        result = r.answer(r.service.saveCopy(operation, 0, second));
        QCOMPARE(result["ok"].toBool(), true);
        QCOMPARE(result["verified"].toBool(), false);
        QCOMPARE(bytesOf(second.toLocalFile()), QByteArray("rating=9"));
        QCOMPARE(r.service.saveCopy(operation, 0, QUrl("https://example.org/a.xmp")), quint64(0));
        const auto code = [&](int index, const QString& path) { return r.answer(r.service.saveCopy(operation, index, QUrl::fromLocalFile(path)))["code"].toString(); };
        QCOMPARE(code(0, rig.journalDir() + "/a.xmp"), "folder");
        QCOMPARE(code(7, rig.file("third.xmp")), "gone");
#ifdef Q_OS_WIN
        QCOMPARE(code(0, rig.file("third.")), "name");
#endif
        // Nothing goes when the question named another number of copies.
        for (const QPoint& named : {QPoint(0, 0), QPoint(0, 1), QPoint(2, 1), QPoint(-1, -1), QPoint(1, 0), QPoint(1, 2)}) {
            result = r.answer(r.service.discard(operation, named.x(), named.y(), false));       // all of them, and the open ones
            QCOMPARE(result["ok"].toBool(), false);
            QCOMPARE(result["code"].toString(), "changed");
            QCOMPARE(result["refused"].toString(), "");
            QCOMPARE(r.only()["copies"].toInt(), 1);
        }
        result = r.answer(r.discard(r.only(), false));
        QCOMPARE(result["ok"].toBool(), true);
        QCOMPARE(r.answer(r.service.discard(operation, 1, 1, false))["code"].toString(), "changed");       // it is gone
        QVERIFY(r.service.kept().isEmpty());
        QCOMPARE(bytesOf(rig.file("a.xmp")), QByteArray("rating=5 of another program"));
    }
    void aDamagedRecordNeedsASecondYes() {
        Rig rig;
        writeBytes(rig.file("a.jpg"), "a photo");
        rig.interrupt(rig.intent(Kind::Move, "a.jpg", "b.jpg"));
        rig.damage();
        for (int start = 0; start < 2; ++start) {
            Report r(rig);
            QVERIFY(r.check());
            QCOMPARE(r.announced.size(), start == 0 ? 1 : 0);
            r.service.announcementShown();
            QVERIFY(r.idle());
            QCOMPARE(r.only()["type"].toString(), "record");
            QCOMPARE(r.only()["state"].toString(), "damaged");
            QVERIFY(r.service.unclear().isEmpty());
        }
        Report r(rig);
        QVERIFY(r.check());
        const QVariantMap row = r.only();
        QVariantMap result = r.answer(r.discard(row, false));
        QCOMPARE(result["ok"].toBool(), false);
        QCOMPARE(result["refused"].toString(), "unreadable");
        QCOMPARE(r.service.kept().size(), 1);
        result = r.answer(r.discard(row, true));
        QCOMPARE(result["ok"].toBool(), true);
        QVERIFY(r.service.kept().isEmpty());
        QCOMPARE(bytesOf(rig.file("a.jpg")), QByteArray("a photo"));
    }
    // The check can come while a transfer runs, for example from the command. It leaves that alone.
    void aRunningTransferIsNotInterrupted() {
        Rig rig;
        writeBytes(rig.file("a.jpg"), cstest::makeData(100000, 1));
        const QString to = QDir::cleanPath(rig.temp.filePath("to"));
        QDir().mkpath(to);
        Report r(rig);
        QSemaphore reached, go;
        const auto open = qScopeGuard([&] { go.release(100); });
        copy_safety::setFaultHookForTesting([&](copy_safety::FaultPoint point, const QString&, qint64) {
            if (point == copy_safety::FaultPoint::AfterChunk) { reached.release(); go.tryAcquire(1, 60000); }
            return false;
        });
        CopyMoveService transfers;
        QSignalSpy done(&transfers, &CopyMoveService::batchFinished);
        transfers.enqueueTransfer({rig.file("a.jpg")}, to, CopyMoveService::TransferMode::Copy, CopyMoveService::CollisionPolicy::RenameBoth);
        QVERIFY(reached.tryAcquire(1, 30000));
        QVERIFY(r.check());
        QCOMPARE(r.announced.size(), 0);
        QVERIFY(r.service.kept().isEmpty());
        QCOMPARE(r.service.state(), "ready");                               // that it runs is nothing that is missing here
        QCOMPARE(entriesIn(to).size(), 1);                                  // its partial
        go.release(100);
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 30000);
        QCOMPARE(done.at(0).at(1).toInt(), 1);
        QCOMPARE(entriesIn(to), QStringList{"a.jpg"});
        QVERIFY(!QDir(rig.journalDir()).entryList({"op-*.gjl"}).isEmpty()); // it was recorded
    }
    void aFolderThatCannotBeUsed() {
        Rig rig;
        QVERIFY(QDir().mkpath(rig.temp.filePath("profile")));
        writeBytes(rig.journalDir(), "a file is in the way");
        Report r(rig);
        QVERIFY(r.check());
        QCOMPARE(r.service.state(), "unavailable");
        QCOMPARE(r.announced.size(), 0);
        QString why;
        std::thread([&] { why = mutation_journal::cannotRecord(); }).join();
        QCOMPARE(why, "folder");
        QCOMPARE(r.answer(r.service.discard("1", 0, 0, false))["code"].toString(), "unavailable");
        QVERIFY(QFile::remove(rig.journalDir()));                           // it comes back without a restart
        QVERIFY(r.check());
        QCOMPARE(r.service.state(), "ready");
        std::thread([&] { why = mutation_journal::cannotRecord(); }).join();
        QCOMPARE(why, QString());
    }
    void closingDoesNotWaitForADriveThatHangs() {
        Rig rig;
        rig.held("a.jpg");
        struct Gate { QSemaphore reached, go, gone; };
        const auto gate = std::make_shared<Gate>();
        auto r = std::make_unique<Report>(rig);
        journal::detail::setHookForTesting([gate](Point point, const QString&) {
            if (point == Point::Look) { gate->reached.release(); gate->go.tryAcquire(1, 60000); gate->gone.release(); }
            return false;
        });
        r->service.check();
        QVERIFY(gate->reached.tryAcquire(1, 30000));
        QElapsedTimer closing;
        closing.start();
        r.reset();
        QVERIFY2(closing.elapsed() < 8000,                                  // a second is meant; the rest is for a busy machine
                 qPrintable(QString::number(closing.elapsed())));
        journal::detail::setHookForTesting({});
        gate->go.release(1000);
        QVERIFY(gate->gone.tryAcquire(1, 30000));                           // it still finds all it uses
        // It holds the operation until it is through, and the folder can't go before that.
        QVERIFY(QTest::qWaitFor([&] { Report next(rig); return next.check() && next.service.kept().size() == 1 && next.only()["type"] == "file"; }, 30000));
    }
    // The program ends while the check waits for a drive, and the drive answers when nearly everything is gone.
    void theProgramEndsInTheMiddleOfACheck() {
        Rig rig;
        writeBytes(rig.file("a.jpg"), "a photo");
        ItemIntent i = rig.intent(Kind::Rename, "a.jpg", "A.jpg");
        i.backupPath = rig.file(".tmp_rename_0a");
        rig.interrupt(i, [&](Operation&, const ItemIntent& intent) { QVERIFY(QFile::rename(rig.file("a.jpg"), intent.backupPath)); });
        rig.damage();
        QProcess p;
        p.start(QCoreApplication::applicationFilePath(), {"--exit-in-a-check", rig.journalDir()});
        QVERIFY(p.waitForFinished(60000));
        QCOMPARE(p.exitStatus(), QProcess::NormalExit);
        QCOMPARE(p.exitCode(), 5);
        QCOMPARE(bytesOf(i.backupPath), QByteArray("a photo"));
    }
    void aNewerLookWins() {
        Rig rig;
        rig.held("a.jpg");
        Report r(rig);
        QSignalSpy changed(&r.service, &RestartReport::keptChanged);
        r.service.refresh();
        r.service.refresh();
        QVERIFY(r.idle());
        QVERIFY(changed.size() == 1 || changed.size() == 2);                // the second one waits for nothing when the first hasn't begun
        QCOMPARE(r.service.kept().size(), 1);
        QCOMPARE(r.only()["state"].toString(), "later");                    // the check hasn't looked at it
        // The window looks again when it opens, which can be before the answer of the check or of an action. That one is shown until then.
        QObject::connect(&r.service, &RestartReport::announced, &r.service, [&] { QCOMPARE(r.service.kept().size(), 1); QCOMPARE(r.service.state(), "ready"); QCOMPARE(r.only()["state"].toString(), "occupied"); });
        r.service.check();
        r.service.refresh();
        QVERIFY(r.idle());
        QCOMPARE(r.announced.size(), 1);
        int left = -1;
        QObject::connect(&r.service, &RestartReport::finished, &r.service, [&] { left = int(r.service.kept().size()); });
        QVERIFY(r.trashIt(r.only()) != 0);
        r.service.refresh();
        QVERIFY(r.idle());
        QCOMPARE(left, 0);
    }
    void oneThingAfterTheOther() {
        Rig rig;
        rig.held("a.jpg");
        rig.held("other.jpg");
        QSemaphore reached, go;
        QMutex mutex;
        QSet<Qt::HANDLE> threads;
        Report r(rig);
        const auto open = qScopeGuard([&] { go.release(1000); });           // before `r` goes
        journal::detail::setHookForTesting([&](Point point, const QString&) {
            if (point != Point::Look) return false;
            { const QMutexLocker lock(&mutex); threads.insert(QThread::currentThreadId()); }
            reached.release();
            go.tryAcquire(1, 60000);
            return false;
        });
        r.service.check();
        QVERIFY(reached.tryAcquire(1, 30000));
        r.service.refresh();
        QVERIFY(r.service.discard("1", 0, 0, false) != 0);                        // a second worker would start here
        go.release(1000);
        QVERIFY(r.idle());
        const QMutexLocker lock(&mutex);
        QCOMPARE(threads.size(), 1);
    }
    void anActionLooksOnlyAtItsOwnOperation() {
        Rig rig;
        rig.held("a.jpg");
        rig.held("other.jpg");
        Report r(rig);
        QVERIFY(r.check());
        QCOMPARE(r.service.kept().size(), 2);
        QVariantMap mine;
        for (const QVariant& each : r.service.kept()) if (each.toMap()["name"] == "a.jpg") mine = each.toMap();
        QStringList looked;                                                 // written by the worker, read when it is idle
        journal::detail::setHookForTesting([&looked](Point point, const QString& path) { if (point == Point::Look) looked << QFileInfo(path).fileName(); return false; });
        QCOMPARE(r.answer(r.trashIt(mine))["ok"].toBool(), true);
        QVERIFY(r.idle());
        QVERIFY(looked.contains("a.jpg"));
        QVERIFY2(!looked.contains("other.jpg"), qPrintable(looked.join(' ')));
        QCOMPARE(r.only()["name"].toString(), "other.jpg");                 // still listed
        r.service.announcementShown();
        QVERIFY(r.idle());
        QVERIFY(!looked.contains("other.jpg"));
        QCOMPARE(r.only()["seen"].toBool(), true);
        QVERIFY(QFile::remove(rig.file("other.jpg")));
        QVERIFY(r.refresh());                                               // this one looks at everything
        QVERIFY(looked.contains("other.jpg"));
        QCOMPARE(r.only()["state"].toString(), "free");
    }
    void moreOperationsThanTheReportNames() {
        constexpr int kMore = 3;
        Rig rig;
        for (int n = 0; n < RestartReport::kMaxOperations + kMore; ++n) {
            const QString name = QStringLiteral("%1.jpg").arg(n);
            writeBytes(rig.file(name), "a photo");
            rig.interrupt(rig.intent(Kind::Move, name, "new " + name));
        }
        Report r(rig);
        QVERIFY(r.check());
        const QVariantMap report = r.announced.value(0).value(0).toMap();
        QCOMPARE(report["operations"].toList().size(), RestartReport::kMaxOperations);
        QCOMPARE(report["operationsNotListed"].toInt(), kMore);
    }
    // One open item far behind many finished ones.
    void theOpenItemIsFound() {
        constexpr int kItems = 300;
        Rig rig;
        {
            const auto journal = OperationJournal::open(rig.journalDir(), nullptr);
            OperationHeader header;
            header.kind = Kind::Move; header.itemCount = kItems; header.totalPathBytes = kItems * 500;
            const auto operation = journal->begin(header, nullptr);
            QVERIFY(operation);
            for (int from = 0; from < kItems; from += int(kMaxIntentBatch)) {
                std::vector<ItemIntent> batch;
                std::vector<ItemOutcome> outcomes;
                for (int n = from; n < (std::min)(kItems, from + int(kMaxIntentBatch)); ++n) {
                    const QString name = QStringLiteral("%1.jpg").arg(n);
                    writeBytes(rig.file(name), "a photo");
                    batch.push_back(rig.intent(Kind::Move, name, "new " + name));
                    batch.back().index = quint32(n);
                    if (n + 1 < kItems) outcomes.push_back(ItemOutcome{quint32(n), Outcome::Done});
                }
                QCOMPARE(operation->recordIntents(batch).code, Code::Ok);
                QCOMPARE(operation->recordOutcomes(outcomes).code, Code::Ok);
            }
            QVERIFY(QFile::remove(rig.file("299.jpg")));
        }
        Report r(rig);
        QVERIFY(r.check());
        QCOMPARE(r.service.unclear().size(), 1);
        QCOMPARE(r.service.unclear().at(0).toMap()["name"].toString(), "299.jpg");
        const QVariantMap one = r.announced.value(0).value(0).toMap()["operations"].toList().value(0).toMap();
        QCOMPARE(one["unknownPaths"].toStringList(), QStringList{QDir::toNativeSeparators(rig.file("299.jpg"))});
        QCOMPARE(one["done"].toInt(), kItems - 1);
        QCOMPARE(one["folder"].toString(), QDir::toNativeSeparators(QDir::cleanPath(rig.temp.filePath("photos"))));
    }
    void aDriveWithoutATrash() {
        Rig rig;
        const QString held = rig.held("a.jpg");
        Report r(rig);
        QVERIFY(r.check());
        QVERIFY(QDir().rmdir(rig.temp.filePath("bin")));                    // the fake can't take the file then
        const QVariantMap result = r.answer(r.trashIt(r.only()));
        QCOMPARE(result["code"].toString(), "notTrashed");
        QCOMPARE(bytesOf(held), QByteArray("the photo a.jpg"));
        QCOMPARE(r.only()["canTrash"].toBool(), true);
    }
    // What Delete refuses, this refuses too: the trash isn't asked, the folder and its record stay, and the answer says why.
    void moveToTrashChecksWhatDeleteChecks_data() {
        QTest::addColumn<QString>("reason");
        QTest::newRow("its folder is reached through a link") << "link";
        QTest::newRow("a path in it is too long") << "pathInsideTooLong";
    }
    void moveToTrashChecksWhatDeleteChecks() {
        QFETCH(QString, reason);
        Rig rig;
        const QString held = rig.file(".tmp_rename_05"), photos = rig.file("."), real = QDir::cleanPath(rig.temp.filePath("real photos"));
        QVERIFY(QDir().mkpath(rig.file("album")));
        writeBytes(rig.file("album/a.jpg"), "a photo");
        ItemIntent i = rig.intent(Kind::Rename, "album", "ALBUM");
        i.backupPath = held;
        rig.interrupt(i, [&](Operation&, const ItemIntent&) {
            QVERIFY(QDir().rename(rig.file("album"), held));
            QVERIFY(QDir().mkpath(rig.file("album")));                      // somebody else's
        });
        Report r(rig);
        QVERIFY(r.check());
        const QVariantMap row = r.only();
        QCOMPARE(row["canTrash"].toBool(), true);
#ifdef Q_OS_WIN
        if (reason == "link") QSKIP("making a link needs a right that the test may not have");
        QString inside = held;
        for (int depth = 0; depth < 3; ++depth) QVERIFY(pathtest::makeFolder(inside += '/' + QString(100, 'x')));
        const auto shorten = [&] { pathtest::removeTree(held + '/' + QString(100, 'x')); };
#else
        if (reason != "link") QSKIP("only Windows has paths that are too long for its trash");
        QVERIFY(QDir().rename(photos, real) && QFile::link(real, photos));
        const auto shorten = [&] { QVERIFY(QFile::remove(photos) && QDir().rename(real, photos)); };
#endif
        const auto back = qScopeGuard(shorten);
        const QVariantMap refused = r.answer(r.trashIt(row));
        QCOMPARE(r.trash->asked.load(), 0);
        QCOMPARE(refused["ok"].toBool(), false);
        QCOMPARE(refused["code"].toString(), "notTrashed");
        QCOMPARE(refused["reason"].toString(), reason);
        QCOMPARE(bytesOf(held + "/a.jpg"), QByteArray("a photo"));
        QCOMPARE(r.only()["path"], row["path"]);                            // still in the list, and can still be moved there
        QCOMPARE(r.only()["canTrash"].toBool(), true);
    }
    void aFolderGoesToTheTrashWhole() {
        Rig rig;
        const QString held = rig.file(".tmp_rename_05");
        QVERIFY(QDir().mkpath(rig.file("album")));
        writeBytes(rig.file("album/a.jpg"), "a photo");
        ItemIntent i = rig.intent(Kind::Rename, "album", "ALBUM");
        i.backupPath = held;
        rig.interrupt(i, [&](Operation&, const ItemIntent&) { QVERIFY(QDir().rename(rig.file("album"), held) && QDir().mkpath(rig.file("album"))); });
        Report r(rig);
        QVERIFY(r.check());
        const QVariantMap result = r.answer(r.trashIt(r.only()));
        QCOMPARE(result["code"].toString(), "ok");
        QVERIFY(!result.contains("reason"));
        QCOMPARE(r.trash->asked.load(), 1);
        QCOMPARE(bytesOf(r.trash->bin + "/.tmp_rename_05/a.jpg"), QByteArray("a photo"));
        QVERIFY(r.service.kept().isEmpty());
    }
    void manyLooksAreOne() {
        Rig rig;
        rig.held("a.jpg");
        QSemaphore reached, go;
        const auto open = qScopeGuard([&] { go.release(1000); });
        Report r(rig);
        journal::detail::setHookForTesting([&](Point point, const QString&) { if (point == Point::Look) { reached.release(); go.tryAcquire(1, 60000); } return false; });
        r.service.refresh();
        QVERIFY(reached.tryAcquire(1, 30000));
        for (int i = 0; i < 100; ++i) r.service.refresh();
        QCOMPARE(RestartReport::jobsForTesting.load(), 2);                  // the one that hangs, and one after it
        go.release(1000);
        QVERIFY(r.idle());
    }
    // More copies than fit: that of the item without a result comes first, and the rest is counted.
    void openItemsComeFirst() {
        constexpr int kItems = RestartReport::kMaxRows + 20;
        Rig rig;
        rig.sidecars(kItems, true);
        Report r(rig);
        QVERIFY(r.check());
        QCOMPARE(r.service.kept().size(), RestartReport::kMaxRows);
        QCOMPARE(r.service.versionsNotListed(), kItems - RestartReport::kMaxRows);
        QCOMPARE(r.service.filesNotListed(), 0);
        const QVariantMap first = r.service.kept().at(0).toMap();
        QCOMPARE(first["name"].toString(), QStringLiteral("%1.xmp").arg(kItems - 1));
        QCOMPARE(first["state"].toString(), "open");
        QCOMPARE(first["copies"].toInt(), kItems);
        QCOMPARE(first["temporaries"].toInt(), 1);
        for (const QVariant& each : r.service.kept()) QCOMPARE(each.toMap()["openCopies"].toInt(), 1);      // also on the rows of finished ones
        QCOMPARE(r.service.kept().at(1).toMap()["state"].toString(), "done");
        QCOMPARE(r.announced.at(0).at(0).toMap()["kept"].toInt(), 1);
        QCOMPARE(r.announced.at(0).at(0).toMap()["versions"].toInt(), kItems - 1);
    }
    // One open result without a file or a copy, in an operation that keeps the earlier versions of all the others.
    void anUnclearResultBesideFinishedOnes_data() {
        QTest::addColumn<int>("count");
        QTest::newRow("a few") << 21;
        QTest::newRow("the list is full") << RestartReport::kMaxRows + 6;
    }
    void anUnclearResultBesideFinishedOnes() {
        QFETCH(int, count);
        Rig rig;
        rig.sidecars(count, false);
        Report r(rig);
        QVERIFY(r.check());
        QCOMPARE(r.service.kept().size(), (std::min)(count - 1, RestartReport::kMaxRows));
        QCOMPARE(r.service.kept().at(0).toMap()["state"].toString(), "done");
        QCOMPARE(r.service.kept().at(0).toMap()["temporaries"].toInt(), 1);  // of the whole operation, as for the row below
        const QVariantMap row = r.unclear();
        QCOMPARE(row["temporaries"].toInt(), 1);
        QCOMPARE(row["temporary"].toString(), row["path"].toString());
        QCOMPARE(row["name"].toString(), QStringLiteral("%1.xmp").arg(count - 1));
        QCOMPARE(row["state"].toString(), "");
        QCOMPARE(row["copies"].toInt(), count - 1);
        QCOMPARE(row["openCopies"].toInt(), 0);
        QCOMPARE(r.report()["unclear"].toInt(), 1);
        QCOMPARE(r.report()["kept"].toInt(), 0);
        QCOMPARE(r.answer(r.discard(row, false))["ok"].toBool(), true);
        QVERIFY(r.service.kept().isEmpty() && r.service.unclear().isEmpty());
        QCOMPARE(bytesOf(rig.file(row["name"].toString())), QByteArray("rating=5 of another program"));
    }
    // For the question before Discard: one name, several, none, or not known, because a long record isn't looked through whole.
    void theTemporaryNamesOfAChange_data() {
        constexpr int kMore = 17 * int(kMaxIntentBatch);
        QTest::addColumn<int>("count"); QTest::addColumn<int>("named"); QTest::addColumn<int>("says");
        QTest::newRow("one") << 1 << 1 << 1;
        QTest::newRow("one of three") << 3 << 1 << 1;
        QTest::newRow("two") << 2 << 2 << 2;
        QTest::newRow("many") << 70 << 70 << 2;
        QTest::newRow("none") << 2 << 0 << 0;
        QTest::newRow("none found in a long record") << kMore << 0 << -1;
        QTest::newRow("one found in a long record") << kMore << 1 << 2;
    }
    void theTemporaryNamesOfAChange() {
        QFETCH(int, count); QFETCH(int, named); QFETCH(int, says);
        Rig rig;
        rig.unclearMoves(count, named);
        Report r(rig);
        QVERIFY(r.check());
        const QVariantMap row = r.unclear();
        QCOMPARE(row["type"].toString(), "unclear");
        QCOMPARE(row["name"].toString(), "0.jpg");
        QCOMPARE(row["temporaries"].toInt(), says);
        QCOMPARE(row["temporary"].toString(), named > 0 ? QDir::toNativeSeparators(rig.file(".~gl00000000.tmp")) : QString());
    }
    // How many items a move or a copy has is counted with everything in its folders, and then a folder can be done as one item.
    void aFolderIsCountedWithWhatIsInIt_data() {
        QTest::addColumn<QString>("name"); QTest::addColumn<bool>("moved"); QTest::addColumn<bool>("says");
        QTest::newRow("files only") << "a.jpg" << true << false;
        QTest::newRow("a folder") << "album" << true << true;
        QTest::newRow("a file in a folder") << "album/b.jpg" << false << true;
    }
    void aFolderIsCountedWithWhatIsInIt() {
        QFETCH(QString, name); QFETCH(bool, moved); QFETCH(bool, says);
        Rig rig;
        QVERIFY(QDir().mkpath(rig.file("album")) && QDir().mkpath(rig.file("to")));
        writeBytes(rig.file("a.jpg"), "a photo");
        writeBytes(rig.file("album/b.jpg"), "another photo");
        {
            const auto journal = OperationJournal::open(rig.journalDir(), nullptr);
            QVERIFY(journal);
            OperationHeader header;
            header.kind = moved ? Kind::Move : Kind::Copy; header.itemCount = 5; header.totalPathBytes = 5000; header.destination = rig.file("to");
            const auto operation = journal->begin(header, nullptr);
            QVERIFY(operation);
            QCOMPARE(operation->recordIntents({rig.intent(header.kind, name, "to/" + name)}).code, Code::Ok);
            QCOMPARE(operation->recordOutcomes({ItemOutcome{0, Outcome::Done}}).code, Code::Ok);
        }
        Report r(rig);
        QVERIFY(r.check());
        const QVariantMap one = r.report()["operations"].toList().value(0).toMap();
        QCOMPARE(one["done"].toInt(), 1);
        QCOMPARE(one["notStarted"].toInt(), 4);
        QCOMPARE(one["withFolders"].toBool(), says);
    }
    // What the list has no room for is counted, and still each operation has a row.
    void whatIsNotListedIsCounted() {
        Rig rig;
        rig.held("first.jpg");
        const qint64 begun = QDateTime::currentMSecsSinceEpoch();
        QTRY_VERIFY_WITH_TIMEOUT(QDateTime::currentMSecsSinceEpoch() > begun, 10000);      // two of the same millisecond have no order
        rig.heldPhotos(15, true);
        RestartReport::maxKept = 10;
        Report r(rig);
        QVERIFY(r.check());
        QCOMPARE(r.service.kept().size(), 11);
        QCOMPARE(r.service.kept().last().toMap()["name"].toString(), "first.jpg");      // the older operation comes last
        QCOMPARE(r.service.filesNotListed(), 5);
        QCOMPARE(r.report()["kept"].toInt(), 16);
    }
    // The window closes while a look is in the middle of an operation with many files.
    void aLookStopsInTheMiddle() {
        Rig rig;
        rig.heldPhotos(200, false);
        struct Gate { QSemaphore reached, go; std::atomic<int> looks{0}; };
        const auto gate = std::make_shared<Gate>();
        auto r = std::make_unique<Report>(rig);
        journal::detail::setHookForTesting([gate](Point point, const QString&) {
            if (point != Point::Look) return false;
            if (++gate->looks == 20) { gate->reached.release(); gate->go.tryAcquire(1, 60000); }
            return false;
        });
        r->service.refresh();
        QVERIFY(gate->reached.tryAcquire(1, 30000));
        r.reset();
        gate->go.release();
        QTRY_COMPARE_WITH_TIMEOUT(RestartReport::jobsForTesting.load(), 0, 30000);
        QVERIFY2(gate->looks.load() < 40, qPrintable(QString::number(gate->looks.load())));
    }
    // More photos were put back than the check names one by one.
    void moreFilesPutBackThanAreNamed() {
        constexpr int kMore = 4;
        Rig rig;
        rig.heldPhotos(int(kMaxBackupFindings) + kMore, false);
        Report r(rig);
        QVERIFY(r.check());
        QCOMPARE(r.report()["restored"].toList().size(), int(kMaxBackupFindings));
        QCOMPARE(r.report()["restoredNotListed"].toInt(), kMore);
        QVERIFY(r.service.kept().isEmpty());
        QCOMPARE(bytesOf(rig.file("0.jpg")), QByteArray("photo 0"));
    }
    // An earlier check couldn't move a photo back and then couldn't finish, because another one was on a drive that was away.
    void whatAnEarlierCheckCouldNotMoveBackIsCounted() {
        Rig rig;
        const QString other = QDir::cleanPath(rig.temp.filePath("other"));
        QVERIFY(QDir().mkpath(other));
        writeBytes(rig.file("a.jpg"), "the photo");
        writeBytes(other + "/b.jpg", "another photo");
        {
            const auto journal = OperationJournal::open(rig.journalDir(), nullptr);
            OperationHeader header;
            header.kind = Kind::Rename; header.itemCount = 2; header.totalPathBytes = 2000;  // a batch rename is never judged, so it wouldn't wait
            const auto operation = journal->begin(header, nullptr);
            QVERIFY(operation);
            ItemIntent first = rig.intent(Kind::Rename, "a.jpg", "A.jpg"), second = first;
            first.backupPath = rig.file(".tmp_rename_0a");
            std::error_code error;
            second.index = 1;
            second.source = mutation_journal::snapshotOf(*snapshotTarget(assets::detail::nativePath(other + "/b.jpg"), error));
            second.target = other + "/c.jpg";
            QCOMPARE(operation->recordIntents({first, second}).code, Code::Ok);
            QVERIFY(QFile::rename(first.source.path, first.backupPath));
        }
        journal::detail::setHookForTesting([other](Point p, const QString& path) { return p == Point::MoveBack || (p == Point::Look && path.startsWith(other)); });
        { Report r(rig); QVERIFY(r.check()); QCOMPARE(r.announced.size(), 1); }
        journal::detail::setHookForTesting([](Point p, const QString&) { return p == Point::MoveBack; });
        Report r(rig);
        QVERIFY(r.check());
        QCOMPARE(r.report()["operations"].toList().size(), 1);
        const QVariantMap one = r.report()["operations"].toList().at(0).toMap();
        QCOMPARE(one["notStarted"].toInt(), 1);
        QCOMPARE(one["unknown"].toInt(), 1);
        QCOMPARE(one["done"].toInt() + one["failed"].toInt(), 0);
        QCOMPARE(one["unknownPaths"].toStringList(), QStringList{QDir::toNativeSeparators(rig.file("a.jpg"))});
        QCOMPARE(r.only()["state"].toString(), "free");
    }
    // The photo has its name again, but the drive reported an error for the folder.
    void puttingBackIsNotConfirmed() {
        Rig rig;
        rig.held("a.jpg");
        Report r(rig);
        QVERIFY(r.check());
        QVERIFY(QFile::remove(rig.file("a.jpg")));
        QVERIFY(r.refresh());
        QCOMPARE(r.only()["state"].toString(), "free");
        const QString media = QDir::cleanPath(rig.temp.filePath("photos"));
        journal::detail::setHookForTesting([media](Point p, const QString& path) { return p == Point::SyncFolder && QDir::cleanPath(path) == media; });
        const QVariantMap result = r.answer(r.putBack(r.only()));
        QCOMPARE(result["code"].toString(), "unconfirmed");
        QCOMPARE(result["ok"].toBool(), false);
        QCOMPARE(bytesOf(rig.file("a.jpg")), QByteArray("the photo a.jpg"));
        QCOMPARE(r.service.kept().size() + r.service.unclear().size(), 1);  // the next start looks at it
    }
    // The person has seen that the result is unclear. That its drive is gone at a later start is nothing new.
    void anUnclearResultStaysSeenWithoutItsDrive() {
        Rig rig;
        writeBytes(rig.file("a.jpg"), "a photo");
        rig.interrupt(rig.intent(Kind::Move, "a.jpg", "b.jpg"), [&](Operation&, const ItemIntent&) { QVERIFY(QFile::remove(rig.file("a.jpg"))); });
        {
            Report r(rig);
            QVERIFY(r.check());
            QCOMPARE(r.unclear()["state"].toString(), "");
            r.service.announcementShown();
            QVERIFY(r.idle());
        }
        for (const bool away : {true, false}) {
            if (away) rig.unplug(QDir::cleanPath(rig.temp.filePath("photos"))); else journal::detail::setHookForTesting({});
            Report r(rig);
            QVERIFY(r.check());
            QCOMPARE(r.announced.size(), 0);
            const QVariantMap row = away ? r.only() : r.unclear();
            QCOMPARE(row["state"].toString(), QString(away ? "away" : ""));
            QCOMPARE(row["seen"].toBool(), true);
        }
    }
    // Another window's check has the record of an operation that an earlier check left open.
    void itLooksAgainWhenARecordIsFree_data() {
        QTest::addColumn<bool>("seenBefore");
        QTest::newRow("it was in the list") << true;
        QTest::newRow("a window that has just opened") << false;
    }
    void itLooksAgainWhenARecordIsFree() {
        QFETCH(bool, seenBefore);
        QSemaphore lists;
        Rig rig;
        writeBytes(rig.file("a.jpg"), "a photo");
        rig.interrupt(rig.intent(Kind::Move, "a.jpg", "b.jpg"));
        rig.unplug(QDir::cleanPath(rig.temp.filePath("photos")));
        RestartReport::lookAgainMs = 50;
        auto r = std::make_unique<Report>(rig);
        QVERIFY(r->check());
        QCOMPARE(r->only()["state"].toString(), "away");
        QCOMPARE(r->service.state(), "ready");
        FileLock other(rig.lockOf(r->only()));
        QVERIFY(other.acquire(0));
        if (!seenBefore) r = std::make_unique<Report>(rig);
        QVERIFY(seenBefore ? r->refresh() : r->check());
        QCOMPARE(r->service.state(), "partly");
        QCOMPARE(r->only()["state"].toString(), "busy");
        QCOMPARE(r->only()["copies"].toInt(), -1);                          // so Discard isn't offered
        QCOMPARE(r->only()["openCopies"].toInt(), -1);
        QSignalSpy busy(&r->service, &RestartReport::busyChanged), changed(&r->service, &RestartReport::keptChanged);
        journal::detail::setHookForTesting([&lists, media = QDir::cleanPath(rig.temp.filePath("photos"))](Point p, const QString& path) {
            if (p == Point::List) lists.release();
            return p == Point::Look && path.startsWith(media);
        });
        QTRY_VERIFY_WITH_TIMEOUT(lists.available() >= 3, 30000);            // it goes on looking, and the window sees nothing of that
        QCOMPARE(busy.size() + changed.size(), 0);
        other.release();
        QTRY_COMPARE_WITH_TIMEOUT(r->service.state(), QString("ready"), 30000);
        QCOMPARE(r->only()["state"].toString(), "away");
        QCOMPARE(busy.size(), 0);
        r.reset();                                                          // before what the hook uses
        QTRY_COMPARE_WITH_TIMEOUT(RestartReport::jobsForTesting.load(), 0, 30000);
    }
    void itLooksAgainWhenTheJournalIsFree() {
        Rig rig;
        RestartReport::lookAgainMs = 50;
        Report r(rig);
        QVERIFY(r.check());
        QCOMPARE(r.service.state(), "ready");
        writeBytes(rig.file("a.jpg"), "a photo");
        rig.interrupt(rig.intent(Kind::Move, "a.jpg", "b.jpg"));
        FileLock other(QDir(rig.journalDir()).filePath("journal.lock"));
        QVERIFY(other.acquire(0));
        QVERIFY(r.refresh());
        QCOMPARE(r.service.state(), "partly");                              // nobody can say whether that operation runs
        QVERIFY(r.service.kept().isEmpty() && r.service.unclear().isEmpty());
        other.release();
        QTRY_COMPARE_WITH_TIMEOUT(r.service.state(), QString("ready"), 30000);
        QCOMPARE(r.unclear()["state"].toString(), "later");
    }
    // Without a listing nobody knows how many copies there are.
    void theCopiesCannotBeListed() {
        Rig rig;
        rig.unclearSidecar();
        Report r(rig);
        QVERIFY(r.check());
        const QVariantMap before = r.only();
        QCOMPARE(before["copies"].toInt(), 1);
        journal::detail::setHookForTesting([](Point p, const QString&) { return p == Point::List; });
        QVERIFY(r.refresh());
        QCOMPARE(r.service.state(), "partly");
        QCOMPARE(r.only()["state"].toString(), "busy");
        QCOMPARE(r.only()["copies"].toInt(), -1);
        QCOMPARE(r.answer(r.discard(before, true))["code"].toString(), "busy");
        journal::detail::setHookForTesting({});
        QVERIFY(r.refresh());
        QCOMPARE(r.service.state(), "ready");
        QCOMPARE(r.only()["type"].toString(), "copy");
    }
    // The size of one copy can't be read. It is there all the same, so nobody knows how many there are, and nothing goes.
    void aCopyThatCannotBeCounted() {
        Rig rig;
        rig.unclearSidecar();
        Report r(rig);
        QVERIFY(r.check());
        const QVariantMap before = r.only();
        const auto copies = [&rig] { return QDir(rig.journalDir()).entryList({"pre-*.bin"}).size(); };
        QCOMPARE(copies(), qsizetype(1));
        journal::detail::setHookForTesting([](Point p, const QString&) { return p == Point::CopySize; });
        for (const int named : {0, 1}) QCOMPARE(r.answer(r.service.discard(before["operation"].toString(), named, named, true))["code"].toString(), "busy");
        QCOMPARE(copies(), qsizetype(1));
        QCOMPARE(r.only()["copies"].toInt(), -1);
        journal::detail::setHookForTesting({});
        QVERIFY(r.refresh());
        QCOMPARE(r.only()["copies"].toInt(), 1);
    }
    // While one record is in use the service looks again by itself, and asks no drive about the others.
    void lookingAgainAsksNoDrive() {
        QSemaphore lists;
        std::atomic<int> asked{0};
        Rig rig;
        rig.held("a.jpg");
        const qint64 begun = QDateTime::currentMSecsSinceEpoch();
        QTRY_VERIFY_WITH_TIMEOUT(QDateTime::currentMSecsSinceEpoch() > begun, 10000);
        rig.held("bb.jpg");
        RestartReport::lookAgainMs = 50;
        auto r = std::make_unique<Report>(rig);
        QVERIFY(r->check());
        QCOMPARE(r->service.kept().size(), 2);
        const QVariantMap newest = r->service.kept().at(0).toMap();
        QCOMPARE(newest["name"].toString(), "bb.jpg");
        FileLock other(rig.lockOf(newest));
        QVERIFY(other.acquire(0));
        QVERIFY(r->refresh());
        QCOMPARE(r->service.state(), "partly");
        journal::detail::setHookForTesting([&lists, &asked, media = QDir::cleanPath(rig.temp.filePath("photos"))](Point p, const QString& path) {
            if (p == Point::List) lists.release();
            if (p == Point::Look && path.startsWith(media)) ++asked;
            return false;
        });
        QTRY_VERIFY_WITH_TIMEOUT(lists.available() >= 3, 30000);
        QCOMPARE(asked.load(), 0);
        QCOMPARE(r->service.kept().size(), 2);
        other.release();
        QTRY_COMPARE_WITH_TIMEOUT(r->service.state(), QString("ready"), 30000);
        QVERIFY(asked.load() > 0);                                          // about that one
        QCOMPARE(r->service.kept().at(0).toMap()["name"].toString(), "bb.jpg");
        QCOMPARE(r->service.kept().at(0).toMap()["state"].toString(), "occupied");
        r.reset();                                                          // before what the hook uses
        QTRY_COMPARE_WITH_TIMEOUT(RestartReport::jobsForTesting.load(), 0, 30000);
    }
    // Another drive is at the place of the one that was used, or the same one has another number now.
    void anotherDriveIsInItsPlace_data() {
        QTest::addColumn<QString>("what");
        QTest::newRow("a held file, not on this drive") << "held";
        QTest::newRow("a file with the held name is on it") << "there";
        QTest::newRow("an unfinished copy, not on this drive") << "partial";
        QTest::newRow("a damaged record") << "damaged";
    }
    void anotherDriveIsInItsPlace() {
        QFETCH(QString, what);
        const bool damaged = what == "damaged", there = what == "there";
        Rig rig;
        writeBytes(rig.file("a.jpg"), "a photo");
        ItemIntent i = rig.intent(there || what == "held" ? Kind::Rename : Kind::Move, "a.jpg", "b.jpg");
        if (there || what == "held") i.backupPath = rig.file(".tmp_rename_0a");
        if (what == "partial") i.partialPath = rig.file(".~gl0000000a.tmp");
        rig.interrupt(i, [&](Operation&, const ItemIntent& intent) {
            QVERIFY(there ? QFile::rename(rig.file("a.jpg"), intent.backupPath) : QFile::remove(rig.file("a.jpg")));
        });
        rig.renumber(true, damaged);
        Report r(rig);
        QVERIFY(r.check());
        const QVariantMap row = r.only();
        QCOMPARE(row["type"].toString(), "record");
#ifndef Q_OS_WIN
        if (damaged) {                                                      // its own names count as the same drive, a hidden one doesn't
            QCOMPARE(row["state"].toString(), "damaged");
            QCOMPARE(r.answer(r.discard(row, false))["refused"].toString(), "unreadable");
        } else
#endif
        {
            QCOMPARE(row["state"].toString(), "away");
            QCOMPARE(row["otherDrive"].toBool(), true);
            QCOMPARE(row["canTrash"].toBool() || row["canPutBack"].toBool(), false);
            if (!damaged) QCOMPARE(row["path"].toString(), QDir::toNativeSeparators(what == "partial" ? i.partialPath : i.backupPath));
        }
        for (const bool accept : {false, true}) {
            if (damaged && !accept) continue;
            const QVariantMap result = r.answer(r.discard(row, accept));
            QCOMPARE(result["ok"].toBool(), false);
            QCOMPARE(result["refused"].toString(), "away");
            QCOMPARE(result["otherDrive"].toBool(), true);
            QVERIFY2(result["detail"].toString().contains("another drive is in its place now"), qPrintable(result["detail"].toString()));
        }
        QCOMPARE(QDir(rig.journalDir()).entryList({"op-*.gjl"}).size(), qsizetype(1));      // the only pointer to it
        if (there) QCOMPARE(bytesOf(i.backupPath), QByteArray("a photo"));
    }
    // A file that a check found, and then another drive is there with a file of that name.
    void nothingIsPutBackFromAnotherDrive() {
        Rig rig;
        const QString held = rig.held("a.jpg");
        QVariantMap row;
        {
            Report r(rig);
            QVERIFY(r.check());
            row = r.only();
            QCOMPARE(row["state"].toString(), "occupied");
        }
        rig.renumber(true);
        const auto journal = OperationJournal::open(rig.journalDir(), nullptr);
        QVERIFY(journal);
        bool valid = false;
        const quint64 id = row["operation"].toString().toULongLong(&valid, 16);
        QVERIFY(valid);
        QCOMPARE(journal->restoreBackup({id}, quint32(row["index"].toInt())).code, Code::Unwritable);
        QCOMPARE(bytesOf(held), QByteArray("the photo a.jpg"));
        QCOMPARE(bytesOf(rig.file("a.jpg")), QByteArray("somebody else's"));
    }
    // A copy that was cut short, to a drive that comes back with another number. While the original is as it was, nothing is lost with it.
    void anInterruptedCopyToADriveWithAnotherNumber_data() {
        QTest::addColumn<bool>("untouched"); QTest::addColumn<bool>("sourceToo");
        QTest::newRow("the original is as it was") << true << false;
        QTest::newRow("the original has changed") << false << false;
        QTest::newRow("the original was on it as well") << true << true;
    }
    void anInterruptedCopyToADriveWithAnotherNumber() {
        QFETCH(bool, untouched); QFETCH(bool, sourceToo);
        Rig rig;
        writeBytes(rig.file("a.jpg"), "a photo");
        ItemIntent i = rig.intent(Kind::Copy, "a.jpg", "b.jpg");
        i.partialPath = copy_safety::temporaryPathFor(i.target);            // the name that the program gives it
        rig.interrupt(i, [&](Operation&, const ItemIntent& intent) {
            writeBytes(intent.partialPath, "a ph");
            if (untouched) return;
            QVERIFY(QFile::remove(rig.file("a.jpg")));
            writeBytes(rig.file("a.jpg"), "another photo");
        });
        rig.renumber(true, false, sourceToo, !sourceToo);                   // without numbers, only size and time could tell
        bool goes = untouched && !sourceToo;                                // a file on another drive isn't that original
#ifdef Q_OS_WIN
        goes = false;                                                       // another number is another drive there
#endif
        Report r(rig);
        QVERIFY(r.check());
        const QVariantMap row = goes ? r.unclear() : r.only();
        QCOMPARE(row["state"].toString(), QString(goes ? "" : "away"));
        const QVariantMap result = r.answer(r.discard(row, false));
        QCOMPARE(result["ok"].toBool(), goes);
        QCOMPARE(result["refused"].toString(), QString(goes ? "" : "away"));
        QCOMPARE(QDir(rig.journalDir()).entryList({"op-*.gjl"}).isEmpty(), goes);
        QCOMPARE(bytesOf(rig.file("a.jpg")), QByteArray(untouched ? "a photo" : "another photo"));
        QCOMPARE(bytesOf(i.partialPath), QByteArray("a ph"));               // Discard touches no file of the person
    }
    // The drive of the original has another number, and its files have none. A file with the same size and time isn't proof of anything.
    void anOriginalOnADriveWithAnotherNumber_data() {
        QTest::addColumn<Kind>("kind"); QTest::addColumn<bool>("begun");
        QTest::newRow("a copy that had begun") << Kind::Copy << true;
        QTest::newRow("a copy") << Kind::Copy << false;
        QTest::newRow("a move") << Kind::Move << false;
        QTest::newRow("to the trash") << Kind::Trash << false;
    }
    void anOriginalOnADriveWithAnotherNumber() {
        QFETCH(Kind, kind); QFETCH(bool, begun);
        Rig rig;
        writeBytes(rig.file("a.jpg"), "a photo");
        ItemIntent i = rig.intent(kind, "a.jpg", "b.jpg");
        if (kind == Kind::Trash) i.target.clear();
        if (begun) i.partialPath = copy_safety::temporaryPathFor(i.target);
        rig.interrupt(i, [&](Operation&, const ItemIntent& intent) { if (begun) writeBytes(intent.partialPath, "a ph"); });
        rig.renumber(true, false, true, false, false);
        Report r(rig);
        QVERIFY(r.check());
        const QVariantMap row = begun ? r.only() : r.unclear();
        QCOMPARE(row["type"].toString(), QString(begun ? "partial" : "unclear"));
        const QVariantMap one = r.report()["operations"].toList().value(0).toMap();
        QCOMPARE(one["unknown"].toInt(), 1);
        QCOMPARE(one["notStarted"].toInt(), 0);
        QCOMPARE(bytesOf(rig.file("a.jpg")), QByteArray("a photo"));
        if (begun) { QCOMPARE(bytesOf(i.partialPath), QByteArray("a ph")); return; }
        // It names no hidden file, so the record can go, and the photo stays.
        QCOMPARE(r.answer(r.discard(row, false))["ok"].toBool(), true);
        QVERIFY(QDir(rig.journalDir()).entryList({"op-*.gjl"}).isEmpty());
        QCOMPARE(bytesOf(rig.file("a.jpg")), QByteArray("a photo"));
    }
    // Outside Windows, a drive can have another number once it was mounted again.
    void aDriveWithAnotherNumber_data() {
        QTest::addColumn<bool>("samePlace");
        QTest::newRow("mounted at the same place") << true;
        QTest::newRow("mounted somewhere else") << false;
    }
    void aDriveWithAnotherNumber() {
        QFETCH(bool, samePlace);
#ifdef Q_OS_WIN
        samePlace = false;                                                  // a volume keeps its number there, so another number is another drive
#endif
        Rig rig;
        writeBytes(rig.file("a.jpg"), "a photo");
        rig.interrupt(rig.intent(Kind::Move, "a.jpg", "b.jpg"), [&](Operation&, const ItemIntent&) { QVERIFY(QFile::remove(rig.file("a.jpg"))); });
        rig.renumber(samePlace);
        Report r(rig);
        QVERIFY(r.check());
        const QVariantMap row = samePlace ? r.unclear() : r.only();
        QCOMPARE(row["state"].toString(), QString(samePlace ? "" : "away"));
        const QVariantMap result = r.answer(r.discard(row, false));
        QCOMPARE(result["ok"].toBool(), samePlace);
        QCOMPARE(result["refused"].toString(), QString(samePlace ? "" : "away"));
        QCOMPARE(QDir(rig.journalDir()).entryList({"op-*.gjl"}).isEmpty(), samePlace);
    }
    // An interrupted operation whose photos are on a drive that isn't connected: nothing is held, but its result is open.
    void anOpenResultOnADriveThatIsAway() {
        Rig rig;
        writeBytes(rig.file("a.jpg"), "a photo");
        rig.interrupt(rig.intent(Kind::Move, "a.jpg", "b.jpg"), [&](Operation&, const ItemIntent&) { QVERIFY(QFile::remove(rig.file("a.jpg"))); });
        const QString media = QDir::cleanPath(rig.temp.filePath("photos"));
        journal::detail::setHookForTesting([media](Point p, const QString& path) { return p == Point::Look && path.startsWith(media); });
        QString away;
        for (int start = 0; start < 4; ++start) {
            Report r(rig);
            QVERIFY(r.check());
            QCOMPARE(r.announced.size(), start < 2 ? 1 : 0);
            const QVariantMap row = r.only();
            QCOMPARE(row["type"].toString(), "record");
            QCOMPARE(row["state"].toString(), "away");
            QCOMPARE(row["kind"].toString(), "move");
            QCOMPARE(row["name"].toString(), "a.jpg");
            QCOMPARE(row["path"].toString(), QDir::toNativeSeparators(rig.file("a.jpg")));
            QCOMPARE(row["seen"].toBool(), start >= 2);
            if (start >= 2) continue;
            const QVariantMap one = r.announced.at(0).at(0).toMap()["operations"].toList().value(0).toMap();
            QCOMPARE(one["kind"].toString(), "move");
            QCOMPARE(one["unreachable"].toInt(), 1);
            QCOMPARE(r.answer(r.discard(row, true))["refused"].toString(), "away");
            if (start == 0) continue;
            const QStringList records = QDir(rig.journalDir()).entryList({"op-*.gjl"});
            away = row["mark"].toString();
            QCOMPARE(r.answer(r.service.dontShowAgain(away))["ok"].toBool(), true);
            QCOMPARE(r.only()["seen"].toBool(), true);                      // still listed, and its record still there
            QCOMPARE(QDir(rig.journalDir()).entryList({"op-*.gjl"}), records);
        }
        journal::detail::setHookForTesting({});                             // the drive is back, so the result is known to be unclear now
        Report r(rig);
        QVERIFY(r.check());
        QCOMPARE(r.announced.size(), 1);
        QCOMPARE(r.service.unclear().size(), 1);
        QCOMPARE(r.answer(r.service.dontShowAgain(away))["code"].toString(), "changed");    // that row is gone
        QCOMPARE(r.service.unclear().at(0).toMap()["seen"].toBool(), false);
        QCOMPARE(r.service.dontShowAgain("no number"), quint64(0));
        QCOMPARE(r.answer(r.discard(r.unclear(), false))["ok"].toBool(), true);
        QVERIFY(r.service.unclear().isEmpty());
    }
    // What was seen of a drive's files still counts after something else was announced while the drive was away.
    void whatWasSeenStaysSeen() {
        Rig rig;
        rig.held("a.jpg");
        const QString media = QDir::cleanPath(rig.temp.filePath("photos")), other = QDir::cleanPath(rig.temp.filePath("other"));
        const auto start = [&](bool away) {
            if (away) journal::detail::setHookForTesting([media](Point p, const QString& path) { return p == Point::Look && path.startsWith(media); });
            else journal::detail::setHookForTesting({});
            Report r(rig);
            const bool ok = r.check();
            const int said = int(r.announced.size());
            r.service.announcementShown();
            return ok && r.idle() ? said : -1;
        };
        QCOMPARE(start(false), 1);
        QVERIFY(QDir().mkpath(other));
        writeBytes(other + "/b.jpg", "another photo");
        std::error_code error;
        ItemIntent i;
        i.kind = Kind::Move;
        i.source = mutation_journal::snapshotOf(*snapshotTarget(assets::detail::nativePath(other + "/b.jpg"), error));
        i.target = other + "/c.jpg";
        rig.interrupt(i, [&](Operation&, const ItemIntent&) { QVERIFY(QFile::remove(other + "/b.jpg")); });
        QCOMPARE(start(true), 1);                                           // that one
        QCOMPARE(start(false), 0);
    }
    void aRecordThatIsInUseStaysInTheList() {
        Rig rig;
        rig.held("a.jpg");
        Report r(rig);
        QVERIFY(r.check());
        const QVariantMap row = r.only();
        FileLock other(rig.lockOf(row));                                               // another window's check
        QVERIFY(other.acquire(0));
        QCOMPARE(r.answer(r.trashIt(row))["code"].toString(), "busy");
        QCOMPARE(r.only()["type"].toString(), "record");
        QCOMPARE(r.only()["state"].toString(), "busy");
        other.release();
        QVERIFY(r.refresh());
        QCOMPARE(r.only()["type"].toString(), "file");
        QVERIFY(QDir().rename(rig.journalDir(), rig.temp.filePath("profile/elsewhere")));
        QVERIFY(r.refresh());
        QCOMPARE(r.service.state(), "unavailable");
        QVERIFY(QDir().rename(rig.temp.filePath("profile/elsewhere"), rig.journalDir()));
    }
    // The folder changed between the look and the click.
    void anActionOnlyDoesWhatTheRowSaid() {
        Rig rig;
        const QString held = rig.held("a.jpg");
        Report r(rig);
        QVERIFY(r.check());
        const QVariantMap row = r.only();
        QCOMPARE(row["state"].toString(), "occupied");
        QVERIFY(QFile::remove(rig.file("a.jpg")));
        QVariantMap result = r.answer(r.trashIt(row));
        QCOMPARE(result["code"].toString(), "changed");
        QCOMPARE(result["ok"].toBool(), false);
        QCOMPARE(bytesOf(held), QByteArray("the photo a.jpg"));
        QCOMPARE(r.only()["state"].toString(), "free");                     // the list shows it already
        QVariantMap elsewhere = r.only();
        elsewhere["path"] = QDir::toNativeSeparators(rig.file(".tmp_rename_0b"));
        QCOMPARE(r.answer(r.putBack(elsewhere))["code"].toString(), "changed");
        QCOMPARE(r.answer(r.putBack(r.only()))["ok"].toBool(), true);
        QCOMPARE(bytesOf(rig.file("a.jpg")), QByteArray("the photo a.jpg"));
    }
    void oldOperationsAreNotForgotten() {
        Rig rig;
        rig.held("held.jpg");
        writeBytes(rig.file("a.jpg"), "a photo");
        rig.interrupt(rig.intent(Kind::Move, "a.jpg", "b.jpg"));            // nothing happened to it, so it is settled in a moment
        journal::detail::limits().retained = 3 * kMaxRetainedOperations;
        {
            const auto journal = OperationJournal::open(rig.journalDir(), nullptr);
            for (int n = 0; n < kMaxRetainedOperations + 5; ++n) {
                OperationHeader header;
                header.kind = Kind::Trash; header.itemCount = 1; header.totalPathBytes = 500;
                const auto operation = journal->begin(header, nullptr);
                QVERIFY(operation && operation->setState(State::Completed).code == Code::Ok);
            }
        }
        Report r(rig);
        QVERIFY(r.check());
        QCOMPARE(r.only()["name"].toString(), "held.jpg");
        QVariantMap one;
        for (const QVariant& each : r.announced.value(0).value(0).toMap()["operations"].toList()) if (each.toMap()["kind"] == "move") one = each.toMap();
        QCOMPARE(one["kind"].toString(), "move");
        QCOMPARE(one["folder"].toString(), QDir::toNativeSeparators(QDir::cleanPath(rig.temp.filePath("photos"))));
        QCOMPARE(one["notStarted"].toInt(), 1);
        QCOMPARE(one["failed"].toInt(), 0);
    }
};

namespace {
QSemaphore* const checkReached = new QSemaphore; // never destroyed: used after everything static is gone
QSemaphore* const checkGoes = new QSemaphore;
void endTheCheck() {
    checkGoes->release(100);
    for (int i = 0; i < 2000 && RestartReport::jobsForTesting != 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5)); // sleep-ok: the end of a child process, with no event loop left
    if (RestartReport::jobsForTesting != 0) std::_Exit(7);
}
int exitInACheck(const QString& directory) {
    RestartReport service;
    service.install(directory);
    service.refresh();                                                      // everything static exists now
    if (!QTest::qWaitFor([&] { return !service.busy(); }, 20000) || service.kept().size() != 1) return 3;
    journal::detail::setHookForTesting([](Point point, const QString&) {
        if (point == Point::Scan) { checkReached->release(); checkGoes->tryAcquire(1, 60000); }
        return false;
    });
    service.check();
    return checkReached->tryAcquire(1, 20000) ? 5 : 4;
}
}
int main(int argc, char** argv) {
#ifdef Q_OS_WIN
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);           // a crash ends the test program without a dialog or a report
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
    const bool child = argc > 2 && QByteArray(argv[1]) == "--exit-in-a-check";
    if (child) std::atexit(endTheCheck);                                    // registered first, so it runs last
    QCoreApplication app(argc, argv);
    if (child) return exitInACheck(app.arguments().at(2));
    RestartReportTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "restart_report_tests.moc"
