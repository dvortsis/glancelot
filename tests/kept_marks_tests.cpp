// MARKS-AT-FORCED-EXIT: the file with marks that weren't saved, what may still be written of them, and the culling controller over several
// starts, with the real sidecar service, journal and decoder. Everything happens in folders of a QTemporaryDir.
#include <QtTest>
#include <QCryptographicHash>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include "operation_journal_internal.hpp"   // first: it sets NOMINMAX before windows.h
#include "../src/core/read_target.hpp"
#include "../src/core/same_file.hpp"
#include "copy_safety_test_support.hpp"
#include "culling_controller.hpp"
#include "directory_scan.hpp"
#include "kept_marks.hpp"
#include "meta_roles_test_support.hpp"
#include "mutation_journal.hpp"
#include "sidecar_service.hpp"

using namespace glancelot;
using cstest::writeBytes;
using journal::OperationJournal;
using journal::detail::Point;
using kept_marks::Mark;
using kept_marks::Verdict;

namespace {
constexpr int kWait = 30000;
constexpr qint64 kThen = 1700000000000;

QByteArray contentOf(const QString& path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>"); }
QByteArray photoBytes() { return jpeg(QSize(9, 9), exifSegment(Exif{})); }
SeenFile seenNow(const QString& path) {
    std::error_code error;
    const auto target = detail::readTarget(directory_scan::nativePath(path), error);
    return target ? detail::seenOf(*target) : SeenFile{};
}
xmp::Edit stars(int count) { xmp::Edit edit; edit.stars = count; return edit; }
xmp::Edit flag(xmp::Flag flag) { xmp::Edit edit; edit.flag = flag; return edit; }
xmp::Edit label(const QString& text) { xmp::Edit edit; edit.label = text; return edit; }
Mark mark(const QString& photo, const xmp::Edit& edit, qint64 at = kThen) { return {photo, edit, at, {}, {}}; }
QStringList namesOf(const std::vector<Mark>& marks) { QStringList names; for (const Mark& one : marks) names << QFileInfo(one.photo).fileName(); return names; }
// The same head as encode() writes, for a body that it wouldn't write.
QByteArray sealed(const QByteArray& body, int version = 1) {
    return "glancelot-marks-to-save " + QByteArray::number(version) + ' ' + QCryptographicHash::hash(body, QCryptographicHash::Sha256).toHex() + '\n' + body;
}
QStringList keptFiles(const QString& folder) { return QDir(folder).entryList({"marks-to-save-*.json"}, QDir::Files, QDir::Name); }

// Photos in one folder, a journal and a settings folder beside it. start() and quit() are one run of the app.
struct Rig {
    QTemporaryDir temp;
    std::unique_ptr<SidecarService> service;
    std::unique_ptr<CullingController> culling;
    std::vector<std::filesystem::path> none;
    QStringList notices, photos;

    Rig() { QDir().mkpath(temp.filePath("photos")); QDir().mkpath(config()); qputenv("GLANCELOT_CONFIG_DIR", config().toUtf8()); }
    ~Rig() {
        culling.reset(); service.reset();
        install(false);
        journal::detail::setHookForTesting({});
        qunsetenv("GLANCELOT_CONFIG_DIR");
    }
    QString config() const { return temp.filePath("config"); }
    QString file(const QString& name) const { return temp.filePath("photos/" + name); }
    void make(int count) { for (int i = 0; i < count; ++i) { photos << file(QString("p%1.jpg").arg(i, 2, 10, QLatin1Char('0'))); QVERIFY(writeBytes(photos.last(), photoBytes())); } }
    void install(bool works) {
        if (!works) return mutation_journal::install(nullptr);
        mutation_journal::install(mutation_journal::adapt(OperationJournal::open(temp.filePath("journal"), nullptr), temp.filePath("journal")));
    }
    void start(int closeMs = 60000) {
        culling.reset(); service.reset();
        notices.clear();
        service = std::make_unique<SidecarService>(nullptr, sidecar::Options{QStringLiteral(GLANCELOT_DECODER_PATH), 60000, 60000, 0, 30000, closeMs});
        culling = std::make_unique<CullingController>(*service, CullingController::Viewer{
            [] { return QString(); }, [] { return QString(); }, [] { return true; }, [] {}, [this] { return temp.filePath("photos"); },
            [this]() -> const std::vector<std::filesystem::path>& { return none; }, [](const QString&) { return true; }});
        QObject::connect(culling.get(), &CullingController::notice, culling.get(), [this](const QString& text, bool) { notices << text; });
        culling->setPaceForTesting({2, 2, 2});
        culling->setSeen([] { return SeenFiles(seenNow); });
        QSignalSpy read(culling.get(), &CullingController::keptChanged);
        culling->keepIn(config());
        QVERIFY(read.wait(kWait));
    }
    void quit() {
        QVERIFY(QMetaObject::invokeMethod(QCoreApplication::instance(), "aboutToQuit", Qt::DirectConnection));
        culling.reset(); service.reset();
    }
    // What the next start would find.
    std::vector<Mark> kept() const {
        std::vector<Mark> all;
        for (const QString& name : keptFiles(config())) if (const auto found = kept_marks::decode(contentOf(config() + "/" + name))) all.insert(all.end(), found->marks.begin(), found->marks.end());
        return all;
    }
    int written(const QString& path) const {
        const auto marks = service->reader()({path}, {});
        return marks.size() == 1 && marks.front().known ? marks.front().rating().value_or(-100) : -200;
    }
    bool isQuiet() const { return !culling->saving() && culling->unsaved() == 0; }
};
}

class KeptMarksTests final : public QObject {
    Q_OBJECT
private slots:
    void init() { QTest::failOnWarning(QRegularExpression("QThread|QThreadPool|QObject::")); }

