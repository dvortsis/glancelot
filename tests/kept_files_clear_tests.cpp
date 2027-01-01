// KEPT-FILES-CLEAR: many earlier versions of sidecars go to the trash together. The report service on a real journal, in folders of the
// test's own, with a fake trash. What the drive didn't confirm is made here as the sidecar service leaves it: the change is recorded as failed,
// the new sidecar is in its place, and the earlier one is beside it under another name.
#include <QtTest>
#include <QJsonObject>
#include <QMap>
#include <QMutex>
#include <QProcess>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <thread>
#include "operation_journal_internal.hpp"   // first: it brings the journal's header and, on Windows, windows.h without min and max
#include "asset_group_internal.hpp"
#include "copy_safety.hpp"
#include "copy_safety_test_support.hpp"
#include "file_lock.hpp"
#include "mutation_journal.hpp"
#include "restart_report.hpp"
#include "glancelot/file_operation_service.hpp"

using namespace glancelot;
using namespace glancelot::journal;
using cstest::entriesIn;
using cstest::writeBytes;
using journal::detail::Point;

namespace {
constexpr int kWait = 30000;
constexpr int kEnded = 9;
QByteArray bytesOf(const QString& path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>"); }
QByteArray sidecar(const char* what, int n) { return QByteArray("<x:xmpmeta>") + what + ' ' + QByteArray::number(n) + "</x:xmpmeta>\n"; }

struct FakeTrash final : TrashBackend {
    const QString bin;
    std::atomic_int asked{0};
    QStringList refused;                        // by name; set before it is used
    std::function<void(int)> before, after;     // with the number of this one, from 1. Called by the worker
    explicit FakeTrash(const QString& folder) : bin(folder) { QDir().mkpath(bin); }
    DeleteResult moveToTrash(const MutationTarget& target) override {
        const int n = ++asked;
        if (before) before(n);
        const QString path = assets::detail::displayPath(target.path), name = QFileInfo(path).fileName();
        const bool ok = !refused.contains(name) && QFile::rename(path, bin + "/" + name);
        if (after) after(n);
        return {target.path, ok ? DeleteOutcome::Trashed : DeleteOutcome::Failed, {}, {}};
    }
};
struct Sidecar { QString path, held, copy; };   // the file, its earlier version, and the journal's copy of that

struct Rig {
    QTemporaryDir temp;
    int made{};
    Rig() { QDir().mkpath(photos()); }
    ~Rig() {
        journal::detail::setHookForTesting({});
        copy_safety::setFaultHookForTesting({});
        copy_safety::forgetUnsavedFoldersForTesting();
        mutation_journal::install(nullptr);
    }
    QString journalDir() const { return QDir::cleanPath(temp.filePath("profile/journal")); }
    QString photos() const { return QDir::cleanPath(temp.filePath("photos")); }
    // One change of `count` sidecars, none of which the drive confirmed.
    QList<Sidecar> unconfirmed(int count, const QString& folder, Kind kind = Kind::SidecarWrite, Outcome outcome = Outcome::Failed, const QString& ending = ".jpg.xmp") {
        QList<Sidecar> all;
        const auto journal = OperationJournal::open(journalDir(), nullptr);
        OperationHeader header;
        header.kind = kind; header.itemCount = quint32(count); header.totalPathBytes = quint64(count) * 1000;
        const auto operation = journal ? journal->begin(header, nullptr) : nullptr;
        if (!operation) return all;
        bool good = true;
        for (int from = 0; from < count; from += int(kMaxIntentBatch)) {
            std::vector<ItemIntent> batch;
            std::vector<ItemOutcome> outcomes;
            for (int n = from; n < (std::min)(count, from + int(kMaxIntentBatch)); ++n, ++made) {
                const QString hex = QStringLiteral("%1").arg(made, 8, 16, QLatin1Char('0'));
                ItemIntent i;
                i.index = quint32(n);
                i.kind = kind;
                i.target = folder + QStringLiteral("/%1").arg(made, 5, 10, QLatin1Char('0')) + ending;
                good = good && writeBytes(i.target, sidecar("earlier", made));
                std::error_code error;
                i.source = mutation_journal::snapshotOf(*snapshotTarget(assets::detail::nativePath(i.target), error));
                i.partialPath = folder + "/.~gl" + hex + ".tmp";
                i.backupPath = folder + "/.~gb" + hex + ".tmp";
                i.preimagePath = operation->preimagePathFor(i.index);
                batch.push_back(i);
            }
            good = good && operation->recordIntents(batch).code == Code::Ok;
            for (const ItemIntent& i : batch) {
                good = good && writeBytes(i.partialPath, sidecar("now", made)) && operation->sealPreimage(i.index).code == Code::Ok
                    && QFile::rename(i.target, i.backupPath) && QFile::rename(i.partialPath, i.target);
                ItemOutcome o;
                o.index = i.index; o.outcome = outcome;
                outcomes.push_back(o);
                all.append({i.target, i.backupPath, i.preimagePath});
            }
            good = good && operation->recordOutcomes(outcomes).code == Code::Ok;
        }
        good = good && operation->setState(State::Completed).code == Code::Ok;
        return good ? all : QList<Sidecar>{};
    }
};
// The service, and what it said.
struct Report {
    std::shared_ptr<FakeTrash> trash;
    RestartReport service;
    QSignalSpy finished{&service, &RestartReport::finished};
    explicit Report(const Rig& rig) : trash(std::make_shared<FakeTrash>(rig.temp.filePath("bin"))) { service.install(rig.journalDir(), trash); }
    bool idle() { return QTest::qWaitFor([this] { return !service.busy(); }, kWait); }
    bool check() { service.check(); return idle(); }
    bool refresh() { service.refresh(); return idle(); }
    QVariantMap rowOf(const QString& held) const {
        for (const QVariant& each : service.kept()) if (const QVariantMap row = each.toMap(); row["path"].toString() == QDir::toNativeSeparators(held)) return row;
        return {};
    }
    // The files of the rows, without the journal's own copies; those of one folder only, when it is given.
    QStringList paths(const QString& folder = {}) const {
        QStringList all;
        for (const QVariant& each : service.kept()) if (const QVariantMap row = each.toMap(); row["type"] == "file" && (folder.isEmpty() || row["folder"].toString() == QDir::toNativeSeparators(folder))) all << QDir::fromNativeSeparators(row["path"].toString());
        return all;
    }
    QStringList marks(const QString& folder) const {
        QStringList all;
        for (const QVariant& each : service.kept()) if (const QVariantMap row = each.toMap(); row["folder"].toString() == QDir::toNativeSeparators(folder)) all << row["mark"].toString();
        return all;
    }
    QVariantMap answer(quint64 id, int ms = kWait) {
        if (id == 0 || !QTest::qWaitFor([this] { return !finished.isEmpty(); }, ms)) return {};
        const auto got = finished.takeFirst();
        return got.at(0).toULongLong() == id ? got.at(1).toMap() : QVariantMap{};
    }
};
bool rewrite(const QString& path, const QByteArray& content) { // as a program does that keeps the time
    const auto native = assets::detail::nativePath(path);
    std::error_code error;
    const auto time = std::filesystem::last_write_time(native, error);
    if (error || !writeBytes(path, content)) return false;
    std::filesystem::last_write_time(native, time, error);
    return !error;
}
// How much this process has read and written so far, in bytes, as the system counts it.
struct Transferred { bool known{}; quint64 read{}, written{}; };
Transferred transferred() {
    Transferred all;
#ifdef Q_OS_WIN
    IO_COUNTERS counters{};
    all.known = GetProcessIoCounters(GetCurrentProcess(), &counters) != 0;
    all.read = counters.ReadTransferCount; all.written = counters.WriteTransferCount;
#else
    const QList<QByteArray> lines = bytesOf("/proc/self/io").split('\n');
    bool read = false, written = false;
    for (const QByteArray& line : lines) {
        if (line.startsWith("rchar: ")) all.read = line.mid(7).toULongLong(&read);
        if (line.startsWith("wchar: ")) all.written = line.mid(7).toULongLong(&written);
    }
    all.known = read && written;
#endif
    return all;
}
QStringList sorted(QStringList list) { list.sort(); return list; }
QStringList heldOf(const QList<Sidecar>& all) { QStringList held; for (const Sidecar& s : all) held << s.held; return held; }
}

class KeptFilesClearTests final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { copy_safety::patienceMs = 50; }

