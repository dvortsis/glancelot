// C2A: which photo a mark goes to, what shows meanwhile, and what comes next (META-05). The real sidecar service, journal and decoder,
// on generated files inside a QTemporaryDir; the viewer is a stand-in that shows a picture only when the test says so.
#include <QtTest>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QtConcurrentRun>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <algorithm>
#include <atomic>
#include <functional>
#include <map>
#include "operation_journal_internal.hpp"   // first: it sets NOMINMAX before windows.h
#include "binding_validation.hpp"
#include "copy_safety.hpp"
#include "copy_safety_test_support.hpp"
#include "culling_controller.hpp"
#include "directory_scan.hpp"
#include "glancelot/settings_file.hpp"
#include "meta_roles_test_support.hpp"
#include "mutation_journal.hpp"
#include "sidecar_service.hpp"

using namespace glancelot;
using journal::OperationJournal;
using copy_safety::FaultPoint;
using cstest::writeBytes;
using journal::detail::Point;

namespace {
constexpr int kWait = 30000;

QByteArray contentOf(const QString& path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>"); }
QByteArray sample(const char* name) { return contentOf(QStringLiteral(GLANCELOT_XMP_SAMPLES "/%1-handwritten.xmp").arg(QLatin1String(name))); }
QByteArray photoBytes(int rating = -100) {
    Exif exif;
    exif.rating = rating;
    return jpeg(QSize(9, 9), exifSegment(exif));
}

// A camera or a program has rejected it, and it has no sidecar.
const QByteArray kRejected = "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
                             "<rdf:Description rdf:about=\"\" xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\" xmp:Rating=\"-1\"/></rdf:RDF></x:xmpmeta>";
const QByteArray kPlainRaw = tiffBlock({}); // a RAW file without a rating
QByteArray rejectedInside() { return jpeg(QSize(9, 9), xmpSegment(kRejected)); }
// Each write stops before its first file until the gate lets it go on. The gate outlives the writes, and the rig takes the hook away.
void holdWrites(QSemaphore& gate) {
    journal::detail::setHookForTesting([&gate](Point point, const QString&) {
        if (point == Point::IntentsDurable) gate.tryAcquire(1, 4 * kWait);
        return false;
    });
}
// Photos in one folder, a journal beside it, and a viewer that steps at once and shows the picture later, as the real one does.
struct Rig {
    QTemporaryDir temp;
    std::shared_ptr<OperationJournal> journal;
    std::map<QString, QByteArray> photos;    // what may never change
    std::vector<std::filesystem::path> files;
    QString shown, current, folder;          // `folder`: another one than media()
    std::function<void()> beforeRead;        // on the service's reading thread; set before start()
    QString filter;                          // the names that pass contain it
    QStringList together;                    // C3: what is compared
    int steps{};
    quint64 move{};                          // the number of the newest move
    int pressed{};                           // how often a search that opens its photo has begun
    bool late{}, stepping{};                 // the step to the next photo is taken only when its picture arrives
    std::unique_ptr<SidecarService> service;
    std::unique_ptr<CullingController> culling;
    QStringList notices, found, none;
    QList<int> ids;                          // of what told() said

    Rig() {
        QDir().mkpath(media());
        QDir().mkpath(temp.filePath("config"));
        qputenv("GLANCELOT_CONFIG_DIR", temp.filePath("config").toUtf8());
        MetadataKeyCache::instance().clear();
    }
    ~Rig() {
        culling.reset();
        service.reset();
        mutation_journal::install(nullptr);
        journal::detail::setHookForTesting({});
        copy_safety::setFaultHookForTesting({});
        setRatingOverlay({});
        qunsetenv("GLANCELOT_CONFIG_DIR");
    }
    QString media() const { return temp.filePath("photos"); }
    QString journalDir() const { return temp.filePath("profile/journal"); }
    QString file(const QString& name) const { return media() + "/" + name; }
    QString photo(const QString& name, const QByteArray& bytes = photoBytes()) {
        photos[name] = bytes;
        if (!writeBytes(file(name), bytes)) QTest::qFail(qPrintable("can't create " + name), __FILE__, __LINE__);
        files.push_back(directory_scan::nativePath(file(name)));
        return file(name);
    }
    void install() {
        journal = OperationJournal::open(journalDir(), nullptr);
        mutation_journal::install(mutation_journal::adapt(journal, journalDir()));
    }
    void start(int mostQueued = 100000) {
        sidecar::Options options{QStringLiteral(GLANCELOT_DECODER_PATH), 60000, 60000, 0, 30000, 60000};
        options.maxQueuedPhotos = mostQueued;
        options.beforeReadForTesting = beforeRead;
        service = std::make_unique<SidecarService>(nullptr, options);
        culling = std::make_unique<CullingController>(*service, CullingController::Viewer{
            [this] { return shown; }, [this] { return current; }, [this] { return !stepping; }, [this] { step(); }, [this] { return folder.isEmpty() ? media() : folder; },
            [this]() -> const std::vector<std::filesystem::path>& { return files; }, [this](const QString& name) { return name.contains(filter); },
            [this] { ++pressed; return ++move; }, [this] { return move; }, {}, [this] { return together; }});
        QObject::connect(culling.get(), &CullingController::notice, culling.get(), [this](const QString& text, bool) { notices << text; });
        QObject::connect(culling.get(), &CullingController::told, culling.get(), [this](int id, const QString& text, const QString&) { notices << text; ids << id; });
        QObject::connect(culling.get(), &CullingController::unreviewedFound, culling.get(), [this](const QString& path) { found << QFileInfo(path).fileName(); });
        QObject::connect(culling.get(), &CullingController::noneUnreviewed, culling.get(), [this](const QString& text) { none << text; });
    }
    void step() {
        ++steps;
        if (late) stepping = true;
        else goOn();
    }
    void goOn() {
        stepping = false;
        for (std::size_t i = 0; i + 1 < files.size(); ++i)
            if (directory_scan::keyFor(directory_scan::displayPath(files[i])) == directory_scan::keyFor(current)) {
                current = QDir::fromNativeSeparators(directory_scan::displayPath(files[i + 1]));
                break;
            }
        culling->follow();
    }
    void open(const QString& path) { shown = current = path; culling->follow(); }
    void pictureArrives() { if (stepping) goOn(); shown = current; culling->follow(); }
    int rating(const QString& path) const { return culling->marksOf(path).value("rating", -100).toInt(); }
    // What the file says, read past the controller.
    std::optional<std::int8_t> written(const QString& path) const {
        const auto marks = service->reader()({path}, {});
        return marks.size() == 1 && marks.front().known ? marks.front().rating() : std::nullopt;
    }
    bool idle(const QStringList& paths) const {
        return std::none_of(paths.begin(), paths.end(), [this](const QString& path) { return service->pendingEdit(path).has_value(); });
    }
    bool photosAreUntouched() const {
        return std::all_of(photos.begin(), photos.end(), [&](const auto& p) { return contentOf(file(p.first)) == p.second; });
    }
};
}

class CullingControllerTests : public QObject {
    Q_OBJECT
private slots:
    void aMarkShowsAtOnceAndIsWritten() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.jpg");
        rig.start();
        rig.open(photo);
        QSignalSpy marked(rig.culling.get(), &CullingController::marked);
        QVERIFY(!rig.culling->saving());
        QVERIFY(rig.culling->markShown("rate-4"));
        QVERIFY(rig.culling->saving());
        QCOMPARE(rig.rating(photo), 4);                                  // before any event ran
        QCOMPARE(rig.culling->shown().value("rating").toInt(), 4);
        QCOMPARE(marked.size(), 1);
        QCOMPARE(marked.at(0).at(0).toString(), QString("4 stars"));
        QCOMPARE(marked.at(0).at(1).toString(), photo);
        QTRY_VERIFY_WITH_TIMEOUT(rig.idle({photo}), kWait);
        QCOMPARE(rig.rating(photo), 4);                                  // and it stays when the write is through
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QCOMPARE(rig.written(photo), std::optional<std::int8_t>(4));
        QCOMPARE(rig.journal->list(10).size(), 1u);
        QVERIFY(rig.culling->markShown("rate-0"));
        QTRY_VERIFY_WITH_TIMEOUT(rig.idle({photo}), kWait);
        QCOMPARE(rig.rating(photo), 0);
        QVERIFY(!rig.culling->markShown("open"));                        // not one of its commands
        QVERIFY(rig.notices.isEmpty());
        QVERIFY(rig.photosAreUntouched());
    }
    // Each key belongs to the photo whose picture was there, and a second one before the next picture corrects it.
    void quickKeysMarkThePhotoThatWasShown() {
        Rig rig;
        rig.install();
        QStringList photos;
        for (int i = 0; i < 20; ++i) photos << rig.photo(QStringLiteral("p%1.jpg").arg(i, 2, 10, QLatin1Char('0')));
        rig.start();
        rig.culling->setAdvance(true);
        rig.open(photos.front());
        for (int i = 0; i < 20; ++i) {
            QCOMPARE(rig.shown, photos[i]);
            rig.late = i % 2;                                            // the viewer may still be on its way at the second key, or not
            QVERIFY(rig.culling->markShown("rate-1"));                   // a slip
            QVERIFY(rig.culling->markShown(QStringLiteral("rate-%1").arg(1 + i % 5)));
            if (i < 19) QCOMPARE(rig.steps, i + 1);                      // one step for the two keys; the last photo has no next
            rig.pictureArrives();
        }
        QTRY_VERIFY_WITH_TIMEOUT(rig.idle(photos), kWait);
        for (int i = 0; i < 20; ++i) {
            QCOMPARE(rig.rating(photos[i]), 1 + i % 5);
            QCOMPARE(rig.written(photos[i]), std::optional<std::int8_t>(std::int8_t(1 + i % 5)));
        }
        QVERIFY(rig.photosAreUntouched());
    }
    void whatAdvances() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("a.jpg");
        rig.photo("b.jpg");
        rig.start();
        QVERIFY(!rig.culling->advance());                                // the user turns it on
        rig.open(photo);
        QVERIFY(rig.culling->markShown("rate-3"));
        QCOMPARE(rig.steps, 0);
        rig.culling->setAdvance(true);
        for (const char* removes : {"rate-0", "flag-none"}) { QVERIFY(rig.culling->markShown(removes)); QCOMPARE(rig.steps, 0); }
        QVERIFY(rig.culling->markShown("flag-pick", false));             // the grid moves its own cursor
        QCOMPARE(rig.steps, 0);
        QVERIFY(rig.culling->markShown("flag-reject"));
        QCOMPARE(rig.steps, 1);
        rig.shown.clear();                                               // nothing to see: the key has no photo
        rig.culling->follow();
        QVERIFY(!rig.culling->markShown("rate-5"));
        QCOMPARE(rig.steps, 1);
    }
    void theSettingIsKept() {
        Rig rig;
        rig.start();
        rig.culling->setAdvance(true);
        QTRY_VERIFY_WITH_TIMEOUT([] { QJsonObject o; return readSettings(o).ok() && o.value("cullingAdvance").toBool(); }(), kWait);
        rig.culling.reset();
        rig.start();
        QVERIFY(rig.culling->advance());
    }
    void aLabelTogglesForAll() {
        Rig rig;
        rig.install();
        const QString a = rig.photo("a.jpg"), b = rig.photo("b.jpg");
        rig.start();
        rig.open(a);
        const auto label = [&](const QString& path) { return rig.culling->marksOf(path).value("labelId").toString(); };
        QVERIFY(rig.culling->mark("label-green", {a}));
        QCOMPARE(label(a), QString("green"));
        QVERIFY(rig.culling->mark("label-green", {a, b}));               // one of them hasn't got it
        QCOMPARE(label(a), QString("green"));
        QCOMPARE(label(b), QString("green"));
        QTRY_VERIFY_WITH_TIMEOUT(rig.idle({a, b}), kWait);
        QCOMPARE(label(b), QString("green"));
        QVERIFY(rig.culling->mark("label-green", {a, b}));
        QCOMPARE(label(a), QString());
        QCOMPARE(label(b), QString());
        QTRY_VERIFY_WITH_TIMEOUT(rig.idle({a, b}), kWait);
        QCOMPARE(label(b), QString());
        QVERIFY(rig.culling->mark("label-red", {a}));
        QVERIFY(rig.culling->mark("label-blue", {a}));                   // another one replaces it
        QCOMPARE(label(a), QString("blue"));
    }
    // The old mark comes back, and the notice names the file.
    void aFailedMarkIsTakenBack_data() {
        QTest::addColumn<QString>("what");
        QTest::addColumn<QString>("says");
        QTest::addColumn<int>("rating");      // what shows afterwards
        QTest::newRow("no journal") << "no journal" << "can't record this change" << 4;
        QTest::newRow("changed meanwhile") << "changed" << "Another program changed the sidecar file" << 1;
        QTest::newRow("refused by the drive") << "failed" << "The drive refused it" << 4;
        QTest::newRow("sidecar is write-protected") << "read-only" << "The sidecar file is write-protected" << 4;
        QTest::newRow("folder is write-protected") << "read-only folder" << "wasn't saved" << 4;
        QTest::newRow("photo gone") << "gone" << "isn't there any more" << 4;
    }
    void aFailedMarkIsTakenBack() {
        QFETCH(QString, what); QFETCH(QString, says); QFETCH(int, rating);
        std::atomic_bool right{true};
        Rig rig;
        if (what != "no journal") rig.install();
        const QString photo = rig.photo("IMG.jpg"), sidecar = rig.file("IMG.xmp");
        QVERIFY(writeBytes(sidecar, sample("lightroom-attributes")));    // four stars
        rig.start();
        rig.open(photo);
        QTRY_COMPARE_WITH_TIMEOUT(rig.rating(photo), 4, kWait);
        if (what == "changed") {
            const QByteArray theirs = sample("lightroom-attributes").replace("xmp:Rating=\"4\"", "xmp:Rating=\"1\"") + "\n";
            journal::detail::setHookForTesting([&right, theirs, sidecar](Point point, const QString&) { if (point == Point::IntentsDurable) right = writeBytes(sidecar, theirs); return false; });
        }
        if (what == "failed") copy_safety::setFaultHookForTesting([](FaultPoint point, const QString&, qint64) { return point == FaultPoint::Replace; });
        if (what == "read-only") {
            QVERIFY(QFile::setPermissions(sidecar, QFile::ReadOwner | QFile::ReadUser));
            if (QFileInfo(sidecar).isWritable()) QSKIP("this account can write a read-only file");
        }
        const auto open = QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadUser | QFile::WriteUser | QFile::ExeUser;
        const auto unlock = qScopeGuard([&] { QFile::setPermissions(rig.media(), open); }); // or the temporary folder stays
        if (what == "read-only folder") {
            QVERIFY(QFile::setPermissions(rig.media(), QFile::ReadOwner | QFile::ExeOwner | QFile::ReadUser | QFile::ExeUser));
            if (writeBytes(rig.file("probe"), "x")) QSKIP("this account or system can write to a read-only folder");
        }
        if (what == "gone") QVERIFY(QFile::remove(photo));
        QVERIFY(rig.culling->markShown("rate-2"));
        QCOMPARE(rig.rating(photo), 2);
        QTRY_COMPARE_WITH_TIMEOUT(rig.notices.size(), 1, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(rig.rating(photo), rating, kWait);
        QVERIFY(right);
        QVERIFY2(rig.notices[0].contains("IMG.jpg") && rig.notices[0].contains(says), qPrintable(rig.notices[0]));
        if (what == "read-only") QVERIFY(QFile::setPermissions(sidecar, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser));
        if (what != "gone") QVERIFY(rig.photosAreUntouched());
    }
    void manyFailuresAreOneNotice() {
        Rig rig;                                                         // without a journal
        QStringList photos;
        for (const char* name : {"a.jpg", "b.jpg", "c.jpg"}) photos << rig.photo(name);
        rig.start();
        rig.open(photos[0]);
        QVERIFY(rig.culling->mark("flag-pick", photos));
        QVERIFY(rig.culling->marksOf(photos[2]).value("picked").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QCOMPARE(rig.notices.size(), 1);                                 // told before the window may close
        QVERIFY2(rig.notices[0].contains("a.jpg and 2 other photos"), qPrintable(rig.notices[0]));
        for (const QString& photo : photos) QVERIFY(!rig.culling->marksOf(photo).value("picked").toBool());
    }
    // Marks that can't be saved one after the other: the notice that is still there gets a count, and a photo counts once.
    void laterFailuresJoinTheFirst() {
        Rig rig;                                                         // without a journal
        const QString a = rig.photo("a.jpg"), b = rig.photo("b.jpg"), c = rig.photo("c.jpg");
        rig.start(); rig.open(a);
        const auto failed = [&](const QString& photo, const char* command, qsizetype notices) {
            return rig.culling->mark(command, {photo}) == 1 && QTest::qWaitFor([&] { return rig.notices.size() == notices && !rig.culling->saving(); }, kWait);
        };
        QVERIFY(failed(a, "rate-3", 1));                                 // each is told of before the next one
        QVERIFY2(rig.culling->toldSince(rig.ids[0]).startsWith("The mark for a.jpg wasn't saved."), qPrintable(rig.notices[0]));
        QVERIFY(failed(a, "flag-pick", 2));
        QVERIFY(rig.culling->toldSince(rig.ids[0]).startsWith("The mark for a.jpg wasn't saved."));
        QVERIFY(failed(b, "rate-3", 3));
        QVERIFY2(rig.notices[2].startsWith("The mark for b.jpg wasn't saved."), qPrintable(rig.notices[2])); // what is spoken: the new one
        QVERIFY(rig.culling->toldSince(rig.ids[0]).startsWith("The marks for a.jpg and 1 other photo weren't saved."));
        QVERIFY(failed(c, "rate-3", 4));
        const QString all = rig.culling->toldSince(rig.ids[0]);
        QVERIFY2(all.startsWith("The marks for a.jpg and 2 other photos weren't saved.") && all.count("can't record this change") == 1, qPrintable(all));
        QVERIFY(rig.culling->toldSince(rig.ids[3]).startsWith("The mark for c.jpg wasn't saved.")); // the user closed the notice before this one
        QCOMPARE(rig.culling->toldSince(rig.ids[0]), QString());
    }
    // Different reasons are all given, and the files that were kept are all named, whichever write they come from.
    void whatIsToldNamesReasonsAndFiles() {
        Rig rig;
        const QString a = rig.photo("a.jpg"), b = rig.photo("b.jpg"), c = rig.photo("c.jpg");
        rig.install(); rig.start(); rig.open(a);
        const auto says = [&](std::vector<sidecar::PhotoResult> photos) {
            sidecar::WriteResult result;
            result.id = 1000000;
            result.photos = std::move(photos);
            emit rig.service->finished(result);
        };
        const auto kept = [](const QString& photo, sidecar::Code code, const QString& file) {
            sidecar::PhotoResult one{photo, code, file};
            one.marks = xmp::Marks{};
            return one;
        };
        says({{a, sidecar::Code::ReadOnly}, {b, sidecar::Code::Failed}, {c, sidecar::Code::ReadOnly}});
        QTRY_COMPARE_WITH_TIMEOUT(rig.notices.size(), 1, kWait);
        QVERIFY2(rig.notices[0].startsWith("The marks for a.jpg and 2 other photos weren't saved.\na.jpg: The sidecar file is write-protected.")
            && rig.notices[0].contains("\nb.jpg: The drive refused it.") && rig.notices[0].count('\n') == 2, qPrintable(rig.notices[0]));
        rig.notices.clear(); rig.ids.clear();
        says({kept(a, sidecar::Code::WrittenOverEdit, rig.file("kept-a.xmp")), kept(b, sidecar::Code::WrittenOverEdit, rig.file("kept-b.xmp"))});
        QTRY_COMPARE_WITH_TIMEOUT(rig.notices.size(), 1, kWait);
        QVERIFY2(rig.notices[0].contains("a.jpg and 1 other photo") && rig.notices[0].endsWith(": kept-a.xmp, kept-b.xmp."), qPrintable(rig.notices[0]));
        says({kept(b, sidecar::Code::WrittenNotChecked, rig.file("old-b.xmp")), kept(c, sidecar::Code::WrittenOverEdit, rig.file("kept-c.xmp"))});
        QTRY_COMPARE_WITH_TIMEOUT(rig.notices.size(), 3, kWait);
        QVERIFY2(rig.culling->toldSince(rig.ids[0]).endsWith(": kept-a.xmp, kept-b.xmp, kept-c.xmp."), qPrintable(rig.culling->toldSince(rig.ids[0])));
        const QString unchecked = rig.notices[1].contains("old-b.xmp") ? rig.notices[1] : rig.notices[2];
        QVERIFY2(unchecked.startsWith("Your mark for b.jpg is saved.") && unchecked.contains("as old-b.xmp,"), qPrintable(unchecked));
    }
    // A rejection inside a file ended with a 0, and another file couldn't be read.
    void starsThatCouldntBeReadAreTold() {
        Rig rig;
        const QString a = rig.photo("a.jpg"), b = rig.photo("b.jpg"), c = rig.photo("c.jpg");
        rig.install(); rig.start(); rig.open(a);
        const auto says = [&](std::vector<sidecar::PhotoResult> photos) {
            sidecar::WriteResult result;
            result.id = 1000000;
            result.photos = std::move(photos);
            emit rig.service->finished(result);
        };
        sidecar::PhotoResult unread{a, sidecar::Code::Written}, read{b, sidecar::Code::Written};
        unread.marks = read.marks = xmp::Marks{};
        unread.starsUnread = true;
        unread.sidecars << rig.file("a.xmp");
        sidecar::PhotoResult half = unread;
        half.photo = rig.file("a.CR2");
        says({unread, half, read});                                      // the two halves are one photo
        QTRY_COMPARE_WITH_TIMEOUT(rig.notices.size(), 1, kWait);
        QVERIFY2(rig.notices[0].startsWith("Your mark for a.jpg is saved without stars,"), qPrintable(rig.notices[0]));
        unread.photo = c;
        says({unread});
        QTRY_COMPARE_WITH_TIMEOUT(rig.notices.size(), 2, kWait);
        QVERIFY2(rig.culling->toldSince(rig.ids[0]).startsWith("Your marks for a.jpg and 1 other photo are saved without stars,"), qPrintable(rig.culling->toldSince(rig.ids[0])));
    }
    // Too much is waiting already. The selection gets the mark as a whole or not at all.
    void aSelectionThatFindsNoRoomIsRefusedAsAWhole() {
        QSemaphore gate{0};                                              // outlives the writes
        Rig rig;
        rig.install();
        const QString a = rig.photo("a.jpg", rejectedInside()), b = rig.photo("b.jpg"), c = rig.photo("c.jpg");
        QStringList others;
        for (int i = 0; i < 4; ++i) others << rig.photo(QString("p%1.jpg").arg(i));
        rig.start();
        rig.culling->setPaceForTesting({1, 1, 1, 10000, 3});
        rig.open(a);
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->marksOf(a).value("rejected").toBool(), kWait);
        const auto release = qScopeGuard([&] { gate.release(1000); });
        holdWrites(gate);
        QCOMPARE(rig.culling->mark("rate-3", others), 1);                // three are with the service, and one waits
        QSignalSpy marked(rig.culling.get(), &CullingController::marked);
        QCOMPARE(rig.culling->mark("flag-pick", {a, b, c}), 0);
        QCOMPARE(marked.size(), 0); QCOMPARE(rig.culling->unsaved(), 4);
        QVERIFY(rig.culling->marksOf(a).value("rejected").toBool());
        QVERIFY(!rig.culling->marksOf(b).value("picked").toBool() && !rig.culling->marksOf(c).value("picked").toBool());
        QTRY_COMPARE_WITH_TIMEOUT(rig.notices.size(), 1, kWait);
        QVERIFY2(rig.notices[0].startsWith("The marks for a.jpg and 2 other photos weren't saved. Too many changes"), qPrintable(rig.notices[0]));
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QCOMPARE(rig.written(others[3]), std::optional<std::int8_t>(3));
        QCOMPARE(rig.culling->mark("flag-pick", {a, b, c}), 1);
        QCOMPARE(marked.size(), 1); QCOMPARE(marked[0][2].toInt(), 3);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        for (const QString& photo : {a, b, c}) QVERIFY(rig.culling->marksOf(photo).value("picked").toBool());
        QCOMPARE(rig.notices.size(), 1); QVERIFY(rig.photosAreUntouched());
    }
    // The service takes no more for now. The mark shows and waits, and nobody hears of it.
    void aFullServiceIsAskedAgain() {
        QSemaphore gate{0};                                              // outlives the writes
        Rig rig;
        const QString a = rig.photo("a.jpg"), b = rig.photo("b.jpg"), c = rig.photo("c.jpg");
        rig.install(); rig.start(2); rig.open(a);
        const auto release = qScopeGuard([&] { gate.release(1000); });
        holdWrites(gate);
        for (const QString& photo : {a, b, c}) QCOMPARE(rig.culling->mark("rate-3", {photo}), 1);
        QCOMPARE(rig.rating(c), 3); QVERIFY(!rig.service->pendingEdit(c)); QCOMPARE(rig.culling->unsaved(), 3);
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        for (const QString& photo : {a, b, c}) { QCOMPARE(rig.rating(photo), 3); QCOMPARE(rig.written(photo), std::optional<std::int8_t>(3)); }
        QCOMPARE(rig.notices.size(), 0);
    }
    // The drive reports an error and the marks are saved all the same: they show, and the user reads about the drive once.
    void aSavedMarkStaysWhenTheDriveReportsAnError() {
        Rig rig;
        const QString photo = rig.photo("a.jpg");
        rig.install(); rig.start(); rig.open(photo);
        QList<bool> stays;
        connect(rig.culling.get(), &CullingController::notice, rig.culling.get(), [&stays](const QString&, bool, bool keep) { stays << keep; });
        copy_safety::setFaultHookForTesting([media = rig.media()](FaultPoint point, const QString& path, qint64) {
            return (point == FaultPoint::SyncName || point == FaultPoint::SyncFolder) && QDir::fromNativeSeparators(path).startsWith(media);
        });
        QVERIFY(rig.culling->markShown("rate-3"));
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QCOMPARE(rig.notices.size(), 1);
        QVERIFY2(rig.notices[0].contains("Your change is saved, but the drive reported an error"), qPrintable(rig.notices[0]));
        QCOMPARE(stays, QList<bool>{true});
        QCOMPARE(rig.rating(photo), 3);
        QCOMPARE(rig.written(photo), std::optional<std::int8_t>(3));
        QVERIFY(rig.culling->markShown("rate-4"));
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QCOMPARE(rig.rating(photo), 4); QCOMPARE(rig.notices.size(), 1);
    }
    // A drive that has gone is noticed. Until the marks are saved, each question whether the session may end gets a no, and nothing waits
    // in the answer.
    void aDriveThatDoesntAnswerIsNoticed() {
        QSemaphore gate{0};                                              // outlives the writes
        Rig rig;
        const QString photo = rig.photo("a.jpg");
        rig.install(); rig.start(); rig.open(photo);
        rig.culling->setStalledAfterForTesting(50);
        QVERIFY(!rig.culling->holdSessionEnd());                         // nothing to save
        const auto release = qScopeGuard([&] { gate.release(1000); });   // before the rig goes, and the hook with it
        holdWrites(gate);
        QSignalSpy stalled(rig.culling.get(), &CullingController::stalledChanged);
        QVERIFY(rig.culling->markShown("rate-3"));
        QVERIFY(rig.culling->saving() && !rig.culling->stalled());
        QVERIFY(rig.culling->holdSessionEnd()); QVERIFY(rig.culling->holdSessionEnd());
        QVERIFY(rig.culling->saving() && !rig.culling->stalled());       // it came back at once
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->stalled(), kWait);
        QVERIFY(rig.culling->holdSessionEnd());                          // only the person gives the marks up
        gate.release(1000);                                              // the drive is back
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QVERIFY(!rig.culling->stalled()); QCOMPARE(stalled.size(), 2);
        QVERIFY(!rig.culling->holdSessionEnd());
        QCOMPARE(rig.written(photo), std::optional<std::int8_t>(3));
    }
    // Only what was read or written shows that the drive works, not that the helper program gave up once more.
    void aHelperThatGivesUpIsNoSign() {
        QSemaphore gate{0};                                              // outlives the writes
        Rig rig;
        const QString a = rig.photo("a.jpg"), b = rig.photo("b.jpg");
        rig.install(); rig.start(); rig.open(a);
        rig.culling->setStalledAfterForTesting(50);
        const auto release = qScopeGuard([&] { gate.release(1000); });
        holdWrites(gate);
        QCOMPARE(rig.culling->mark("rate-3", {a}), 1);
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->stalled(), kWait);
        sidecar::WriteResult other;                                      // as if it came from the service
        other.id = 1000000;
        other.photos.push_back({b, sidecar::Code::WorkerFailed});
        emit rig.service->finished(other);
        QVERIFY(rig.culling->stalled());
        other.photos.push_back({b, sidecar::Code::Missing});
        emit rig.service->finished(other);
        QVERIFY(!rig.culling->stalled());
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QCOMPARE(rig.written(a), std::optional<std::int8_t>(3));
    }
    // A large selection goes to the service in portions. Each one that ends is safe, and a sign that the drive works.
    void theFirstPortionsAreSafeEarly() {
        QSemaphore gate{0};                                              // outlives the writes
        Rig rig;
        QStringList photos;
        for (int i = 0; i < 12; ++i) photos << rig.photo(QString("p%1.jpg").arg(i, 2, 10, QLatin1Char('0')));
        rig.install(); rig.start(); rig.open(photos[0]);
        rig.culling->setStalledAfterForTesting(300);
        rig.culling->setPaceForTesting({2, 2, 2});
        const auto release = qScopeGuard([&] { gate.release(1000); });
        holdWrites(gate);
        QSignalSpy finished(rig.service.get(), &SidecarService::finished);
        QSignalSpy stalled(rig.culling.get(), &CullingController::stalledChanged);
        QCOMPARE(rig.culling->mark("rate-3", photos), 1);
        QCOMPARE(rig.culling->unsaved(), 12);
        for (const QString& photo : std::as_const(photos)) QCOMPARE(rig.rating(photo), 3); // all of them show it at once
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->stalled(), kWait);
        QVERIFY(QTest::qWaitFor([&] { if (finished.isEmpty() && gate.available() == 0) gate.release(); return !finished.isEmpty(); }, kWait));
        QVERIFY(stalled.size() >= 2);                                    // it was taken back
        QVERIFY(rig.culling->saving()); QVERIFY(rig.culling->unsaved() < 12);
        QCOMPARE(rig.written(photos[0]), std::optional<std::int8_t>(3)); QCOMPARE(rig.written(photos[1]), std::optional<std::int8_t>(3));
        QCOMPARE(rig.written(photos[11]), std::optional<std::int8_t>()); QCOMPARE(rig.rating(photos[11]), 3);
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QVERIFY(!rig.culling->stalled()); QCOMPARE(finished.size(), 6); QCOMPARE(rig.culling->unsaved(), 0);
        for (const QString& photo : std::as_const(photos)) { QCOMPARE(rig.rating(photo), 3); QCOMPARE(rig.written(photo), std::optional<std::int8_t>(3)); }
        QCOMPARE(rig.notices.size(), 0); QVERIFY(rig.photosAreUntouched());
    }
    // Keys that come while the portions are being written: the last one counts for each photo. The same selection again changes what
    // still waits, instead of writing everything twice.
    void aLaterMarkWinsOverPortions() {
        QSemaphore gate{0};                                              // outlives the writes
        Rig rig;
        QStringList photos;
        for (int i = 0; i < 12; ++i) photos << rig.photo(QString("p%1.jpg").arg(i, 2, 10, QLatin1Char('0')));
        rig.install(); rig.start(); rig.open(photos[0]);
        rig.culling->setPaceForTesting({2, 2, 2});
        const auto release = qScopeGuard([&] { gate.release(1000); });
        holdWrites(gate);
        QSignalSpy finished(rig.service.get(), &SidecarService::finished);
        QCOMPARE(rig.culling->mark("rate-3", photos), 1);
        QCOMPARE(rig.culling->mark("rate-5", photos), 1);
        QCOMPARE(rig.culling->mark("rate-1", {photos[11]}), 1);          // it waits behind the others
        QCOMPARE(rig.culling->mark("flag-pick", {photos[0]}), 1);
        const auto right = [&] {
            for (int i = 0; i < 12; ++i) if (rig.rating(photos[i]) != (i == 11 ? 1 : 5)) return false;
            return rig.culling->marksOf(photos[0]).value("picked").toBool() && !rig.culling->marksOf(photos[1]).value("picked").toBool();
        };
        QVERIFY(right()); QCOMPARE(rig.culling->unsaved(), 12);
        gate.release(1000);
        bool always = true;                                              // no older mark comes back in between
        QVERIFY(QTest::qWaitFor([&] { always = always && right(); return !rig.culling->saving(); }, kWait));
        QVERIFY(always && right());
        QCOMPARE(finished.size(), 11);                                   // six portions, the three that had gone already once more, and two photos
        for (int i = 0; i < 12; ++i) QCOMPARE(rig.written(photos[i]), std::optional<std::int8_t>(i == 11 ? 1 : 5));
        QCOMPARE(rig.notices.size(), 0);
    }
    // Nothing can be recorded. The portions that wait aren't tried one after the other, and it is one notice about all photos.
    void portionsThatCannotBeWrittenAreTakenBackTogether() {
        Rig rig;                                                         // without a journal
        QStringList photos;
        for (int i = 0; i < 12; ++i) photos << rig.photo(QString("p%1.jpg").arg(i, 2, 10, QLatin1Char('0')));
        rig.start(); rig.open(photos[0]);
        rig.culling->setPaceForTesting({2, 2, 2});
        QSignalSpy finished(rig.service.get(), &SidecarService::finished);
        QCOMPARE(rig.culling->mark("rate-3", photos), 1);
        QCOMPARE(rig.rating(photos[11]), 3);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QCOMPARE(finished.size(), 3);
        for (const QString& photo : std::as_const(photos)) QVERIFY(rig.rating(photo) != 3);
        QVERIFY(!rig.ids.isEmpty());
        const QString all = rig.culling->toldSince(rig.ids[0]);
        QVERIFY2(all.startsWith("The marks for p00.jpg and 11 other photos weren't saved.") && all.count("can't record this change") == 1, qPrintable(all));
        QCOMPARE(rig.culling->unsaved(), 0); QCOMPARE(rig.culling->reviewed(), 0);
    }
    // A portion should take about as long as the last one should have: large ones on a fast drive, small ones on a slow one.
    void portionsFollowTheSpeed_data() {
        QTest::addColumn<int>("first"); QTest::addColumn<int>("ms"); QTest::addColumn<int>("photos"); QTest::addColumn<QList<int>>("sizes");
        QTest::newRow("a fast drive") << 2 << 100000000 << 30 << QList<int>{2, 2, 2, 4, 4, 8, 8};
        QTest::newRow("a slow drive") << 4 << 0 << 14 << QList<int>{4, 4, 4, 1, 1};
    }
    void portionsFollowTheSpeed() {
        QFETCH(int, first); QFETCH(int, ms); QFETCH(int, photos); QFETCH(QList<int>, sizes);
        Rig rig;
        QStringList all;
        for (int i = 0; i < photos; ++i) all << rig.photo(QString("p%1.jpg").arg(i, 2, 10, QLatin1Char('0')));
        rig.install(); rig.start(); rig.open(all[0]);
        rig.culling->setPaceForTesting({first, 1, 8, ms});
        QList<int> were;
        connect(rig.service.get(), &SidecarService::finished, rig.culling.get(), [&were](const sidecar::WriteResult& result) { were << int(result.photos.size()); });
        QCOMPARE(rig.culling->mark("rate-3", all), 1);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QCOMPARE(were, sizes);
        for (const QString& photo : std::as_const(all)) QCOMPARE(rig.written(photo), std::optional<std::int8_t>(3));
    }
    // A selection that is sorted by type has all JPEG files before the first RAW file. The two of one photo are written together.
    void aPairIsNeverSplit() {
        Rig rig;
        QStringList photos;
        for (const char* name : {"a.jpg", "b.jpg", "c.jpg"}) photos << rig.photo(name);
        for (const char* name : {"a.CR2", "b.CR2"}) photos << rig.photo(name, kPlainRaw);
        rig.install(); rig.start(); rig.open(photos[0]);
        rig.culling->setPaceForTesting({1, 1, 1});
        QStringList were;
        connect(rig.service.get(), &SidecarService::finished, rig.culling.get(), [&were](const sidecar::WriteResult& result) {
            QStringList names;
            for (const auto& one : result.photos) names << QFileInfo(one.photo).fileName();
            were << names.join(QLatin1Char('+'));
        });
        QCOMPARE(rig.culling->mark("rate-3", photos), 1);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QCOMPARE(were, QStringList({"a.jpg+a.CR2", "b.jpg+b.CR2", "c.jpg"}));
        for (const QString& photo : std::as_const(photos)) QCOMPARE(rig.rating(photo), 3);
        QVERIFY(rig.photosAreUntouched());
    }
    // The folder is gone: the rest isn't tried portion by portion. A sidecar that can't be read is no reason to give the others up.
    void onlyAFolderThatIsGoneEndsTheRest_data() { QTest::addColumn<bool>("gone"); QTest::newRow("the folder is gone") << true; QTest::newRow("some sidecars can't be read") << false; }
    void onlyAFolderThatIsGoneEndsTheRest() {
        QFETCH(bool, gone);
        Rig rig;
        QStringList photos;
        for (int i = 0; i < 12; ++i) photos << rig.photo(QString("p%1.jpg").arg(i, 2, 10, QLatin1Char('0')));
        rig.install(); rig.start(); rig.open(photos[0]);
        rig.culling->setPaceForTesting({2, 2, 2});
        if (gone) {
            QVERIFY(rig.temp.isValid() && rig.media().startsWith(rig.temp.path() + '/'));
            QTRY_VERIFY_WITH_TIMEOUT(QDir(rig.media()).removeRecursively(), kWait); // a reader may still have it open
        } else for (int i = 0; i < 8; ++i) {
            const QString sidecar = rig.file(QString("p%1.xmp").arg(i, 2, 10, QLatin1Char('0')));
            QVERIFY(writeBytes(sidecar, sample("lightroom-attributes")));
            QVERIFY(QFile::setPermissions(sidecar, QFile::WriteOwner | QFile::WriteUser)); // one without any right counts as write-protected
            if (QFile file(sidecar); file.open(QIODevice::ReadOnly)) QSKIP("this account or system can read every file");
        }
        QSignalSpy finished(rig.service.get(), &SidecarService::finished);
        QCOMPARE(rig.culling->mark("rate-3", photos), 1);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QCOMPARE(finished.size(), gone ? 3 : 6);
        QCOMPARE(rig.culling->unsaved(), 0);
        QVERIFY(!rig.ids.isEmpty());
        const QString all = rig.culling->toldSince(rig.ids[0]);
        QVERIFY2(all.startsWith(QString("The marks for p00.jpg and %1 other photos weren't saved.").arg(gone ? 11 : 7)) && all.count("can't be read") == 1, qPrintable(all));
        QVERIFY(rig.rating(photos[0]) != 3);
        if (!gone) for (int i = 8; i < 12; ++i) QCOMPARE(rig.written(photos[i]), std::optional<std::int8_t>(3));
    }
    // What is saved later is no longer lost, and the notice stops saying so. Another kind of mark doesn't make up for it.
    void aLaterMarkMakesUpForALostOne() {
        Rig rig;                                                         // without a journal
        const QString a = rig.photo("a.jpg"), b = rig.photo("b.jpg");
        rig.start(); rig.open(a);
        const auto marked = [&](const char* command, const QStringList& photos) {
            return rig.culling->mark(command, photos) == 1 && QTest::qWaitFor([&] { return !rig.culling->saving(); }, kWait);
        };
        QVERIFY(marked("rate-3", {a, b}));
        QCOMPARE(rig.notices.size(), 1);
        const int id = rig.ids[0];
        QVERIFY(rig.culling->toldSince(id).startsWith("The marks for a.jpg and 1 other photo weren't saved."));
        rig.install();                                                   // the journal works again
        QSignalSpy news(rig.culling.get(), &CullingController::lostChanged);
        QVERIFY(marked("flag-pick", {a, b}));
        QCOMPARE(news.size(), 0);
        QVERIFY(rig.culling->toldSince(id).startsWith("The marks for a.jpg and 1 other photo weren't saved."));
        QVERIFY(marked("rate-4", {a}));
        QCOMPARE(news.size(), 1);
        QVERIFY2(rig.culling->toldSince(id).startsWith("The mark for b.jpg wasn't saved."), qPrintable(rig.culling->toldSince(id)));
        QVERIFY(marked("rate-5", {b}));
        QCOMPARE(news.size(), 2);
        QCOMPARE(rig.culling->toldSince(id), QString());
        QCOMPARE(rig.notices.size(), 1);
    }
    // A lost mark that is still to be read holds the session up after a no, but never an app that closes.
    void nothingHoldsTheSessionUpOnceTheAppCloses() {
        Rig rig;                                                         // without a journal
        const QString photo = rig.photo("a.jpg");
        rig.start(); rig.open(photo);
        QCOMPARE(rig.culling->mark("rate-3", {photo}), 1);
        QVERIFY(rig.culling->holdSessionEnd());
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QVERIFY(rig.culling->stillLost(rig.ids.value(0))); QVERIFY(rig.culling->holdSessionEnd());
        QVERIFY(QMetaObject::invokeMethod(QCoreApplication::instance(), "aboutToQuit", Qt::DirectConnection));
        QVERIFY(!rig.culling->holdSessionEnd());
    }
    // What still waits here when the app closes is written in the order of the marks, for as long as there is time, and a photo that was
    // marked several times is written once. Where a RAW file was marked between two marks of its JPEG, the last key wins for both.
    void whatWaitsIsWrittenWhenTheAppCloses() {
        QSemaphore gate{0};                                              // outlives the writes
        Rig rig;
        QStringList photos;
        for (int i = 0; i < 12; ++i) photos << rig.photo(QString("p%1.jpg").arg(i, 2, 10, QLatin1Char('0')));
        const QString raw = rig.photo("IMG.CR2", kPlainRaw), jpg = rig.photo("IMG.jpg");
        rig.install(); rig.start(); rig.open(photos[0]);
        rig.culling->setPaceForTesting({2, 2, 2});
        const auto release = qScopeGuard([&] { gate.release(1000); });
        holdWrites(gate);
        QStringList order;
        QObject::connect(rig.service.get(), &SidecarService::finished, rig.culling.get(), [&](const sidecar::WriteResult& result) {
            for (const auto& one : result.photos) order << QFileInfo(one.photo).fileName() + (sidecar::landed(one.code) ? "" : " failed");
        });
        QCOMPARE(rig.culling->mark("rate-3", photos), 1);                // the service has the first six
        QCOMPARE(rig.culling->mark("label-red", {photos[7], photos[11]}), 1);
        QCOMPARE(rig.culling->mark("rate-5", {photos[7]}), 1);
        QCOMPARE(rig.culling->mark("rate-2", {jpg}), 1);
        QCOMPARE(rig.culling->mark("rate-4", {raw}), 1);
        QCOMPARE(rig.culling->mark("label-green", {jpg}), 1);
        QCOMPARE(rig.culling->unsaved(), 14); QVERIFY(order.isEmpty());
        gate.release(1000);
        QVERIFY(QMetaObject::invokeMethod(QCoreApplication::instance(), "aboutToQuit", Qt::DirectConnection));
        QCoreApplication::sendPostedEvents(rig.service.get(), QEvent::MetaCall); // what the service has to say about it
        const QStringList names{"p00.jpg", "p01.jpg", "p02.jpg", "p03.jpg", "p04.jpg", "p05.jpg", "p06.jpg", "p08.jpg", "p09.jpg", "p10.jpg", "p11.jpg", "p07.jpg", "IMG.jpg", "IMG.CR2", "IMG.jpg"};
        QCOMPARE(order, names);
        QCOMPARE(rig.culling->unsaved(), 0);
        rig.culling.reset(); rig.service.reset(); rig.start();           // as after the next start
        for (int i = 0; i < 12; ++i) QCOMPARE(rig.written(photos[i]), std::optional<std::int8_t>(i == 7 ? 5 : 3));
        const auto said = rig.service->reader()({photos[7], photos[11], photos[10], raw, jpg}, {});
        QCOMPARE(said.size(), std::size_t(5));
        QCOMPARE(said[0].marks.label, xmp::Label::Red); QCOMPARE(said[1].marks.label, xmp::Label::Red); QCOMPARE(said[2].marks.label, xmp::Label::None);
        for (const std::size_t i : {3u, 4u}) { QCOMPARE(said[i].marks.stars, 4); QCOMPARE(said[i].marks.label, xmp::Label::Green); }
        QCOMPARE(rig.notices.size(), 0); QVERIFY(rig.photosAreUntouched());
    }
    // A later mark that is saved takes an older one off the notice if nothing is left to do about it, and only then.
    void whatMakesUpForALostMark_data() {
        QTest::addColumn<QString>("photo"); QTest::addColumn<QString>("lost"); QTest::addColumn<QString>("later"); QTest::addColumn<bool>("gone");
        QTest::newRow("stars end a rejection") << "plain" << "flag-reject" << "rate-3" << true;
        QTest::newRow("a rejection replaces a pick") << "plain" << "flag-pick" << "flag-reject" << true;
        QTest::newRow("stars aren't a pick") << "plain" << "flag-pick" << "rate-3" << false;
        QTest::newRow("a pick brings a 0 that nobody asked for") << "rejected inside" << "rate-3" << "flag-pick" << false;
        QTest::newRow("the other half of a pair") << "pair" << "rate-3" << "rate-4" << true;
        QTest::newRow("the other half has a sidecar of its own too") << "pair with two sidecars" << "rate-3" << "rate-4" << false;
    }
    void whatMakesUpForALostMark() {
        QFETCH(QString, photo); QFETCH(QString, lost); QFETCH(QString, later); QFETCH(bool, gone);
        Rig rig;                                                         // without a journal
        const QString first = photo == "rejected inside" ? rig.photo("IMG.jpg", rejectedInside()) : rig.photo("IMG.jpg");
        QStringList all{first};
        if (photo.startsWith("pair")) all << rig.photo("IMG.CR2", kPlainRaw);
        if (photo == "pair with two sidecars") for (const char* name : {"IMG.xmp", "IMG.CR2.xmp"}) QVERIFY(writeBytes(rig.file(name), sample("lightroom-attributes")));
        rig.start(); rig.open(first);
        QTRY_COMPARE_WITH_TIMEOUT(rig.culling->total(), int(all.size()), kWait);
        if (photo == "rejected inside") QTRY_VERIFY_WITH_TIMEOUT(rig.culling->marksOf(first).value("rejected").toBool(), kWait);
        QCOMPARE(rig.culling->mark(lost, all), 1);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving() && !rig.ids.isEmpty(), kWait);
        const int id = rig.ids[0];
        QVERIFY(rig.culling->stillLost(id));
        rig.install();                                                   // the journal works again
        QSignalSpy finished(rig.service.get(), &SidecarService::finished);
        QCOMPARE(rig.culling->mark(later, {first}), 1);
        QTRY_VERIFY_WITH_TIMEOUT(!finished.isEmpty() && !rig.culling->saving(), kWait);
        QCOMPARE(rig.culling->stillLost(id), !gone);
        QCOMPARE(rig.culling->toldSince(id).isEmpty(), gone);
        QCOMPARE(rig.ids.size(), 1); QVERIFY(rig.photosAreUntouched());
    }
    // 3 and then P at once, on a photo whose only rejection is inside it. The pick leaves the stars alone that were written before it. If
    // their write fails, they are lost and said to be so, and no number comes along with the pick that looks like one somebody asked for.
    void aPickLeavesTheStarsBeforeIt_data() { QTest::addColumn<bool>("fails"); QTest::newRow("all goes well") << false; QTest::newRow("the stars fail on their own") << true; }
    void aPickLeavesTheStarsBeforeIt() {
        QFETCH(bool, fails);
        QSemaphore gate{0};                                              // these outlive the writes
        std::atomic_int began{0};
        std::atomic_bool broken{fails};
        Rig rig;
        const QString photo = rig.photo("IMG.jpg", rejectedInside());
        rig.install(); rig.start(); rig.open(photo);
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->marksOf(photo).value("rejected").toBool(), kWait);
        const auto release = qScopeGuard([&] { gate.release(1000); });
        QSignalSpy finished(rig.service.get(), &SidecarService::finished);
        journal::detail::setHookForTesting([&](Point point, const QString&) { if (point == Point::IntentsDurable) { ++began; gate.tryAcquire(1, 4 * kWait); } return false; });
        copy_safety::setFaultHookForTesting([&broken](FaultPoint point, const QString&, qint64) { return broken && point == FaultPoint::Replace; });
        const auto shows = [&](int stars) { return rig.rating(photo) == stars && rig.culling->marksOf(photo).value("picked").toBool(); };
        QVERIFY(rig.culling->markShown("rate-3"));
        QTRY_COMPARE_WITH_TIMEOUT(began.load(), 1, kWait);               // so the pick is a write of its own
        QVERIFY(rig.culling->markShown("flag-pick"));
        QVERIFY(shows(3));
        gate.release();
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, kWait);
        QVERIFY(shows(fails ? 0 : 3));
        broken = false;
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QCOMPARE(finished.size(), 2);
        QVERIFY(shows(fails ? 0 : 3));
        QCOMPARE(rig.written(photo), std::optional<std::int8_t>(std::int8_t(fails ? 0 : 3)));
        QCOMPARE(rig.culling->stillLost(0), fails);
        QVERIFY(rig.photosAreUntouched());
    }
    // The sidecar says rejected and keeps 4 stars. It hasn't been read yet when the key comes: the grid's rating is known, and that is -1.
    void aRejectionEndsBeforeItsSidecarWasRead_data() { QTest::addColumn<QString>("key"); QTest::newRow("U") << "flag-none"; QTest::newRow("P") << "flag-pick"; }
    void aRejectionEndsBeforeItsSidecarWasRead() {
        QFETCH(QString, key);
        QSemaphore reads{0};                                             // outlives the service
        std::atomic_bool held{false};
        Rig rig;
        const QString photo = rig.photo("IMG.jpg");
        rig.beforeRead = [&] { if (held) reads.tryAcquire(1, 4 * kWait); };
        rig.install(); rig.start(); rig.open(photo);
        for (const char* first : {"rate-4", "flag-reject"}) QCOMPARE(rig.culling->mark(first, {photo}), 1);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QCOMPARE(rig.written(photo), std::optional<std::int8_t>(-1));
        rig.culling.reset(); rig.service.reset();
        MetaKeys keys;
        keys.state = MetaState::Ready; keys.rating = std::int8_t(-1);    // as the grid has it from the sidecar
        MetadataKeyCache::instance().store(directory_scan::keyFor(photo), std::uintmax_t(QFileInfo(photo).size()),
            std::int64_t(std::filesystem::last_write_time(directory_scan::nativePath(photo)).time_since_epoch().count()), keys);
        const auto release = qScopeGuard([&] { held = false; reads.release(1000); });
        held = true;
        rig.start(); rig.open(photo);
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->marksOf(photo).contains("rating"), kWait); // what is inside the photo has been read, and that is no rejection
        QVERIFY(!rig.culling->marksOf(photo).value("rejected").toBool() && !rig.culling->marksOf(photo).value("noneInSidecars").toBool());
        QVERIFY(rig.culling->markShown(key));
        QVERIFY(!rig.culling->marksOf(photo).value("rejected").toBool());  // at once
        QVERIFY(rig.culling->marksOf(photo).value("rejectionEnds").toBool()); // so the grid's own -1 counts no more
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QCOMPARE(rig.rating(photo), 4);                                  // the result has them, and nothing has been read yet
        QCOMPARE(rig.culling->marksOf(photo).value("picked").toBool(), key == "flag-pick");
        QVERIFY(!rig.culling->marksOf(photo).value("rejectionEnds").toBool());
        held = false; reads.release(1000);
        QCOMPARE(rig.written(photo), std::optional<std::int8_t>(4));
        QVERIFY(rig.photosAreUntouched());
    }
    // A 3 was lost. P and then U on the photo, which is rejected inside, bring a 0 that nobody asked for. The 3 stays in the notice.
    void aZeroThatNobodyAskedForMakesUpForNothing() {
        Rig rig;                                                         // without a journal
        const QString photo = rig.photo("IMG.jpg", rejectedInside());
        rig.start(); rig.open(photo);
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->marksOf(photo).value("rejected").toBool(), kWait);
        QCOMPARE(rig.culling->mark("rate-3", {photo}), 1);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving() && !rig.ids.isEmpty(), kWait);
        rig.install();                                                   // the journal works again
        for (const char* key : {"flag-pick", "flag-none"}) QCOMPARE(rig.culling->mark(key, {photo}), 1);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QCOMPARE(rig.written(photo), std::optional<std::int8_t>(0));     // or the rejection inside would go on in the grid
        QVERIFY(rig.culling->stillLost(rig.ids[0]));
        QVERIFY(rig.culling->toldSince(rig.ids[0]).startsWith("The mark for IMG.jpg wasn't saved."));
    }
    // A pair, before the folder is listed and with no sidecar read: the controller doesn't know that the two belong together, nor what is
    // inside the other one. The file has to be right all the same.
    void whatIsWrittenDoesntDependOnWhatWasRead_data() {
        QTest::addColumn<QByteArray>("rawFile"); QTest::addColumn<QByteArray>("jpgFile"); QTest::addColumn<QStringList>("steps");
        QTest::addColumn<int>("stars"); QTest::addColumn<bool>("picked");
        Exif four;
        four.rating = 4;
        const QByteArray plain = photoBytes(), raw = kPlainRaw, rated = tiffBlock(four);
        QTest::newRow("3 on the RAW, P on the JPEG") << raw << rejectedInside() << QStringList{"raw rate-3", "jpg flag-pick"} << 3 << true;
        QTest::newRow("3 on the RAW, saved, P on the JPEG") << raw << rejectedInside() << QStringList{"raw rate-3", "saved", "jpg flag-pick"} << 3 << true;
        QTest::newRow("3 on the RAW, to another folder and back, P on the JPEG") << raw << rejectedInside() << QStringList{"hold", "raw rate-3", "away", "jpg flag-pick"} << 3 << true;
        QTest::newRow("P on the JPEG comes first, the RAW has 4 inside") << rated << rejectedInside() << QStringList{"jpg flag-pick"} << 4 << true;
        QTest::newRow("X on the JPEG, saved, U, the RAW has 4 inside") << rated << plain << QStringList{"jpg flag-reject", "saved", "jpg flag-none"} << 4 << false;
        QTest::newRow("X on the JPEG, saved, U on the RAW, which has 4 inside") << rated << plain << QStringList{"jpg flag-reject", "saved", "raw flag-none"} << 4 << false;
    }
    void whatIsWrittenDoesntDependOnWhatWasRead() {
        QFETCH(QByteArray, rawFile); QFETCH(QByteArray, jpgFile); QFETCH(QStringList, steps); QFETCH(int, stars); QFETCH(bool, picked);
        QSemaphore reads{0}, writes{0};                                  // these outlive the service
        std::atomic_bool held{true};
        Rig rig;
        const QString raw = rig.photo("IMG.CR2", rawFile), jpg = rig.photo("IMG.jpg", jpgFile);
        rig.beforeRead = [&] { if (held) reads.tryAcquire(1, 4 * kWait); };
        rig.install(); rig.start();
        const auto release = qScopeGuard([&] { held = false; reads.release(1000); writes.release(1000); });
        rig.stepping = true;                                             // so the folder isn't listed
        rig.open(jpg);
        const bool rejected = jpgFile == rejectedInside();
        QTRY_VERIFY_WITH_TIMEOUT(!rejected || rig.culling->marksOf(jpg).value("rejected").toBool(), kWait);
        for (const QString& step : std::as_const(steps)) {
            if (step == "hold") holdWrites(writes);
            else if (step == "saved") QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
            else if (step == "away") {
                rig.folder = rig.temp.filePath("other"); rig.open({});
                rig.folder.clear(); rig.open(jpg);
                QTRY_VERIFY_WITH_TIMEOUT(!rejected || rig.culling->marksOf(jpg).value("rejected").toBool(), kWait);
            } else QCOMPARE(rig.culling->mark(step.section(' ', 1), {step.startsWith("raw") ? raw : jpg}), 1);
        }
        writes.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QCOMPARE(rig.culling->total(), 0);                               // it still isn't listed
        for (const QString& photo : {raw, jpg}) {                        // the result has both halves
            QCOMPARE(rig.rating(photo), stars);
            QCOMPARE(rig.culling->marksOf(photo).value("picked").toBool(), picked);
        }
        held = false; reads.release(1000);
        for (const QString& photo : {raw, jpg}) QCOMPARE(rig.written(photo), std::optional<std::int8_t>(std::int8_t(stars)));
        QVERIFY(rig.notices.isEmpty()); QVERIFY(rig.photosAreUntouched());
    }
    // The RAW file has a sidecar of its own, which hasn't been read. So nobody knows whether the two share one, and the second red is no
    // key that takes the first away.
    void aLabelIsOnlyTakenFromWhoHasIt() {
        QSemaphore reads{0}, writes{0};                                  // these outlive the service
        std::atomic_bool held{true};
        Rig rig;
        const QString raw = rig.photo("IMG.CR2", kPlainRaw), jpg = rig.photo("IMG.jpg");
        QVERIFY(writeBytes(rig.file("IMG.CR2.xmp"), sample("lightroom-attributes").replace("Red", "Blue")));
        rig.beforeRead = [&] { if (held) reads.tryAcquire(1, 4 * kWait); };
        rig.install(); rig.start();
        const auto release = qScopeGuard([&] { held = false; reads.release(1000); writes.release(1000); });
        rig.open(jpg);
        QTRY_COMPARE_WITH_TIMEOUT(rig.culling->total(), 2, kWait);
        holdWrites(writes);
        const auto label = [&](const QString& photo) { return rig.culling->marksOf(photo).value("labelId").toString(); };
        QCOMPARE(rig.culling->mark("label-red", {raw}), 1);
        QCOMPARE(rig.culling->mark("label-red", {jpg}), 1);
        QCOMPARE(label(jpg), QString("red"));
        writes.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QCOMPARE(label(raw), QString("red")); QCOMPARE(label(jpg), QString("red"));
        held = false; reads.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->progressKnown(), kWait);
        QCOMPARE(label(raw), QString("red")); QCOMPARE(label(jpg), QString("red"));
        QVERIFY(QFile::exists(rig.file("IMG.xmp")));
    }
    // A RAW file and its JPEG have one sidecar, so the last key wins there, whichever of the two it was pressed on. Both show it at once,
    // and both have it when all is written.
    void theLastKeyWinsForAPair_data() {
        QTest::addColumn<QByteArray>("rawFile"); QTest::addColumn<QByteArray>("jpgFile"); QTest::addColumn<QStringList>("keys");
        QTest::addColumn<int>("rating"); QTest::addColumn<bool>("picked"); QTest::addColumn<QString>("label");
        Exif four;
        four.rating = 4;
        const QByteArray plain = photoBytes(), raw = kPlainRaw;
        const auto row = [](const char* name, const QByteArray& rawFile, const QByteArray& jpgFile, const QStringList& keys, int rating, bool picked, const char* label) {
            QTest::newRow(name) << rawFile << jpgFile << keys << rating << picked << QString(label);
        };
        row("3 on the RAW, P on the JPEG", raw, rejectedInside(), {"raw rate-3", "jpg flag-pick"}, 3, true, "");
        row("3 on the RAW, P on both", raw, rejectedInside(), {"raw rate-3", "both flag-pick"}, 3, true, "");
        row("3 on the JPEG, 5 on the RAW, P on the JPEG", raw, rejectedInside(), {"jpg rate-3", "raw rate-5", "jpg flag-pick"}, 5, true, "");
        row("3 on the RAW, U on the JPEG", raw, rejectedInside(), {"raw rate-3", "jpg flag-none"}, 3, false, "");
        row("X on a RAW with 4 inside, P on the JPEG", tiffBlock(four), rejectedInside(), {"raw flag-reject", "jpg flag-pick"}, 4, true, "");
        row("P on the RAW, the JPEG is rejected inside", raw, rejectedInside(), {"raw flag-pick"}, 0, true, "");
        row("P on a RAW with 4 inside, the JPEG is rejected inside", tiffBlock(four), rejectedInside(), {"raw flag-pick"}, 4, true, "");
        row("P on the JPEG, and the RAW has 4 inside", tiffBlock(four), rejectedInside(), {"jpg flag-pick"}, 4, true, "");
        row("P on the RAW, X on the JPEG", raw, plain, {"raw flag-pick", "jpg flag-reject"}, -1, false, "");
        row("X on the JPEG, 2 on the RAW", raw, plain, {"jpg flag-reject", "raw rate-2"}, 2, false, "");
        row("red on the JPEG, green on the RAW, blue on the JPEG", raw, plain, {"jpg label-red", "raw label-green", "jpg label-blue"}, 0, false, "blue");
        row("red on the RAW, red again on the JPEG", raw, plain, {"raw label-red", "jpg label-red"}, 0, false, "");
    }
    void theLastKeyWinsForAPair() {
        QFETCH(QByteArray, rawFile); QFETCH(QByteArray, jpgFile); QFETCH(QStringList, keys);
        QFETCH(int, rating); QFETCH(bool, picked); QFETCH(QString, label);
        QSemaphore gate{0};                                              // outlives the writes
        Rig rig;
        const QString raw = rig.photo("IMG.CR2", rawFile), jpg = rig.photo("IMG.jpg", jpgFile);
        const QString other = rig.photo("other.jpg");                    // its mark makes the controller read the ratings inside all photos
        rig.install(); rig.start(); rig.open(jpg);
        QTRY_COMPARE_WITH_TIMEOUT(rig.culling->total(), 3, kWait);
        QCOMPARE(rig.culling->mark("rate-1", {other}), 1);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving() && rig.culling->progressKnown() && !rig.culling->counting(), kWait);
        if (jpgFile == rejectedInside()) QTRY_VERIFY_WITH_TIMEOUT(rig.culling->marksOf(jpg).value("rejected").toBool(), kWait);
        if (rawFile != kPlainRaw) QTRY_COMPARE_WITH_TIMEOUT(rig.rating(raw), 4, kWait);
        const auto release = qScopeGuard([&] { gate.release(1000); });
        holdWrites(gate);
        for (const QString& key : std::as_const(keys)) {
            const QString where = key.section(' ', 0, 0);
            QVERIFY(rig.culling->mark(key.section(' ', 1), where == "both" ? QStringList{raw, jpg} : QStringList{where == "raw" ? raw : jpg}) != 0);
        }
        const auto wrong = [&]() -> QString {
            for (const QString& photo : {raw, jpg}) {
                const QVariantMap marks = rig.culling->marksOf(photo);
                const int shown = marks.value("rejected").toBool() ? -1 : std::max(0, marks.value("rating", 0).toInt());
                if (shown != rating || marks.value("picked").toBool() != picked || marks.value("labelId").toString() != label)
                    return QStringLiteral("%1 shows %2, picked %3, label '%4'").arg(QFileInfo(photo).fileName()).arg(shown).arg(marks.value("picked").toBool()).arg(marks.value("labelId").toString());
            }
            return {};
        };
        QVERIFY2(wrong().isEmpty(), qPrintable("at once: " + wrong()));
        QStringList between;                                             // after each write, before the other half has been read
        QObject::connect(rig.service.get(), &SidecarService::finished, rig.culling.get(), [&] { between << wrong(); });
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QVERIFY2(std::all_of(between.begin(), between.end(), [](const QString& one) { return one.isEmpty(); }), qPrintable(between.join("; ")));
        QVERIFY2(wrong().isEmpty(), qPrintable("saved: " + wrong()));
        const auto files = rig.service->reader()({raw, jpg}, {});
        QCOMPARE(files.size(), std::size_t(2));
        for (const auto& file : files) {
            QVERIFY(file.known); QCOMPARE(file.sidecars, QStringList{files.front().sidecars.value(0)});
            QCOMPARE(file.marks.flag, rating < 0 ? xmp::Flag::Reject : picked ? xmp::Flag::Pick : xmp::Flag::None);
            QCOMPARE(int(file.marks.stars), std::max(rating, 0));
            if (jpgFile == rejectedInside()) QVERIFY(file.hasStars);     // else the grid would still show the rejection inside
            QCOMPARE(file.marks.label == xmp::Label::None, label.isEmpty());
        }
        QVERIFY(rig.photosAreUntouched());
    }
    // P on the JPEG at the very moment when the 3 of its RAW file is saved. The JPEG has it already, without another look at the disk.
    void theOtherHalfComesWithTheResult() {
        Rig rig;
        const QString raw = rig.photo("IMG.CR2", kPlainRaw), jpg = rig.photo("IMG.jpg", rejectedInside());
        rig.install(); rig.start(); rig.open(jpg);
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->total() == 2 && rig.culling->marksOf(jpg).value("rejected").toBool(), kWait);
        int done = 0;
        QObject::connect(rig.service.get(), &SidecarService::finished, rig.culling.get(), [&] { // after the controller
            if (++done != 1) return;
            QCOMPARE(rig.rating(jpg), 3);
            QCOMPARE(rig.culling->mark("flag-pick", {jpg}), 1);
        });
        QCOMPARE(rig.culling->mark("rate-3", {raw}), 1);
        QTRY_VERIFY_WITH_TIMEOUT(done == 2 && !rig.culling->saving(), kWait);
        for (const QString& photo : {raw, jpg}) {
            QCOMPARE(rig.written(photo), std::optional<std::int8_t>(3));
            QVERIFY(rig.rating(photo) == 3 && rig.culling->marksOf(photo).value("picked").toBool());
        }
    }
    // Two RAW files of one name have a sidecar each, and so has a JPEG with them. A mark for one is no mark for the others.
    void photosWithASidecarEachShareNothing() {
        QSemaphore gate{0};                                              // outlives the writes
        Rig rig;
        const QString one = rig.photo("IMG.CR2", kPlainRaw), two = rig.photo("IMG.NEF", kPlainRaw), jpg = rig.photo("IMG.jpg", rejectedInside());
        rig.install(); rig.start(); rig.open(jpg);
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->total() == 3 && rig.culling->marksOf(jpg).value("rejected").toBool(), kWait);
        const auto release = qScopeGuard([&] { gate.release(1000); });
        holdWrites(gate);
        QCOMPARE(rig.culling->mark("rate-5", {one}), 1); QCOMPARE(rig.culling->mark("flag-pick", {jpg}), 1);
        QCOMPARE(rig.rating(one), 5); QVERIFY(rig.rating(two) <= 0); QCOMPARE(rig.rating(jpg), 0);
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        QCOMPARE(rig.written(one), std::optional<std::int8_t>(5)); QVERIFY(!rig.written(two)); QCOMPARE(rig.written(jpg), std::optional<std::int8_t>(0));
    }
    // How long the window stands still. The photos are made up, so only this thread's own work counts, and no write takes long. The
    // limits are only there to notice something that grows with the square of the number; what is measured is printed.
    void twentyThousandPhotosAreMarkedQuickly() {
        constexpr int kMany = 20000, kLimitMs = 3000;
        Rig rig;
        rig.install();
        QStringList photos;
        for (int i = 0; i < kMany; ++i) {
            photos << rig.file(QString("IMG_%1.jpg").arg(i, 5, 10, QLatin1Char('0')));
            rig.files.push_back(directory_scan::nativePath(photos.back()));
        }
        rig.start(); rig.open(photos[0]);
        QTRY_COMPARE_WITH_TIMEOUT(rig.culling->total(), kMany, kWait);
        QElapsedTimer clock;
        const auto took = [&](const char* what) { const qint64 ms = clock.elapsed(); qInfo("20,000 photos: %s took %lld ms", what, static_cast<long long>(ms)); return ms < kLimitMs; };
        clock.start();
        QCOMPARE(rig.culling->mark("rate-3", photos), 1);
        QVERIFY(took("a rating"));
        clock.restart();
        QCOMPARE(rig.culling->mark("label-red", photos), 1);
        QVERIFY(took("a label"));
        // The writes end, and fail because there are no such photos. The longest time without an answer to the user.
        qint64 longest = 0;
        QDeadlineTimer limit(120000);
        while (rig.culling->saving() && !limit.hasExpired()) {
            clock.restart();
            QCoreApplication::processEvents();                           // doesn't wait, so all of the time is work
            longest = std::max(longest, clock.elapsed());
        }
        QVERIFY(!rig.culling->saving());
        qInfo("20,000 photos: the longest wait while they failed was %lld ms", static_cast<long long>(longest));
        QCOMPARE(rig.culling->marksOf(photos[kMany - 1]).value("label").toString(), QString());
        sidecar::WriteResult result;                                     // and as if they had been written
        result.id = 1000000;
        xmp::Marks marks;
        marks.stars = 4;
        for (const QString& photo : photos) {
            sidecar::PhotoResult one{photo, sidecar::Code::Written};
            one.marks = marks;
            one.hasStars = true;
            result.photos.push_back(one);
        }
        clock.restart();
        emit rig.service->finished(result);
        QVERIFY(took("the end of a write"));
        clock.restart();
        emit rig.service->pendingChanged(photos);
        QVERIFY(took("showing it"));
        QCOMPARE(rig.rating(photos[kMany - 1]), 4); QCOMPARE(rig.culling->reviewed(), kMany);
        QVERIFY(longest < kLimitMs);
    }
    // Two sidecars that disagree: what they disagree about doesn't show, and new marks settle it.
    void contradictingSidecarsRejectNothing() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.jpg");
        QVERIFY(writeBytes(rig.file("IMG.jpg.xmp"), sample("darktable-list"))); // rejected
        QVERIFY(writeBytes(rig.file("IMG.xmp"), sample("lightroom-attributes"))); // four stars
        rig.start();
        rig.open(photo);
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->marksOf(photo).value("conflicting").toBool(), kWait);
        QVERIFY(!rig.culling->marksOf(photo).value("rejected").toBool());
        QVERIFY(rig.rating(photo) >= 0);
        for (const char* id : {"rate-2", "flag-pick", "label-blue"}) QVERIFY(rig.culling->markShown(id));
        QTRY_VERIFY_WITH_TIMEOUT(rig.idle({photo}), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->marksOf(photo).value("conflicting").toBool(), kWait);
        QCOMPARE(rig.rating(photo), 2);
    }
    // A rejection has ended, and nobody could tell the stars. The sidecar has no rating any more, so the one inside shows.
    void whatIsInsideShowsAgain_data() { QTest::addColumn<bool>("first"); QTest::newRow("seen before the rejection") << false; QTest::newRow("rejected from the start") << true; }
    void whatIsInsideShowsAgain() {
        QFETCH(bool, first);
        Rig rig;
        const QString photo = rig.photo("IMG.jpg", photoBytes(4)), other = rig.photo("other.jpg", photoBytes(3)), third = rig.photo("third.jpg");
        const QString sidecar = rig.file("IMG.xmp"), beside = rig.file("other.xmp");
        const auto reject = [&] { return writeBytes(sidecar, kRejected) && writeBytes(beside, kRejected); };
        if (first) QVERIFY(reject());
        rig.install(); rig.start(); rig.open(photo);
        QCOMPARE(rig.culling->mark("flag-pick", {third}), 1);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving() && rig.culling->progressKnown() && !rig.culling->counting(), kWait); // all has been read
        if (!first) {
            QVERIFY(rig.rating(photo) == 4 && rig.rating(other) == 3);
            QVERIFY(reject());
            rig.culling->sidecarsChanged({sidecar, beside});
        }
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->marksOf(photo).value("rejected").toBool() && rig.culling->marksOf(other).value("rejected").toBool(), kWait);
        sidecar::WriteResult result;                                     // as the service says it
        result.id = 1000000;
        for (const QString& one : {photo, other}) {
            sidecar::PhotoResult ended{one, sidecar::Code::Written};
            ended.marks = xmp::Marks{};
            ended.hasFlag = true;
            ended.sidecars << (one == photo ? sidecar : beside);
            result.photos.push_back(ended);
        }
        emit rig.service->finished(result);
        // Nobody looks into a photo whose sidecar rejects it, so there the grid's own reading counts until somebody has.
        if (first) QVERIFY(!rig.culling->marksOf(other).contains("rating"));
        else QVERIFY(rig.rating(photo) == 4 && rig.rating(other) == 3);  // it is still known, so there is no moment without stars
        QTRY_COMPARE_WITH_TIMEOUT(rig.rating(photo), 4, kWait);
        QVERIFY(!rig.culling->marksOf(photo).value("rejected").toBool());
        QTRY_COMPARE_WITH_TIMEOUT(rig.rating(other), 3, kWait);
        QVERIFY(rig.notices.isEmpty());
    }
    // The RAW file has 5 stars in a sidecar of its own. X and U on the JPEG leave them alone, and the two sidecars don't contradict each other.
    void starsInTheRawsOwnSidecarStayClear() {
        Rig rig;
        const QString raw = rig.photo("IMG.CR2", kPlainRaw), jpg = rig.photo("IMG.jpg");
        const QByteArray five = QByteArray(kRejected).replace("-1", "5");
        QVERIFY(writeBytes(rig.file("IMG.CR2.xmp"), five));
        rig.install(); rig.start(); rig.open(raw);
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->total() == 2 && rig.rating(raw) == 5, kWait);
        for (const char* key : {"flag-reject", "flag-none"}) {
            QCOMPARE(rig.culling->mark(key, {jpg}), 1);
            QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->saving(), kWait);
        }
        QCOMPARE(contentOf(rig.file("IMG.CR2.xmp")), five);
        QVERIFY(contentOf(rig.file("IMG.xmp")).contains("pick=\"0\"") && !contentOf(rig.file("IMG.xmp")).contains("Rating"));
        const QVariantMap bar = rig.culling->shown();
        QCOMPARE(bar.value("path").toString(), raw);
        QCOMPARE(bar.value("rating", -100).toInt(), 5);
        QVERIFY(!bar.value("conflicting").toBool() && !bar.value("rejected").toBool());
    }
    // A label says nothing about the stars that a camera or a program wrote into the photo.
    void aLabelLeavesTheStarsInsideThePhoto() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.jpg", photoBytes(4));
        rig.start();
        rig.open(photo);
        QTRY_COMPARE_WITH_TIMEOUT(rig.rating(photo), 4, kWait);
        QVERIFY(rig.culling->markShown("label-red"));
        QCOMPARE(rig.rating(photo), 4);
        QTRY_VERIFY_WITH_TIMEOUT(rig.idle({photo}), kWait);
        QCOMPARE(rig.rating(photo), 4);
        QCOMPARE(rig.culling->marksOf(photo).value("labelId").toString(), QString("red"));
    }
    // RAW and JPEG with one sidecar: marking one marks both, and the grid is told to read the other's rating again.
    void photosWithOneSidecarShareTheMark() {
        Rig rig;
        rig.install();
        const QString jpg = rig.photo("IMG.jpg"), raw = rig.photo("IMG.CR2", kPlainRaw);
        QVERIFY(writeBytes(rig.file("IMG.xmp"), sample("lightroom-attributes")));
        rig.start();
        QSignalSpy stale(rig.culling.get(), &CullingController::ratingsStale);
        rig.open(raw);
        QTRY_COMPARE_WITH_TIMEOUT(rig.culling->total(), 2, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(rig.rating(jpg), 4, kWait);
        MetaKeys old;
        old.state = MetaState::Ready;
        MetadataKeyCache::instance().store(directory_scan::keyFor(jpg), 1, 1, old);
        stale.clear();
        QVERIFY(rig.culling->markShown("rate-2"));
        QCOMPARE(rig.rating(jpg), 2);                                    // before any event ran
        QTRY_VERIFY_WITH_TIMEOUT(!stale.isEmpty(), kWait);
        QCOMPARE(rig.rating(jpg), 2);
        QVERIFY(!MetadataKeyCache::instance().find(directory_scan::keyFor(jpg), 1, 1).has_value());
    }
    // Another program rates a photo while it is open here.
    void aSidecarChangedOutsideIsReadAgain() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.jpg"), sidecar = rig.file("IMG.xmp");
        const QString other = rig.photo("other.jpg");
        rig.start();
        rig.open(photo);
        QVERIFY(rig.culling->mark("flag-pick", {other}));
        QTRY_VERIFY_WITH_TIMEOUT(rig.idle({other}) && rig.culling->progressKnown() && !rig.culling->counting(), kWait); // all has been read
        QVERIFY(writeBytes(sidecar, sample("lightroom-attributes")));
        QSignalSpy stale(rig.culling.get(), &CullingController::ratingsStale);
        rig.culling->sidecarsChanged({sidecar});
        QTRY_COMPARE_WITH_TIMEOUT(rig.rating(photo), 4, kWait);
        QCOMPARE(stale.size(), 1);
    }
    // Another program is in the middle of saving the sidecar when the grid reads its row, and the file watcher says nothing later.
    void aSidecarThatIsBeingSavedIsAskedForAgain() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.jpg", photoBytes(2)), sidecar = rig.file("IMG.xmp");
        QVERIFY(writeBytes(sidecar, sample("lightroom-attributes").first(200)));
        rig.start();
        rig.culling->installOverlay();
        QSignalSpy stale(rig.culling.get(), &CullingController::ratingsStale);
        const QFileInfo info(photo);
        const std::vector<MetaFile> row{{photo, directory_scan::keyFor(photo), std::uintmax_t(info.size()),
            std::int64_t(std::filesystem::last_write_time(directory_scan::nativePath(photo)).time_since_epoch().count())}};
        const auto rating = [&]() -> int {             // what the grid gets for its row
            auto reading = QtConcurrent::run([&row] { loadMetaKeys(row, MetaPass::Window, {}, [](const QString&) {}); });
            if (!QTest::qWaitFor([&] { return reading.isFinished(); }, kWait)) return -200;
            const auto keys = knownMetaKeys(row[0].key, row[0].size, row[0].modified);
            return keys && keys->rating ? int(*keys->rating) : -100;
        };
        QCOMPARE(rating(), 2);                         // inside the photo: nothing better is known
        QVERIFY(writeBytes(sidecar, sample("lightroom-attributes")));
        QTRY_COMPARE_WITH_TIMEOUT(stale.size(), 1, kWait);
        QCOMPARE(rating(), 4);
        QCOMPARE(rig.rating(photo), 4);
        QVERIFY(rig.photosAreUntouched());
    }
    // Reviewed: stars, a pick or a rejection, in the sidecar or inside the photo. A label isn't enough, and neither are zero stars.
    void theNextUnreviewed() {
        Rig rig;
        rig.install();
        const QString first = rig.photo("a.jpg");
        rig.photo("b-stars-inside.jpg", photoBytes(3));
        rig.photo("c-stars.jpg");
        QVERIFY(writeBytes(rig.file("c-stars.xmp"), sample("lightroom-attributes")));
        rig.photo("d-rejected.jpg");
        QVERIFY(writeBytes(rig.file("d-rejected.xmp"), sample("darktable-list")));
        const QString plain = rig.photo("e.jpg");
        const QString zero = rig.photo("f-zero.jpg", photoBytes(0));
        rig.photo("g-stars-inside.jpg", photoBytes(5));
        rig.start();
        rig.open(first);
        rig.culling->findUnreviewed(first);                              // nothing has been read yet
        QTRY_COMPARE_WITH_TIMEOUT(rig.found, QStringList{"e.jpg"}, kWait);
        rig.open(plain);
        QVERIFY(rig.culling->mark("label-red", {zero}));
        rig.culling->findUnreviewed(plain);
        QTRY_COMPARE_WITH_TIMEOUT(rig.found, (QStringList{"e.jpg", "f-zero.jpg"}), kWait);
        rig.open(zero);
        rig.culling->findUnreviewed(zero);
        QTRY_COMPARE_WITH_TIMEOUT(rig.none.size(), 1, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->counting(), kWait);
        rig.culling->findUnreviewed(zero);
        QTRY_COMPARE_WITH_TIMEOUT(rig.none.size(), 2, kWait);
        QVERIFY2(rig.none[1].contains("before it: 2"), qPrintable(rig.none[1]));
        rig.filter = "z";                                                // the photos that the name filter hides don't count
        rig.culling->findUnreviewed(zero);
        QTRY_COMPARE_WITH_TIMEOUT(rig.none.size(), 3, kWait);
        QVERIFY2(!rig.none[2].contains("before it"), qPrintable(rig.none[2]));
        rig.filter.clear();
        for (const QString& photo : {first, plain, zero}) QVERIFY(rig.culling->mark("flag-pick", {photo}));
        rig.culling->findUnreviewed({});
        QTRY_COMPARE_WITH_TIMEOUT(rig.none.size(), 4, kWait);
        QVERIFY2(rig.none[3].contains("Every photo"), qPrintable(rig.none[3]));
        QCOMPARE(rig.found.size(), 2);
    }
    // C3: `shown` is the selected photo then. The marks of the others are known too, also in a folder that nobody lists or watches.
    void photosSideBySideHaveTheirMarks() {
        Rig rig;
        rig.install();
        const QString open = rig.photo("open.jpg");
        QVERIFY(QDir().mkpath(rig.temp.filePath("other")));
        const QString sidecar = rig.temp.filePath("other/b.jpg"), inside = rig.temp.filePath("other/c.jpg");
        QVERIFY(writeBytes(sidecar, photoBytes()) && writeBytes(rig.temp.filePath("other/b.xmp"), sample("lightroom-attributes")) && writeBytes(inside, photoBytes(3)));
        rig.start();
        rig.open(open);
        rig.together = {open, sidecar, inside};
        rig.culling->follow();
        QTRY_COMPARE_WITH_TIMEOUT(rig.rating(sidecar), 4, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(rig.rating(inside), 3, kWait);
        // A key marks the selected one. The viewer still has the open photo, so nothing goes on to the next.
        rig.culling->setAdvance(true);
        rig.shown = inside;
        rig.culling->follow();
        QVERIFY(rig.culling->markShown("rate-5", false));
        QTRY_VERIFY_WITH_TIMEOUT(rig.idle({inside}), kWait);
        QCOMPARE(rig.written(inside), std::optional<std::int8_t>(5));
        QCOMPARE(rig.rating(sidecar), 4);
        QVERIFY(rig.rating(open) <= 0);
        QCOMPARE(rig.steps, 0);
        // The open photo's folder gives way to another one behind them, and they are still on screen.
        rig.files.clear();
        rig.folder = rig.temp.filePath("elsewhere");
        rig.culling->follow();
        QCOMPARE(rig.rating(sidecar), 4);
        QCOMPARE(rig.rating(inside), 5);
        // What changed there while nobody looked shows when the photo is compared again.
        rig.shown = open;
        rig.together.clear();
        rig.culling->follow();
        QVERIFY(QFile::remove(rig.temp.filePath("other/b.xmp")) && writeBytes(rig.temp.filePath("other/b.xmp"), sample("darktable-list")));
        rig.together = {open, sidecar};
        rig.culling->follow();
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->marksOf(sidecar).value("rejected").toBool(), kWait);
        QVERIFY(rig.photosAreUntouched());
    }
    // C3: a search that is under way when photos are compared would put another photo in their place.
    void comparingEndsTheSearch() {
        ReadGate gate(false);
        Rig rig;
        rig.install();
        const QString a = rig.photo("a.jpg"), b = rig.photo("b.jpg");
        rig.start();
        rig.open(a);
        rig.culling->findUnreviewed(a);
        QTRY_VERIFY_WITH_TIMEOUT(rig.notices.contains("Looking for the next unreviewed photo…"), kWait);
        rig.together = {a, b};
        rig.culling->follow();
        gate.open();
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->counting(), kWait);
        QVERIFY(rig.found.isEmpty());
        QVERIFY(rig.none.isEmpty());
    }
    // The user moves on: a late answer mustn't pull the canvas away.
    void movingOnEndsTheSearch() {
        ReadGate gate(false);                                            // no header is read, so nothing is known for certain
        Rig rig;
        rig.install();
        const QString a = rig.photo("a.jpg"), b = rig.photo("b.jpg");
        rig.photo("c.jpg");
        rig.start();
        rig.open(a);
        rig.culling->findUnreviewed(a);
        QTRY_VERIFY_WITH_TIMEOUT(rig.notices.contains("Looking for the next unreviewed photo…"), kWait);
        QVERIFY(rig.found.isEmpty());
        rig.open(b);
        gate.open();
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->counting(), kWait);
        QVERIFY(rig.found.isEmpty());
        QVERIFY(rig.none.isEmpty());
    }
    // Also when the photo on the canvas stays, because the folder they go to is on a slow drive. In the grid only the cursor moves.
    void goingToASlowFolderEndsTheSearch_data() {
        QTest::addColumn<bool>("opens"); QTest::addColumn<bool>("goes");
        QTest::newRow("canvas") << true << true; QTest::newRow("canvas, staying") << true << false; QTest::newRow("grid") << false << true;
    }
    void goingToASlowFolderEndsTheSearch() {
        QFETCH(bool, opens); QFETCH(bool, goes);
        ReadGate gate(false);
        Rig rig;
        rig.install();
        const QString a = rig.photo("a.jpg");
        rig.photo("b.jpg");
        rig.start();
        rig.open(a);
        rig.culling->findUnreviewed(a, opens);
        QCOMPARE(rig.pressed, opens ? 1 : 0);
        QTRY_VERIFY_WITH_TIMEOUT(rig.notices.contains("Looking for the next unreviewed photo…"), kWait);
        if (goes) ++rig.move;
        gate.open();
        QTRY_VERIFY_WITH_TIMEOUT(!rig.culling->counting(), kWait);
        if (opens && goes) QVERIFY(rig.found.isEmpty());
        else QTRY_COMPARE_WITH_TIMEOUT(rig.found, QStringList{"b.jpg"}, kWait);
        QVERIFY(rig.none.isEmpty());
    }
    void progress() {
        Rig rig;
        rig.install();
        const QString a = rig.photo("a.jpg");
        const QString b = rig.photo("b.jpg", photoBytes(2));
        rig.photo("c.jpg");
        rig.start();
        rig.open(a);
        QTRY_COMPARE_WITH_TIMEOUT(rig.culling->total(), 3, kWait);
        QVERIFY(!rig.culling->progressKnown());                          // nobody is culling: no header is read for a count
        QVERIFY(rig.culling->markShown("flag-reject"));
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->progressKnown() && !rig.culling->counting(), kWait);
        QCOMPARE(rig.culling->reviewed(), 2);
        QVERIFY(rig.culling->markShown("flag-none"));
        QCOMPARE(rig.culling->reviewed(), 1);
        QVERIFY(rig.culling->mark("rate-0", {b}));                       // over the stars inside the photo
        QCOMPARE(rig.culling->reviewed(), 0);
        QTRY_VERIFY_WITH_TIMEOUT(rig.idle({a, b}), kWait);
        QCOMPARE(rig.culling->reviewed(), 0);
        QVERIFY(rig.photosAreUntouched());
    }
    // A rejection inside the photo doesn't outlast a pick here.
    void aPickEndsARejectionInsideThePhoto() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.jpg", rejectedInside());
        rig.start();
        rig.open(photo);
        QTRY_VERIFY_WITH_TIMEOUT(rig.culling->marksOf(photo).value("rejected").toBool(), kWait);
        QVERIFY(rig.culling->markShown("flag-pick"));
        QVERIFY(!rig.culling->marksOf(photo).value("rejected").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(rig.idle({photo}), kWait);
        QVERIFY(rig.culling->marksOf(photo).value("picked").toBool());
        QCOMPARE(rig.rating(photo), 0);
        QCOMPARE(rig.written(photo), std::optional<std::int8_t>(0));     // so the grid's rating role agrees
    }

    // ---- keys
    void theDefaultKeysDontCollide() {
        QJsonObject defaults;
        for (const auto& command : commandRegistry()) defaults[QString::fromStdString(command.id)] = QString::fromStdString(command.defaultBinding);
        QVERIFY(bindings::usableBindings(defaults));
        QCOMPARE(defaults.value("actual").toString(), QString("Ctrl+1"));
        QCOMPARE(defaults.value("rate-1").toString(), QString("1"));
    }
    void aSavedOldDefaultGivesTheKeyBack_data() {
        QTest::addColumn<QJsonObject>("saved"); QTest::addColumn<QString>("star"); QTest::addColumn<QString>("actual");
        QTest::newRow("defaults restored by an older version") << QJsonObject{{"actual", "1"}, {"fit", "F"}} << "1" << "Ctrl+1";
        QTest::newRow("the user's own choice since") << QJsonObject{{"actual", "1"}, {"rate-1", ""}} << "" << "1";
        QTest::newRow("another key for actual size") << QJsonObject{{"actual", "A"}} << "1" << "A";
        QTest::newRow("the user's key wins over a new command") << QJsonObject{{"fit", "X"}} << "1" << "Ctrl+1";
    }
    void aSavedOldDefaultGivesTheKeyBack() {
        QFETCH(QJsonObject, saved); QFETCH(QString, star); QFETCH(QString, actual);
        const auto resolved = resolveCommandBindings(saved);
        QVERIFY(resolved.valid);
        QCOMPARE(resolved.effective.value("rate-1").toString(), star);
        QCOMPARE(resolved.effective.value("actual").toString(), actual);
        if (saved.contains("fit") && saved.value("fit").toString() == "X") QCOMPARE(resolved.effective.value("flag-reject").toString(), QString());
    }
};

QTEST_GUILESS_MAIN(CullingControllerTests)
#include "culling_controller_tests.moc"