    void whatIsKeptComesBack() {
        QTemporaryDir temp;
        kept_marks::Found all;
        all.left = 7;
        Mark first = mark(temp.filePath("a/one.jpg"), stars(3));
        first.seen = {{~std::uint64_t(0), 1}, 2, 3, -4, 5, false, true, true};
        first.before = xmp::Marks{0, xmp::Flag::Reject, 4, xmp::Label::Custom, QString::fromUtf8("Grün \" \\")};
        Mark second = mark(temp.filePath("b/two %1.jpg"), flag(xmp::Flag::None), kThen + 1);
        second.edit.label = QString();
        all.marks = {first, second};
        const auto back = kept_marks::decode(kept_marks::encode(all));
        QVERIFY(back); QCOMPARE(back->marks.size(), std::size_t(2)); QCOMPARE(back->left, 7);
        const Mark& one = back->marks[0]; const Mark& two = back->marks[1];
        QCOMPARE(one.photo, first.photo); QCOMPARE(one.at, kThen); QVERIFY(one.seen == first.seen); QVERIFY(one.edit.stars == 3 && !one.edit.flag && !one.edit.label);
        QVERIFY(one.before); QCOMPARE(one.before->labelText, first.before->labelText); QCOMPARE(one.before->starsBeforeReject, 4); QVERIFY(one.before->flag == xmp::Flag::Reject);
        QCOMPARE(two.photo, second.photo); QVERIFY(!two.seen.known && !two.before); QVERIFY(two.edit.flag == xmp::Flag::None && two.edit.label && two.edit.label->isEmpty() && !two.edit.stars);
    }
    // What an earlier version wrote is still read, and written the same way (docs/RELEASING.md, "Files that a later version reads").
    void theFormatStays() {
#ifdef Q_OS_WIN
        const QByteArray folder = "C:/made-up/";
#else
        const QByteArray folder = "/made-up/";
#endif
        const QByteArray bytes = sealed("{\"folders\":[\"" + folder + "\"],\"left\":2,\"marks\":[{\"at\":1700000000000,\"before\":[3,0,1,\"Red\"],"
                                        "\"file\":[\"18446744073709551615\",\"2\",\"3\",\"4\",\"-5\",\"6\",true],\"flag\":2,\"folder\":0,\"label\":\"Blue\",\"name\":\"a.jpg\",\"stars\":5}]}");
        const auto found = kept_marks::decode(bytes);
        QVERIFY(found); QCOMPARE(found->left, 2); QCOMPARE(found->marks.size(), std::size_t(1));
        const Mark& one = found->marks[0];
        QCOMPARE(one.photo, QString::fromUtf8(folder + "a.jpg")); QCOMPARE(one.at, kThen);
        QVERIFY(one.edit.stars == 5 && one.edit.flag == xmp::Flag::Reject && one.edit.label == QString("Blue"));
        QVERIFY(one.before && one.before->stars == 3 && one.before->flag == xmp::Flag::Pick && one.before->labelText == "Red");
        QVERIFY((one.seen == SeenFile{{~std::uint64_t(0), 2}, 3, 4, -5, 6, false, true, true}));
        QCOMPARE(kept_marks::encode(*found), bytes);
    }
    void whatIsDamagedIsNotUsed_data() {
        QTest::addColumn<QByteArray>("bytes"); QTest::addColumn<bool>("good");
        const QString folder = QDir::tempPath() + "/";
        const auto body = [&](const QString& in, const QString& name, const QByteArray& rest = "\"stars\":3") {
            return "{\"folders\":[" + QJsonDocument(QJsonArray{in}).toJson(QJsonDocument::Compact).chopped(1).mid(1) + "],\"left\":0,\"marks\":[{\"at\":1,\"folder\":0,\"name\":"
                + QJsonDocument(QJsonArray{name}).toJson(QJsonDocument::Compact).chopped(1).mid(1) + "," + rest + "}]}";
        };
        const QByteArray fine = sealed(body(folder, "a.jpg"));
        QTest::newRow("as it was written") << fine << true;
        QTest::newRow("nothing") << QByteArray() << false;
        QTest::newRow("cut off") << fine.chopped(1) << false;
        QTest::newRow("another byte") << QByteArray(fine).replace("a.jpg", "b.jpg") << false;
        QTest::newRow("no version") << QByteArray(fine).replace("save 1 ", "save x ") << false;
        QTest::newRow("no full path") << sealed(body("photos/", "a.jpg")) << false;
        QTest::newRow("a way out of the folder") << sealed(body(folder + "x/../", "a.jpg")) << false;
        QTest::newRow("a folder in the name") << sealed(body(folder, "../a.jpg")) << false;
        QTest::newRow("a zero in the name") << sealed(body(folder, QString("a") + QChar(0) + ".jpg")) << false;
        QTest::newRow("a sidecar") << sealed(body(folder, "a.XMP")) << false;
#ifdef Q_OS_WIN
        QTest::newRow("a name that reaches its neighbour") << sealed(body(folder, "a.jpg.")) << false;
#endif
        QTest::newRow("six stars") << sealed(body(folder, "a.jpg", "\"stars\":6")) << false;
        QTest::newRow("half a star") << sealed(body(folder, "a.jpg", "\"stars\":0.5")) << false;
        QTest::newRow("no such flag") << sealed(body(folder, "a.jpg", "\"flag\":3")) << false;
        QTest::newRow("a label that is no text") << sealed(body(folder, "a.jpg", "\"label\":3")) << false;
        QTest::newRow("no mark at all") << sealed(body(folder, "a.jpg", "\"more\":3")) << false;
        QTest::newRow("numbers of the file that are none") << sealed(body(folder, "a.jpg", "\"stars\":3,\"file\":[\"1\",\"x\",\"1\",\"1\",\"1\",\"1\",false]")) << false;
    }
    void whatIsDamagedIsNotUsed() {
        QFETCH(QByteArray, bytes); QFETCH(bool, good);
        bool newer = true;
        QCOMPARE(kept_marks::decode(bytes, &newer).has_value(), good);
        QVERIFY(!newer);
    }
    // It is set aside under another name, as it was, and the marks of the other file are offered. What a later version wrote stays.
    void aDamagedFileIsSetAside() {
        QTemporaryDir temp;
        const QString folder = temp.filePath("config");
        QVERIFY(QDir().mkpath(folder));
        const QByteArray later = sealed("{\"new\":1}", 2);
        QVERIFY(writeBytes(folder + "/marks-to-save-1.json", "nonsense") && writeBytes(folder + "/marks-to-save-2.json", later));
        kept_marks::Store store(folder);
        const auto found = store.load();
        QVERIFY(found.marks.empty()); QCOMPARE(found.damaged, QStringList({"marks-to-save-1-damaged-1"}));
        QCOMPARE(contentOf(folder + "/marks-to-save-1-damaged-1"), QByteArray("nonsense"));
        QVERIFY(store.save(nullptr, {mark(temp.filePath("a.jpg"), stars(1))}));
        QVERIFY(writeBytes(folder + "/marks-to-save-3.json", "more nonsense"));
        QCOMPARE(keptFiles(folder), QStringList({"marks-to-save-1.json", "marks-to-save-2.json", "marks-to-save-3.json"}));
        QCOMPARE(contentOf(folder + "/marks-to-save-2.json"), later);
        kept_marks::Store other(folder);
        QCOMPARE(other.load().damaged, QStringList({"marks-to-save-3-damaged-1"}));
    }
    // Two windows at once have a file each. Of two starts after that, one gets all of them, and it is one file again.
    void windowsDontShareAFile() {
        QTemporaryDir temp;
        const QString folder = temp.filePath("config"), a = temp.filePath("a.jpg"), b = temp.filePath("b.jpg");
        auto first = std::make_unique<kept_marks::Store>(folder), second = std::make_unique<kept_marks::Store>(folder);
        QVERIFY(second->load().marks.empty());
        QVERIFY(first->save(nullptr, {mark(b, stars(2), kThen + 5)})); QVERIFY(second->save(nullptr, {mark(a, stars(1))}));
        QCOMPARE(keptFiles(folder), QStringList({"marks-to-save-1.json", "marks-to-save-2.json"}));
        kept_marks::Store meanwhile(folder);
        QVERIFY(meanwhile.load().marks.empty());                        // both windows are still there
        first.reset(); second.reset();
        kept_marks::Store third(folder), fourth(folder);
        auto found = third.load();
        QCOMPARE(namesOf(found.marks), QStringList({"a.jpg", "b.jpg"})); // the older one first
        QCOMPARE(keptFiles(folder), QStringList({"marks-to-save-1.json"}));
        QVERIFY(fourth.load().marks.empty());
        // Another mark, and nobody has answered yet. Then the answer is there, and the file goes.
        QVERIFY(third.save(nullptr, {mark(temp.filePath("c.jpg"), stars(3), kThen + 9)}));
        const auto kept = kept_marks::decode(contentOf(folder + "/marks-to-save-1.json"));
        QVERIFY(kept); QCOMPARE(namesOf(kept->marks), QStringList({"a.jpg", "b.jpg", "c.jpg"}));
        found.marks.clear();
        QVERIFY(third.save(&found, {})); QCOMPARE(keptFiles(folder), QStringList());
    }
    void theNewestHaveRoom() {
        QTemporaryDir temp;
        std::vector<Mark> many;
        for (std::size_t i = 0; i < kept_marks::kMost + 5; ++i) many.push_back(mark(temp.filePath(QString("p%1.jpg").arg(i)), stars(1)));
        kept_marks::Store store(temp.filePath("config"));
        QVERIFY(store.save(nullptr, many));
        const auto kept = kept_marks::decode(contentOf(temp.filePath("config/marks-to-save-1.json")));
        QVERIFY(kept); QCOMPARE(kept->marks.size(), kept_marks::kMost); QCOMPARE(kept->left, 5); QCOMPARE(QFileInfo(kept->marks[0].photo).fileName(), QString("p5.jpg"));
    }

