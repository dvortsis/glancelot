// MARKS-AT-FORCED-EXIT: the file with marks that weren't saved, what may still be written of them, and the culling controller over several
// starts, with the real sidecar service, journal and decoder. Everything happens in folders of a QTemporaryDir.
#include <QtTest>
#include <QCryptographicHash>
#include <QScopeGuard>
#include <QSemaphore>
#include <QTemporaryDir>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include "operation_journal_internal.hpp"   // first: it sets NOMINMAX before windows.h
#include "../src/core/read_target.hpp"
#include "../src/core/same_file.hpp"
#include "copy_safety.hpp"
#include "copy_safety_test_support.hpp"
#include "culling_controller.hpp"
#include "directory_scan.hpp"
#include "kept_marks.hpp"
#include "main_thread_warnings.hpp"
#include "meta_roles_test_support.hpp"
#include "mutation_journal.hpp"
#include "sidecar_service.hpp"

using namespace glancelot;
using cstest::writeBytes;
using journal::OperationJournal;
using journal::detail::Point;
using kept_marks::Before;
using kept_marks::Mark;
using kept_marks::Verdict;

namespace {
constexpr int kWait = 30000;
constexpr qint64 kThen = 1700000000000;

QByteArray contentOf(const QString& path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>"); }
QByteArray photoBytes() { return jpeg(QSize(9, 9), exifSegment(Exif{})); }
QByteArray photoWith(int rating) { Exif exif; exif.rating = rating; return jpeg(QSize(9, 9), exifSegment(exif)); } // always the same size
// As a program does that writes into the photo itself. `timeStays`: it sets the time back to what it was.
bool rewrite(const QString& photo, const QByteArray& bytes, bool timeStays) {
    const std::filesystem::path path = directory_scan::nativePath(photo);
    std::error_code error;
    const auto was = std::filesystem::last_write_time(path, error);
    if (error || !writeBytes(photo, bytes)) return false;
    std::filesystem::last_write_time(path, timeStays ? was : was + std::chrono::minutes(1), error);
    return !error;
}
SeenFile seenNow(const QString& path) {
    std::error_code error;
    const auto target = detail::readTarget(directory_scan::nativePath(path), error);
    return target ? detail::seenOf(*target) : SeenFile{};
}
SeenFile seenInListing(const QString& path) { // a row that is known only from the listing of its folder
    const SeenFile now = seenNow(path);
    SeenFile row;
    row.modified = now.modified; row.bytes = now.bytes; row.known = now.known;
    return row;
}
std::optional<int> nothingInside(const QString&, std::stop_token) { return kept_marks::kNoRating; }
qint64 neverLate() { return -1; }
xmp::Edit stars(int count) { xmp::Edit edit; edit.stars = count; return edit; }
xmp::Edit flag(xmp::Flag flag) { xmp::Edit edit; edit.flag = flag; return edit; }
xmp::Edit label(const QString& text) { xmp::Edit edit; edit.label = text; return edit; }
Mark mark(const QString& photo, const xmp::Edit& edit, qint64 at = kThen) { return {photo, edit, at, {}, {}}; }
QStringList namesOf(const std::vector<Mark>& marks) { QStringList names; for (const Mark& one : marks) names << QFileInfo(one.photo).fileName(); return names; }
// The same head as encode() writes, for a body that it wouldn't write.
QByteArray sealed(const QByteArray& body, int version = 1) {
    return "glancelot-marks-to-save " + QByteArray::number(version) + ' ' + QCryptographicHash::hash(body, QCryptographicHash::Sha256).toHex() + '\n' + body;
}
// What another program writes: a rating, and a label if there is one.
QByteArray sidecarOf(int stars, const QByteArray& label = {}) {
    return "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\"><rdf:Description rdf:about=\"\" "
           "xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\" xmp:Rating=\"" + QByteArray::number(stars) + "\"" + (label.isEmpty() ? QByteArray() : " xmp:Label=\"" + label + "\"") + "/></rdf:RDF></x:xmpmeta>\n";
}
QString wordsOf(const xmp::Edit& edit) {
    QStringList words;
    if (edit.stars) words << QString("stars %1").arg(*edit.stars);
    if (edit.flag) words << QString("flag %1").arg(int(*edit.flag));
    if (edit.label) words << "label " + *edit.label;
    return words.join(" and ");
}
QStringList wordsOf(const std::vector<Mark>& marks) { QStringList all; for (const Mark& one : marks) all << QFileInfo(one.photo).fileName() + ": " + wordsOf(one.edit); return all; }
const QString kChecking = QString::fromUtf8("Checking the photos…");
QStringList keptFiles(const QString& folder) { return QDir(folder).entryList({"marks-to-save-*.json"}, QDir::Files, QDir::Name); }

// Photos in one folder, a journal and a settings folder beside it. start() and quit() are one run of the app.
struct Rig {
    QTemporaryDir temp;
    std::unique_ptr<SidecarService> service;
    std::unique_ptr<CullingController> culling;
    std::vector<std::filesystem::path> none;
    QStringList notices, photos;
    bool checkingShown{};                       // such a notice came. A slow machine can show it in any test
    QString shown;                              // the photo on the canvas
    std::function<void()> beforeRead;           // on the service's reading thread; set before start()
    std::function<void()> atOnce;               // what the person does before the kept marks have been read
    std::function<SeenFile(const QString&)> seenBy = seenNow; // what the window knows of a photo's file

    Rig() { QDir().mkpath(temp.filePath("photos")); QDir().mkpath(config()); qputenv("GLANCELOT_CONFIG_DIR", config().toUtf8()); }
    ~Rig() {
        culling.reset(); service.reset();
        install(false);
        journal::detail::setHookForTesting({});
        copy_safety::setFaultHookForTesting({});
        qunsetenv("GLANCELOT_CONFIG_DIR");
    }
    QString config() const { return temp.filePath("config"); }
    QString file(const QString& name) const { return temp.filePath("photos/" + name); }
    void make(int count) { for (int i = 0; i < count; ++i) { photos << file(QString("p%1.jpg").arg(i, 2, 10, QLatin1Char('0'))); QVERIFY(writeBytes(photos.last(), photoBytes())); } }
    void install(bool works) {
        mutation_journal::install(nullptr);
        if (works) mutation_journal::install(mutation_journal::adapt(OperationJournal::open(temp.filePath("journal"), nullptr), temp.filePath("journal")));
    }
    void openWindow(std::unique_ptr<SidecarService>& service, std::unique_ptr<CullingController>& culling, int closeMs = 60000) {
        sidecar::Options options{QStringLiteral(GLANCELOT_DECODER_PATH), 60000, 60000, 0, 30000, closeMs};
        options.beforeReadForTesting = beforeRead;
        service = std::make_unique<SidecarService>(nullptr, options);
        culling = std::make_unique<CullingController>(*service, CullingController::Viewer{
            [this] { return shown; }, [this] { return shown; }, [] { return true; }, [] {}, [this] { return temp.filePath("photos"); },
            [this]() -> const std::vector<std::filesystem::path>& { return none; }, [](const QString&) { return true; }});
        culling->setPaceForTesting({2, 2, 2});
        culling->setSeen([this] { return SeenFiles(seenBy); });
    }
    void start(int closeMs = 60000) {
        culling.reset(); service.reset();
        notices.clear(); checkingShown = false; shown.clear();
        openWindow(service, culling, closeMs);
        QObject::connect(culling.get(), &CullingController::notice, culling.get(), [this](const QString& text, bool) { if (text == kChecking) checkingShown = true; else notices << text; });
        QSignalSpy read(culling.get(), &CullingController::keptChanged);
        culling->keepIn(config());
        if (atOnce) atOnce();
        QVERIFY(read.wait(kWait));
    }
    // The photo comes onto the canvas, and its sidecars have been read.
    void look(const QString& photo) {
        shown = photo;
        culling->follow();
        QTRY_VERIFY_WITH_TIMEOUT(culling->marksOf(photo).value("noneInSidecars").toBool() || !culling->marksOf(photo).value("onlyInside").toBool(), kWait);
    }
    // One run that keeps this mark, because nothing can be recorded. The person has seen the photo's marks.
    void keepOne(const QString& command, const QString& photo) {
        install(false); start(); if (QTest::currentTestFailed()) return;
        look(photo); if (QTest::currentTestFailed()) return;
        QCOMPARE(culling->mark(command, {photo}), 1);
        quit();
    }
    void saveAndWait() {
        culling->saveKept();
        QTRY_VERIFY_WITH_TIMEOUT(!notices.isEmpty() && isQuiet(), kWait);
    }
    // All of its marks, as "4 none red".
    QString says(const QString& photo) const {
        const auto all = service->reader()({photo}, {});
        if (all.size() != 1 || !all.front().known) return "unknown";
        const xmp::Marks& marks = all.front().marks;
        const QString flags[] = {"none", "pick", "reject"};
        return QString("%1 %2 %3").arg(std::max(marks.stars, marks.starsBeforeReject)).arg(flags[int(marks.flag)], marks.labelText.isEmpty() ? QString("-") : marks.labelText.toLower());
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
    void init() { failOnMainThreadWarning(QRegularExpression("QThread|QThreadPool|QObject::")); }

    void whatIsKeptComesBack() {
        QTemporaryDir temp;
        kept_marks::Found all;
        all.left = 7;
        Mark first = mark(temp.filePath("a/one.jpg"), stars(3));
        first.seen = {{~std::uint64_t(0), 1}, 2, 3, -4, 5, false, true, true};
        first.before = Before{4, xmp::Flag::Reject, QString::fromUtf8("Grün \" \\"), -1};
        first.clock = kThen - 5000;
        Mark second = mark(temp.filePath("b/two %1.jpg"), flag(xmp::Flag::None), kThen + 1);
        second.edit.label = QString();
        second.before.label = QString();                                 // known, and there was none. Nobody knew the others
        second.before.inside = kept_marks::kNoRating;
        all.marks = {first, second};
        const auto back = kept_marks::decode(kept_marks::encode(all));
        QVERIFY(back); QCOMPARE(back->marks.size(), std::size_t(2)); QCOMPARE(back->left, 7);
        const Mark& one = back->marks[0]; const Mark& two = back->marks[1];
        QCOMPARE(one.photo, first.photo); QCOMPARE(one.at, kThen); QVERIFY(one.seen == first.seen); QVERIFY(one.edit.stars == 3 && !one.edit.flag && !one.edit.label);
        QVERIFY(one.before == first.before); QCOMPARE(one.clock, kThen - 5000); QCOMPARE(two.clock, qint64(0)); QVERIFY(two.before == second.before);
        QCOMPARE(two.photo, second.photo); QVERIFY(!two.seen.known && two.before.label && two.before.label->isEmpty() && !two.before.stars && !two.before.flag); QVERIFY(two.edit.flag == xmp::Flag::None && two.edit.label && two.edit.label->isEmpty() && !two.edit.stars);
    }
    // What an earlier version wrote is still read, and written the same way (docs/RELEASING.md, "Files that a later version reads").
    void theFormatStays() {
#ifdef Q_OS_WIN
        const QByteArray folder = "C:/made-up/";
#else
        const QByteArray folder = "/made-up/";
#endif
        const QByteArray bytes = sealed("{\"folders\":[\"" + folder + "\"],\"left\":2,\"marks\":[{\"at\":1700000000000,\"before\":{\"flag\":1,\"inside\":7,\"label\":\"Red\",\"stars\":3},"
                                        "\"clock\":1699990000000,\"file\":[\"18446744073709551615\",\"2\",\"3\",\"4\",\"-5\",\"6\",true],\"flag\":2,\"folder\":0,\"label\":\"Blue\",\"name\":\"a.jpg\",\"stars\":5}]}");
        const auto found = kept_marks::decode(bytes);
        QVERIFY(found); QCOMPARE(found->left, 2); QCOMPARE(found->marks.size(), std::size_t(1));
        const Mark& one = found->marks[0];
        QCOMPARE(one.photo, QString::fromUtf8(folder + "a.jpg")); QCOMPARE(one.at, kThen);
        QVERIFY(one.edit.stars == 5 && one.edit.flag == xmp::Flag::Reject && one.edit.label == QString("Blue"));
        QVERIFY((one.before == Before{3, xmp::Flag::Pick, QString("Red"), 5})); QCOMPARE(one.clock, qint64(1699990000000));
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
        const auto with = [&](const QByteArray& number, const QByteArray& other) { return sealed(QByteArray(body(folder, "a.jpg")).replace(number, other)); };
        QTest::newRow("the last time") << with("\"at\":1", "\"at\":253402300799999") << true;
        QTest::newRow("a later time") << with("\"at\":1", "\"at\":253402300800000") << false;
        QTest::newRow("a time before 1970") << with("\"at\":1", "\"at\":-1") << false;
        QTest::newRow("half a millisecond") << with("\"at\":1", "\"at\":1.5") << false;
        QTest::newRow("a number that no time has") << with("\"at\":1", "\"at\":1e300") << false;
        QTest::newRow("no time") << with("\"at\":1,", "") << false;
        QTest::newRow("fewer than none had no room") << with("\"left\":0", "\"left\":-1") << false;
        QTest::newRow("more had no room than can be") << with("\"left\":0", "\"left\":1e12") << false;
        QTest::newRow("six stars before") << sealed(body(folder, "a.jpg", "\"stars\":3,\"before\":{\"stars\":6}")) << false;
        QTest::newRow("six stars inside before") << sealed(body(folder, "a.jpg", "\"stars\":3,\"before\":{\"inside\":8}")) << false;
        QTest::newRow("no rating inside before") << sealed(body(folder, "a.jpg", "\"stars\":3,\"before\":{\"inside\":0}")) << true;
        QTest::newRow("a clock before 1970") << sealed(body(folder, "a.jpg", "\"stars\":3,\"clock\":-1")) << false;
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
    // Two windows on one folder, closed together. The last of all marks is the last one, whichever file it is in.
    void windowsAreJoinedMarkByMark() {
        QTemporaryDir temp;
        const QString folder = temp.filePath("config"), x = temp.filePath("x.jpg"), z = temp.filePath("z.jpg");
        auto first = std::make_unique<kept_marks::Store>(folder), second = std::make_unique<kept_marks::Store>(folder);
        QVERIFY(first->save(nullptr, {mark(z, stars(1)), mark(x, stars(5), kThen + 10)})); QVERIFY(second->save(nullptr, {mark(x, stars(3), kThen + 5), mark(z, stars(2), kThen + 20)}));
        first.reset(); second.reset();
        kept_marks::Store third(folder);
        const QStringList all{"z.jpg: stars 1", "x.jpg: stars 3", "x.jpg: stars 5", "z.jpg: stars 2"};
        QCOMPARE(wordsOf(third.load().marks), all);
        const auto kept = kept_marks::decode(contentOf(folder + "/marks-to-save-1.json"));
        QVERIFY(kept); QCOMPARE(wordsOf(kept->marks), all);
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
        QTest::newRow("the sidecar is gone") << "" << "none" << "unsure, unsure, write Red";
        QTest::newRow("other stars, which are older") << "old sidecar" << "5" << "unsure, unsure, write Red";
        QTest::newRow("sidecars disagree about the stars") << "" << "2 stars?" << "unsure, unsure, write Red";
        QTest::newRow("sidecars disagree about the label") << "" << "2 label?" << "write stars3, write stars4, unsure";
        QTest::newRow("never read, and no sidecar") << "unknown before" << "none" << "write stars3, write stars4, write Red";
        QTest::newRow("never read, and written since") << "unknown before" << "2" << "unsure, unsure, unsure";
        QTest::newRow("never read, and the clock was wrong") << "unknown before, old sidecar, later" << "2" << "unsure, unsure, unsure";
        QTest::newRow("never read, and older") << "unknown before, old sidecar" << "2" << "write stars3, write stars4, write Red";
        // Another window can have written an older mark that late, and then the sidecar says nothing about the last one.
        QTest::newRow("other stars right after the mark") << "right after" << "5" << "unsure, unsure, write Red";
        QTest::newRow("other stars, and a late mark was saved since") << "late after" << "5" << "unsure, unsure, write Red";
        QTest::newRow("other stars, and a late mark was saved before") << "late before" << "5" << "overruled, overruled, write Red";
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
            if (!what.contains("unknown before")) one.before = Before{2, xmp::Flag::None, QString()};
            if (what == "right after") one.at = QFileInfo(sidecar).lastModified().toMSecsSinceEpoch() - 1000;
            if (what.contains("later")) one.at = QDateTime::currentMSecsSinceEpoch() + 3600000;
        }
        if (what.contains("old sidecar")) {
            QFile old(sidecar);
            QVERIFY(old.open(QIODevice::ReadWrite) && old.setFileTime(QDateTime::fromMSecsSinceEpoch(kThen - 3600000), QFileDevice::FileModificationTime));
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
            if (now.endsWith("stars?")) said.starsInDoubt = true;
            else if (now.endsWith("label?")) said.labelInDoubt = true;
            else if (now.contains(' ')) { said.hasLabel = true; said.marks.labelText = now.section(' ', 1); said.marks.label = said.marks.labelText == "Red" ? xmp::Label::Red : xmp::Label::Blue; }
        }
        qint64 late = -1;                                                // another window notes it while the sidecars are read
        const auto answer = kept_marks::check(marks, [&](const QStringList& asked, std::stop_token) {
            late = what == "late after" ? kThen + 1 : what == "late before" ? kThen - 1 : -1;
            return std::vector<sidecar::PhotoMarks>(std::size_t(asked.size()), said);
        }, nothingInside, [](const QString& path) { return path.section('.', 0, 0); }, [&late] { return late; }, {});
        QStringList is;
        for (const auto& one : answer.marks) {
            const char* const words[] = {"write", "saved", "overruled", "unsure", "another", "gone", "later"};
            const auto& edit = one.mark.edit;
            is << words[int(one.verdict)] + (one.verdict != Verdict::Write ? QString() : edit.stars ? QString(" stars%1").arg(*edit.stars) : " " + edit.label.value_or("?"));
            QCOMPARE(one.partly, one.verdict == Verdict::Overruled);
            QCOMPARE(wordsOf(one.unsure), one.verdict == Verdict::Unsure ? wordsOf(marks[std::size_t(is.size() - 1)].edit) : QString());
        }
        QCOMPARE(is.join(", "), result);
    }
    // A RAW file and its JPEG have one sidecar. What the other one's key made of it is no change by somebody else.
    void theOtherHalfIsNoStranger() {
        QTemporaryDir temp;
        const QString jpg = temp.filePath("IMG.jpg"), raw = temp.filePath("IMG.CR2"), sidecar = temp.filePath("IMG.xmp");
        QVERIFY(writeBytes(jpg, photoBytes()) && writeBytes(raw, tiffBlock({})) && writeBytes(sidecar, "x"));
        std::vector<Mark> marks{mark(jpg, stars(2)), mark(raw, stars(4)), mark(jpg, label("Green"))};
        for (Mark& one : marks) { one.seen = seenNow(one.photo); one.before = Before{0, xmp::Flag::None, QString()}; }
        sidecar::PhotoMarks said;
        said.known = said.hasStars = true; said.sidecars = {sidecar};
        const auto ask = [&](int count) {
            said.marks.stars = count;
            return kept_marks::check(marks, [&](const QStringList& asked, std::stop_token) { return std::vector<sidecar::PhotoMarks>(std::size_t(asked.size()), said); },
                                     nothingInside, [](const QString& path) { return path.section('.', 0, -2); }, neverLate, {}).marks;
        };
        for (const int count : {0, 2}) for (const auto& one : ask(count)) QVERIFY(one.verdict == Verdict::Write);
        const auto done = ask(4);
        QVERIFY(done[0].verdict == Verdict::Saved && done[1].verdict == Verdict::Saved && done[2].verdict == Verdict::Write);
        QVERIFY(ask(5)[1].verdict == Verdict::Overruled);
    }
    // The name went to another photo, and both marks were kept. Each is for the photo that the person saw, and the other one has no weight.
    void aNameIsNoPhoto() {
        QTemporaryDir temp;
        const QString photo = temp.filePath("IMG_0001.jpg"), next = temp.filePath("next.jpg"), sidecar = temp.filePath("IMG_0001.jpg.xmp");
        QVERIFY(writeBytes(photo, photoBytes()));
        Mark old = mark(photo, stars(5)), last = mark(photo, label("Red"), kThen + 1);
        old.seen = seenNow(photo); old.before = Before{0, xmp::Flag::None, QString()};
        QVERIFY(writeBytes(next, photoBytes() + "another") && QFile::remove(photo) && QFile::rename(next, photo) && writeBytes(sidecar, "x"));
        last.seen = seenNow(photo); last.before = old.before;
        sidecar::PhotoMarks said{photo};
        said.known = true;
        const auto ask = [&](const std::vector<Mark>& marks) {
            return kept_marks::check(marks, [&](const QStringList& asked, std::stop_token) { return std::vector<sidecar::PhotoMarks>(std::size_t(asked.size()), said); },
                                     nothingInside, [](const QString& path) { return path.section('.', 0, 0); }, neverLate, {}).marks;
        };
        auto answer = ask({old, last});
        QVERIFY(answer[0].verdict == Verdict::Another && answer[1].verdict == Verdict::Write);
        last.edit = stars(2);
        said.sidecars = {sidecar}; said.hasStars = true; said.marks.stars = 5; // somebody else's five stars for the new photo
        answer = ask({old, last});
        QVERIFY(answer[0].verdict == Verdict::Another); QVERIFY(answer[1].verdict == Verdict::Overruled);
        // The same at the key: a mark for the new photo ends only what was kept for that one.
        std::vector<Mark> kept{old, last};
        QVERIFY(kept_marks::endOlder(kept, {{directory_scan::keyFor(photo), seenNow(photo)}}, stars(1), kThen + 2));
        QCOMPARE(wordsOf(kept), QStringList({"IMG_0001.jpg: stars 5"}));
    }
    // A program can write a mark into the photo itself, and no sidecar tells of it. Only the rating can be read there.
    void whatIsInsideThePhotoCounts_data() {
        QTest::addColumn<QString>("key"); QTest::addColumn<bool>("timeStays"); QTest::addColumn<int>("was"); QTest::addColumn<int>("now"); QTest::addColumn<bool>("written");
        constexpr int kUnknown = -9, kNone = kept_marks::kNoRating;
        for (const bool timeStays : {true, false}) {
            const char* const how = timeStays ? "the time stays" : "a new time";
            for (const char* key : {"stars", "rejection"}) {
                QTest::addRow("%s, another rating, %s", key, how) << key << timeStays << 1 << 2 << false;
                QTest::addRow("%s, the rating was taken out, %s", key, how) << key << timeStays << 1 << kNone << false;
                QTest::addRow("%s, the same rating, %s", key, how) << key << timeStays << 1 << 1 << true;
                QTest::addRow("%s, none before and now, %s", key, how) << key << timeStays << kNone << kNone << true;
                QTest::addRow("%s, nobody knew it before, %s", key, how) << key << timeStays << kUnknown << 1 << timeStays; // a backup or a new name does that as well
                QTest::addRow("%s, it can't be read now, %s", key, how) << key << timeStays << 1 << kUnknown << timeStays;
            }
            for (const char* key : {"pick", "label"}) {
                QTest::addRow("%s, the same rating, %s", key, how) << key << timeStays << 1 << 1 << timeStays;
                QTest::addRow("%s, another rating, %s", key, how) << key << timeStays << 1 << 2 << false;
            }
        }
    }
    void whatIsInsideThePhotoCounts() {
        QFETCH(QString, key); QFETCH(bool, timeStays); QFETCH(int, was); QFETCH(int, now); QFETCH(bool, written);
        QTemporaryDir temp;
        QVERIFY(QDir().mkpath(temp.filePath("photos")));
        const QString photo = temp.filePath("photos/a.jpg");
        QVERIFY(writeBytes(photo, photoBytes()));
        Mark one = mark(photo, key == "stars" ? stars(3) : key == "rejection" ? flag(xmp::Flag::Reject) : key == "pick" ? flag(xmp::Flag::Pick) : label("Red"));
        one.seen = seenNow(photo); one.before = Before{0, xmp::Flag::None, QString()};
        if (was != -9) one.before.inside = was;
        int asked = 0;
        const auto ask = [&] {
            return kept_marks::check({one}, [](const QStringList& paths, std::stop_token) { sidecar::PhotoMarks said{paths.value(0)}; said.known = true; return std::vector<sidecar::PhotoMarks>{said}; },
                                     [&](const QString&, std::stop_token) { ++asked; return now == -9 ? std::optional<int>() : std::optional<int>(now); },
                                     [](const QString& path) { return path.section('.', 0, 0); }, neverLate, {}).marks.front().verdict;
        };
        QVERIFY(ask() == Verdict::Write); QCOMPARE(asked, 0);            // nothing has happened to the photo, so nobody reads it
        QVERIFY(rewrite(photo, photoBytes(), timeStays));
        QTRY_VERIFY_WITH_TIMEOUT(rewrite(photo, photoBytes(), true) && seenNow(photo).changed != one.seen.changed, kWait); // a coarse clock
        QVERIFY(detail::matchSeen(one.seen, seenNow(photo), [] { return detail::Numbers::Lasting; }) == detail::SeenMatch::Same);
        QCOMPARE(int(ask()), int(written ? Verdict::Write : Verdict::Unsure)); QCOMPARE(asked, 1);
    }
    // Two windows have only the clock in common. Where it was set back between their marks, nobody knows which is the last one.
    void aClockThatWasSetBackIsADoubt_data() {
        QTest::addColumn<qint64>("apart"); QTest::addColumn<qint64>("moved"); QTest::addColumn<bool>("written");
        QTest::newRow("the same clock") << qint64(1000) << qint64(0) << true;
        QTest::newRow("it drifts a little") << qint64(1000) << qint64(-900) << true;
        QTest::newRow("set back by an hour") << qint64(1000) << qint64(-3600000) << false;
        QTest::newRow("set forward by an hour") << qint64(1000) << qint64(3600000) << false;
        QTest::newRow("more time than that lies between them") << qint64(7200000) << qint64(-3600000) << true;
    }
    void aClockThatWasSetBackIsADoubt() {
        QFETCH(qint64, apart); QFETCH(qint64, moved); QFETCH(bool, written);
        QTemporaryDir temp;
        const QString photo = temp.filePath("a.jpg");
        QVERIFY(writeBytes(photo, photoBytes()));
        std::vector<Mark> marks{mark(photo, stars(5)), mark(photo, stars(2), kThen + apart)};
        for (Mark& one : marks) { one.seen = seenNow(photo); one.before = Before{0, xmp::Flag::None, QString()}; one.clock = kThen - 86400000; }
        marks[1].clock += moved;
        QCOMPARE(kept_marks::isAfter(marks[1], marks[0]), written); QVERIFY(!kept_marks::isAfter(marks[0], marks[1]));
        const auto answer = kept_marks::check(marks, [](const QStringList& paths, std::stop_token) { sidecar::PhotoMarks said{paths.value(0)}; said.known = true; return std::vector<sidecar::PhotoMarks>{said}; },
                                              nothingInside, [](const QString& path) { return path.section('.', 0, 0); }, neverLate, {});
        for (const auto& one : answer.marks) QCOMPARE(int(one.verdict), int(written ? Verdict::Write : Verdict::Unsure));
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
        if (slow) journal::detail::setHookForTesting([&gate](Point point, const QString&) { if (point == Point::IntentsDurable) gate.tryAcquire(1, 1000); return false; }); // sleep-ok: a drive that is slower than the wait and answers before its end. On a slow machine fewer photos are saved, and each is saved or kept all the same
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
        QCOMPARE(rig.notices[0], QString("These marks are saved already.")); // the key has ended the kept mark of p01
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
        QCOMPARE(rig.notices, QStringList({"p01.jpg isn't in its folder any more. Glancelot keeps the mark that it couldn't save and asks again at the next start."}));
        for (const int i : {0, 2}) QVERIFY(rig.culling->marksOf(rig.photos[i]).value("picked").toBool());
        QVERIFY(rig.culling->keptOffered());
        QTRY_COMPARE_WITH_TIMEOUT(namesOf(rig.kept()), QStringList({"p01.jpg"}), kWait);
    }

    // ---- the last mark wins
    // One photo. The first mark is kept in run 1, and the person gives the second one in run 2, before they answer the offer.
    void theLastMarkWins_data() {
        QTest::addColumn<int>("was"); QTest::addColumn<QString>("first"); QTest::addColumn<QString>("then"); QTest::addColumn<QString>("how"); QTest::addColumn<QString>("kept"); QTest::addColumn<QString>("result");
        for (const char* how : {"", "at once", "another start"}) {
            const QByteArray end = *how ? QByteArray(", ").append(how) : QByteArray();
            QTest::addRow("stars after a rejection%s", end.constData()) << 0 << "flag-reject" << "rate-4" << how << "" << "4 none -";
            QTest::addRow("the stars that it had before%s", end.constData()) << 3 << "rate-5" << "rate-3" << how << "" << "3 none -";
            QTest::addRow("a rejection after stars%s", end.constData()) << 0 << "rate-5" << "flag-reject" << how << "" << "0 reject -";
            QTest::addRow("a label after stars%s", end.constData()) << 0 << "rate-5" << "label-red" << how << "p00.jpg: stars 5" << "5 none red";
        }
        QTest::newRow("stars that fail too") << 0 << "rate-5" << "rate-2" << "fails" << "p00.jpg: stars 2" << "2 none -";
        QTest::newRow("stars after a rejection that fail too") << 0 << "flag-reject" << "rate-4" << "fails" << "p00.jpg: stars 4" << "4 none -";
        QTest::newRow("a label after a pick that fails too") << 0 << "flag-pick" << "label-red" << "fails" << "p00.jpg: flag 1, p00.jpg: label Red" << "0 pick red";
    }
    void theLastMarkWins() {
        QFETCH(int, was); QFETCH(QString, first); QFETCH(QString, then); QFETCH(QString, how); QFETCH(QString, kept); QFETCH(QString, result);
        Rig rig;
        rig.make(1); if (QTest::currentTestFailed()) return;
        const QString photo = rig.photos[0];
        if (was > 0) QVERIFY(writeBytes(rig.file("p00.xmp"), sidecarOf(was)));
        rig.keepOne(first, photo); if (QTest::currentTestFailed()) return;
        QCOMPARE(rig.kept().size(), std::size_t(1));
        rig.install(how != "fails");
        if (how == "at once") rig.atOnce = [&] { QCOMPARE(rig.culling->mark(then, {photo}), 1); };
        rig.start(); if (QTest::currentTestFailed()) return;
        rig.atOnce = {};
        if (how != "at once") QCOMPARE(rig.culling->mark(then, {photo}), 1);
        QTRY_VERIFY_WITH_TIMEOUT(rig.isQuiet(), kWait);
        if (how == "fails" || how == "another start") {
            rig.quit(); if (QTest::currentTestFailed()) return;
            QCOMPARE(wordsOf(rig.kept()).join(", "), kept);
            rig.install(true); rig.start(); if (QTest::currentTestFailed()) return;
        }
        QCOMPARE(rig.culling->keptOffered(), !kept.isEmpty());
        if (!kept.isEmpty()) {
            rig.saveAndWait(); if (QTest::currentTestFailed()) return;
            QCOMPARE(rig.notices, QStringList({"The mark for p00.jpg is being saved."}));
        }
        QTRY_COMPARE_WITH_TIMEOUT(keptFiles(rig.config()), QStringList(), kWait);
        QCOMPARE(rig.says(photo), result);
    }
    void anotherProgramCountsToo_data() {
        QTest::addColumn<QString>("first"); QTest::addColumn<int>("theirs"); QTest::addColumn<QString>("result");
        QTest::newRow("stars after a rejection") << "flag-reject" << 4 << "4 none -";
        QTest::newRow("other stars") << "rate-5" << 2 << "2 none -";
    }
    void anotherProgramCountsToo() {
        QFETCH(QString, first); QFETCH(int, theirs); QFETCH(QString, result);
        Rig rig;
        rig.make(1); if (QTest::currentTestFailed()) return;
        rig.keepOne(first, rig.photos[0]); if (QTest::currentTestFailed()) return;
        // Two hours later, so that no coarse clock is in the way.
        auto kept = rig.kept(); QCOMPARE(kept.size(), std::size_t(1));
        kept[0].at -= 7200000;
        QVERIFY(writeBytes(rig.config() + "/marks-to-save-1.json", kept_marks::encode({kept, 0, {}})) && writeBytes(rig.file("p00.xmp"), sidecarOf(theirs)));
        rig.install(true); rig.start(); if (QTest::currentTestFailed()) return;
        rig.saveAndWait(); if (QTest::currentTestFailed()) return;
        QCOMPARE(rig.notices, QStringList({"The sidecar file of p00.jpg has been changed since, so the photo keeps the marks that it has now."}));
        QTRY_COMPARE_WITH_TIMEOUT(keptFiles(rig.config()), QStringList(), kWait);
        QCOMPARE(rig.says(rig.photos[0]), result);
    }
    // Five stars have failed. What comes after them in the same run counts: a rejection that is saved, or what another program has written and
    // the grid has read.
    void whatComesAfterAFailedMark_data() { QTest::addColumn<bool>("ours"); QTest::newRow("a rejection") << true; QTest::newRow("another program") << false; }
    void whatComesAfterAFailedMark() {
        QFETCH(bool, ours);
        QSemaphore gate{0};                                              // these outlive the service
        std::atomic_bool held{false};
        Rig rig;
        rig.make(1); if (QTest::currentTestFailed()) return;
        const QString photo = rig.photos[0];
        rig.beforeRead = [&] { if (held) gate.tryAcquire(1, 4 * kWait); };
        rig.start(); if (QTest::currentTestFailed()) return;
        const auto release = qScopeGuard([&] { gate.release(1000); });
        rig.look(photo); if (QTest::currentTestFailed()) return;
        held = !ours;                                                    // the photo is read again after a mark that failed
        QCOMPARE(rig.culling->mark("rate-5", {photo}), 1);
        QTRY_VERIFY_WITH_TIMEOUT(rig.isQuiet(), kWait);
        if (ours) {
            rig.install(true);
            QCOMPARE(rig.culling->mark("flag-reject", {photo}), 1);
            QTRY_VERIFY_WITH_TIMEOUT(rig.isQuiet(), kWait);
        } else {
            QVERIFY(writeBytes(rig.file("p00.xmp"), sidecarOf(2)));
            held = false;
            gate.release(1000);
            QTRY_COMPARE_WITH_TIMEOUT(rig.culling->marksOf(photo).value("rating").toInt(), 2, kWait);
        }
        rig.quit(); if (QTest::currentTestFailed()) return;
        auto kept = rig.kept();
        QCOMPARE(kept.size(), std::size_t(ours ? 0 : 1));
        rig.install(true);
        if (!ours) {
            QCOMPARE(kept[0].before.stars, std::optional<int>(0));       // when it was given, and not when the app closed
            kept[0].at -= 7200000;
            QVERIFY(writeBytes(rig.config() + "/marks-to-save-1.json", kept_marks::encode({kept, 0, {}})));
        }
        rig.start(); if (QTest::currentTestFailed()) return;
        QCOMPARE(rig.culling->keptOffered(), !ours);
        if (!ours) { rig.saveAndWait(); if (QTest::currentTestFailed()) return; }
        QCOMPARE(rig.says(photo), QString(ours ? "0 reject -" : "2 none -"));
    }
    // 3 is being written when the person presses 4, and the 4 can't be saved any more. The 3 is no change by somebody else, also where two
    // other programs don't agree about the label: that is in doubt, and only that stays kept.
    void whatThisRunWroteIsNoStranger_data() { QTest::addColumn<bool>("doubt"); QTest::newRow("no sidecar before") << false; QTest::newRow("two that disagree about the label") << true; }
    void whatThisRunWroteIsNoStranger() {
        QFETCH(bool, doubt);
        QSemaphore gate{0};                                              // these outlive the writes
        std::atomic_int began{0};
        std::atomic_bool broken{false};
        Rig rig;
        rig.make(1); if (QTest::currentTestFailed()) return;
        const QString photo = rig.photos[0];
        if (doubt) QVERIFY(writeBytes(rig.file("p00.xmp"), sidecarOf(1, "Red")) && writeBytes(rig.file("p00.jpg.xmp"), sidecarOf(1, "Blue")));
        rig.install(true); rig.start(); if (QTest::currentTestFailed()) return;
        rig.look(photo); if (QTest::currentTestFailed()) return;
        const auto release = qScopeGuard([&] { gate.release(1000); });
        QSignalSpy finished(rig.service.get(), &SidecarService::finished);
        journal::detail::setHookForTesting([&](Point point, const QString&) { if (point == Point::IntentsDurable) { ++began; gate.tryAcquire(1, 4 * kWait); } return false; });
        copy_safety::setFaultHookForTesting([&broken](copy_safety::FaultPoint point, const QString&, qint64) { return broken && point == copy_safety::FaultPoint::Replace; });
        QCOMPARE(rig.culling->mark("rate-3", {photo}), 1);
        QTRY_COMPARE_WITH_TIMEOUT(began.load(), 1, kWait);               // so the 4 is a write of its own
        QCOMPARE(rig.culling->mark("rate-4", {photo}), 1);
        if (doubt) QCOMPARE(rig.culling->mark("label-green", {photo}), 1);
        gate.release();
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, kWait);
        broken = true;
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(rig.isQuiet(), kWait);
        rig.quit(); if (QTest::currentTestFailed()) return;
        journal::detail::setHookForTesting({});
        copy_safety::setFaultHookForTesting({});
        const auto kept = rig.kept();
        QCOMPARE(wordsOf(kept), doubt ? QStringList({"p00.jpg: stars 4", "p00.jpg: label Green"}) : QStringList({"p00.jpg: stars 4"}));
        QCOMPARE(kept[0].before.stars, std::optional<int>(3)); QCOMPARE(kept[0].before.label.has_value(), !doubt); QVERIFY(kept[0].before.flag == xmp::Flag::None); // one doubt is none about the rest
        rig.start(); if (QTest::currentTestFailed()) return;
        rig.saveAndWait(); if (QTest::currentTestFailed()) return;
        QCOMPARE(rig.written(photo), 4);
        QCOMPARE(rig.notices, QStringList({doubt ? "Glancelot can't tell whether p00.jpg has been marked again since. Mark the photo again to decide. Glancelot keeps the mark that it couldn't save and asks again at the next start."
                                                 : "The mark for p00.jpg is being saved."}));
        QTRY_COMPARE_WITH_TIMEOUT(wordsOf(rig.kept()), doubt ? QStringList({"p00.jpg: label Green"}) : QStringList(), kWait);
    }
    // A pick was kept for the JPEG, and now the person rejects its RAW file. As long as nobody knows whether that is saved, nothing is
    // written. When it is, both have the sidecar with the rejection, and the pick has ended.
    void theOtherHalfWasMarkedAgain() {
        QSemaphore gate{0};                                              // outlives the writes
        Rig rig;
        const QString jpg = rig.file("IMG.jpg"), raw = rig.file("IMG.CR2");
        QVERIFY(writeBytes(jpg, photoBytes()) && writeBytes(raw, tiffBlock({})));
        rig.keepOne("flag-pick", jpg); if (QTest::currentTestFailed()) return;
        rig.install(true); rig.start(); if (QTest::currentTestFailed()) return;
        const auto release = qScopeGuard([&] { gate.release(1000); });
        journal::detail::setHookForTesting([&gate](Point point, const QString&) { if (point == Point::IntentsDurable) gate.tryAcquire(1, 4 * kWait); return false; });
        QCOMPARE(rig.culling->mark("flag-reject", {raw}), 1);
        rig.culling->saveKept();
        QTRY_COMPARE_WITH_TIMEOUT(rig.notices.size(), 1, kWait);
        QVERIFY2(rig.notices[0].startsWith("Glancelot can't tell whether IMG.jpg has been marked again since."), qPrintable(rig.notices[0]));
        QVERIFY(rig.culling->keptOffered());
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(rig.isQuiet() && !rig.culling->keptOffered() && keptFiles(rig.config()).isEmpty(), kWait);
        for (const QString& half : {jpg, raw}) QCOMPARE(rig.says(half), QString("0 reject -"));
    }
    // The drive is slow, so a notice says that the photos are looked at. The mark that comes meanwhile is the last one, and nobody hears that
    // all is saved before it is.
    void aMarkDuringTheCheckCounts() {
        QSemaphore gate{0};                                              // these outlive the service
        std::atomic_bool held{false};
        Rig rig;
        rig.make(2); if (QTest::currentTestFailed()) return;
        QVERIFY(writeBytes(rig.file("p00.xmp"), sidecarOf(1)));          // else nothing has to be read
        rig.beforeRead = [&] { if (held) gate.tryAcquire(1, 4 * kWait); };
        rig.start(); if (QTest::currentTestFailed()) return;
        for (const QString& photo : std::as_const(rig.photos)) { rig.look(photo); if (QTest::currentTestFailed()) return; }
        QCOMPARE(rig.culling->mark("rate-5", rig.photos), 1);
        rig.quit(); if (QTest::currentTestFailed()) return;
        rig.install(true); rig.start(); if (QTest::currentTestFailed()) return;
        const auto release = qScopeGuard([&] { gate.release(1000); });
        held = true;
        rig.culling->saveKept();
        QTRY_VERIFY_WITH_TIMEOUT(rig.checkingShown, kWait);
        QVERIFY(rig.notices.isEmpty());
        QCOMPARE(rig.culling->mark("rate-2", {rig.photos[1]}), 1);
        held = false;
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.notices.isEmpty() && rig.isQuiet() && keptFiles(rig.config()).isEmpty(), kWait);
        QCOMPARE(rig.notices, QStringList({"The mark for p00.jpg is being saved."}));
        QCOMPARE(rig.written(rig.photos[0]), 5); QCOMPARE(rig.written(rig.photos[1]), 2);
    }
    // The photo has no sidecar. Since the kept mark, another program has written into the photo itself and left its size and time as they
    // were. A rating that it changed is newer than the kept one, or nobody can tell. Then a key decides.
    void anotherProgramRatesInsideThePhoto_data() { QTest::addColumn<int>("theirs"); QTest::newRow("another rating") << 2; QTest::newRow("the same rating") << 1; }
    void anotherProgramRatesInsideThePhoto() {
        QFETCH(int, theirs);
        Rig rig;
        rig.make(1); if (QTest::currentTestFailed()) return;
        const QString photo = rig.photos[0];
        QVERIFY(writeBytes(photo, photoWith(1)));
        rig.start(); if (QTest::currentTestFailed()) return;
        rig.look(photo); if (QTest::currentTestFailed()) return;
        QTRY_COMPARE_WITH_TIMEOUT(rig.culling->marksOf(photo).value("rating").toInt(), 1, kWait);
        QCOMPARE(rig.culling->mark("rate-5", {photo}), 1);
        rig.quit(); if (QTest::currentTestFailed()) return;
        const auto kept = rig.kept();
        QCOMPARE(kept.size(), std::size_t(1)); QCOMPARE(kept[0].before.inside, std::optional<int>(1));
        QTRY_VERIFY_WITH_TIMEOUT(rewrite(photo, photoWith(theirs), true) && seenNow(photo).changed != kept[0].seen.changed, kWait);
        rig.install(true); rig.start(); if (QTest::currentTestFailed()) return;
        rig.saveAndWait(); if (QTest::currentTestFailed()) return;
        if (theirs == 1) {
            QCOMPARE(rig.notices, QStringList({"The mark for p00.jpg is being saved."}));
            QCOMPARE(rig.written(photo), 5);
            return;
        }
        QVERIFY2(rig.notices[0].startsWith("Glancelot can't tell whether p00.jpg has been marked again since."), qPrintable(rig.notices[0]));
        QVERIFY(rig.culling->keptOffered()); QVERIFY(!QFileInfo::exists(rig.file("p00.xmp")) && !QFileInfo::exists(rig.file("p00.jpg.xmp")));
        QCOMPARE(rig.culling->mark("rate-3", {photo}), 1);
        QTRY_VERIFY_WITH_TIMEOUT(rig.isQuiet() && !rig.culling->keptOffered() && keptFiles(rig.config()).isEmpty(), kWait);
        QCOMPARE(rig.written(photo), 3);
    }
    // The grid knows the photo only from the listing, without a file number, and another program has changed it since. The key is the last
    // mark all the same.
    void aKeyCountsForAChangedRow_data() { QTest::addColumn<bool>("works"); QTest::newRow("it is saved") << true; QTest::newRow("it fails too") << false; }
    void aKeyCountsForAChangedRow() {
        QFETCH(bool, works);
        Rig rig;
        rig.make(1); if (QTest::currentTestFailed()) return;
        const QString photo = rig.photos[0];
        rig.keepOne("rate-5", photo); if (QTest::currentTestFailed()) return; // this one knew the file number
        rig.seenBy = seenInListing;
        QVERIFY(rewrite(photo, photoBytes() + "more", false));
        rig.install(works); rig.start(); if (QTest::currentTestFailed()) return;
        QVERIFY(rig.culling->keptOffered());
        QCOMPARE(rig.culling->mark("rate-2", {photo}), 1);
        QVERIFY(!rig.culling->keptOffered());
        QTRY_VERIFY_WITH_TIMEOUT(rig.isQuiet(), kWait);
        rig.quit(); if (QTest::currentTestFailed()) return;
        QCOMPARE(wordsOf(rig.kept()), works ? QStringList() : QStringList({"p00.jpg: stars 2"}));
    }
    // At the key, the photo seemed to be another file than the one whose mark was kept. While the new mark is being written, the kept one waits.
    void anOpenMarkOfTheSamePhotoCounts() {
        QSemaphore gate{0};                                              // outlives the writes
        Rig rig;
        rig.make(1); if (QTest::currentTestFailed()) return;
        const QString photo = rig.photos[0];
        rig.keepOne("rate-5", photo); if (QTest::currentTestFailed()) return;
        rig.seenBy = [](const QString& path) { SeenFile other = seenNow(path); ++other.identity.file; ++other.bytes; return other; };
        rig.install(true); rig.start(); if (QTest::currentTestFailed()) return;
        const auto release = qScopeGuard([&] { gate.release(1000); });
        journal::detail::setHookForTesting([&gate](Point point, const QString&) { if (point == Point::IntentsDurable) gate.tryAcquire(1, 4 * kWait); return false; });
        QCOMPARE(rig.culling->mark("rate-2", {photo}), 1);
        QVERIFY(rig.culling->keptOffered());
        rig.culling->saveKept();
        QTRY_COMPARE_WITH_TIMEOUT(rig.notices.size(), 1, kWait);
        QVERIFY2(rig.notices[0].startsWith("Glancelot can't tell whether p00.jpg has been marked again since."), qPrintable(rig.notices[0]));
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(rig.isQuiet(), kWait);
        QCOMPARE(rig.says(photo), QString("2 none -"));
    }
    // The first window offers five stars that were kept. Meanwhile the person gives two in another one, which can't save them. The first one
    // sees that, and writes nothing, also when it can't read the other one's file. When both have closed, the two stars are the last mark.
    void anotherWindowHasANewerMark_data() { QTest::addColumn<bool>("readable"); QTest::newRow("its file says so") << true; QTest::newRow("its file can't be read") << false; }
    void anotherWindowHasANewerMark() {
        QFETCH(bool, readable);
        Rig rig;
        std::unique_ptr<SidecarService> service;
        std::unique_ptr<CullingController> second;
        const auto closed = qScopeGuard([&] { second.reset(); service.reset(); });
        rig.make(1); if (QTest::currentTestFailed()) return;
        const QString photo = rig.photos[0];
        rig.keepOne("rate-5", photo); if (QTest::currentTestFailed()) return;
        rig.start(); if (QTest::currentTestFailed()) return;
        QVERIFY(rig.culling->keptOffered());
        rig.openWindow(service, second);
        QSignalSpy read(second.get(), &CullingController::keptChanged);
        second->keepIn(rig.config());
        QVERIFY(read.wait(kWait)); QVERIFY(!second->keptOffered());
        QCOMPARE(second->mark("rate-2", {photo}), 1);
        QTRY_COMPARE_WITH_TIMEOUT(keptFiles(rig.config()), QStringList({"marks-to-save-1.json", "marks-to-save-2.json"}), kWait); // at once, and not only at closing
        if (!readable) QVERIFY(writeBytes(rig.config() + "/marks-to-save-2.json", "nonsense")); // until that window writes it again
        rig.install(true);
        rig.saveAndWait(); if (QTest::currentTestFailed()) return;
        QVERIFY2(rig.notices[0].startsWith("Glancelot can't tell whether p00.jpg has been marked again since."), qPrintable(rig.notices[0]));
        QCOMPARE(rig.says(photo), QString("0 none -"));
        rig.quit(); if (QTest::currentTestFailed()) return;
        second.reset(); service.reset();
        QCOMPARE(wordsOf(rig.kept()), QStringList({"p00.jpg: stars 5", "p00.jpg: stars 2"}));
        rig.start(); if (QTest::currentTestFailed()) return;
        rig.saveAndWait(); if (QTest::currentTestFailed()) return;
        QCOMPARE(rig.says(photo), QString("2 none -"));
    }
    // Other windows hear that a mark was saved long after its key, because it can be older than what they have.
    void aLateMarkIsNoted() {
        Rig rig;
        rig.make(1); if (QTest::currentTestFailed()) return;
        rig.keepOne("rate-5", rig.photos[0]); if (QTest::currentTestFailed()) return;
        auto kept = rig.kept(); QCOMPARE(kept.size(), std::size_t(1));
        kept[0].at -= 7200000;
        QVERIFY(writeBytes(rig.config() + "/marks-to-save-1.json", kept_marks::encode({kept, 0, {}})));
        const kept_marks::Store other(rig.config());
        QCOMPARE(other.lastLate(), qint64(-1));
        rig.install(true); rig.start(); if (QTest::currentTestFailed()) return;
        rig.saveAndWait(); if (QTest::currentTestFailed()) return;
        QCOMPARE(rig.written(rig.photos[0]), 5);
        QTRY_VERIFY_WITH_TIMEOUT(other.lastLate() > kept[0].at && other.lastLate() <= QDateTime::currentMSecsSinceEpoch(), kWait);
        QVERIFY(writeBytes(rig.config() + "/marks-saved-late", "")); // half written
        QCOMPARE(other.lastLate(), std::numeric_limits<qint64>::max());
    }
    // The file is written twice when the app closes. The drive is slow the first time and hangs the second time. Both share three seconds.
    void twoSlowSavesShareOneLimit() {
        QSemaphore gate{0};                                              // these outlive the store
        std::atomic_bool closing{false};
        std::atomic_int saves{0};
        Rig rig;
        rig.make(1); if (QTest::currentTestFailed()) return;
        const auto calm = qScopeGuard([&] { gate.release(1000); rig.culling.reset(); rig.service.reset(); kept_marks::beforeSaveForTesting = {}; });
        kept_marks::beforeSaveForTesting = [&] {
            if (!closing) return;
            if (++saves == 1) gate.tryAcquire(1, 2000); // sleep-ok: a drive that takes two of the three seconds, and nobody lets it go
            else gate.tryAcquire(1, 4 * kWait);
        };
        rig.start(); if (QTest::currentTestFailed()) return;
        QCOMPARE(rig.culling->mark("rate-5", rig.photos), 1);            // without a journal it fails, and is in the file at once
        QTRY_COMPARE_WITH_TIMEOUT(rig.kept().size(), std::size_t(1), kWait);
        QSignalSpy ended(rig.culling.get(), &CullingController::unsavedChanged);
        closing = true;
        QElapsedTimer took;
        took.start();
        QVERIFY(QMetaObject::invokeMethod(QCoreApplication::instance(), "aboutToQuit", Qt::DirectConnection));
        const qint64 ms = took.elapsed();
        ended.clear();
        QCOMPARE(saves.load(), 2);
        QVERIFY2(ms < 4500, qPrintable(QString::number(ms)));            // five with three seconds for each
        QCOMPARE(rig.kept().size(), std::size_t(1));
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(ended.size() >= 2, kWait);              // both saves, before what they use goes
    }
    // Glancelot itself has given the photo another name, or its folder.
    void aRenamedPhotoKeepsItsMark_data() { QTest::addColumn<bool>("folder"); QTest::newRow("the photo") << false; QTest::newRow("its folder") << true; }
    void aRenamedPhotoKeepsItsMark() {
        QFETCH(bool, folder);
        Rig rig;
        rig.make(1); if (QTest::currentTestFailed()) return;
        rig.keepOne("rate-5", rig.photos[0]); if (QTest::currentTestFailed()) return;
        rig.install(true); rig.start(); if (QTest::currentTestFailed()) return;
        const QString from = folder ? rig.temp.filePath("photos") : rig.photos[0], to = folder ? rig.temp.filePath("Holiday") : rig.file("Beach.jpg");
        const QString now = folder ? to + "/p00.jpg" : to;
        QVERIFY(QDir().rename(from, to));
        rig.culling->filesMoved({from}, {to});
        QTRY_VERIFY_WITH_TIMEOUT(rig.kept().size() == 1 && rig.kept().front().photo == now, kWait);
        rig.saveAndWait(); if (QTest::currentTestFailed()) return;
        QCOMPARE(rig.notices, QStringList({"The mark for " + QFileInfo(now).fileName() + " is being saved."}));
        QCOMPARE(rig.written(now), 5);
    }
};

QTEST_MAIN(KeptMarksTests)
#include "kept_marks_tests.moc"