    // Everything of one folder, from several changes, and nothing else.
    void aFolderGoesTogether() {
        Rig rig;
        const QString other = rig.photos() + "/trip";
        QVERIFY(QDir().mkpath(other));
        QList<Sidecar> here = rig.unconfirmed(3, rig.photos());
        QCOMPARE(here.size(), 3);
        for (int i = 0; i < 2; ++i) here += rig.unconfirmed(1, rig.photos());
        const QList<Sidecar> there = rig.unconfirmed(2, other);
        QCOMPARE(here.size() + there.size(), 7);
        QVERIFY(writeBytes(rig.photos() + "/00000.jpg", "a photo"));
        QHash<QString, QByteArray> earlier, now;
        for (const Sidecar& s : here) { earlier.insert(QFileInfo(s.held).fileName(), bytesOf(s.held)); now.insert(s.path, bytesOf(s.path)); }
        {
            Report r(rig);
            QVERIFY(r.check());
            QCOMPARE(sorted(r.paths(rig.photos())), sorted(heldOf(here)));
            QCOMPARE(sorted(r.paths(other)), sorted(heldOf(there)));
            for (const QVariant& row : r.service.kept()) QCOMPARE(row.toMap()["driveError"].toBool(), false);
            const QVariantMap result = r.answer(r.service.moveAllToTrash(r.marks(rig.photos())));
            QCOMPARE(result["action"].toString(), "trashAll");
            QVERIFY(result["ok"].toBool());
            QCOMPARE(result["moved"].toInt(), 5);
            QCOMPARE(result["notTried"].toInt(), 0);
            QVERIFY(result["stayed"].toList().isEmpty());
            QCOMPARE(r.trash->asked.load(), 5);
            QCOMPARE(sorted(r.paths()), sorted(heldOf(there)));             // the list is right when the answer comes
            QCOMPARE(r.service.movingTotal(), 0);
        }
        for (auto it = earlier.cbegin(); it != earlier.cend(); ++it) QCOMPARE(bytesOf(rig.temp.filePath("bin/" + it.key())), it.value());
        for (auto it = now.cbegin(); it != now.cend(); ++it) QCOMPARE(bytesOf(it.key()), it.value());
        QCOMPARE(bytesOf(rig.photos() + "/00000.jpg"), QByteArray("a photo"));
        Report next(rig);                                                   // and the journal says the same
        QVERIFY(next.check());
        QCOMPARE(sorted(next.paths()), sorted(heldOf(there)));
    }
    // Something about one of two files isn't certain when its turn comes, or already when it is listed. It stays, whole, and the other one goes.
    void whatIsNotCertainStays_data() {
        QTest::addColumn<QString>("what"); QTest::addColumn<QString>("code"); QTest::addColumn<QString>("reason");
        const auto row = [](const char* what, const char* code, const char* reason) { QTest::newRow(what) << QString(what) << QString(code) << QString(reason); };
        row("edited", "stays", "otherContent");
        row("longer", "stays", "otherContent");
        row("copy-changed", "stays", "otherContent");
        row("sidecar-empty", "stays", "noSidecar");
        row("sidecar-zeros", "stays", "noSidecar");
        row("sidecar-cut", "stays", "noSidecar");
        row("sidecar-folder", "stays", "noSidecar");
#ifndef Q_OS_WIN
        row("sidecar-link", "stays", "noSidecar");
#endif
        row("sidecar-gone", "changed", "");
        row("gone", "changed", "");
        row("refused", "notTrashed", "");
    }
    void whatIsNotCertainStays() {
        QFETCH(QString, what); QFETCH(QString, code); QFETCH(QString, reason);
        Rig rig;
        const QList<Sidecar> all = rig.unconfirmed(2, rig.photos());
        QCOMPARE(all.size(), 2);
        const Sidecar& one = all.at(0);
        Report r(rig);
        if (what == "refused") r.trash->refused << QFileInfo(one.held).fileName();
        QVERIFY(r.check());
        const QStringList marks = r.marks(rig.photos());
        QCOMPARE(marks.size(), 2);
        const QByteArray now = bytesOf(one.path);
        if (what == "edited") QVERIFY(rewrite(one.held, bytesOf(one.held).replace("earlier", "another")));
        else if (what == "longer") QVERIFY(rewrite(one.held, bytesOf(one.held) + "\n"));
        else if (what == "copy-changed") QVERIFY(rewrite(one.copy, bytesOf(one.copy).replace("earlier", "another")));
        else if (what == "sidecar-empty") QVERIFY(rewrite(one.path, {}));
        else if (what == "sidecar-zeros") QVERIFY(rewrite(one.path, QByteArray(now.size(), '\0')));
        else if (what == "sidecar-cut") QVERIFY(rewrite(one.path, now.first(now.size() / 2)));
        else if (what == "gone") QVERIFY(QFile::rename(one.held, rig.temp.filePath("elsewhere.xmp")));
        else if (what.startsWith("sidecar-")) {
            QVERIFY(QFile::rename(one.path, rig.temp.filePath("elsewhere.xmp")));
            if (what == "sidecar-folder") QVERIFY(QDir().mkpath(one.path));
            if (what == "sidecar-link") QVERIFY(QFile::link(rig.temp.filePath("elsewhere.xmp"), one.path));
        }
        const QByteArray before = bytesOf(one.held);
        const QVariantMap result = r.answer(r.service.moveAllToTrash(marks));
        QCOMPARE(result["ok"].toBool(), false);
        QCOMPARE(result["moved"].toInt(), 1);
        QCOMPARE(result["stayed"].toList().size(), 1);
        const QVariantMap stayed = result["stayed"].toList().at(0).toMap();
        QCOMPARE(stayed["code"].toString(), code);
        QCOMPARE(stayed["reason"].toString(), reason);
        QVERIFY(marks.contains(stayed["mark"].toString()));
        QCOMPARE(bytesOf(one.held), before);
        QCOMPARE(r.trash->asked.load(), what == "refused" ? 2 : 1);         // nobody asks the trash about a file that stays
        QVERIFY(!QFile::exists(all.at(1).held));
        QCOMPARE(r.paths(), what == "gone" ? QStringList() : QStringList{one.held});
        if (what != "gone") QCOMPARE(r.rowOf(one.held)["mark"].toString(), stayed["mark"].toString()); // so the window can say it there
    }
    // The same, but it happens while the file before it goes. Each one is looked at when its turn comes.
    void whatChangesMeanwhileStays_data() {
        QTest::addColumn<QString>("what"); QTest::addColumn<QString>("reason");
        QTest::newRow("edited") << QString("edited") << QString("otherContent");
        QTest::newRow("gone") << QString("gone") << QString("otherContent");
        QTest::newRow("sidecar-gone") << QString("sidecar-gone") << QString("noSidecar");
        QTest::newRow("sidecar-cut") << QString("sidecar-cut") << QString("noSidecar");
        QTest::newRow("drive-error") << QString("drive-error") << QString("driveError");
    }
    void whatChangesMeanwhileStays() {
        QFETCH(QString, what); QFETCH(QString, reason);
        Rig rig;
        const QList<Sidecar> all = rig.unconfirmed(2, rig.photos());        // one change, so its record is read once for both
        QCOMPARE(all.size(), 2);
        Report r(rig);
        QVERIFY(r.check());
        const QStringList order = r.paths(rig.photos()), marks = r.marks(rig.photos());
        QCOMPARE(order.size(), 2);
        const auto next = std::find_if(all.begin(), all.end(), [&](const Sidecar& s) { return s.held == order.at(1); });
        QVERIFY(next != all.end());
        const Sidecar one = *next;
        std::atomic_bool done{false};
        r.trash->before = [&](int n) {
            if (n != 1) return;
            if (what == "edited") done = rewrite(one.held, bytesOf(one.held).replace("earlier", "another"));
            else if (what == "gone") done = QFile::rename(one.held, rig.temp.filePath("elsewhere.xmp"));
            else if (what == "sidecar-gone") done = QFile::rename(one.path, rig.temp.filePath("elsewhere.xmp"));
            else if (what == "sidecar-cut") done = rewrite(one.path, bytesOf(one.path).first(8));
            else { copy_safety::askAboutFolder(rig.photos(), [](bool) { return true; }); done = true; }
        };
        const QVariantMap result = r.answer(r.service.moveAllToTrash(marks));
        QVERIFY(done);
        QCOMPARE(result["moved"].toInt(), 1);
        QCOMPARE(r.trash->asked.load(), 1);
        QCOMPARE(result["stayed"].toList().size(), 1);
        const QVariantMap stayed = result["stayed"].toList().at(0).toMap();
        QCOMPARE(stayed["mark"].toString(), marks.at(1));
        QCOMPARE(stayed["code"].toString(), QString("stays"));
        QCOMPARE(stayed["reason"].toString(), reason);
        QVERIFY(!QFile::exists(order.at(0)));
        QCOMPARE(QFile::exists(one.held), what != "gone");
    }
    // The single button still does what it always did with such a file.
    void oneByOneIsStillPossible() {
        Rig rig;
        const QList<Sidecar> all = rig.unconfirmed(1, rig.photos());
        QCOMPARE(all.size(), 1);
        QVERIFY(writeBytes(all.at(0).path, "no sidecar"));
        Report r(rig);
        QVERIFY(r.check());
        const QVariantMap row = r.rowOf(all.at(0).held);
        QCOMPARE(row["canTrash"].toBool(), true);
        QVERIFY(r.answer(r.service.moveToTrash(row["operation"].toString(), row["index"].toInt(), row["path"].toString(), row["state"].toString()))["ok"].toBool());
        QVERIFY(r.service.kept().isEmpty());
    }
    // After an error of the drive nothing in the folder counts as saved until the next start.
    void nothingGoesAfterAnErrorOfTheDrive() {
        Rig rig;
        const QList<Sidecar> all = rig.unconfirmed(2, rig.photos());
        QCOMPARE(all.size(), 2);
        Report r(rig);
        QVERIFY(r.check());
        const QStringList marks = r.marks(rig.photos());
        copy_safety::askAboutFolder(rig.photos(), [](bool) { return true; });
        QVariantMap result = r.answer(r.service.moveAllToTrash(marks));     // listed before the error
        QCOMPARE(result["moved"].toInt(), 0);
        QCOMPARE(result["stayed"].toList().size(), 2);
        for (const QVariant& each : result["stayed"].toList()) QCOMPARE(each.toMap()["reason"].toString(), "driveError");
        QCOMPARE(r.trash->asked.load(), 0);
        QVERIFY(r.refresh());
        for (const Sidecar& s : all) QCOMPARE(r.rowOf(s.held)["driveError"].toBool(), true);
        copy_safety::forgetUnsavedFoldersForTesting();                      // the next start
        QVERIFY(r.refresh());
        for (const Sidecar& s : all) QCOMPARE(r.rowOf(s.held)["driveError"].toBool(), false);
        result = r.answer(r.service.moveAllToTrash(r.marks(rig.photos())));
        QCOMPARE(result["moved"].toInt(), 2);
    }
    // What isn't such a version is for one decision at a time, whoever asks for it.
    void whatIsNoEarlierSidecarNeverGoesTogether_data() {
        QTest::addColumn<QString>("what");
        for (const char* what : {"photo", "photo-called-xmp", "other-name", "displaced", "unknown"}) QTest::newRow(what) << QString(what);
    }
    void whatIsNoEarlierSidecarNeverGoesTogether() {
        QFETCH(QString, what);
        Rig rig;
        const bool photo = what.startsWith("photo");
        const QList<Sidecar> all = rig.unconfirmed(2, rig.photos(), photo ? Kind::LosslessTransform : Kind::SidecarWrite,
            what == "displaced" ? Outcome::OriginalDisplaced : what == "unknown" ? Outcome::Unknown : Outcome::Failed, what == "photo" || what == "other-name" ? ".jpg" : ".jpg.xmp");
        QCOMPARE(all.size(), 2);
        Report r(rig);
        QVERIFY(r.refresh());
        QVERIFY(!r.service.kept().isEmpty());
        QStringList marks;
        for (const QVariant& each : r.service.kept()) {
            QCOMPARE(each.toMap()["folder"].toString(), QString());
            marks << each.toMap()["mark"].toString();
        }
        const QVariantMap result = r.answer(r.service.moveAllToTrash(marks));
        QCOMPARE(result["moved"].toInt(), 0);
        QCOMPARE(r.trash->asked.load(), 0);
        for (const Sidecar& s : all) QVERIFY(QFile::exists(s.held));
    }
    // Another window has a record at the first look. Its files get a second turn after all the others, or once that window had a moment.
    void whatIsInUseGetsASecondTurn_data() {
        QTest::addColumn<QString>("until");
        QTest::newRow("the others are through") << QString("others");
        QTest::newRow("later") << QString("later");
        QTest::newRow("a file changes meanwhile") << QString("changed");
        QTest::newRow("cancelled") << QString("cancelled");
    }
    void whatIsInUseGetsASecondTurn() {
        QFETCH(QString, until);
        Rig rig;
        QCOMPARE(rig.unconfirmed(2, rig.photos()).size(), 2);
        QCOMPARE(rig.unconfirmed(2, rig.photos()).size(), 2);
        Report r(rig);
        QVERIFY(r.check());
        const QStringList marks = r.marks(rig.photos()), order = r.paths(rig.photos());
        QCOMPARE(order.size(), 4);
        const QVariantMap first = r.rowOf(order.at(0));
        FileLock other(QDir(rig.journalDir()).filePath("op-" + first["operation"].toString().rightJustified(16, QLatin1Char('0')) + ".lock"));
        QVERIFY(other.acquire(0));
        std::atomic_bool changed{false};
        r.trash->after = [&](int n) {
            if (until == "changed" && n == 2) changed = rewrite(order.at(0), bytesOf(order.at(0)).replace("earlier", "another"));
            if ((until == "others" || until == "changed") && n == 2) other.release();
            if (until == "cancelled" && n == 2) QMetaObject::invokeMethod(&r.service, [&] { r.service.stopMoving(); }, Qt::BlockingQueuedConnection);
        };
        const QVariantMap result = r.answer(r.service.moveAllToTrash(marks));
        if (until == "changed") {                                           // everything is looked at again at the second turn
            QVERIFY(changed);
            QCOMPARE(result["moved"].toInt(), 3);
            QCOMPARE(r.trash->asked.load(), 3);
            QCOMPARE(result["stayed"].toList().size(), 1);
            QCOMPARE(result["stayed"].toList().at(0).toMap()["reason"].toString(), QString("otherContent"));
            QVERIFY(QFile::exists(order.at(0)) && !QFile::exists(order.at(1)));
            return;
        }
        QCOMPARE(result["moved"].toInt(), until == "others" ? 4 : 2);
        QCOMPARE(r.trash->asked.load(), until == "others" ? 4 : 2);
        if (until == "later") {                                             // so a file without a row isn't a file that is gone
            QCOMPARE(r.service.state(), QString("partly"));
            QVERIFY(r.paths(rig.photos()).isEmpty());
        }
        QCOMPARE(result["notTried"].toInt(), until == "cancelled" ? 2 : 0);
        QCOMPARE(result["stayed"].toList().size(), until == "later" ? 2 : 0);
        for (const QVariant& each : result["stayed"].toList()) QCOMPARE(each.toMap()["code"].toString(), QString("busy"));
        for (const int i : {0, 1}) QCOMPARE(QFile::exists(order.at(i)), until != "others");
        if (until != "others") {
            other.release();
            QVERIFY(r.refresh());
            QCOMPARE(r.answer(r.service.moveAllToTrash(r.marks(rig.photos())))["moved"].toInt(), 2);
        }
    }
    // Neither Cancel nor closing waits for the second turn.
    void theWaitForTheSecondTurnCanBeEnded_data() {
        QTest::addColumn<bool>("closes");
        QTest::newRow("cancel") << false;
        QTest::newRow("closing") << true;
    }
    void theWaitForTheSecondTurnCanBeEnded() {
        QFETCH(bool, closes);
        Rig rig;
        QCOMPARE(rig.unconfirmed(1, rig.photos()).size(), 1);
        QCOMPARE(rig.unconfirmed(1, rig.photos()).size(), 1);
        auto r = std::make_unique<Report>(rig);
        QVERIFY(r->check());
        const QStringList order = r->paths(rig.photos());
        QCOMPARE(order.size(), 2);
        FileLock other(QDir(rig.journalDir()).filePath("op-" + r->rowOf(order.at(0))["operation"].toString().rightJustified(16, QLatin1Char('0')) + ".lock"));
        QVERIFY(other.acquire(0));
        const auto trash = r->trash;
        const int before = RestartReport::inUseWaitMs.exchange(2 * kWait);      // longer than anything here waits for it
        const auto back = qScopeGuard([before] { RestartReport::inUseWaitMs = before; });
        const quint64 id = r->service.moveAllToTrash(r->marks(rig.photos()));
        QVERIFY(id != 0);
        QTRY_COMPARE_WITH_TIMEOUT(r->service.movingDone(), 1, kWait);           // all that is left is the one in use
        if (closes) {
            r.reset();
            QTRY_COMPARE_WITH_TIMEOUT(RestartReport::jobsForTesting.load(), 0, kWait);
        } else {
            r->service.stopMoving();
            const QVariantMap result = r->answer(id);
            QCOMPARE(result["moved"].toInt(), 1);
            QCOMPARE(result["notTried"].toInt(), 1);
        }
        QCOMPARE(trash->asked.load(), 1);
        QVERIFY(QFile::exists(order.at(0)));
    }
    // Hundreds of files aren't tried where the trash takes none. One that goes shows that it takes some, so then each one is tried.
    void withoutATrashItEndsSoon_data() {
        QTest::addColumn<int>("files"); QTest::addColumn<int>("goes"); QTest::addColumn<int>("asked"); QTest::addColumn<QString>("code");
        QTest::newRow("none goes") << 8 << -1 << RestartReport::kTrashTries + 1 << QString("noTrash");
        QTest::newRow("the first one goes") << 8 << 0 << 8 << QString("notTrashed");
        QTest::newRow("the last one goes") << 8 << 7 << 8 << QString("notTrashed");
        QTest::newRow("three, and there are no others") << 3 << -1 << 3 << QString("notTrashed");
        QTest::newRow("four, and there are no others") << 4 << -1 << 4 << QString("notTrashed");
    }
    void withoutATrashItEndsSoon() {
        QFETCH(int, files); QFETCH(int, goes); QFETCH(int, asked); QFETCH(QString, code);
        Rig rig;
        const QString other = rig.photos() + "/trip";
        QVERIFY(QDir().mkpath(other));
        QCOMPARE(rig.unconfirmed(files, rig.photos()).size(), files);
        QCOMPARE(rig.unconfirmed(1, other).size(), 1);                     // another folder can be on another drive
        Report r(rig);
        QVERIFY(r.check());
        const QStringList order = r.paths(rig.photos());
        QCOMPARE(order.size(), files);
        for (int i = 0; i < files; ++i) if (i != goes) r.trash->refused << QFileInfo(order.at(i)).fileName();
        const QVariantMap result = r.answer(r.service.moveAllToTrash(r.marks(rig.photos()) + r.marks(other)));
        QCOMPARE(r.trash->asked.load(), asked + 1);
        QCOMPARE(result["moved"].toInt(), goes < 0 ? 1 : 2);
        QCOMPARE(result["notTried"].toInt(), 0);
        QCOMPARE(result["stayed"].toList().size(), goes < 0 ? files : files - 1);
        for (const QVariant& each : result["stayed"].toList()) QCOMPARE(each.toMap()["code"].toString(), code);
        for (int i = 0; i < files; ++i) QCOMPARE(QFile::exists(order.at(i)), i != goes);
        QVERIFY(r.paths(other).isEmpty());
    }
    void cancelStopsAfterTheFileItIsAt() {
        Rig rig;
        QCOMPARE(rig.unconfirmed(4, rig.photos()).size(), 4);
        QCOMPARE(rig.unconfirmed(1, rig.photos()).size(), 1);
        QSemaphore reached{0}, go{0};
        Report r(rig);
        QVERIFY(r.check());
        const auto through = qScopeGuard([&] { go.release(100); });
        r.trash->before = [&](int n) { if (n == 2) { reached.release(); go.tryAcquire(1, 60000); } };
        const quint64 id = r.service.moveAllToTrash(r.marks(rig.photos()));
        QVERIFY(id != 0);
        QCOMPARE(r.service.movingTotal(), 5);
        QVERIFY(reached.tryAcquire(1, kWait));
        QTRY_COMPARE_WITH_TIMEOUT(r.service.movingDone(), 1, kWait);
        QCOMPARE(r.service.movingStops(), false);
        QCOMPARE(r.service.moveAllToTrash(r.marks(rig.photos())), quint64(0));  // one at a time
        r.service.stopMoving();
        QCOMPARE(r.service.movingStops(), true);
        go.release();
        const QVariantMap result = r.answer(id);
        QCOMPARE(result["ok"].toBool(), false);
        QCOMPARE(result["code"].toString(), "cancelled");
        QCOMPARE(result["moved"].toInt(), 2);
        QCOMPARE(result["notTried"].toInt(), 3);
        QVERIFY(result["stayed"].toList().isEmpty());
        QCOMPARE(r.trash->asked.load(), 2);
        QCOMPARE(r.paths(rig.photos()).size(), 3);
        for (const QString& path : r.paths()) QVERIFY(QFile::exists(path));
        QCOMPARE(r.service.movingTotal(), 0);
        QCOMPARE(r.service.movingStops(), false);
        QCOMPARE(r.answer(r.service.moveAllToTrash(r.marks(rig.photos())))["moved"].toInt(), 3); // the rest goes the next time
    }
    void nothingIsAskedOnTheCallingThread() {
        Rig rig;
        QCOMPARE(rig.unconfirmed(3, rig.photos()).size(), 3);
        Report r(rig);
        QVERIFY(r.check());
        std::atomic<int> here{0}, elsewhere{0};
        const auto self = std::this_thread::get_id();
        journal::detail::setHookForTesting([&](Point, const QString&) { ++(std::this_thread::get_id() == self ? here : elsewhere); return false; });
        QVERIFY(r.answer(r.service.moveAllToTrash(r.marks(rig.photos())))["ok"].toBool());
        journal::detail::setHookForTesting({});
        QCOMPARE(here.load(), 0);
        QVERIFY(elsewhere > 0);
    }
    // The drive hangs in the middle. Closing waits a moment for it, and nothing more is moved once it answers.
    void closingDoesNotWaitForADriveThatHangs() {
        Rig rig;
        QCOMPARE(rig.unconfirmed(3, rig.photos()).size(), 3);
        struct Gate { QSemaphore reached{0}, go{0}; };
        const auto gate = std::make_shared<Gate>();
        auto r = std::make_unique<Report>(rig);
        QVERIFY(r->check());
        const auto trash = r->trash;
        trash->before = [gate](int n) { if (n == 2) { gate->reached.release(); gate->go.tryAcquire(1, 60000); } };
        QVERIFY(r->service.moveAllToTrash(r->marks(rig.photos())) != 0);
        QVERIFY(gate->reached.tryAcquire(1, kWait));
        QElapsedTimer closing;
        closing.start();
        r.reset();
        QVERIFY2(closing.elapsed() < 8000, qPrintable(QString::number(closing.elapsed()))); // a second is meant; the rest is for a busy machine
        gate->go.release();
        QTRY_COMPARE_WITH_TIMEOUT(RestartReport::jobsForTesting.load(), 0, kWait);
        QCOMPARE(trash->asked.load(), 2);
        Report next(rig);
        QVERIFY(next.check());
        QCOMPARE(next.paths(rig.photos()).size(), 1);
    }
    // The program ends right after a file went, before that is recorded. The next check lists what is really left.
    void theProgramEndsInTheMiddle() {
        for (const int at : {1, 3}) {
            Rig rig;
            QCOMPARE(rig.unconfirmed(3, rig.photos()).size(), 3);
            QCOMPARE(rig.unconfirmed(1, rig.photos()).size(), 1);
            QProcess p;
            p.start(QCoreApplication::applicationFilePath(), {"--end-after", rig.journalDir(), rig.temp.filePath("bin"), rig.photos(), QString::number(at)});
            QVERIFY(p.waitForFinished(60000));
            QCOMPARE(p.exitCode(), kEnded);
            QStringList left;
            for (const QString& name : entriesIn(rig.photos())) if (name.startsWith(".~gb")) left << rig.photos() + "/" + name;
            QCOMPARE(left.size(), 4 - at);
            Report r(rig);
            QVERIFY(r.check());
            QCOMPARE(sorted(r.paths()), sorted(left));
            QCOMPARE(r.answer(r.service.moveAllToTrash(r.marks(rig.photos())))["moved"].toInt(), 4 - at);
            QVERIFY(r.service.kept().isEmpty());
        }
    }
    // Between two files of one change its record becomes another one, or something else ends what is known of it. Then all of it is read
    // again, and the journal's folder is listed again. Each row differs in one point only.
    void aRecordThatIsAnotherIsReadAgain_data() {
        QTest::addColumn<QString>("what"); QTest::addColumn<bool>("goes"); QTest::addColumn<int>("lists");
        QTest::newRow("as it was left") << QString("left") << true << 0;
        QTest::newRow("the trash refused one") << QString("refused") << true << 0;  // that says nothing about the record
        QTest::newRow("one by one") << QString("single") << true << 1;
        QTest::newRow("another window adds to it") << QString("window") << true << 1;
        QTest::newRow("replaced") << QString("replaced") << false << 0;             // a damaged record ends it before the listing
        QTest::newRow("its last line damaged") << QString("last") << false << 0;
        QTest::newRow("its last line another one") << QString("other") << true << 1;    // as good as the one that was there, and as long
        QTest::newRow("looked at, then left") << QString("looked") << true << 0;
        QTest::newRow("looked at, then another window adds to it") << QString("lookedWindow") << true << 1;
        QTest::newRow("written to at another time") << QString("time") << false << 0;
        QTest::newRow("the copy of the next one gone") << QString("copy") << true << 1;
        QTest::newRow("in use for a moment") << QString("busy") << true << 1;
        QTest::newRow("an entry that failed") << QString("entry") << true << 1;
        QTest::newRow("another round") << QString("round") << true << 1;
        QTest::newRow("another service") << QString("service") << true << 1;
        QTest::newRow("a drive without file numbers") << QString("numbers") << true << 1;
    }
    void aRecordThatIsAnotherIsReadAgain() {
        QFETCH(QString, what); QFETCH(bool, goes); QFETCH(int, lists);
        Rig rig;
        const QList<Sidecar> all = rig.unconfirmed(4, rig.photos());
        QCOMPARE(all.size(), 4);
        FakeTrash trash(rig.temp.filePath("bin"));
        const auto journal = OperationJournal::open(rig.journalDir(), nullptr, &trash), other = OperationJournal::open(rig.journalDir(), nullptr, &trash);
        QVERIFY(journal && other);
        const auto listed = journal->list();
        QCOMPARE(listed.size(), std::size_t(1));
        const OperationId id = listed.front().id;
        const QString record = rig.journalDir() + "/op-" + journal::detail::hex(id.value) + ".gjl";
        const auto native = assets::detail::nativePath(record);
        const auto noNumbers = qScopeGuard([] { copy_safety::noFileIndexHookForTesting = nullptr; });
        if (what == "numbers") copy_safety::noFileIndexHookForTesting = +[](const QString& path) { return path.endsWith(".gjl"); };
        std::optional<journal::detail::KnownRecord> round;
        if (what != "single") round.emplace();
        QVERIFY(journal->trashBackup(id, 0).code == Code::Ok);
        int recorded = 1;

        std::error_code error;
        const auto time = std::filesystem::last_write_time(native, error);
        QVERIFY(!error);
        QByteArray content = bytesOf(record);
        const auto damage = [&content](qsizetype at) { if (at >= 0) content[at + 1] = 'j'; return at >= 0; };      // the key of a line that isn't the next item's
        if (what.startsWith("looked")) {                                    // a look has the entry of the file that went, also before the next one goes
            Status status;
            const auto page = journal->items(id, 0, 1, &status);
            QVERIFY(status.code == Code::Ok);
            QCOMPARE(page.size(), std::size_t(1));
            QVERIFY(page.front().outcome && page.front().outcome->message.contains("moved to the trash"));
        }
        if (what == "window" || what == "lookedWindow") {
            Status moved{Code::Busy, {}};
            std::thread([&] { moved = other->trashBackup(id, 2); }).join();
            QVERIFY(moved.code == Code::Ok);
            ++recorded;
            std::filesystem::last_write_time(native, time, error);
        } else if (what == "replaced") {
            QVERIFY(damage(content.indexOf("\"i\":3,")));
            QVERIFY(writeBytes(record + ".new", content));
            const auto made = assets::detail::nativePath(record + ".new");
            std::filesystem::last_write_time(made, time, error);
            QVERIFY(!error);
            std::filesystem::rename(made, native, error);
        } else if (what == "last") {
            QVERIFY(damage(content.lastIndexOf("\"i\":0,")));
            QVERIFY(rewrite(record, content));
        } else if (what == "other") {
            QFile file(record);
            QJsonObject entry;
            ItemOutcome outcome;
            std::optional<BackupState> held;
            const qsizetype at = content.lastIndexOf('\n', content.size() - 2) + 1;
            QVERIFY(file.open(QIODevice::ReadOnly) && journal::detail::readRecordAt(file, at, &entry) && journal::detail::readOutcome(entry, &outcome, &held));
            file.close();
            const QByteArray line = journal::detail::outcomeLine(outcome, held, entry.value("t").toInteger() - 1);
            QCOMPARE(line.size(), content.size() - at);
            QVERIFY(line != content.sliced(at));
            QVERIFY(rewrite(record, content.first(at) + line));
        } else if (what == "time") {
            QVERIFY(damage(content.indexOf("\"i\":3,")));
            QVERIFY(writeBytes(record, content));
            std::filesystem::last_write_time(native, time + std::chrono::seconds(4), error);
        } else if (what == "copy") {
            QVERIFY(QFile::remove(all.at(1).copy));
        } else if (what == "refused") {
            trash.refused << QFileInfo(all.at(2).held).fileName();
            QVERIFY(journal->trashBackup(id, 2).code == Code::Unwritable);
            QVERIFY(QFile::exists(all.at(2).held));
        } else if (what == "busy") {
            FileLock window(rig.journalDir() + "/op-" + journal::detail::hex(id.value) + ".lock");
            QVERIFY(window.acquire(0));
            QVERIFY(journal->trashBackup(id, 2).code == Code::Busy);
        } else if (what == "entry") {
            journal::detail::setHookForTesting([](Point point, const QString&) { return point == Point::Append; });
            const Status moved = journal->trashBackup(id, 2);
            journal::detail::setHookForTesting({});
            QVERIFY(moved.code == Code::Ok && !moved.detail.isEmpty());      // it went, and the journal doesn't say so
        } else if (what == "round") {
            round.reset();
            round.emplace();
        }
        QVERIFY(!error);

        int listings = 0;
        journal::detail::setHookForTesting([&](Point point, const QString&) { listings += point == Point::List; return false; });
        const Status status = (what == "service" ? other : journal)->trashBackup(id, 1);
        journal::detail::setHookForTesting({});
        QVERIFY2(status.code == (goes ? Code::Ok : Code::Corrupt), qPrintable(status.detail));
        QCOMPARE(QFile::exists(all.at(1).held), !goes);
        QCOMPARE(listings, lists);
        if (!goes) return;
        const auto after = OperationJournal::open(rig.journalDir(), nullptr, &trash)->list();      // with every entry
        QCOMPARE(after.size(), std::size_t(1));
        QVERIFY(!after.front().damaged);
        QCOMPARE(after.front().heldBackups, quint32(4 - recorded - 1));
    }
    // Twice as many files of one change take about twice the reading and writing, not four times. Counted, so that the speed of the machine doesn't matter.
    void theWorkGrowsWithTheFiles_data() {
        QTest::addColumn<int>("files"); QTest::addColumn<QString>("what");
        QTest::newRow("all go") << 200 << QString("go");
        QTest::newRow("the trash refuses all but one") << 200 << QString("refused");    // when it takes none at all, the rest isn't tried
        QTest::newRow("every second one stays") << 200 << QString("edited");
    }
    void theWorkGrowsWithTheFiles() {
        QFETCH(int, files); QFETCH(QString, what);
        struct Work { quint64 read{}, written{}, copies{}; } work[2];
        for (int turn = 0; turn < 2; ++turn) {
            const int count = files * (turn + 1);
            Rig rig;
            QCOMPARE(rig.unconfirmed(count, rig.photos()).size(), count);
            Report r(rig);
            r.service.check();
            QVERIFY(QTest::qWaitFor([&] { return !r.service.busy(); }, 120000));
            const QStringList marks = r.marks(rig.photos()), order = r.paths(rig.photos());
            QCOMPARE(marks.size(), count);
            QCOMPARE(order.size(), count);
            if (what == "refused") for (int i = 1; i < count; ++i) r.trash->refused << QFileInfo(order.at(i)).fileName();
            if (what == "edited") for (int i = 1; i < count; i += 2) QVERIFY(rewrite(order.at(i), bytesOf(order.at(i)).replace("earlier", "another")));
            std::atomic<quint64> copies{0};                                 // whose size a listing of the journal's folder asked for
            journal::detail::setHookForTesting([&](Point point, const QString&) { copies += point == Point::CopySize; return false; });
            QElapsedTimer time;
            time.start();
            const Transferred before = transferred();
            const QVariantMap result = r.answer(r.service.moveAllToTrash(marks), 240000);
            const Transferred now = transferred();
            const qint64 took = time.elapsed();
            journal::detail::setHookForTesting({});
            QVERIFY(before.known && now.known);
            QCOMPARE(result["moved"].toInt(), what == "go" ? count : what == "edited" ? count / 2 : 1);
            QCOMPARE(r.trash->asked.load(), what == "edited" ? count / 2 : count);
            work[turn] = {now.read - before.read, now.written - before.written, copies.load()};
            qInfo("%d files of one change: %lld ms, %llu bytes read, %llu written, %llu copies listed", count, static_cast<long long>(took),
                  static_cast<unsigned long long>(work[turn].read), static_cast<unsigned long long>(work[turn].written), static_cast<unsigned long long>(work[turn].copies));
        }
        QVERIFY(work[0].read > 0 && work[0].copies > 0);
        QVERIFY2(work[1].read * 10 <= work[0].read * 25, "read");
        QVERIFY2(work[1].copies * 10 <= work[0].copies * 25, "copies listed");
        if (what != "refused") QVERIFY2(work[1].written * 10 <= work[0].written * 25, "written");  // there one entry is all, whatever the number
        else QVERIFY2(work[1].written <= quint64(files) * 2 * 100, "written");
    }
    // Most changes have one file. Nothing reads a record again after its only file went, until all files have gone and the list is read anew.
    void aChangeOfOneFileIsNotReadAgain() {
        constexpr int kChanges = 100;
        Rig rig;
        for (int i = 0; i < kChanges; ++i) QCOMPARE(rig.unconfirmed(1, rig.photos()).size(), 1);
        Report r(rig);
        QVERIFY(r.check());
        const QStringList marks = r.marks(rig.photos());
        QCOMPARE(marks.size(), kChanges);

        QMutex mutex;                                                       // for everything up to `clock`
        QSet<QString> written;                                              // the records that have the entry of their file
        int whole = 0, parts = 0, again = 0;                                // openings to read. The one to write is always one for each file
        QMap<QString, qint64> spent;                                        // from one of these moments to the next one, whichever it is
        QString last;
        QElapsedTimer clock;
        const auto at = [&](const char* moment) {                           // with the mutex
            if (!last.isEmpty()) spent[last] += clock.nsecsElapsed();
            last = QLatin1String(moment);
            clock.start();
        };
        r.trash->before = [&](int) { const QMutexLocker lock(&mutex); at("the trash"); };
        r.trash->after = [&](int) { const QMutexLocker lock(&mutex); at("after the trash"); };
        journal::detail::setHookForTesting([&](Point point, const QString& path) {
            if (!path.endsWith(".gjl") || r.trash->asked.load() == kChanges) return false;      // after the last file everything is read again
            const QMutexLocker lock(&mutex);
            const bool reads = point == Point::Scan || point == Point::ReadPart;
            whole += point == Point::Scan;
            parts += point == Point::ReadPart;
            again += reads && written.contains(path);
            if (point == Point::Append) written.insert(path);
            if (reads) at("reading the record");
            else if (point == Point::Append) at("writing the entry");
            else if (point == Point::Sync) at("flushing and closing it");
            else if (point == Point::Look) at(written.contains(path) ? "looking at the record after its entry" : "looking at the record before");
            return false;
        });
        const auto noHook = qScopeGuard([] { journal::detail::setHookForTesting({}); });
        QElapsedTimer time;
        time.start();
        const Transferred before = transferred();
        const QVariantMap result = r.answer(r.service.moveAllToTrash(marks), 240000);
        const Transferred now = transferred();
        const qint64 took = time.elapsed();
        journal::detail::setHookForTesting({});
        QCOMPARE(result["moved"].toInt(), kChanges);
        QVERIFY(before.known && now.known);
        const QMutexLocker lock(&mutex);
        qInfo("%d changes of one file: %lld ms. For each file: its record read from the start %.2f times and in part %.2f times, %llu bytes read, %llu written", kChanges,
              static_cast<long long>(took), double(whole) / kChanges, double(parts) / kChanges,
              static_cast<unsigned long long>((now.read - before.read) / kChanges), static_cast<unsigned long long>((now.written - before.written) / kChanges));
        for (auto each = spent.cbegin(); each != spent.cend(); ++each) qInfo("  %s: %.2f ms for each file", qPrintable(each.key()), double(each.value()) / 1e6 / kChanges);
        QCOMPARE(written.size(), kChanges - 1);                             // the last one is written after its file went
        QVERIFY(whole >= kChanges);                                         // each one is read before its file goes
        QCOMPARE(again, 0);
    }
    // As many as an evening of culling can leave, in one change and in many. The times are for the handoff.
    void manyOfThem_data() {
        QTest::addColumn<int>("changes"); QTest::addColumn<int>("files");
        QTest::newRow("one change") << 1 << 500;
        QTest::newRow("many changes") << 250 << 1;
    }
    void manyOfThem() {
        QFETCH(int, changes); QFETCH(int, files);
        Rig rig;
        for (int i = 0; i < changes; ++i) QCOMPARE(rig.unconfirmed(files, rig.photos()).size(), files);
        Report r(rig);
        QElapsedTimer time;
        time.start();
        r.service.check();
        QVERIFY(QTest::qWaitFor([&] { return !r.service.busy(); }, 120000));
        const qint64 checked = time.restart();
        const QStringList marks = r.marks(rig.photos());
        QCOMPARE(marks.size(), changes * files);
        const quint64 id = r.service.moveAllToTrash(marks);
        QVERIFY(r.service.busy());                                          // the window goes on while the files are moved
        const QVariantMap result = r.answer(id, 120000);
        QCOMPARE(result["moved"].toInt(), changes * files);
        qInfo("check %lld ms, moving %d files %lld ms", static_cast<long long>(checked), changes * files, static_cast<long long>(time.elapsed()));
        QVERIFY(r.service.kept().isEmpty());
    }
};

namespace {
// A child: moves everything of a folder, and ends at once when the file with that number has gone.
int endAfter(const QStringList& args) {
    RestartReport service;
    const auto trash = std::make_shared<FakeTrash>(args.at(3));
    trash->after = [at = args.at(5).toInt()](int n) { if (n == at) std::_Exit(kEnded); };
    service.install(args.at(2), trash);
    service.refresh();
    if (!QTest::qWaitFor([&] { return !service.busy(); }, kWait)) return 3;
    QStringList marks;
    for (const QVariant& each : service.kept()) if (each.toMap()["folder"].toString() == QDir::toNativeSeparators(args.at(4))) marks << each.toMap()["mark"].toString();
    if (service.moveAllToTrash(marks) == 0) return 4;
    return QTest::qWaitFor([&] { return !service.busy(); }, kWait) ? 5 : 6;
}
}
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if (app.arguments().value(1) == "--end-after") return endAfter(app.arguments());
    KeptFilesClearTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "kept_files_clear_tests.moc"