    // ---- what may still be written
    void whatMayStillBeWritten_data() {
        QTest::addColumn<QString>("what"); QTest::addColumn<QString>("now"); QTest::addColumn<QString>("result");
        // Before: two stars. Then the keys 3, 4 and the red label. `now`: what the sidecar says at the next start.
        QTest::newRow("nothing has happened") << "" << "2" << "write stars3, write stars4, write Red";
        QTest::newRow("it ended after the first") << "" << "3" << "write stars3, write stars4, write Red";
        QTest::newRow("only the label is missing") << "" << "4" << "saved, saved, write Red";
        QTest::newRow("all is there") << "" << "4 Red" << "saved, saved, saved";
        QTest::newRow("other stars since") << "" << "5" << "overruled, overruled, write Red";
        QTest::newRow("another label since") << "" << "2 Blue" << "write stars3, write stars4, overruled";
        QTest::newRow("rejected since") << "" << "x2" << "overruled, overruled, write Red";
        QTest::newRow("the sidecar is gone") << "" << "none" << "overruled, overruled, write Red";
        QTest::newRow("never read, and no sidecar") << "unknown before" << "none" << "write stars3, write stars4, write Red";
        QTest::newRow("never read, and written since") << "unknown before" << "2" << "overruled, overruled, overruled";
        QTest::newRow("never read, and older") << "unknown before, old sidecar" << "2" << "write stars3, write stars4, write Red";
        QTest::newRow("another photo") << "replaced" << "2" << "another, another, another";
        QTest::newRow("nobody knows which photo it was") << "never seen" << "2" << "another, another, another";
        QTest::newRow("the photo is gone") << "gone" << "2" << "gone, gone, gone";
        QTest::newRow("the folder is gone") << "folder gone" << "2" << "later, later, later";
        QTest::newRow("the sidecar can't be read") << "" << "unreadable" << "later, later, later";
    }
    void whatMayStillBeWritten() {
        QFETCH(QString, what); QFETCH(QString, now); QFETCH(QString, result);
        QTemporaryDir temp;
        const QString folder = temp.filePath("photos"), photo = folder + "/a.jpg", sidecar = folder + "/a.jpg.xmp";
        QVERIFY(QDir().mkpath(folder) && writeBytes(photo, photoBytes()) && writeBytes(sidecar, "x"));
        std::vector<Mark> marks{mark(photo, stars(3)), mark(photo, stars(4)), mark(photo, label("Red"))};
        for (Mark& one : marks) {
            if (what != "never seen") one.seen = seenNow(photo);
            if (!what.contains("unknown before")) { one.before = xmp::Marks{}; one.before->stars = 2; }
            if (what.contains("old sidecar")) one.at = QDateTime::currentMSecsSinceEpoch() + 3600000;
        }
        if (what == "replaced") QVERIFY(writeBytes(folder + "/new.jpg", photoBytes() + "another") && QFile::remove(photo) && QFile::rename(folder + "/new.jpg", photo));
        if (what == "gone") QVERIFY(QFile::remove(photo));
        if (what == "folder gone") QVERIFY(QDir(temp.path()).rename("photos", "elsewhere"));
        sidecar::PhotoMarks said{photo};
        said.known = now != "unreadable";
        if (now != "none" && said.known) {
            said.sidecars = {sidecar}; said.hasStars = true;
            if (now.startsWith('x')) { said.hasFlag = true; said.marks.flag = xmp::Flag::Reject; said.marks.starsBeforeReject = 2; }
            else said.marks.stars = now.left(1).toInt();
            if (now.contains(' ')) { said.hasLabel = true; said.marks.labelText = now.section(' ', 1); said.marks.label = said.marks.labelText == "Red" ? xmp::Label::Red : xmp::Label::Blue; }
        }
        const auto answer = kept_marks::check(marks, [&](const QStringList& asked, std::stop_token) { return std::vector<sidecar::PhotoMarks>(std::size_t(asked.size()), said); },
                                              [](const QString& path) { return path.section('.', 0, 0); }, {});
        QStringList is;
        for (const auto& one : answer.marks) {
            const char* const words[] = {"write", "saved", "overruled", "another", "gone", "later"};
            const auto& edit = one.mark.edit;
            is << words[int(one.verdict)] + (one.verdict != Verdict::Write ? QString() : edit.stars ? QString(" stars%1").arg(*edit.stars) : " " + edit.label.value_or("?"));
            QCOMPARE(one.partly, one.verdict == Verdict::Overruled);
        }
        QCOMPARE(is.join(", "), result);
    }
    // A RAW file and its JPEG have one sidecar. What the other one's key made of it is no change by somebody else.
    void theOtherHalfIsNoStranger() {
        QTemporaryDir temp;
        const QString jpg = temp.filePath("IMG.jpg"), raw = temp.filePath("IMG.CR2"), sidecar = temp.filePath("IMG.xmp");
        QVERIFY(writeBytes(jpg, photoBytes()) && writeBytes(raw, tiffBlock({})) && writeBytes(sidecar, "x"));
        std::vector<Mark> marks{mark(jpg, stars(2)), mark(raw, stars(4)), mark(jpg, label("Green"))};
        for (Mark& one : marks) { one.seen = seenNow(one.photo); one.before = xmp::Marks{}; }
        sidecar::PhotoMarks said;
        said.known = said.hasStars = true; said.sidecars = {sidecar};
        const auto ask = [&](int count) {
            said.marks.stars = count;
            return kept_marks::check(marks, [&](const QStringList& asked, std::stop_token) { return std::vector<sidecar::PhotoMarks>(std::size_t(asked.size()), said); },
                                     [](const QString& path) { return path.section('.', 0, -2); }, {}).marks;
        };
        for (const int count : {0, 2}) for (const auto& one : ask(count)) QVERIFY(one.verdict == Verdict::Write);
        const auto done = ask(4);
        QVERIFY(done[0].verdict == Verdict::Saved && done[1].verdict == Verdict::Saved && done[2].verdict == Verdict::Write);
        QVERIFY(ask(5)[1].verdict == Verdict::Overruled);
    }

    // ---- the controller, from one start to the next
    void theNextStartSavesThem_data() {
        QTest::addColumn<bool>("slow");
        QTest::newRow("nothing could be recorded") << false; QTest::newRow("there wasn't time for all") << true;
    }
    void theNextStartSavesThem() {
        QFETCH(bool, slow);
        QSemaphore gate{0};                                              // outlives the writes
        Rig rig;
        rig.make(12); if (QTest::currentTestFailed()) return;
        rig.install(slow);
        if (slow) journal::detail::setHookForTesting([&gate](Point point, const QString&) { if (point == Point::IntentsDurable) gate.tryAcquire(1, 1000); return false; }); // longer than the wait, and shorter than its end
        rig.start(slow ? 300 : 60000); if (QTest::currentTestFailed()) return;
        QVERIFY(!rig.culling->keptOffered());
        QCOMPARE(rig.culling->mark("rate-3", rig.photos), 1);
        QCOMPARE(rig.culling->mark("label-red", {rig.photos[11]}), 1);
        rig.quit(); if (QTest::currentTestFailed()) return;
        journal::detail::setHookForTesting({});
        const auto kept = rig.kept();
        QVERIFY2(kept.size() >= 6, qPrintable(namesOf(kept).join(' ')));
        for (const Mark& one : kept) QVERIFY(one.seen.known);
        rig.install(true);
        rig.start(); if (QTest::currentTestFailed()) return;
        for (const QString& photo : std::as_const(rig.photos))           // each of them is saved or kept
            QVERIFY2(rig.written(photo) == 3 || std::any_of(kept.begin(), kept.end(), [&](const Mark& one) { return one.photo == photo && one.edit.stars == 3; }), qPrintable(photo));
        QVERIFY(rig.culling->keptOffered());
        QVERIFY2(rig.culling->keptText().contains(QString::fromUtf8("photos in “photos” weren't saved when Glancelot closed.")), qPrintable(rig.culling->keptText()));
        rig.culling->saveKept();
        QTRY_VERIFY_WITH_TIMEOUT(!rig.notices.isEmpty() && rig.isQuiet() && keptFiles(rig.config()).isEmpty(), kWait);
        QVERIFY(!rig.culling->keptOffered()); QCOMPARE(rig.notices.size(), 1); QVERIFY2(rig.notices[0].endsWith("are being saved."), qPrintable(rig.notices[0]));
        for (const QString& photo : std::as_const(rig.photos)) { QCOMPARE(rig.written(photo), 3); QCOMPARE(contentOf(photo), photoBytes()); }
        QCOMPARE(rig.culling->marksOf(rig.photos[11]).value("labelId").toString(), QString("red"));
    }
    // The file is complete before the last writes begin, and gone when they have worked. If the system ends the app in between, what the
    // next start finds is saved already, or a later mark counts.
    void theFileComesBeforeTheWrites() {
        Rig rig;
        rig.make(5); if (QTest::currentTestFailed()) return;
        rig.install(true); rig.start(); if (QTest::currentTestFailed()) return;
        QSemaphore gate{0};
        std::mutex mutex;
        QByteArray early;
        journal::detail::setHookForTesting([&, path = rig.config() + "/marks-to-save-1.json"](Point point, const QString&) {
            if (point != Point::IntentsDurable) return false;
            for (const QDeadlineTimer limit(kWait); !QFileInfo::exists(path) && !limit.hasExpired();) gate.tryAcquire(1, 10);
            const std::lock_guard lock(mutex);
            if (early.isEmpty()) early = contentOf(path);
            return false;
        });
        QCOMPARE(rig.culling->mark("rate-4", rig.photos), 1);
        rig.quit(); if (QTest::currentTestFailed()) return;
        journal::detail::setHookForTesting({});
        QVERIFY(rig.kept().empty()); QCOMPARE(keptFiles(rig.config()), QStringList());
        const auto all = kept_marks::decode(early);
        QVERIFY(all); QCOMPARE(namesOf(all->marks), QStringList({"p00.jpg", "p01.jpg", "p02.jpg", "p03.jpg", "p04.jpg"}));
        QVERIFY(writeBytes(rig.config() + "/marks-to-save-1.json", early)); // as if it had ended there
        rig.start(); if (QTest::currentTestFailed()) return;
        QVERIFY(rig.culling->keptOffered());
        QCOMPARE(rig.culling->mark("rate-1", {rig.photos[1]}), 1);
        QTRY_VERIFY_WITH_TIMEOUT(rig.isQuiet(), kWait);
        QSignalSpy finished(rig.service.get(), &SidecarService::finished);
        rig.culling->saveKept();
        QTRY_COMPARE_WITH_TIMEOUT(rig.notices.size(), 1, kWait);
        QCOMPARE(rig.notices[0], QString("The sidecar file of p01.jpg has been changed since, so the photo keeps the marks that it has now."));
        QTRY_VERIFY_WITH_TIMEOUT(keptFiles(rig.config()).isEmpty(), kWait);
        QVERIFY(!rig.culling->keptOffered() && rig.isQuiet()); QCOMPARE(finished.size(), 0);
        for (int i = 0; i < 5; ++i) QCOMPARE(rig.written(rig.photos[i]), i == 1 ? 1 : 4);
    }
    // Nobody has answered yet, and this run can't save its marks either: both stay. Discarding them is for good.
    void anOpenOfferIsKept() {
        Rig rig;                                                         // without a journal
        rig.make(3); if (QTest::currentTestFailed()) return;
        rig.start(); if (QTest::currentTestFailed()) return;
        QCOMPARE(rig.culling->mark("rate-2", {rig.photos[0]}), 1);
        rig.quit(); if (QTest::currentTestFailed()) return;
        QCOMPARE(namesOf(rig.kept()), QStringList({"p00.jpg"}));
        rig.start(); if (QTest::currentTestFailed()) return;
        QCOMPARE(rig.culling->keptText(), QString::fromUtf8("The mark for p00.jpg in “photos” wasn't saved when Glancelot closed."));
        QCOMPARE(rig.culling->mark("rate-5", {rig.photos[1]}), 1);
        rig.quit(); if (QTest::currentTestFailed()) return;
        QCOMPARE(namesOf(rig.kept()), QStringList({"p00.jpg", "p01.jpg"}));
        rig.start(); if (QTest::currentTestFailed()) return;             // and a run that does nothing changes nothing
        rig.quit(); if (QTest::currentTestFailed()) return;
        QCOMPARE(namesOf(rig.kept()), QStringList({"p00.jpg", "p01.jpg"}));
        rig.start(); if (QTest::currentTestFailed()) return;
        rig.culling->discardKept();
        QVERIFY(!rig.culling->keptOffered());
        QTRY_COMPARE_WITH_TIMEOUT(keptFiles(rig.config()), QStringList(), kWait);
        rig.start(); if (QTest::currentTestFailed()) return;
        QVERIFY(!rig.culling->keptOffered());
    }
    // One photo is gone. The others are saved, and its mark is still there for the next start.
    void whatCantBeSavedStaysKept() {
        Rig rig;
        rig.make(3); if (QTest::currentTestFailed()) return;
        rig.start(); if (QTest::currentTestFailed()) return;
        QCOMPARE(rig.culling->mark("flag-pick", rig.photos), 1);
        rig.quit(); if (QTest::currentTestFailed()) return;
        QVERIFY(QFile::remove(rig.photos[1]));
        rig.install(true); rig.start(); if (QTest::currentTestFailed()) return;
        rig.culling->saveKept();
        QTRY_VERIFY_WITH_TIMEOUT(!rig.notices.isEmpty() && rig.isQuiet(), kWait);
        QCOMPARE(rig.notices, QStringList({"p01.jpg isn't in its folder any more. Glancelot keeps the marks that it couldn't save and asks again at the next start."}));
        for (const int i : {0, 2}) QVERIFY(rig.culling->marksOf(rig.photos[i]).value("picked").toBool());
        QVERIFY(rig.culling->keptOffered());
        QTRY_COMPARE_WITH_TIMEOUT(namesOf(rig.kept()), QStringList({"p01.jpg"}), kWait);
    }
};

QTEST_MAIN(KeptMarksTests)
#include "kept_marks_tests.moc"
