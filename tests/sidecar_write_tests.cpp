// C1B: ratings into sidecars through the worker process and the journal (docs/contracts/OPERATION-JOURNAL.md, Preimages). A real
// journal and the real decoder, on generated files inside a QTemporaryDir. This program starts itself again in two roles: as a viewer
// that is killed in the middle of a write (--serve), and as a decoder that misbehaves (--sidecar-server).
#include <QtTest>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonArray>
#include <QProcess>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <tuple>
#include <utility>
#include <vector>
#include "operation_journal_internal.hpp"   // first: it sets NOMINMAX before windows.h
#include "../src/core/revalidation.hpp"
#include "../src/worker/sidecar_protocol.hpp"
#include "copy_safety.hpp"
#include "copy_safety_test_support.hpp"
#include "directory_scan.hpp"
#include "meta_roles_test_support.hpp"
#include "mutation_journal.hpp"
#include "sidecar_service.hpp"
#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#else
#include <unistd.h>
#endif

using namespace glancelot;
using namespace glancelot::journal;
using copy_safety::FaultPoint;
using cstest::entriesIn;
using cstest::writeBytes;
using glancelot::sidecar::PhotoMarks;
using glancelot::sidecar::WriteResult;
using journal::detail::Point;
using SidecarCode = glancelot::sidecar::Code;
namespace protocol = glancelot::detail::sidecar_protocol;

// This program doesn't link the engine. If anything on the viewer's side calls it, the linker takes these, and they count.
static std::atomic_int parses{0};
namespace glancelot::xmp {
ReadResult read(const QByteArray&, std::stop_token) { ++parses; return {}; }
RewriteResult rewrite(const QByteArray&, const Edit&, std::stop_token) { ++parses; return {}; }
}

namespace {
constexpr int kLong = 60000;                         // no wait here is meant to end by its deadline
constexpr int kKilled = 97;
constexpr int kKeptRecords = 300;                    // for the run that measures, 3000
[[noreturn]] void die() {
#ifdef Q_OS_WIN
    TerminateProcess(GetCurrentProcess(), kKilled);
#else
    ::kill(::getpid(), SIGKILL);
#endif
    std::abort();
}
QByteArray contentOf(const QString& path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>"); }
QByteArray sample(const char* name) { return contentOf(QStringLiteral(GLANCELOT_XMP_SAMPLES "/%1-handwritten.xmp").arg(QLatin1String(name))); }
xmp::Edit stars(int value) { xmp::Edit edit; edit.stars = value; return edit; }
xmp::Edit flag(xmp::Flag value) { xmp::Edit edit; edit.flag = value; return edit; }
xmp::Edit label(const QString& value) { xmp::Edit edit; edit.label = value; return edit; }
bool same(const xmp::Edit& a, const xmp::Edit& b) { return a.stars == b.stars && a.flag == b.flag && a.label == b.label; }

struct Recorded { OperationSummary summary; std::vector<OperationJournal::ItemRecord> items; };
std::vector<Recorded> recordsOf(const OperationJournal& journal) {   // newest first
    std::vector<Recorded> all;
    for (const OperationSummary& s : journal.list(1000)) {
        Recorded r{s, {}};
        for (quint32 first = 0;;) {
            auto page = journal.items(s.id, first, kMaxIntentBatch, nullptr);
            if (page.empty()) break;
            first = page.back().intent.index + 1;
            for (auto& item : page) r.items.push_back(std::move(item));
        }
        all.push_back(std::move(r));
    }
    return all;
}

quint32 heldBy(const OperationJournal& journal) {   // files that the records still name
    quint32 held = 0;
    for (const OperationSummary& s : journal.list(1000)) held += s.heldBackups;
    return held;
}

// The service as the viewer has it, and a call that waits for the result.
struct Client {
    SidecarService service;
    std::vector<WriteResult> results;
    explicit Client(const QString& program = QStringLiteral(GLANCELOT_DECODER_PATH), int settleMs = 0, int deadlineMs = kLong, int closeMs = kLong, int momentMs = kLong)
        : service(nullptr, sidecar::Options{program, deadlineMs, kLong, settleMs, 30000, closeMs, momentMs}) {
        QObject::connect(&service, &SidecarService::finished, &service, [this](const WriteResult& result) { results.push_back(result); });
    }
    WriteResult write(const QStringList& photos, const xmp::Edit& edit) {
        const std::size_t before = results.size();
        if (service.write(photos, edit) == 0) return {};
        const bool came = QTest::qWaitFor([&] { return results.size() > before; }, 60000);
        return came ? results.back() : WriteResult{};
    }
    bool finished(std::size_t count) const { return QTest::qWaitFor([&] { return results.size() >= count; }, 60000); }
    PhotoMarks read(const QString& photo) const {
        const auto marks = service.reader()({photo}, {});
        return marks.size() == 1 ? marks.front() : PhotoMarks{};
    }
};

// Which marks are in doubt, in words.
template <typename Marks> QString doubtsIn(const Marks& m) {
    QStringList doubts;
    if (m.starsInDoubt) doubts << "stars";
    if (m.flagInDoubt) doubts << "flag";
    if (m.labelInDoubt) doubts << "label";
    return doubts.join(' ');
}
QByteArray sidecarWith(const QByteArray& attributes) {
    return QByteArray("<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\"><rdf:Description rdf:about=\"\" "
                      "xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\" xmlns:xmpDM=\"http://ns.adobe.com/xmp/1.0/DynamicMedia/\" ") + attributes + "/></rdf:RDF></x:xmpmeta>";
}
// A camera or a program has rejected it, and it has no sidecar.
QByteArray rejectedInside() { return jpeg(QSize(9, 9), xmpSegment(sidecarWith("xmp:Rating=\"-1\""))); }
// As the folder's listing has a photo. snapshotTarget() counts the time from another year on Linux, and the file would look changed.
std::optional<MetaFile> listedFile(const QString& photo) {
    std::error_code error;
    const std::filesystem::directory_entry entry(assets::detail::nativePath(photo), error);
    if (error) return std::nullopt;
    MetaFile file{photo, directory_scan::keyFor(photo), entry.file_size(error)};
    if (error) return std::nullopt;
    file.modified = std::int64_t(entry.last_write_time(error).time_since_epoch().count());
    return error ? std::nullopt : std::optional(file);
}
// The grid's own way to a rating: its loader, with this service as the overlay. -9 for none.
void letTheGridAsk(const SidecarService& service) {
    setRatingOverlay([reader = service.reader()](const QString& path) -> std::optional<std::int8_t> {
        const auto marks = reader({path}, {});
        return marks.size() == 1 ? marks.front().rating() : std::nullopt;
    });
}
int ratingInTheGrid(const MetaFile& file) {
    if (!loadMetaKeys({file}, MetaPass::Window, {}, [](const QString&) {})) return -9;
    const auto keys = knownMetaKeys(file.key, file.size, file.modified);
    return keys && keys->rating ? int(*keys->rating) : -9;
}

QByteArrayList sorted(QByteArrayList all) { std::sort(all.begin(), all.end()); return all; }
// Another program puts its own file in this one's place, with the same content and time.
bool putTheSameThere(const QString& path) {
    const auto there = assets::detail::nativePath(path), other = assets::detail::nativePath(path + QStringLiteral(".other"));
    std::error_code error;
    const auto time = std::filesystem::last_write_time(there, error);
    if (error || !writeBytes(path + QStringLiteral(".other"), contentOf(path))) return false;
    std::filesystem::rename(other, there, error);
    if (!error) std::filesystem::last_write_time(there, time, error);
    return !error;
}

// What the drive answers when it is asked whether the names in the photos' folder are saved. Two threads use it, one after the other.
struct Drive {
    std::atomic_int errors{0};                       // so many of the next answers are an error
    std::atomic_int asked{0};
    std::function<void()> beforeReplace{};           // another program, in the last moment
    std::function<void()> whenAsked{};               // or when the new file is there, and before the drive answers
};

// Photos in one folder and a journal beside it.
struct Rig {
    QTemporaryDir temp;
    std::shared_ptr<OperationJournal> journal;
    std::map<QString, QByteArray> photos;            // what may never change
    const int kPatience = copy_safety::patienceMs;
    QString journalDir() const { return temp.filePath("profile/journal"); }
    QString media() const { return temp.filePath("photos"); }
    QString file(const QString& name) const { return media() + "/" + name; }
    Rig() { QDir().mkpath(media()); }
    ~Rig() {
        mutation_journal::install(nullptr);
        journal::detail::setHookForTesting({});
        copy_safety::setFaultHookForTesting({});
        journal::detail::limits() = {};
        setRatingOverlay({});
        glancelot::detail::setMetaReadSeam({});
        sidecar::syncFaultForTesting = nullptr;
        glancelot::detail::noFileIndexForTesting = nullptr;
        copy_safety::patienceMs = kPatience;
        qunsetenv("GLANCELOT_FAKE_WORKER");
        qunsetenv("GLANCELOT_FAKE_LOG");
    }
    void install() {
        journal = OperationJournal::open(journalDir(), nullptr);
        mutation_journal::install(mutation_journal::adapt(journal, journalDir()));
    }
    void use(Drive& drive) const {
        copy_safety::setFaultHookForTesting([&drive, media = media()](FaultPoint point, const QString& path, qint64) {
            if (point == FaultPoint::Replace && drive.beforeReplace) drive.beforeReplace();
            if ((point != FaultPoint::SyncName && point != FaultPoint::SyncFolder) || !QDir::fromNativeSeparators(path).startsWith(media)) return false;
            ++drive.asked;
            if (drive.whenAsked) drive.whenAsked();
            if (drive.errors == 0) return false;
            --drive.errors;
            return true;
        });
    }
    // As a new start of the app does it. No service may live.
    void startAgain() {
        copy_safety::forgetUnsavedFoldersForTesting();
        install();
        journal->reconcile();
    }
    QStringList copies() const {                     // what is kept beside the sidecars
        QStringList found;
        for (const QString& name : entriesIn(media())) if (name.startsWith(".~gb")) found << file(name);
        return found;
    }
    QByteArrayList kept() const {                    // and what they say, sorted
        QByteArrayList found;
        for (const QString& copy : copies()) found << contentOf(copy);
        std::sort(found.begin(), found.end());
        return found;
    }
    bool remembers(quint64 id) const {
        const auto listed = journal->list(1000);
        return std::any_of(listed.begin(), listed.end(), [id](const OperationSummary& s) { return s.id.value == id; });
    }
    // The record of a write of K<number>.xmp that the drive didn't confirm, as the service leaves it. The files are there.
    bool addKeptRecord(quint64 id, int number) const {
        const QString name = journal::detail::hex(id), sidecar = file(QStringLiteral("K%1.xmp").arg(number));
        const QByteArray content = contentOf(sidecar);
        ItemIntent intent;
        intent.kind = Kind::SidecarWrite;
        intent.backupPath = file(QStringLiteral(".~gb%1.tmp").arg(number, 8, 16, QLatin1Char('0')));
        std::error_code error;
        const auto held = snapshotTarget(assets::detail::nativePath(intent.backupPath), error);
        if (!held) return false;
        intent.source = mutation_journal::snapshotOf(*held);
        intent.source.path = intent.target = sidecar;
        intent.partialPath = file(QStringLiteral(".~gl%1.tmp").arg(number, 8, 16, QLatin1Char('0')));
        intent.preimagePath = journalDir() + QStringLiteral("/pre-%1-0.bin").arg(name);
        OperationHeader header;
        header.kind = Kind::SidecarWrite; header.origin = "command"; header.scope = "file"; header.itemCount = 1; header.totalPathBytes = 2000;
        const QByteArray sum = QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        return writeBytes(intent.preimagePath, content)
            && writeBytes(journalDir() + QStringLiteral("/op-%1.gjl").arg(name),
                          journal::detail::headerLine(id, header, now) + journal::detail::intentLine(intent) + journal::detail::preimageLine(0, sum, content.size(), sum)
                              + journal::detail::outcomeLine({0, Outcome::Failed, {}, {}, {}, 0, {}}, BackupState::TargetOccupied, now)
                              + journal::detail::stateLine(State::Completed, false, now));
    }
    QString photo(const QString& name, const QByteArray& bytes = tiffBlock({})) { // a RAW file without a rating
        photos[name] = bytes;
        if (!writeBytes(file(name), bytes)) QTest::qFail(qPrintable("can't create " + name), __FILE__, __LINE__);
        return file(name);
    }
    bool photosAreUntouched() const {
        return std::all_of(photos.begin(), photos.end(), [&](const auto& p) { return contentOf(file(p.first)) == p.second; });
    }
    bool killed(const QStringList& args) const {
        QProcess p;
        p.start(QCoreApplication::applicationFilePath(), QStringList{"--serve", journalDir(), media()} + args);
        if (!p.waitForFinished(kLong)) { p.kill(); p.waitForFinished(kLong); return false; }
#ifdef Q_OS_WIN
        return p.exitCode() == kKilled;
#else
        return p.exitStatus() == QProcess::CrashExit;
#endif
    }
};

// While it lives, another program has this file open. `shared` false: and lets nobody else read it.
class InUse {
public:
    explicit InUse(const QString& path, [[maybe_unused]] bool shared = true) {
#ifdef Q_OS_WIN
        handle_ = CreateFileW(cstest::nativeW(path).c_str(), GENERIC_READ, shared ? FILE_SHARE_READ : 0, nullptr, OPEN_EXISTING, 0, nullptr);
#else
        path_ = path;                                // nothing here knows that a file is open, so it can't be read for another reason
        was_ = QFile::permissions(path);
        QFile::setPermissions(path, QFile::Permissions());
#endif
    }
    ~InUse() {
#ifdef Q_OS_WIN
        if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);
#else
        QFile::setPermissions(path_, was_);
#endif
    }
    InUse(const InUse&) = delete;
    InUse& operator=(const InUse&) = delete;
    static bool works() {
#ifdef Q_OS_WIN
        return true;
#else
        return ::geteuid() != 0;                     // an administrator reads everything
#endif
    }
private:
#ifdef Q_OS_WIN
    HANDLE handle_{INVALID_HANDLE_VALUE};
#else
    QString path_;
    QFile::Permissions was_;
#endif
};

// Talks to the decoder without the service.
struct Decoder {
    QProcess process;
    qint64 id{};
    Decoder() { process.start(QStringLiteral(GLANCELOT_DECODER_PATH), {QString::fromLatin1(protocol::kArgument)}); }
    ~Decoder() { process.closeWriteChannel(); if (process.state() != QProcess::NotRunning && !process.waitForFinished(kLong)) process.kill(); }
    std::optional<QJsonObject> answer(QByteArray* body = nullptr) {
        while (!process.canReadLine()) if (!process.waitForReadyRead(kLong)) return std::nullopt;
        const QJsonObject said = QJsonDocument::fromJson(process.readLine()).object();
        const qint64 bytes = said.value("bytes").toInteger();
        while (process.bytesAvailable() < bytes) if (!process.waitForReadyRead(kLong)) return std::nullopt;
        if (body) *body = process.read(bytes);
        return said;
    }
    std::optional<QJsonObject> ask(QJsonObject request, const QByteArray& document, QByteArray* body = nullptr) {
        request["bytes"] = document.size();
        process.write(protocol::toLine(request, ++id) + document);
        return answer(body);
    }
    // The document after an edit; the same one when there was nothing to change.
    std::optional<QByteArray> edited(const QByteArray& document, const xmp::Edit& edit, xmp::Marks* marks) {
        QJsonObject request{{"op", "rewrite"}};
        protocol::putEdit(request, edit);
        QByteArray body;
        const auto said = ask(request, document, &body);
        if (!said || said->value("refusal").toString() != "none") return std::nullopt;
        const auto now = protocol::toMarks(said->value("marks"));
        if (!now) return std::nullopt;
        *marks = *now;
        return said->value("changed").toBool() ? body : document;
    }
};

// ---- the child roles ----
int viewerThatIsKilled(const QStringList& args) {
    if (args.size() < 5) return 6;
    static std::atomic_bool replacing{false};
    const QString when = args.at(4), photo = args.at(3) + "/IMG.CR2";
    journal::detail::setHookForTesting([when](Point point, const QString&) {
        if (when == "after the intent" && point == Point::IntentsDurable) die();
        if (when == "after the replace" && point == Point::Append && replacing) die();
        return false;
    });
    copy_safety::setFaultHookForTesting([when](FaultPoint point, const QString&, qint64) {
        if (point != FaultPoint::Replace) return false;
        if (when == "after the seal") die();
        replacing = true;
        return false;
    });
    mutation_journal::install(mutation_journal::adapt(OperationJournal::open(args.at(2), nullptr), args.at(2)));
    Client client;
    client.write({photo}, stars(5));
    return 4;
}
// Answers `resolve` as the decoder does, and then does what GLANCELOT_FAKE_WORKER says.
int fakeWorker() {
#ifdef Q_OS_WIN
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    const QByteArray mode = qgetenv("GLANCELOT_FAKE_WORKER");
    const auto note = [](const char* what) { if (QFile log(qEnvironmentVariable("GLANCELOT_FAKE_LOG")); log.open(QIODevice::WriteOnly | QIODevice::Append)) log.write(what); };
    note("start\n");
    const QString goes = qEnvironmentVariable("GLANCELOT_FAKE_LOG") + ".go";
    // Until the test makes this file. If the test program is gone, so is this one after a while.
    const auto wait = [](const QString& file) {
        const QDeadlineTimer most(4 * kLong);
        while (!QFile::exists(file) && !most.hasExpired()) QThread::msleep(5); // sleep-ok: a process of its own, which has nothing to wait on
        return QFile::exists(file);
    };
    int reads = 0;
    const auto send = [](const QByteArray& bytes) { std::fwrite(bytes.constData(), 1, std::size_t(bytes.size()), stdout); std::fflush(stdout); };
    for (;;) {
        QByteArray line;
        for (int c = 0; !line.endsWith('\n'); line += char(c)) if ((c = std::getc(stdin)) == EOF) return 0;
        const QJsonObject request = QJsonDocument::fromJson(line).object();
        const qint64 id = request.value("id").toInteger();
        QByteArray got;
        for (qint64 rest = request.value("bytes").toInteger(); rest > 0; --rest) {
            const int c = std::getc(stdin);
            if (c == EOF) return 0;
            got += char(c);
        }
        if (request.value("op").toString() == "resolve") {
            if (!request.value("again").toBool()) note("list\n");
            if (mode == "saves" && request.value("photos").toArray().at(0).toString() == "IMG.jpg" && !writeBytes(request.value("folder").toString() + "/IMG.xmp", "old")) return 5;
            QJsonArray photos;
            for (const QJsonValue& name : request.value("photos").toArray()) {
                const QString own = QFileInfo(name.toString()).completeBaseName() + ".xmp";
                if (mode == "holds" && !QFile::exists(request.value("folder").toString() + "/" + own)) {
                    photos.append(QJsonObject{{"existing", QJsonArray()}, {"create", own}});
                    continue;
                }
                const QString said = mode == "another file" ? QStringLiteral("other.xmp") : mode == "a photo" ? name.toString()
                    : mode == "another folder" ? "../photos/" + own : own;
                photos.append(QJsonObject{{"existing", mode == "ends when it reads" ? QJsonArray{name.toString() + ".xmp", own} : QJsonArray{said}}, {"create", ""}});
            }
            send(protocol::toLine({{"photos", photos}, {"caseSensitive", true}}, id));
            continue;
        }
        if (request.value("op").toString() == "read" && mode == "holds") {
            note("read\n");
            xmp::Marks marks;
            marks.stars = got == "old" ? 1 : 2;
            if (got == "wait" && !wait(goes)) return 6;
            send(protocol::toLine({{"refusal", "none"}, {"marks", protocol::fromMarks(marks)}, {"hasStars", true}}, id));
            continue;
        }
        if (request.value("op").toString() == "read") {
            note("read\n");
            if (mode == "ends when it reads") return 3;
            if (mode == "holds each read" && !wait(goes + QString::number(++reads))) return 6;
            send(protocol::toLine({{"refusal", "none"}, {"marks", protocol::fromMarks({})}, {"hasStars", true}, {"hasFlag", false}, {"hasLabel", false}}, id));
            continue;
        }
        const QByteArray body = "<a new document/>";
        QJsonObject answer{{"refusal", "none"}, {"changed", true}, {"marks", protocol::fromMarks({})}, {"bytes", body.size()}};
        note("rewrite\n");
        if (mode == "hangs" || (mode == "hangs at one" && got == "hang")) { while (std::getc(stdin) != EOF) {} return 0; }
        if (mode == "ends") return 3;
        if (mode == "ends halfway") { answer["bytes"] = 1000; send(protocol::toLine(answer, id) + body); return 3; }
        if (mode == "another request") { send(protocol::toLine(answer, id + 1) + body); continue; }
        if (mode == "too long") { answer["bytes"] = qint64(protocol::kMaxBodyBytes) + 1; send(protocol::toLine(answer, id) + body); continue; }
        if (mode == "nothing new") { answer["bytes"] = 0; send(protocol::toLine(answer, id)); continue; }
        if (mode == "no JSON") { send("hello\n"); continue; }
        if (mode == "another version") {
            QJsonObject other = QJsonDocument::fromJson(protocol::toLine(answer, id)).object();
            other["protocol"] = protocol::kVersion + 1;
            send(QJsonDocument(other).toJson(QJsonDocument::Compact) + '\n' + body);
            continue;
        }
        send(protocol::toLine(answer, id) + body);
    }
}
}

class SidecarWriteTests final : public QObject {
    Q_OBJECT
private slots:
    void init() { parses = 0; }
    void cleanup() { QCOMPARE(parses.load(), 0); }   // no test makes the viewer parse XMP

    // ---- the record that seals ----
    void aRecordRefusesWhatIsNotSealed() {
        struct Plain final : mutation_journal::Record {
            Status intents(const std::vector<ItemIntent>&) override { return {Code::Ok, {}}; }
            Status outcomes(const std::vector<ItemOutcome>&) override { return {Code::Ok, {}}; }
            Status finish(State) override { return {Code::Ok, {}}; }
        } plain;
        QString error;
        bool displaced = true;
        QVERIFY(plain.preimagePathFor(0).isEmpty());
        QVERIFY(plain.seal(0).code != Code::Ok);
        QVERIFY(!plain.replaceInPlace({}, &error, &displaced));
        QVERIFY(!error.isEmpty());
        QVERIFY(!displaced);
        QVERIFY(!plain.replaceInPlace({}, nullptr, nullptr));
        QVERIFY(plain.removeHeld({}).code != Code::Ok);
        QVERIFY(plain.release({}, 0, {}).code != Code::Ok);

        Rig rig;
        rig.install();
        const QString sidecar = rig.file("a.xmp");
        QVERIFY(writeBytes(sidecar, "rating=3"));
        OperationHeader header;
        header.kind = Kind::SidecarWrite; header.itemCount = 1; header.totalPathBytes = 2000;
        const auto record = mutation_journal::installed()->begin(header, nullptr);
        QVERIFY(record);
        std::error_code failure;
        ItemIntent intent;
        intent.kind = Kind::SidecarWrite;
        intent.source = mutation_journal::snapshotOf(*snapshotTarget(assets::detail::nativePath(sidecar), failure));
        intent.target = intent.source.path;
        intent.partialPath = copy_safety::temporaryPathFor(intent.target);
        intent.backupPath = copy_safety::backupPathFor(intent.target);
        intent.preimagePath = record->preimagePathFor(0);
        QCOMPARE(record->intents({intent}).code, Code::Ok);
        QVERIFY(writeBytes(intent.partialPath, "rating=4"));
        QVERIFY(!record->replaceInPlace(intent, &error, &displaced));          // not sealed yet
        QVERIFY(!error.isEmpty());
        QCOMPARE(contentOf(sidecar), QByteArray("rating=3"));
        QCOMPARE(record->seal(0).code, Code::Ok);
        ItemIntent other = intent;
        other.target = other.source.path = rig.file("b.xmp");
        QVERIFY(!record->replaceInPlace(other, &error, &displaced));           // another file than the recorded one
        QVERIFY(!QFile::exists(rig.file("b.xmp")));
        QVERIFY2(record->replaceInPlace(intent, &error, &displaced), qPrintable(error));
        QCOMPARE(contentOf(sidecar), QByteArray("rating=4"));
        QVERIFY(writeBytes(intent.partialPath, "rating=5"));
        QVERIFY(!record->replaceInPlace(intent, &error, &displaced));          // one seal, one replace
        QCOMPARE(contentOf(sidecar), QByteArray("rating=4"));
        QVERIFY(QFile::remove(intent.partialPath));
        QCOMPARE(record->outcomes({{0, Outcome::Done, {}, {}, {}, 0, {}}}).code, Code::Ok);
        QCOMPARE(record->finish(State::Completed).code, Code::Ok);
    }
    void aJournalThatCantSealWritesNothing() {
        struct Plain final : mutation_journal::Record {
            Status intents(const std::vector<ItemIntent>&) override { return {Code::Ok, {}}; }
            Status outcomes(const std::vector<ItemOutcome>&) override { return {Code::Ok, {}}; }
            Status finish(State) override { return {Code::Ok, {}}; }
        };
        struct Fake final : mutation_journal::Journal {
            Status probe() override { return {Code::Ok, {}}; }
            std::unique_ptr<mutation_journal::Record> begin(const OperationHeader&, Status*) override { return std::make_unique<Plain>(); }
            QString reason(const Status&) const override { return "folder"; }
            copy_safety::Unnamed unnamedNow() const override { return {}; }
        };
        Rig rig;
        mutation_journal::install(std::make_shared<Fake>());
        const QString photo = rig.photo("IMG.CR2");
        QVERIFY(writeBytes(rig.file("IMG.xmp"), sample("lightroom-attributes")));
        Client client;
        const WriteResult result = client.write({photo, rig.photo("NEW.CR2")}, stars(2));
        QCOMPARE(result.failed, 2);
        QCOMPARE(contentOf(rig.file("IMG.xmp")), sample("lightroom-attributes"));
        QCOMPARE(entriesIn(rig.media()), (QStringList{"IMG.CR2", "IMG.xmp", "NEW.CR2"}));
    }

    // ---- one write ----
    void aWriteIsRecordedWithTheEarlierContent() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        const QByteArray before = sample("lightroom-attributes");
        QVERIFY(before.contains("xmp:Rating=\"4\""));
        QVERIFY(writeBytes(sidecar, before));
        Client client;
        const WriteResult result = client.write({photo}, stars(2));
        QCOMPARE(result.photos.size(), 1u);
        QVERIFY2(result.photos[0].code == SidecarCode::Written, qPrintable(result.photos[0].detail));
        QCOMPARE(result.photos[0].sidecars, QStringList{sidecar});
        QVERIFY(result.photos[0].marks.has_value());
        QCOMPARE(result.photos[0].marks->stars, 2);
        QCOMPARE(result.written, 1);
        QByteArray after = before;                                              // everything else is kept, byte for byte
        after.replace("xmp:Rating=\"4\"", "xmp:Rating=\"2\"");
        QCOMPARE(contentOf(sidecar), after);
        const auto records = recordsOf(*rig.journal);
        QCOMPARE(records.size(), 1u);
        QCOMPARE(records[0].summary.header.kind, Kind::SidecarWrite);
        QCOMPARE(records[0].summary.state, State::Completed);
        QCOMPARE(records[0].items.size(), 1u);
        const auto& item = records[0].items[0];
        QVERIFY(item.outcome.has_value());
        QCOMPARE(item.outcome->outcome, Outcome::Done);
        QCOMPARE(item.outcome->undo, std::uint32_t(UndoCapability::RestorePreimage));
        QCOMPARE(contentOf(item.intent.preimagePath), before);
        QCOMPARE(entriesIn(rig.media()), (QStringList{"IMG.CR2", "IMG.xmp"}));
        QVERIFY(rig.photosAreUntouched());
    }
    void aNewSidecar() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2");
        Client client;
        QCOMPARE(client.write({photo}, stars(3)).written, 1);
        QCOMPARE(entriesIn(rig.media()), (QStringList{"IMG.CR2", "IMG.xmp"}));
        QCOMPARE(client.read(photo).rating(), std::optional<std::int8_t>(3));
        const auto records = recordsOf(*rig.journal);
        QCOMPARE(records.size(), 1u);
        QVERIFY(records[0].items.at(0).intent.preimagePath.isEmpty());
        QCOMPARE(records[0].items.at(0).outcome->undo, std::uint32_t(UndoCapability::TrashCopy));
    }
    void nothingToChangeNeedsNoRecord() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2");
        QVERIFY(writeBytes(rig.file("IMG.xmp"), sample("lightroom-attributes")));
        Client client;
        const WriteResult result = client.write({photo}, stars(4));
        QCOMPARE(result.unchanged, 1);
        QCOMPARE(result.photos.at(0).marks->stars, 4);
        QCOMPARE(contentOf(rig.file("IMG.xmp")), sample("lightroom-attributes"));
        QVERIFY(recordsOf(*rig.journal).empty());
    }
    void aSidecarThatCantBeEditedStays() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2");
        QVERIFY(writeBytes(rig.file("IMG.xmp"), "<x:xmpmeta><cut off"));
        Client client;
        const WriteResult result = client.write({photo}, stars(4));
        QCOMPARE(result.photos.at(0).code, SidecarCode::Refused);
        QVERIFY(!result.photos.at(0).detail.isEmpty());
        QCOMPARE(contentOf(rig.file("IMG.xmp")), QByteArray("<x:xmpmeta><cut off"));
        QVERIFY(recordsOf(*rig.journal).empty());
        QVERIFY(!client.read(photo).known);
    }

    void whatIsNoOrdinaryFileStays() {
        Rig rig;
        rig.install();
        const QString folder = rig.photo("a.CR2"), locked = rig.photo("b.CR2");
        QVERIFY(QDir().mkpath(rig.file("a.xmp")));
        QVERIFY(writeBytes(rig.file("b.xmp"), sample("lightroom-attributes")));
        QVERIFY(QFile::setPermissions(rig.file("b.xmp"), QFile::ReadOwner | QFile::ReadUser));
        const bool writable = QFileInfo(rig.file("b.xmp")).isWritable(); // for an administrator on Linux
        Client client;
        const WriteResult result = client.write({folder, locked}, stars(2));
        QVERIFY(QFile::setPermissions(rig.file("b.xmp"), QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser));
        QCOMPARE(result.photos.at(0).code, SidecarCode::NotAFile);
        QVERIFY(QFileInfo(rig.file("a.xmp")).isDir());
        if (writable) QSKIP("this account can write a read-only file");
        QCOMPARE(result.photos.at(1).code, SidecarCode::ReadOnly);
        QCOMPARE(contentOf(rig.file("b.xmp")), sample("lightroom-attributes"));
    }
    void aLinkedSidecarIsNotFollowed() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("a.CR2");
        QVERIFY(writeBytes(rig.file("elsewhere"), sample("lightroom-attributes")));
        const bool linked = cstest::makeFileSymlink(rig.file("elsewhere"), rig.file("a.xmp"));
#ifdef Q_OS_WIN
        if (!linked) QSKIP("this account can't create a symbolic link");
#endif
        QVERIFY(linked);
        Client client;
        QCOMPARE(client.write({photo}, stars(2)).photos.at(0).code, SidecarCode::NotAFile);
        QVERIFY(QFileInfo(rig.file("a.xmp")).isSymLink());
        QCOMPARE(contentOf(rig.file("elsewhere")), sample("lightroom-attributes"));
    }
    void aSidecarThatIsCutShortStays() {
        const QByteArray whole = sample("lightroom-attributes");
        const auto upTo = [&](const char* text) { return whole.left(whole.indexOf(text)); };
        const std::vector<QByteArray> starts{upTo("</x:xmpmeta>"), upTo("</rdf:RDF>"), upTo("</rdf:Description>"), upTo("xmp:Label"), whole.left(1), "\xEF\xBB\xBF", " \n"};
        Rig rig;
        rig.install();
        QStringList photos;
        for (std::size_t i = 0; i < starts.size(); ++i) {
            QVERIFY(!starts[i].isEmpty() && starts[i].size() < whole.size());
            photos << rig.photo(QStringLiteral("p%1.CR2").arg(i));
            QVERIFY(writeBytes(rig.file(QStringLiteral("p%1.xmp").arg(i)), starts[i]));
        }
        Client client;
        const WriteResult result = client.write(photos, stars(2));
        for (std::size_t i = 0; i < starts.size(); ++i) {
            QCOMPARE(result.photos.at(i).code, SidecarCode::Refused);
            QCOMPARE(contentOf(rig.file(QStringLiteral("p%1.xmp").arg(i))), starts[i]);
        }
        QVERIFY(recordsOf(*rig.journal).empty());
        // And at every other place before the last tag is complete.
        Decoder decoder;
        const qsizetype end = whole.lastIndexOf("</x:xmpmeta>") + qstrlen("</x:xmpmeta>");
        xmp::Marks marks;
        for (qsizetype size = 1; size < end; ++size) {
            const auto edited = decoder.edited(whole.left(size), stars(2), &marks);
            QVERIFY2(!edited, qPrintable(QString::number(size)));
        }
        QCOMPARE(decoder.process.state(), QProcess::Running);                   // refused, each of them, and not ended
        QVERIFY(decoder.edited(whole, stars(2), &marks).has_value());
    }

    // ---- a sidecar that another program is saving ----
    void anEmptySidecarIsNotReplaced() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        QVERIFY(writeBytes(sidecar, sample("lightroom-attributes")));
        QFile theirs(sidecar);                       // it has begun to save: the file is empty and still open
        QVERIFY(theirs.open(QIODevice::WriteOnly | QIODevice::Truncate));
        Client client(QStringLiteral(GLANCELOT_DECODER_PATH), 0, kLong, kLong, 100);
        const WriteResult result = client.write({photo}, stars(2));
        QCOMPARE(result.photos.at(0).code, SidecarCode::Changed);
        QVERIFY(!result.photos.at(0).help.isEmpty());
        QCOMPARE(theirs.write(sample("darktable-list")), qint64(sample("darktable-list").size()));
        theirs.close();
        QCOMPARE(contentOf(sidecar), sample("darktable-list"));                 // what it saved is where it saved it
        QCOMPARE(entriesIn(rig.media()), (QStringList{"IMG.CR2", "IMG.xmp"}));
        QVERIFY(recordsOf(*rig.journal).empty());
        QCOMPARE(client.write({photo}, label("Red")).written, 1);
    }
    void aSaveThatEndsSoonIsWaitedFor() {
        Rig rig;
        rig.install();
        const QString saving = rig.photo("a.CR2"), other = rig.photo("b.CR2");
        QVERIFY(writeBytes(rig.file("a.xmp"), ""));
        QVERIFY(QFile::exists(rig.file("a.xmp")));
        // The service has seen the empty file by the time it replaces the other one.
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) {
            if (point == FaultPoint::Replace && contentOf(rig.file("a.xmp")).isEmpty()) writeBytes(rig.file("a.xmp"), sample("lightroom-attributes"));
            return false;
        });
        QVERIFY(writeBytes(rig.file("b.xmp"), sample("lightroom-attributes")));
        Client client;
        const WriteResult result = client.write({saving, other}, stars(2));
        QCOMPARE(result.written, 2);
        QVERIFY(contentOf(rig.file("a.xmp")).contains("xmp:Rating=\"2\""));
        QVERIFY(contentOf(rig.file("a.xmp")).contains("xmp:Label=\"Red\""));
    }
    // Another program saves a sidecar and takes its time. Another photo's mark doesn't wait for that.
    void anEmptySidecarHoldsUpNobodyElse() {
        Rig rig;
        rig.install();
        const QString saving = rig.photo("a.CR2"), other = rig.photo("b.CR2");
        QVERIFY(writeBytes(rig.file("a.xmp"), ""));
        Client client;
        const quint64 first = client.service.write({saving}, stars(2)), second = client.service.write({other}, stars(3));
        QVERIFY(first != 0 && second != 0);
        QVERIFY(client.finished(1));
        QCOMPARE(client.results[0].id, second);
        QCOMPARE(client.results[0].written, 1);
        QVERIFY(client.service.pendingEdit(saving).has_value());                // it still waits, and its key still shows
        QVERIFY(client.service.writesPending());
        QVERIFY(recordsOf(*rig.journal).size() == 1u);
        QVERIFY(writeBytes(rig.file("a.xmp"), sample("lightroom-attributes")));
        QVERIFY(client.finished(2));
        QCOMPARE(client.results[1].id, first);
        QCOMPARE(client.results[1].written, 1);
        QVERIFY(contentOf(rig.file("a.xmp")).contains("xmp:Rating=\"2\""));
        QVERIFY(contentOf(rig.file("a.xmp")).contains("xmp:Label=\"Red\""));
    }
    // The other program is through when the later write looks. Going first, that one would lose its value to the older one.
    void aLaterWriteToTheSameSidecarWaits() {
        Rig rig;
        rig.install();
        const QString raw = rig.photo("IMG.CR2"), jpg = rig.photo("IMG.jpg");
        QVERIFY(writeBytes(rig.file("IMG.xmp"), ""));
        qputenv("GLANCELOT_FAKE_WORKER", "saves");   // when it is asked about the JPEG
        Client client(QCoreApplication::applicationFilePath(), 0, kLong, kLong, 3000);
        const quint64 first = client.service.write({raw}, stars(2)), second = client.service.write({jpg}, stars(3));
        QVERIFY(first != 0 && second != 0);
        QVERIFY(client.finished(2));
        QCOMPARE(client.results[0].id, first);
        QCOMPARE(client.results[0].photos.at(0).code, SidecarCode::Changed);
        QCOMPARE(client.results[1].id, second);
        QCOMPARE(client.results[1].written, 1);
    }
    // The later write doesn't cut the moment of the older one short.
    void anOlderWriteKeepsItsMoment() {
        Rig rig;
        rig.install();
        const QString raw = rig.photo("IMG.CR2"), jpg = rig.photo("IMG.jpg");
        QVERIFY(writeBytes(rig.file("IMG.xmp"), ""));
        Client client;
        const quint64 first = client.service.write({raw}, stars(2)), other = client.service.write({rig.photo("b.CR2")}, stars(1));
        QVERIFY(first != 0 && other != 0);
        QVERIFY(client.finished(1));                 // so the first one has looked and waits
        QVERIFY(client.service.write({jpg}, stars(3)) != 0);
        QVERIFY(!QTest::qWaitFor([&] { return client.results.size() > 1; }, 500)); // sleep-ok: nothing may happen until the file is saved
        QVERIFY(writeBytes(rig.file("IMG.xmp"), sample("lightroom-attributes")));
        QVERIFY(client.finished(3));
        QCOMPARE(client.results[0].id, other);
        QCOMPARE(client.results[1].id, first);
        QCOMPARE(client.results[1].written, 1);
        QCOMPARE(client.results[2].written, 1);
        QVERIFY(contentOf(rig.file("IMG.xmp")).contains("xmp:Rating=\"3\""));
        QVERIFY(contentOf(rig.file("IMG.xmp")).contains("xmp:Label=\"Red\""));
    }
    // Two photos are marked together, and the sidecar of one is being saved, so the write is done with only one of them. A newer mark for
    // that one is what counts in the end, and what shows all the time.
    void aWriteThatIsPartlyDoneComesFirst_data() {
        QTest::addColumn<QString>("later");          // the photo with the newer mark
        QTest::addColumn<xmp::Edit>("edit");
        QTest::addColumn<xmp::Edit>("newer");
        QTest::addColumn<bool>("own");               // a.CR2 has its own sidecar, so a JPEG beside it makes the shared one
        QTest::newRow("other stars") << "a.CR2" << stars(3) << stars(5) << false;
        QTest::newRow("a rejection that is taken back") << "a.CR2" << flag(xmp::Flag::Reject) << flag(xmp::Flag::None) << false;
        QTest::newRow("the JPEG with the same sidecar") << "a.jpg" << stars(3) << stars(5) << false;
        QTest::newRow("the JPEG of a RAW with its own") << "a.jpg" << stars(3) << stars(5) << true;
    }
    void aWriteThatIsPartlyDoneComesFirst() {
        QFETCH(QString, later);
        QFETCH(xmp::Edit, edit);
        QFETCH(xmp::Edit, newer);
        QFETCH(bool, own);
        Rig rig;
        rig.install();
        const QString a = rig.photo("a.CR2"), b = rig.photo("b.CR2"), photo = later == "a.CR2" ? a : rig.photo(later);
        const QString written = rig.file(own ? "a.CR2.xmp" : "a.xmp");
        if (own) QVERIFY(writeBytes(written, sample("lightroom-attributes")));
        QVERIFY(writeBytes(rig.file("b.xmp"), ""));
        Client client;
        const xmp::Marks wanted = sidecar::preview({}, newer);
        std::vector<xmp::Marks> shown;               // for the later photo, whenever there is a result, as a view does it
        connect(&client.service, &SidecarService::finished, &client.service, [&](const WriteResult& result) {
            for (const auto& one : result.photos) {
                if (one.photo != photo || !one.marks) continue;
                const auto pending = client.service.pendingEdit(photo);
                shown.push_back(pending ? sidecar::preview(*one.marks, *pending) : *one.marks);
            }
        });
        const quint64 first = client.service.write({a, b}, edit), other = client.service.write({rig.photo("c.CR2")}, stars(1));
        QVERIFY(first != 0 && other != 0);
        QVERIFY(client.finished(1));                 // so the first one has looked, and is done with a
        QCOMPARE(client.results[0].id, other);
        QVERIFY(QFile::exists(written));
        const quint64 second = client.service.write({photo}, newer);
        QVERIFY(second != 0 && second != first);
        QVERIFY(client.service.pendingEdit(photo).has_value());
        QVERIFY(sidecar::preview({}, *client.service.pendingEdit(photo)) == wanted);
        QVERIFY(!QTest::qWaitFor([&] { return client.results.size() > 1; }, 500)); // sleep-ok: nothing may happen until the file is saved
        QVERIFY(sidecar::preview({}, *client.service.pendingEdit(photo)) == wanted);
        QVERIFY(writeBytes(rig.file("b.xmp"), sample("lightroom-attributes")));
        QVERIFY(client.finished(3));
        QCOMPARE(client.results[1].id, first);
        QCOMPARE(client.results[1].written, 2);
        QCOMPARE(client.results[2].id, second);
        QCOMPARE(client.results[2].written, 1);
        QCOMPARE(shown.size(), photo == a ? 2u : 1u);
        for (const xmp::Marks& marks : shown) { QCOMPARE(marks.stars, wanted.stars); QVERIFY(marks.flag == wanted.flag); }
        QVERIFY(client.read(photo).marks == *client.results[2].photos.at(0).marks);
        QVERIFY(!client.service.pendingEdit(photo).has_value());
    }
    // The same, but the other sidecar stays empty until the write gives up, or until the app closes.
    void aWriteThatIsPartlyDoneCanEndEarly_data() {
        QTest::addColumn<bool>("closing");
        QTest::newRow("it gives up") << false;
        QTest::newRow("the app closes") << true;
    }
    void aWriteThatIsPartlyDoneCanEndEarly() {
        QFETCH(bool, closing);
        Rig rig;
        rig.install();
        const QString a = rig.photo("a.CR2"), b = rig.photo("b.CR2"), c = rig.photo("c.CR2");
        QVERIFY(writeBytes(rig.file("b.xmp"), ""));
        Client client(QStringLiteral(GLANCELOT_DECODER_PATH), 0, kLong, closing ? 100 : kLong, closing ? kLong : 3000);
        const quint64 first = client.service.write({a, b}, stars(3)), other = client.service.write({c}, stars(1));
        QVERIFY(first != 0 && other != 0);
        QVERIFY(client.finished(1));                 // so the first one has looked, and is done with a
        QVERIFY(contentOf(rig.file("a.xmp")).contains("xmp:Rating=\"3\""));
        const quint64 second = client.service.write({a}, stars(5));
        QVERIFY(second != 0);
        if (closing) client.service.finishQueue();
        QVERIFY(client.finished(3));
        const auto at = [&](quint64 id) { return std::find_if(client.results.begin(), client.results.end(), [&](const WriteResult& r) { return r.id == id; }); };
        QVERIFY(at(first) < at(second) && at(second) != client.results.end());
        QCOMPARE(at(first)->written, 1);
        QCOMPARE(at(first)->failed, 1);
        QCOMPARE(at(first)->photos.at(0).marks->stars, 3);
        QCOMPARE(at(first)->photos.at(1).code, closing ? SidecarCode::Cancelled : SidecarCode::Changed);
        QCOMPARE(at(second)->photos.at(0).code, closing ? SidecarCode::Cancelled : SidecarCode::Written);
        QVERIFY(contentOf(rig.file("a.xmp")).contains(closing ? "xmp:Rating=\"3\"" : "xmp:Rating=\"5\""));
        QCOMPARE(contentOf(rig.file("b.xmp")), QByteArray());
        QCOMPARE(entriesIn(rig.media()), (QStringList{"a.CR2", "a.xmp", "b.CR2", "b.xmp", "c.CR2", "c.xmp"}));
        QVERIFY(!client.service.pendingEdit(a).has_value() && !client.service.writesPending());
        QVERIFY(rig.photosAreUntouched());
    }
    // A sidecar without stars, beside one that is being saved, which turns out to have some.
    void aRejectionWaitsForTheOtherSidecar() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2");
        Decoder decoder;
        xmp::Marks marks;
        QVERIFY(writeBytes(rig.file("IMG.CR2.xmp"), decoder.edited({}, label("Red"), &marks).value()));
        QVERIFY(writeBytes(rig.file("IMG.xmp"), ""));
        Client client;
        QVERIFY(client.service.write({photo}, flag(xmp::Flag::Reject)) != 0);
        QVERIFY(client.service.write({rig.photo("b.CR2")}, stars(3)) != 0);
        QVERIFY(client.finished(1));                 // so the first one has looked and waits
        QVERIFY(writeBytes(rig.file("IMG.xmp"), decoder.edited({}, stars(4), &marks).value()));
        QVERIFY(client.finished(2));
        QCOMPARE(client.results[1].written, 1);
        QCOMPARE(client.results[1].photos.at(0).marks->starsBeforeReject, 4);
        QCOMPARE(client.write({photo}, flag(xmp::Flag::None)).written, 1);
        QCOMPARE(client.read(photo).rating(), std::optional<std::int8_t>(4));
    }
    void anEmptySidecarIsUnknown() {
        Rig rig;
        const QString photo = rig.photo("IMG.CR2");
        QVERIFY(writeBytes(rig.file("IMG.xmp"), ""));
        QVERIFY(QFile::exists(rig.file("IMG.xmp")));
        Client client;
        QVERIFY(!client.read(photo).known);
    }
    void aFileThatIsStillOpenIsNobodysEdit() {
        Rig rig;
        rig.install();
        copy_safety::patienceMs = 50;
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        const QByteArray before = sample("lightroom-attributes");
        QVERIFY(writeBytes(sidecar, before));
        std::unique_ptr<InUse> scanner;
        journal::detail::setHookForTesting([&](Point point, const QString& path) {
            if (path.contains(QStringLiteral(".~gb")) && QFile::exists(path)) {
#ifdef Q_OS_WIN
                if (point == Point::Look && !scanner) scanner = std::make_unique<InUse>(path);
#else
                // Only its time changes, during the comparison: then it isn't removed, and its content is the original's.
                if (QFile f(path); point == Point::Compare && f.open(QIODevice::ReadWrite)) f.setFileTime(QDateTime::fromSecsSinceEpoch(1700000000), QFileDevice::FileModificationTime);
#endif
            }
            return false;
        });
        Client client;
        const WriteResult result = client.write({photo}, stars(2));
        journal::detail::setHookForTesting({});
        QCOMPARE(result.photos.at(0).code, SidecarCode::Written);
        QCOMPARE(contentOf(result.photos.at(0).detail), before);                // it is still there, and the journal knows
        QCOMPARE(recordsOf(*rig.journal).at(0).summary.heldBackups, 1u);
        QVERIFY(contentOf(sidecar).contains("xmp:Rating=\"2\""));
    }
    // What was replaced is still there and can't be compared.
    void aFileThatCantBeComparedIsSaidToBeSo() {
        if (!InUse::works()) QSKIP("this account can read every file");
        Rig rig;
        rig.install();
        copy_safety::patienceMs = 50;
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        QVERIFY(writeBytes(sidecar, sample("lightroom-attributes")));
        std::unique_ptr<InUse> scanner;
        journal::detail::setHookForTesting([&](Point point, const QString& path) {
            if (point != Point::Look || scanner || !path.contains(QStringLiteral(".~gb")) || !QFile::exists(path)) return false;
#ifndef Q_OS_WIN
            // Here an unreadable file can still be removed. With another time, it isn't.
            if (QFile f(path); f.open(QIODevice::ReadWrite)) f.setFileTime(QDateTime::fromSecsSinceEpoch(1700000000), QFileDevice::FileModificationTime);
#endif
            scanner = std::make_unique<InUse>(path, false);
            return false;
        });
        Client client;
        const WriteResult result = client.write({photo}, stars(2));
        journal::detail::setHookForTesting({});
        scanner.reset();
        QCOMPARE(result.photos.at(0).code, SidecarCode::WrittenNotChecked);
        QCOMPARE(result.written, 1);
        QCOMPARE(result.photos.at(0).marks->stars, 2);
        QCOMPARE(contentOf(result.photos.at(0).detail), sample("lightroom-attributes"));
        QVERIFY(contentOf(sidecar).contains("xmp:Rating=\"2\""));
    }
    // It was in use when it was to be replaced, and no longer when anybody could ask who has it.
    void aReplaceThatFailsOnceIsTriedOnceMore() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        QVERIFY(writeBytes(sidecar, sample("lightroom-attributes")));
        std::atomic_int tries{0};
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) { return point == FaultPoint::Replace && ++tries == 1; });
        Client client;
        const WriteResult result = client.write({photo}, stars(2));
        QCOMPARE(result.photos.at(0).code, SidecarCode::Written);
        QCOMPARE(tries.load(), 2);
        QVERIFY(contentOf(sidecar).contains("xmp:Rating=\"2\""));
        QCOMPARE(entriesIn(rig.media()), (QStringList{"IMG.CR2", "IMG.xmp"}));
    }
    // What becomes of the second attempt, here without the new copy, isn't why the first one failed.
    void aFailureGivesItsFirstReason() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        QVERIFY(writeBytes(sidecar, sample("lightroom-attributes")));
        std::atomic_int tries{0};
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) {
            if (point != FaultPoint::Replace) return false;
            if (++tries == 1) return true;
            for (const QString& name : entriesIn(rig.media())) if (name != "IMG.CR2" && name != "IMG.xmp") QFile::remove(rig.file(name));
            return false;
        });
        Client client;
        const WriteResult result = client.write({photo}, stars(2));
        QCOMPARE(tries.load(), 2);
        QCOMPARE(result.failed, 1);
        QCOMPARE(result.photos.at(0).detail, QStringLiteral("injected replace failure"));
        QCOMPARE(contentOf(sidecar), sample("lightroom-attributes"));
        QCOMPARE(entriesIn(rig.media()), (QStringList{"IMG.CR2", "IMG.xmp"}));
    }
    void aFileThatIsOpenForAMomentIsWaitedFor_data() {
        QTest::addColumn<bool>("failing");
        QTest::newRow("the drive works") << false;
        QTest::newRow("after an error of the drive") << true;                   // then the earlier copy stays, and this one goes
    }
    void aFileThatIsOpenForAMomentIsWaitedFor() {
        QFETCH(bool, failing);
        if (!InUse::works()) QSKIP("this account can read every file");
        Rig rig;
        rig.install();
        copy_safety::patienceMs = kLong;
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        QVERIFY(writeBytes(sidecar, sample("lightroom-attributes")));
        Drive drive;
        rig.use(drive);
        Client client;
        if (failing) {
            drive.errors = 1;
            QCOMPARE(client.write({photo}, stars(3)).photos.at(0).code, SidecarCode::Unconfirmed);
        }
        std::unique_ptr<InUse> scanner;
        std::atomic_int looks{0};
        journal::detail::setHookForTesting([&](Point point, const QString& path) {
            if (point != Point::Look || !path.contains(QStringLiteral(".~gb")) || !QFile::exists(path)) return false;
            ++looks;
            if (looks == 1) {
#ifdef Q_OS_WIN
                scanner = std::make_unique<InUse>(path);
#else
                scanner = std::make_unique<InUse>(sidecar);                     // the new file, which is compared first
#endif
            }
            if (looks == 3) scanner.reset();                                    // it was tried twice by then
            return false;
        });
        const WriteResult result = client.write({photo}, stars(2));
        journal::detail::setHookForTesting({});
        QCOMPARE(result.photos.at(0).code, failing ? SidecarCode::Unconfirmed : SidecarCode::Written);
        if (!failing) QCOMPARE(result.photos.at(0).detail, QString());
        QVERIFY(looks >= 3);
        QCOMPARE(rig.copies().size(), failing ? 1 : 0);
        QCOMPARE(entriesIn(rig.media()).size(), failing ? 3 : 2);               // nothing else
        QCOMPARE(recordsOf(*rig.journal).at(0).summary.heldBackups, 0u);
    }
#ifdef Q_OS_WIN
    void aSidecarInUseIsWaitedFor_data() {
        QTest::addColumn<bool>("saved");
        QTest::newRow("it is only read") << false;
        QTest::newRow("it is saved") << true;
    }
    void aSidecarInUseIsWaitedFor() {
        QFETCH(bool, saved);
        Rig rig;
        rig.install();
        copy_safety::patienceMs = kLong;
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        QVERIFY(writeBytes(sidecar, sample("lightroom-attributes")));
        std::unique_ptr<InUse> scanner;
        QFile theirs(sidecar);                       // Qt opens files without sharing their deletion
        std::atomic_int tries{0};
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) {
            if (point != FaultPoint::Replace) return false;
            ++tries;
            if (tries == 1 && saved) { if (theirs.open(QIODevice::WriteOnly | QIODevice::Truncate)) { theirs.write("theirs"); theirs.flush(); } }
            else if (tries == 1) scanner = std::make_unique<InUse>(sidecar);
            else if (tries == 3) scanner.reset();
            return false;
        });
        Client client;
        const WriteResult result = client.write({photo}, stars(2));
        theirs.close();
        QCOMPARE(result.photos.at(0).code, saved ? SidecarCode::Changed : SidecarCode::Written);
        QCOMPARE(tries.load(), saved ? 1 : 3);
        if (saved) QCOMPARE(contentOf(sidecar), QByteArray("theirs"));
        QCOMPARE(entriesIn(rig.media()), (QStringList{"IMG.CR2", "IMG.xmp"}));
    }
#endif
    void aDriveThatCantSaveTheNewContentLeavesTheSidecar() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2");
        QVERIFY(writeBytes(rig.file("IMG.xmp"), sample("lightroom-attributes")));
        sidecar::syncFaultForTesting = [](const QString&) { return true; };
        Client client;
        const WriteResult result = client.write({photo, rig.photo("NEW.CR2")}, stars(2));
        for (const auto& p : result.photos) QCOMPARE(p.code, SidecarCode::Failed);
        QCOMPARE(contentOf(rig.file("IMG.xmp")), sample("lightroom-attributes"));
        QCOMPARE(entriesIn(rig.media()), (QStringList{"IMG.CR2", "IMG.xmp", "NEW.CR2"}));
    }

    // ---- the contract's three kill points ----
    void killed_data() {
        QTest::addColumn<QString>("when");
        QTest::addColumn<bool>("exists");
        for (const char* when : {"after the intent", "after the seal", "after the replace"})
            for (const bool exists : {true, false}) QTest::addRow("%s, %s sidecar", when, exists ? "existing" : "new") << QString(when) << exists;
    }
    void killed() {
        QFETCH(QString, when);
        QFETCH(bool, exists);
        Rig rig;
        rig.photo("IMG.CR2");
        const QString sidecar = rig.file("IMG.xmp");
        const QByteArray before = exists ? sample("lightroom-attributes") : QByteArray("<missing>");
        if (exists) QVERIFY(writeBytes(sidecar, before));
        QVERIFY(rig.killed({when}));
        const bool done = when == "after the replace";
        rig.install();
        const auto report = rig.journal->reconcile();
        QCOMPARE(report.operations.size(), 1u);
        QCOMPARE(report.operations[0].resolvedDone, done ? 1u : 0u);
        QCOMPARE(report.operations[0].notStarted, done ? 0u : 1u);
        QCOMPARE(report.operations[0].stillUnknown, 0u);
        QCOMPARE(contentOf(sidecar) == before, !done);
        QStringList left{"IMG.CR2"};
        if (exists || done) left << "IMG.xmp";
        QCOMPARE(entriesIn(rig.media()), left);
        const auto records = recordsOf(*rig.journal);
        QCOMPARE(records.size(), 1u);
        const auto& item = records[0].items.at(0);
        if (done) {
            QCOMPARE(item.outcome->outcome, Outcome::Done);
            QCOMPARE(item.outcome->undo, std::uint32_t(exists ? UndoCapability::RestorePreimage : UndoCapability::TrashCopy));
        }
        if (exists) QCOMPARE(QFile::exists(item.intent.preimagePath), done);
        if (exists && done) QCOMPARE(contentOf(item.intent.preimagePath), before);
        QVERIFY(rig.photosAreUntouched());
    }

    // ---- no journal, no write ----
    void withoutAJournalNothingIsWritten_data() {
        QTest::addColumn<QString>("what");
        for (const char* what : {"none installed", "no folder", "full before the intent"}) QTest::newRow(what) << QString(what);
    }
    void withoutAJournalNothingIsWritten() {
        QFETCH(QString, what);
        Rig rig;
        const QString photo = rig.photo("IMG.CR2"), other = rig.photo("NEW.CR2");
        QVERIFY(writeBytes(rig.file("IMG.xmp"), sample("lightroom-attributes")));
        if (what == "no folder") {                   // a file where the folder should be; permissions wouldn't stop an administrator
            QVERIFY(QDir().mkpath(QFileInfo(rig.journalDir()).path()));
            QVERIFY(writeBytes(rig.journalDir(), "in the way"));
        }
        if (what != "none installed") rig.install();
        std::atomic_int appends{0};
        if (what == "full before the intent")
            journal::detail::setHookForTesting([&](Point point, const QString&) { return point == Point::Append && ++appends == 2; }); // the first is the header
        Client client;
        const WriteResult result = client.write({photo, other}, stars(2));
        QCOMPARE(result.failed, 2);
        for (const auto& p : result.photos) QCOMPARE(p.code, SidecarCode::Unrecorded);
        QVERIFY(!result.why.isEmpty());
        QCOMPARE(contentOf(rig.file("IMG.xmp")), sample("lightroom-attributes"));
        QCOMPARE(entriesIn(rig.media()), (QStringList{"IMG.CR2", "IMG.xmp", "NEW.CR2"}));
    }
    void aJournalThatStopsPartwayStopsTheWrites() {
        Rig rig;
        rig.install();
        QStringList photos;
        for (int i = 0; i < 140; ++i) photos << rig.photo(QStringLiteral("p%1.CR2").arg(i, 3, 10, QLatin1Char('0')));
        std::atomic_int replaced{0}, appends{0};
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) { if (point == FaultPoint::Replace) ++replaced; return false; });
        // After the first batch of 64: its outcomes, and then the intents of the second. The third could be recorded again.
        journal::detail::setHookForTesting([&](Point point, const QString&) { return point == Point::Append && replaced == 64 && ++appends == 2; });
        Client client;
        const WriteResult result = client.write(photos, stars(2));
        QCOMPARE(result.written, 64);
        QCOMPARE(result.failed, 76);
        QVERIFY(!result.why.isEmpty());
        QCOMPARE(result.photos.at(139).code, SidecarCode::Unrecorded);
        QCOMPARE(entriesIn(rig.media()).filter(".xmp").size(), 64);
        QCOMPARE(entriesIn(rig.media()).size(), 204);
        QCOMPARE(recordsOf(*rig.journal).at(0).summary.done, 64u);
    }
    void aLostOutcomeIsFoundAtTheNextStart() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2");
        std::atomic_bool replaced{false};
        std::atomic_int appends{0};
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) { if (point == FaultPoint::Replace) replaced = true; return false; });
        journal::detail::setHookForTesting([&](Point point, const QString&) { return point == Point::Append && replaced && ++appends == 1; });
        Client client;
        QCOMPARE(client.write({photo}, stars(2)).written, 1);
        journal::detail::setHookForTesting({});
        QCOMPARE(recordsOf(*rig.journal).at(0).summary.state, State::Interrupted);  // not finished without the outcome
        const auto report = rig.journal->reconcile();
        QCOMPARE(report.operations.size(), 1u);
        QCOMPARE(report.operations[0].resolvedDone, 1u);
    }

    void ratingsLeaveTheRestOfTheHistory() {
        Rig rig;
        rig.install();
        const auto finished = [&](Kind kind) -> quint64 {
            OperationHeader header;
            header.kind = kind; header.itemCount = 1;
            const auto operation = rig.journal->begin(header, nullptr);
            return operation && operation->setState(State::Completed).code == Code::Ok ? operation->id().value : 0;
        };
        const auto has = [&](quint64 id) { const auto all = recordsOf(*rig.journal); return std::any_of(all.begin(), all.end(), [id](const Recorded& r) { return r.summary.id.value == id; }); };
        const auto ratings = [&] { const auto all = recordsOf(*rig.journal); return int(std::count_if(all.begin(), all.end(), [](const Recorded& r) { return r.summary.header.kind == Kind::SidecarWrite; })); };
        const quint64 deletion = finished(Kind::Trash);
        QVERIFY(deletion != 0);
        const qint64 then = QDateTime::currentMSecsSinceEpoch();                // so that the deletion is the oldest for certain
        QTRY_VERIFY_WITH_TIMEOUT(QDateTime::currentMSecsSinceEpoch() > then, 10000);
        for (int i = 0; i < kMaxRetainedOperations + 5; ++i) QVERIFY(finished(Kind::SidecarWrite) != 0);
        Client client;
        QCOMPARE(client.write({rig.photo("IMG.CR2")}, stars(3)).written, 1);
        QVERIFY(has(deletion));
        QCOMPARE(ratings(), kMaxRetainedOperations + 6);
        // They have a limit, too.
        journal::detail::limits().retained = 2;
        QVERIFY(finished(Kind::SidecarWrite) != 0);
        QVERIFY(has(deletion));
        QCOMPARE(ratings(), 2 * journal::detail::kSidecarWritesPerOther);
        // When the space runs out, the oldest rating goes and not the older deletion.
        journal::detail::limits().retained = kMaxRetainedOperations;
        qint64 used = 0;
        const QFileInfoList files = QDir(rig.journalDir()).entryInfoList({"op-*.gjl", "pre-*.bin"}, QDir::Files);
        for (const QFileInfo& file : files) used += file.size();
        journal::detail::limits().journalBytes = used + 4096 + 900 - 1;         // one byte less than a record for one item asks for
        QVERIFY(finished(Kind::SidecarWrite) != 0);
        QVERIFY(has(deletion));
        QCOMPARE(ratings(), 2 * journal::detail::kSidecarWritesPerOther);       // one went, and one was added
    }

    // ---- save conflicts ----
    void aChangedSidecarIsNotOverwritten_data() {
        QTest::addColumn<QString>("change");
        for (const char* change : {"another size", "same size", "same size and time", "removed", "appeared", "appeared at the last moment"})
            QTest::newRow(change) << QString(change);
    }
    void aChangedSidecarIsNotOverwritten() {
        QFETCH(QString, change);
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        const bool existed = !change.startsWith("appeared");
        const QByteArray before = sample("lightroom-attributes");
        const QDateTime then = QDateTime::fromSecsSinceEpoch(1700000000);     // whole seconds, so that it can be set again exactly
        const auto setTime = [&] { QFile f(sidecar); return f.open(QIODevice::ReadWrite) && f.setFileTime(then, QFileDevice::FileModificationTime); };
        if (existed) { QVERIFY(writeBytes(sidecar, before)); QVERIFY(setTime()); }
        QByteArray theirs = before;
        theirs.replace("xmp:Rating=\"4\"", "xmp:Rating=\"1\"");
        if (change == "another size") theirs += "\n";
        if (change == "removed") theirs = "<missing>";
        std::atomic_bool right{true};
        const auto theyChangeIt = [&] {
            if (change == "removed") right = QFile::remove(sidecar);
            else right = writeBytes(sidecar, theirs) && (change != "same size and time" || setTime());
        };
        const bool late = change == "appeared at the last moment";
        // By then the worker has the old content and has answered.
        journal::detail::setHookForTesting([&](Point point, const QString&) { if (point == Point::IntentsDurable && !late) theyChangeIt(); return false; });
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) { if (point == FaultPoint::Replace && late) theyChangeIt(); return false; });
        Client client;
        const WriteResult result = client.write({photo}, stars(2));
        QVERIFY(right);
        QCOMPARE(result.photos.at(0).code, SidecarCode::Changed);
        QCOMPARE(result.failed, 1);
        QCOMPARE(contentOf(sidecar), theirs);
        QCOMPARE(entriesIn(rig.media()), change == "removed" ? QStringList{"IMG.CR2"} : (QStringList{"IMG.CR2", "IMG.xmp"}));
        QCOMPARE(recordsOf(*rig.journal).at(0).items.at(0).outcome->outcome, Outcome::Changed);
    }
    void aSaveInTheLastMomentIsKept_data() {
        QTest::addColumn<QByteArray>("theirs");
        QTest::newRow("small") << QByteArray("theirs");
        QTest::newRow("too large to read") << QByteArray(protocol::kMaxBodyBytes + 1, 'x');
    }
    void aSaveInTheLastMomentIsKept() {
        QFETCH(QByteArray, theirs);
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        QVERIFY(writeBytes(sidecar, sample("lightroom-attributes")));
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) { if (point == FaultPoint::Replace) writeBytes(sidecar, theirs); return false; });
        Client client;
        const WriteResult result = client.write({photo}, stars(2));
        QCOMPARE(result.photos.at(0).code, SidecarCode::WrittenOverEdit);
        QVERIFY(contentOf(result.photos.at(0).detail) == theirs);
        QVERIFY(contentOf(sidecar).contains("xmp:Rating=\"2\""));
        QCOMPARE(recordsOf(*rig.journal).at(0).summary.heldBackups, 1u);
    }
    void aFailedReplaceLeavesTheSidecar() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2");
        QVERIFY(writeBytes(rig.file("IMG.xmp"), sample("lightroom-attributes")));
        copy_safety::setFaultHookForTesting([](FaultPoint point, const QString&, qint64) { return point == FaultPoint::Replace; });
        Client client;
        const WriteResult result = client.write({photo, rig.photo("NEW.CR2")}, stars(2));
        for (const auto& p : result.photos) QCOMPARE(p.code, SidecarCode::Failed);
        QCOMPARE(contentOf(rig.file("IMG.xmp")), sample("lightroom-attributes"));
        QCOMPARE(entriesIn(rig.media()), (QStringList{"IMG.CR2", "IMG.xmp", "NEW.CR2"}));
    }
    // ---- a drive that reports an error ----
    void aChangeCountsAlsoWhenTheDriveReportsAnError() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2"), fresh = rig.photo("NEW.CR2");
        QVERIFY(writeBytes(rig.file("IMG.xmp"), sample("lightroom-attributes")));
        Drive drive;
        rig.use(drive);
        drive.errors = 1;
        Client client;
        const WriteResult result = client.write({photo, fresh}, stars(2));
        QCOMPARE(result.photos.size(), 2u);
        for (const auto& p : result.photos) {
            QCOMPARE(p.code, SidecarCode::Unconfirmed);
            QVERIFY(p.marks && p.hasStars);
            QCOMPARE(p.marks->stars, 2);
            QCOMPARE(p.sidecars.size(), 1);
        }
        QCOMPARE(result.written, 2);
        QCOMPARE(result.failed, 0);
        QVERIFY(contentOf(rig.file("IMG.xmp")).contains("xmp:Rating=\"2\""));
        QVERIFY2(result.note.contains(QDir::toNativeSeparators(rig.media()) + QStringLiteral("”")), qPrintable(result.note));
        const auto records = recordsOf(*rig.journal);
        QCOMPARE(records.at(0).items.size(), 2u);
        for (const auto& item : records.at(0).items) {                          // the journal calls nothing done that isn't confirmed
            QCOMPARE(item.outcome->outcome, Outcome::Failed);
            QCOMPARE(item.outcome->undo, 0u);
        }
        const WriteResult next = client.write({photo}, stars(3));
        QCOMPARE(next.photos.at(0).code, SidecarCode::Unconfirmed);
        QCOMPARE(next.photos.at(0).marks->stars, 3);
        QCOMPARE(next.note, QString());                                         // said already
        QVERIFY(QDir().mkpath(rig.file("other")));
        const WriteResult below = client.write({rig.photo("other/IMG.CR2")}, stars(3));
        QCOMPARE(below.photos.at(0).code, SidecarCode::Unconfirmed);            // the drive isn't trusted there either
        QVERIFY2(below.note.contains(QStringLiteral("other”")), qPrintable(below.note));
        QVERIFY(rig.photosAreUntouched());
    }
    void oneCopyIsKeptForEachSidecar_data() {
        QTest::addColumn<int>("photos");
        QTest::addColumn<int>("times");
        QTest::newRow("one photo, 20 times") << 1 << 20;
        QTest::newRow("20 photos, once each") << 20 << 1;
    }
    void oneCopyIsKeptForEachSidecar() {
        QFETCH(int, photos);
        QFETCH(int, times);
        Rig rig;
        rig.install();
        Drive drive;
        rig.use(drive);
        const QByteArray before = sample("lightroom-attributes");               // 4 stars
        QStringList all;
        for (int i = 0; i < photos; ++i) {
            all << rig.photo(QStringLiteral("IMG%1.CR2").arg(i));
            QVERIFY(writeBytes(rig.file(QStringLiteral("IMG%1.xmp").arg(i)), before));
        }
        const QString other = rig.photo("OTHER.CR2");
        QVERIFY(writeBytes(rig.file("OTHER.xmp"), before));
        Client client;
        QCOMPARE(client.write({other}, stars(2)).photos.at(0).code, SidecarCode::Written);
        const int usual = drive.asked.exchange(0);
        QVERIFY(usual > 0);
        drive.errors = 1;
        int notes = 0;
        for (int time = 0; time < times; ++time) {
            for (const QString& photo : all) {
                const WriteResult result = client.write({photo}, stars(1 + time % 5));
                QCOMPARE(result.photos.at(0).code, SidecarCode::Unconfirmed);
                QCOMPARE(result.photos.at(0).marks->stars, 1 + time % 5);
                notes += !result.note.isEmpty();
                QVERIFY(drive.asked.exchange(0) <= usual);                      // no second question, not even about the copy
            }
        }
        QCOMPARE(notes, 1);
        const QStringList copies = rig.copies();
        QCOMPARE(copies.size(), photos);
        for (const QString& copy : copies) QCOMPARE(contentOf(copy), before);   // the last state that the drive has confirmed
        QCOMPARE(heldBy(*rig.journal), quint32(photos));
        QVERIFY(rig.photosAreUntouched());
    }
    // Within one run of the app. An error of the drive counts for its folder until the next start, so these tests let the app forget it: as
    // when nobody could ask the drive for a moment (aDriveThatCantBeAskedIsNoError).
    void aSavedChangeRemovesTheCopy() {
        Rig rig;
        rig.install();
        Drive drive;
        rig.use(drive);
        const QByteArray before = sample("lightroom-attributes");
        const QString one = rig.photo("A.CR2"), two = rig.photo("B.CR2"), three = rig.photo("C.CR2");
        for (const char* name : {"A.xmp", "B.xmp", "C.xmp"}) QVERIFY(writeBytes(rig.file(name), before));
        Client client;
        drive.errors = 1;
        QCOMPARE(client.write({one, two}, stars(2)).written, 2);
        const quint64 both = rig.journal->list().at(0).id.value;
        QCOMPARE(client.write({three}, stars(2)).photos.at(0).code, SidecarCode::Unconfirmed);
        quint64 single = 0;
        for (const OperationSummary& s : rig.journal->list()) if (s.id.value != both) single = s.id.value;
        QVERIFY(single != 0);
        QCOMPARE(rig.kept(), (QByteArrayList{before, before, before}));
        copy_safety::forgetUnsavedFoldersForTesting();
        drive.asked = 0;
        const WriteResult first = client.write({one}, stars(3));
        QCOMPARE(first.photos.at(0).code, SidecarCode::Written);
        QCOMPARE(first.note, QString());
        const int asked = drive.asked;
        QCOMPARE(rig.kept(), (QByteArrayList{before, before}));
        QCOMPARE(heldBy(*rig.journal), 2u);
        QCOMPARE(client.write({two}, stars(3)).photos.at(0).code, SidecarCode::Written);
        QCOMPARE(rig.kept(), QByteArrayList{before});
        QVERIFY(rig.remembers(both));                                           // each of its two photos may need the other's sealed copy
        QVERIFY(rig.remembers(single));
        QCOMPARE(client.write({three}, stars(3)).photos.at(0).code, SidecarCode::Written);
        QCOMPARE(rig.copies(), QStringList());
        QCOMPARE(heldBy(*rig.journal), 0u);
        QVERIFY(!rig.remembers(single));
        QCOMPARE(QDir(rig.journalDir()).entryList({QStringLiteral("pre-%1-*").arg(journal::detail::hex(single))}, QDir::Files | QDir::Hidden), QStringList());
        drive.asked = 0;
        QCOMPARE(client.write({one}, stars(1)).photos.at(0).code, SidecarCode::Written);
        QCOMPARE(asked, drive.asked.load());                                    // a write that removes a copy asks no more than one that doesn't
        for (const char* name : {"A.xmp", "B.xmp", "C.xmp"}) QVERIFY(contentOf(rig.file(name)).contains("xmp:Rating="));
    }
    // What an earlier run left is the person's: nothing shows any more what is newer.
    void aRestartLeavesTheCopies() {
        Rig rig;
        rig.install();
        Drive drive;
        rig.use(drive);
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        QVERIFY(writeBytes(sidecar, sample("lightroom-attributes")));
        QByteArrayList replaced;
        for (const int value : {2, 3}) {
            replaced << contentOf(sidecar);
            drive.errors = 1;
            const WriteResult result = Client().write({photo}, stars(value));
            QCOMPARE(result.photos.at(0).code, SidecarCode::Unconfirmed);
            QVERIFY(!result.note.isEmpty());                                    // once more in each run of the app
            rig.startAgain();
            QCOMPARE(rig.kept(), sorted(replaced));
            QCOMPARE(heldBy(*rig.journal), quint32(replaced.size()));
        }
        Client client;
        for (const int value : {5, 1}) {
            QCOMPARE(client.write({photo}, stars(value)).photos.at(0).code, SidecarCode::Written);
            QCOMPARE(rig.kept(), sorted(replaced));
        }
    }
    void aNewSidecarKeepsOneCopy() {
        Rig rig;
        rig.install();
        Drive drive;
        rig.use(drive);
        drive.errors = 1;
        const QString photo = rig.photo("NEW.CR2");
        Client client;
        QCOMPARE(client.write({photo}, stars(2)).photos.at(0).code, SidecarCode::Unconfirmed);
        QCOMPARE(entriesIn(rig.media()), (QStringList{"NEW.CR2", "NEW.xmp"}));
        const QByteArray first = contentOf(rig.file("NEW.xmp"));
        for (const int value : {3, 4, 5}) {
            QCOMPARE(client.write({photo}, stars(value)).photos.at(0).code, SidecarCode::Unconfirmed);
            QCOMPARE(rig.kept(), QByteArrayList{first});
        }
        copy_safety::forgetUnsavedFoldersForTesting();
        QCOMPARE(client.write({photo}, stars(1)).photos.at(0).code, SidecarCode::Written);
        QCOMPARE(entriesIn(rig.media()), (QStringList{"NEW.CR2", "NEW.xmp"}));
        QCOMPARE(heldBy(*rig.journal), 0u);
    }
    void anotherProgramsVersionStaysBesideTheCopy() {
        Rig rig;
        rig.install();
        Drive drive;
        rig.use(drive);
        const QByteArray before = sample("lightroom-attributes");
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        QVERIFY(writeBytes(sidecar, before));
        drive.errors = 1;
        Client client;
        QCOMPARE(client.write({photo}, stars(2)).photos.at(0).code, SidecarCode::Unconfirmed);
        drive.beforeReplace = [&] { writeBytes(sidecar, "theirs"); };
        const WriteResult result = client.write({photo}, stars(3));
        drive.beforeReplace = {};
        QCOMPARE(result.photos.at(0).code, SidecarCode::WrittenOverEdit);
        QCOMPARE(contentOf(result.photos.at(0).detail), QByteArray("theirs"));
        QCOMPARE(rig.kept(), sorted({before, "theirs"}));
        copy_safety::forgetUnsavedFoldersForTesting();
        QCOMPARE(client.write({photo}, stars(5)).photos.at(0).code, SidecarCode::Written);
        QCOMPARE(rig.kept(), sorted({before, "theirs"}));
        QCOMPARE(heldBy(*rig.journal), 2u);
        const QByteArray saved = contentOf(sidecar);
        drive.errors = 1;
        QCOMPARE(client.write({photo}, stars(1)).photos.at(0).code, SidecarCode::Unconfirmed);
        QCOMPARE(rig.kept(), sorted({before, "theirs", saved}));                // their version doesn't stand for the confirmed state
    }
    // The sidecar isn't the one that this window wrote last, though one half of the proof would say so.
    void aFileThatIsNotOursEndsTheChain_data() {
        QTest::addColumn<bool>("sameFile");
        QTest::addColumn<bool>("confirmed");
        QTest::newRow("another content, and the next write is confirmed") << true << true;
        QTest::newRow("another content, and the next write isn't") << true << false;
        QTest::newRow("another file, and the next write is confirmed") << false << true;
        QTest::newRow("another file, and the next write isn't") << false << false;
    }
    void aFileThatIsNotOursEndsTheChain() {
        QFETCH(bool, sameFile);
        QFETCH(bool, confirmed);
        Rig rig;
        rig.install();
        Drive drive;
        rig.use(drive);
        const QByteArray before = sample("lightroom-attributes");
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        QVERIFY(writeBytes(sidecar, before));
        drive.errors = 1;
        Client client;
        QCOMPARE(client.write({photo}, stars(2)).photos.at(0).code, SidecarCode::Unconfirmed);
        QByteArray theirs = contentOf(sidecar);
        if (sameFile) {                                                         // as large, and with its old time
            const auto path = assets::detail::nativePath(sidecar);
            const auto time = std::filesystem::last_write_time(path);
            theirs.replace("xmp:Rating=\"2\"", "xmp:Rating=\"1\"");
            QVERIFY(theirs != contentOf(sidecar));
            QFile file(sidecar);
            QVERIFY(file.open(QIODevice::ReadWrite));
            QCOMPARE(file.write(theirs), theirs.size());
            file.close();
            std::filesystem::last_write_time(path, time);
        } else QVERIFY(putTheSameThere(sidecar));                               // as another window writes the same mark
        QCOMPARE(contentOf(sidecar), theirs);
        if (confirmed) copy_safety::forgetUnsavedFoldersForTesting();
        QCOMPARE(client.write({photo}, stars(3)).photos.at(0).code, confirmed ? SidecarCode::Written : SidecarCode::Unconfirmed);
        QCOMPARE(rig.kept(), confirmed ? QByteArrayList{before} : sorted({before, theirs}));
    }
    // The same, while this service writes. Then only the files around the replace show it.
    void aFileThatComesDuringAWriteIsNotOurs_data() {
        QTest::addColumn<QString>("when");
        for (const char* when : {"the same content, before a write that isn't confirmed", "the same content, after a write that isn't confirmed",
                                 "another content, before a confirmed write"}) QTest::newRow(when) << QString(when);
    }
    void aFileThatComesDuringAWriteIsNotOurs() {
        QFETCH(QString, when);
        const bool after = when.contains("after a write"), confirmed = when.contains("a confirmed write");
        Rig rig;
        rig.install();
        Drive drive;
        rig.use(drive);
        const QByteArray before = sample("lightroom-attributes");
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        QVERIFY(writeBytes(sidecar, before));
        std::atomic_bool came{false};
        if (after) drive.whenAsked = [&] { if (!came && contentOf(sidecar).contains("xmp:Rating=\"2\"")) came = putTheSameThere(sidecar); };
        drive.errors = 1;
        Client client;
        QCOMPARE(client.write({photo}, stars(2)).photos.at(0).code, SidecarCode::Unconfirmed);
        drive.whenAsked = {};
        const QByteArray theirs = confirmed ? QByteArray("theirs") : contentOf(sidecar);
        if (!after) drive.beforeReplace = [&] { came = confirmed ? writeBytes(sidecar, theirs) : putTheSameThere(sidecar); };
        if (confirmed) copy_safety::forgetUnsavedFoldersForTesting();
        const SidecarCode code = client.write({photo}, stars(3)).photos.at(0).code;
        drive.beforeReplace = {};
        QVERIFY(came);
        QCOMPARE(code, confirmed ? SidecarCode::WrittenOverEdit : SidecarCode::Unconfirmed);
        QVERIFY(contentOf(sidecar).contains("xmp:Rating=\"3\""));
        QCOMPARE(rig.kept(), sorted({before, theirs}));
    }
    void aDriveWithoutFileNumbersKeepsEveryCopy() {
        Rig rig;
        rig.install();
        Drive drive;
        rig.use(drive);
        glancelot::detail::noFileIndexForTesting = [](const std::filesystem::path&) { return true; };
        const QByteArray before = sample("lightroom-attributes");
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        QVERIFY(writeBytes(sidecar, before));
        drive.errors = 1;
        Client client;
        QCOMPARE(client.write({photo}, stars(2)).photos.at(0).code, SidecarCode::Unconfirmed);
        const QByteArray first = contentOf(sidecar);
        QCOMPARE(client.write({photo}, stars(3)).photos.at(0).code, SidecarCode::Unconfirmed);
        QCOMPARE(rig.kept(), sorted({before, first}));
    }
#ifdef Q_OS_WIN
    // As a downloaded file has one. Windows carries it over to the new file, which may change that file's time. Then a copy more may stay.
    void aSidecarWithANamedStreamLosesNothing() {
        Rig rig;
        rig.install();
        Drive drive;
        rig.use(drive);
        const QByteArray before = sample("lightroom-attributes");
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        QVERIFY(writeBytes(sidecar, before));
        {
            std::ofstream mark(assets::detail::nativePath(sidecar + QStringLiteral(":Zone.Identifier")), std::ios::binary);
            mark << "[ZoneTransfer]\r\nZoneId=3\r\n";
            mark.close();
            if (!mark) QSKIP("this drive has no named streams");
        }
        drive.errors = 1;
        Client client;
        QCOMPARE(client.write({photo}, stars(2)).photos.at(0).code, SidecarCode::Unconfirmed);
        QCOMPARE(client.write({photo}, stars(3)).photos.at(0).code, SidecarCode::Unconfirmed);
        const QByteArrayList kept = rig.kept();
        QVERIFY(kept.contains(before));
        QVERIFY(contentOf(sidecar).contains("xmp:Rating=\"3\""));
        qInfo("%lld copies stay after two writes that weren't confirmed", qlonglong(kept.size()));
    }
#endif
    // The write that the drive didn't confirm is lost, and the person marks the photo again. The copy has what other programs had written.
    void aSidecarThatWasLostAndMadeAnewLeavesTheCopy_data() {
        QTest::addColumn<bool>("restart");
        QTest::newRow("in one run") << false;
        QTest::newRow("after a restart") << true;
    }
    void aSidecarThatWasLostAndMadeAnewLeavesTheCopy() {
        QFETCH(bool, restart);
        Rig rig;
        rig.install();
        Drive drive;
        rig.use(drive);
        const QByteArray before = sample("lightroom-attributes");
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        QVERIFY(writeBytes(sidecar, before));
        drive.errors = 1;
        auto client = std::make_unique<Client>();
        QCOMPARE(client->write({photo}, stars(2)).photos.at(0).code, SidecarCode::Unconfirmed);
        QVERIFY(QFile::remove(sidecar));
        copy_safety::forgetUnsavedFoldersForTesting();
        if (restart) {
            client.reset();
            rig.startAgain();
            client = std::make_unique<Client>();
        }
        for (const int value : {3, 5}) {
            QCOMPARE(client->write({photo}, stars(value)).photos.at(0).code, SidecarCode::Written);
            QCOMPARE(rig.kept(), QByteArrayList{before});
            QCOMPARE(heldBy(*rig.journal), 1u);
        }
    }
    void aCopyThatIsGoneCountsNoMore_data() {
        QTest::addColumn<QString>("what");
        for (const char* what : {"it was removed", "another file has its name", "the sidecar is another one too"}) QTest::newRow(what) << QString(what);
    }
    void aCopyThatIsGoneCountsNoMore() {
        QFETCH(QString, what);
        Rig rig;
        rig.install();
        Drive drive;
        rig.use(drive);
        const QByteArray before = sample("lightroom-attributes");
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        QVERIFY(writeBytes(sidecar, before));
        drive.errors = 1;
        Client client;
        QCOMPARE(client.write({photo}, stars(2)).photos.at(0).code, SidecarCode::Unconfirmed);
        QCOMPARE(rig.copies().size(), 1);
        const QString copy = rig.copies().value(0);
        QVERIFY(QFile::remove(copy));
        QByteArrayList expected;
        if (what == "another file has its name") { QVERIFY(writeBytes(copy, "somebody else's")); expected << "somebody else's"; }
        if (what == "the sidecar is another one too") {
            QByteArray later = before;
            later.replace("xmp:Rating=\"4\"", "xmp:Rating=\"1\"");
            QVERIFY(later != before && writeBytes(sidecar, later));
        }
        expected << contentOf(sidecar);
        QCOMPARE(client.write({photo}, stars(5)).photos.at(0).code, SidecarCode::Unconfirmed);
        QCOMPARE(rig.kept(), sorted(expected));
    }
    // A confirmed write couldn't remove the file it replaced. That one is older than the last state that the drive has confirmed.
    void aLeftoverDoesntStandForTheLastState() {
        if (!InUse::works()) QSKIP("this account can read every file");
        Rig rig;
        rig.install();
        copy_safety::patienceMs = 50;
        Drive drive;
        rig.use(drive);
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        QVERIFY(writeBytes(sidecar, sample("lightroom-attributes")));
        std::unique_ptr<InUse> scanner;
        journal::detail::setHookForTesting([&](Point point, const QString& path) {
            if (point != Point::Look || scanner || !path.contains(QStringLiteral(".~gb")) || !QFile::exists(path)) return false;
#ifndef Q_OS_WIN
            if (QFile f(path); f.open(QIODevice::ReadWrite)) f.setFileTime(QDateTime::fromSecsSinceEpoch(1700000000), QFileDevice::FileModificationTime);
#endif
            scanner = std::make_unique<InUse>(path, false);
            return false;
        });
        QVERIFY(sidecar::landed(Client().write({photo}, stars(2)).photos.at(0).code));
        journal::detail::setHookForTesting({});
        scanner.reset();
        QCOMPARE(rig.copies().size(), 1);
        const QString leftover = rig.copies().value(0);
        const QByteArray saved = contentOf(sidecar);
        rig.startAgain();
        drive.errors = 1;
        QCOMPARE(Client().write({photo}, stars(3)).photos.at(0).code, SidecarCode::Unconfirmed);
        QStringList copies = rig.copies();
        QCOMPARE(copies.size(), 2);
        copies.removeOne(leftover);
        QCOMPARE(contentOf(copies.value(0)), saved);
    }
    // Each window knows its own writes only. A state that the drive confirmed for the other one stays.
    void anotherWindowsWritesAreNotOurs() {
        Rig rig;
        rig.install();
        Drive drive;
        rig.use(drive);
        const QByteArray before = sample("lightroom-attributes");
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        QVERIFY(writeBytes(sidecar, before));
        Client here, there;
        drive.errors = 1;
        QCOMPARE(here.write({photo}, stars(2)).photos.at(0).code, SidecarCode::Unconfirmed);
        copy_safety::forgetUnsavedFoldersForTesting();
        QCOMPARE(there.write({photo}, stars(3)).photos.at(0).code, SidecarCode::Written);
        QCOMPARE(rig.kept(), QByteArrayList{before});
        const QByteArray saved = contentOf(sidecar);
        drive.errors = 1;
        QCOMPARE(here.write({photo}, stars(5)).photos.at(0).code, SidecarCode::Unconfirmed);
        QCOMPARE(rig.kept(), sorted({before, saved}));
        const QByteArray unconfirmed = contentOf(sidecar);
        QCOMPARE(there.write({photo}, stars(1)).photos.at(0).code, SidecarCode::Unconfirmed);
        QCOMPARE(rig.kept(), sorted({before, saved, unconfirmed}));
        copy_safety::forgetUnsavedFoldersForTesting();
        QCOMPARE(there.write({photo}, stars(2)).photos.at(0).code, SidecarCode::Written);
        QCOMPARE(rig.kept(), sorted({before, saved}));                          // the one that this window kept itself
        QCOMPARE(here.write({photo}, stars(3)).photos.at(0).code, SidecarCode::Written);
        QCOMPARE(rig.kept(), sorted({before, saved}));
    }
    // The same sidecar by two paths: each has a chain of its own, and none releases or removes what the other one left.
    void twoSpellingsOfAFolderShareNothing() {
        Rig rig;
        rig.install();
        Drive drive;
        rig.use(drive);
        const QByteArray before = sample("lightroom-attributes");
        const QString photo = rig.photo("IMG.CR2"), fresh = rig.photo("NEW.CR2"), sidecar = rig.file("IMG.xmp");
#ifdef Q_OS_WIN
        const QString again = rig.temp.filePath("PHOTOS/IMG.CR2");
#else
        QVERIFY(QFile::link(rig.media(), rig.temp.filePath("link")));
        const QString again = rig.temp.filePath("link/IMG.CR2");
#endif
        QVERIFY(writeBytes(sidecar, before));
        drive.errors = 1;
        Client client;
        QByteArrayList replaced{before};
        QCOMPARE(client.write({photo}, stars(2)).photos.at(0).code, SidecarCode::Unconfirmed);
        replaced << contentOf(sidecar);
        QCOMPARE(client.write({again}, stars(3)).photos.at(0).code, SidecarCode::Unconfirmed);
        QCOMPARE(rig.kept(), sorted(replaced));
        copy_safety::forgetUnsavedFoldersForTesting();
        QCOMPARE(client.write({photo}, stars(5)).photos.at(0).code, SidecarCode::Written);
        QCOMPARE(rig.kept(), sorted(replaced));
        replaced << contentOf(sidecar);
        drive.errors = 1;
        QCOMPARE(client.write({fresh}, stars(1)).photos.at(0).code, SidecarCode::Unconfirmed); // the error, for both paths of the folder
        QCOMPARE(client.write({again}, stars(1)).photos.at(0).code, SidecarCode::Unconfirmed);
        QCOMPARE(rig.kept(), sorted(replaced));
    }
    // The confirmed write can't remove the copy. It stays for the person, and never stands for a later state.
    void aCopyInUseStaysAndCountsNoMore() {
        if (!InUse::works()) QSKIP("this account can read every file");
        Rig rig;
        rig.install();
        Drive drive;
        rig.use(drive);
        const QByteArray before = sample("lightroom-attributes");
        const QString photo = rig.photo("IMG.CR2"), sidecar = rig.file("IMG.xmp");
        QVERIFY(writeBytes(sidecar, before));
        drive.errors = 1;
        Client client;
        QCOMPARE(client.write({photo}, stars(2)).photos.at(0).code, SidecarCode::Unconfirmed);
        QCOMPARE(rig.copies().size(), 1);
        copy_safety::forgetUnsavedFoldersForTesting();
        {
            const InUse scanner(rig.copies().value(0), false);
            QCOMPARE(client.write({photo}, stars(3)).photos.at(0).code, SidecarCode::Written);
        }
        QCOMPARE(rig.kept(), QByteArrayList{before});
        const QByteArray saved = contentOf(sidecar);
        drive.errors = 1;
        QCOMPARE(client.write({photo}, stars(5)).photos.at(0).code, SidecarCode::Unconfirmed);
        QCOMPARE(rig.kept(), sorted({before, saved}));
        copy_safety::forgetUnsavedFoldersForTesting();
        QCOMPARE(client.write({photo}, stars(1)).photos.at(0).code, SidecarCode::Written);
        QCOMPARE(rig.kept(), QByteArrayList{before});
        QCOMPARE(heldBy(*rig.journal), 1u);
    }
    void closingStopsBetweenTwoCopies() {
        Rig rig;
        rig.install();
        Drive drive;
        rig.use(drive);
        QStringList photos;
        for (int i = 0; i < 4; ++i) {
            photos << rig.photo(QStringLiteral("P%1.CR2").arg(i));
            QVERIFY(writeBytes(rig.file(QStringLiteral("P%1.xmp").arg(i)), sample("lightroom-attributes")));
        }
        drive.errors = 1;
        Client client(QStringLiteral(GLANCELOT_DECODER_PATH), 0, kLong, 50);
        QCOMPARE(client.write(photos, stars(2)).written, 4);
        QStringList copies;
        for (const QString& copy : rig.copies()) copies << QFileInfo(copy).fileName();
        QCOMPARE(copies.size(), 4);
        copy_safety::forgetUnsavedFoldersForTesting();
        QSemaphore reached, closed;
        std::atomic_bool waited{false};
        journal::detail::setHookForTesting([&](Point point, const QString& path) { // the thread stands still at the first copy
            if (point == Point::Look && copies.contains(QFileInfo(path).fileName()) && !waited.exchange(true)) { reached.release(); closed.tryAcquire(1, kLong); }
            return false;
        });
        QVERIFY(client.service.write(photos, stars(3)) != 0);
        const bool there = reached.tryAcquire(1, kLong);
        client.service.finishQueue();                                           // it gives the thread its time, and then leaves it
        closed.release();
        QTRY_COMPARE_WITH_TIMEOUT(client.results.size(), 2u, kLong);
        journal::detail::setHookForTesting({});
        QVERIFY(there);
        QCOMPARE(client.results.back().written, 4);
        QCOMPARE(rig.copies().size(), 3);                                       // the one that it was at, and no other
    }
#ifndef Q_OS_WIN
    // Too many files are open, so nobody can ask the drive. That is no error, and the next write can be confirmed.
    void aDriveThatCantBeAskedIsNoError() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2");
        QVERIFY(writeBytes(rig.file("IMG.xmp"), sample("lightroom-attributes")));
        std::atomic_bool full{true};
        copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) { return point == FaultPoint::OpenFolder && full; });
        Client client;
        const WriteResult result = client.write({photo}, stars(2));
        QCOMPARE(result.photos.at(0).code, SidecarCode::Unconfirmed);
        QCOMPARE(result.photos.at(0).marks->stars, 2);
        QCOMPARE(result.note, QString());
        QCOMPARE(rig.copies().size(), 1);
        full = false;
        QCOMPARE(client.write({photo}, stars(3)).photos.at(0).code, SidecarCode::Written);
        QCOMPARE(rig.copies(), QStringList());
        QCOMPARE(heldBy(*rig.journal), 0u);
    }
#endif
    // Thousands of photos rated after an error: each has a copy and a record. Prints how long a write takes before and with them.
    void manyKeptCopiesStayUsable() {
        constexpr int kTimed = 11;
        Rig rig;
        rig.install();
        Drive drive;
        rig.use(drive);
        const QByteArray before = sample("lightroom-attributes");
        QStringList photos;
        for (int i = 0; i < 2 * kTimed; ++i) {
            photos << rig.photo(QStringLiteral("M%1.CR2").arg(i));
            QVERIFY(writeBytes(rig.file(QStringLiteral("M%1.xmp").arg(i)), before));
        }
        for (int i = 0; i < kKeptRecords; ++i)
            QVERIFY(writeBytes(rig.file(QStringLiteral("K%1.CR2").arg(i)), "a photo") && writeBytes(rig.file(QStringLiteral("K%1.xmp").arg(i)), before)
                    && writeBytes(rig.file(QStringLiteral(".~gb%1.tmp").arg(i, 8, 16, QLatin1Char('0'))), before));
        const auto timed = [](Client& client, const QString& photo, int value) {
            QEventLoop loop;
            QObject::connect(&client.service, &SidecarService::finished, &loop, &QEventLoop::quit);
            QTimer::singleShot(kLong, &loop, &QEventLoop::quit);
            QElapsedTimer timer;
            timer.start();
            client.service.write({photo}, stars(value));
            loop.exec();
            return double(timer.nsecsElapsed()) / 1e6;
        };
        const auto middle = [](std::vector<double> times) { std::sort(times.begin(), times.end()); return times.at(times.size() / 2); };
        const auto alone = [&] {                     // what the journal itself takes for a write, without any item
            std::vector<double> times;
            for (int i = 0; i < kTimed; ++i) {
                OperationHeader header;
                header.kind = Kind::SidecarWrite; header.itemCount = 1; header.totalPathBytes = 2000;
                QElapsedTimer timer;
                timer.start();
                auto record = mutation_journal::installed()->begin(header, nullptr);
                if (record) record->finish(State::Completed);
                times.push_back(double(timer.nsecsElapsed()) / 1e6);
            }
            return times;
        };
        {
            drive.errors = 1;
            Client client;
            std::vector<double> few, many;
            for (int i = 0; i < kTimed; ++i) few.push_back(timed(client, photos.at(i), 2));
            const double journalFew = middle(alone());
            QCOMPARE(rig.copies().size(), kKeptRecords + kTimed);
            for (int i = 0; i < kKeptRecords; ++i) QVERIFY(rig.addKeptRecord(quint64(i) + 1, i));
            for (int i = kTimed; i < 2 * kTimed; ++i) many.push_back(timed(client, photos.at(i), 2));
            const double journalMany = middle(alone());
            QCOMPARE(heldBy(*rig.journal), quint32(kKeptRecords + 2 * kTimed));
            QCOMPARE(client.results.size(), std::size_t(2 * kTimed));
            for (const WriteResult& result : client.results) QCOMPARE(result.photos.at(0).code, SidecarCode::Unconfirmed);
            qInfo("%d kept records: a write took %.1f ms at first (%.1f to %.1f, the journal alone %.1f), then once %.1f ms, and at the end %.1f ms (%.1f to %.1f, the journal alone %.1f)",
                  kKeptRecords, middle(few), *std::min_element(few.begin(), few.end()), *std::max_element(few.begin(), few.end()), journalFew, many.front(),
                  middle({many.begin() + 1, many.end()}), *std::min_element(many.begin() + 1, many.end()), *std::max_element(many.begin() + 1, many.end()), journalMany);
        }
        QElapsedTimer timer;
        timer.start();
        rig.startAgain();
        const double check = double(timer.nsecsElapsed()) / 1e6;
        timer.start();
        Client client;
        const double start = double(timer.nsecsElapsed()) / 1e6;
        const double first = timed(client, photos.at(0), 3), second = timed(client, photos.at(1), 3), third = timed(client, photos.at(1), 1);
        qInfo("after a restart: the check of the journal %.1f ms, the start of the service %.1f ms, the first write %.1f ms, the second %.1f ms, the third %.1f ms",
              check, start, first, second, third);
        QCOMPARE(client.results.size(), 3u);
        for (const WriteResult& result : client.results) QCOMPARE(result.photos.at(0).code, SidecarCode::Written);
        QCOMPARE(rig.copies().size(), kKeptRecords + 2 * kTimed);               // all from before the restart
        QCOMPARE(heldBy(*rig.journal), quint32(kKeptRecords + 2 * kTimed));
    }

    // ---- a worker that can't be trusted ----
    void aBadWorkerLeavesTheSidecar_data() {
        QTest::addColumn<QString>("mode");
        for (const char* mode : {"hangs", "ends", "ends halfway", "another request", "another version", "too long", "nothing new", "no JSON",
                                 "another file", "a photo", "another folder", "isn't there"}) QTest::newRow(mode) << QString(mode);
    }
    void aBadWorkerLeavesTheSidecar() {
        QFETCH(QString, mode);
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2");
        QVERIFY(writeBytes(rig.file("IMG.xmp"), sample("lightroom-attributes")));
        QVERIFY(writeBytes(rig.file("other.xmp"), "somebody else's"));
        qputenv("GLANCELOT_FAKE_WORKER", mode.toUtf8());
        const bool absent = mode == "isn't there";
        Client client(absent ? rig.temp.filePath("no-such-program") : QCoreApplication::applicationFilePath(), 0, mode == "hangs" ? 3000 : kLong);
        const WriteResult result = client.write({photo}, stars(2));
        QCOMPARE(result.photos.size(), 1u);
        QCOMPARE(result.photos[0].code, SidecarCode::WorkerFailed);
        QCOMPARE(contentOf(rig.file("IMG.xmp")), sample("lightroom-attributes"));
        QCOMPARE(contentOf(rig.file("other.xmp")), QByteArray("somebody else's"));
        QCOMPARE(entriesIn(rig.media()), (QStringList{"IMG.CR2", "IMG.xmp", "other.xmp"}));
        QVERIFY(rig.photosAreUntouched());
        QVERIFY(recordsOf(*rig.journal).empty());
    }
    void theFakeWorkerIsGoodOtherwise() {            // so the failures above have the reason they name
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2");
        QVERIFY(writeBytes(rig.file("IMG.xmp"), "old"));
        qputenv("GLANCELOT_FAKE_WORKER", "good");
        Client client(QCoreApplication::applicationFilePath());
        QCOMPARE(client.write({photo}, stars(2)).written, 1);
        QCOMPARE(contentOf(rig.file("IMG.xmp")), QByteArray("<a new document/>"));
    }
    void aBrokenWorkerIsNotAskedForEveryPhoto() {
        Rig rig;
        rig.install();
        QStringList photos;
        for (int i = 0; i < 8; ++i) {
            photos << rig.photo(QStringLiteral("p%1.CR2").arg(i));
            QVERIFY(writeBytes(rig.file(QStringLiteral("p%1.xmp").arg(i)), "old"));
        }
        const QString log = rig.temp.filePath("starts");
        qputenv("GLANCELOT_FAKE_WORKER", "ends");    // counted by what it was asked, so no deadline is involved
        qputenv("GLANCELOT_FAKE_LOG", log.toUtf8());
        Client client(QCoreApplication::applicationFilePath());
        QCOMPARE(client.write(photos, stars(2)).failed, 8);
        QCOMPARE(contentOf(log).count("rewrite"), 3);
    }
    void theDecoderChecksItsRequests_data() {
        QTest::addColumn<QByteArray>("request");
        QTest::addColumn<QString>("error");
        const auto line = [](QJsonObject o, int version) {
            o["protocol"] = version;
            o["id"] = 1;
            return QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n';
        };
        QTest::newRow("another version") << line({{"op", "read"}, {"bytes", 0}}, protocol::kVersion + 1) << "protocol";
        QTest::newRow("a body that is too long") << line({{"op", "read"}, {"bytes", qint64(protocol::kMaxBodyBytes) + 1}}, protocol::kVersion) << "request";
        QTest::newRow("a negative length") << line({{"op", "read"}, {"bytes", -1}}, protocol::kVersion) << "request";
        QTest::newRow("no such operation") << line({{"op", "write"}, {"bytes", 0}}, protocol::kVersion) << "request";
        QTest::newRow("six stars") << line({{"op", "rewrite"}, {"bytes", 0}, {"stars", 6}}, protocol::kVersion) << "request";
        QTest::newRow("no JSON") << QByteArray("hello\n") << "";
    }
    void theDecoderChecksItsRequests() {
        QFETCH(QByteArray, request);
        QFETCH(QString, error);
        Decoder decoder;
        QVERIFY(decoder.process.waitForStarted(kLong));
        decoder.process.write(request);
        const auto said = decoder.answer();
        QCOMPARE(said.has_value(), !error.isEmpty());
        if (said) QCOMPARE(said->value("error").toString(), error);
        QVERIFY(decoder.process.state() == QProcess::NotRunning || decoder.process.waitForFinished(kLong));
        QCOMPARE(decoder.process.exitCode(), 2);
    }

    // ---- which sidecar ----
    void whichSidecar_data() {
        QTest::addColumn<QStringList>("files");      // besides the photo
        QTest::addColumn<QString>("photo");
        QTest::addColumn<QStringList>("written");
        QTest::newRow("a RAW") << QStringList{} << "IMG.CR2" << QStringList{"IMG.xmp"};
        QTest::newRow("a JPEG beside its RAW") << QStringList{"IMG.CR2"} << "IMG.jpg" << QStringList{"IMG.xmp"};
        QTest::newRow("the shared one") << QStringList{"IMG.jpg", "IMG.xmp"} << "IMG.CR2" << QStringList{"IMG.xmp"};
        QTest::newRow("the RAW's own") << QStringList{"IMG.CR2.xmp"} << "IMG.CR2" << QStringList{"IMG.CR2.xmp"};
        QTest::newRow("both") << QStringList{"IMG.CR2.xmp", "IMG.xmp"} << "IMG.CR2" << QStringList{"IMG.CR2.xmp", "IMG.xmp"};
        QTest::newRow("a JPEG whose RAW has its own") << QStringList{"IMG.CR2", "IMG.CR2.xmp"} << "IMG.jpg" << QStringList{"IMG.xmp"};
        QTest::newRow("a TIFF beside a RAW") << QStringList{"IMG.CR2", "IMG.xmp"} << "IMG.tif" << QStringList{"IMG.tif.xmp"};
        QTest::newRow("two RAWs and one that may be either's") << QStringList{"IMG.NEF", "IMG.xmp"} << "IMG.CR2" << QStringList{"IMG.CR2.xmp"};
        QTest::newRow("a GIF") << QStringList{} << "a.gif" << QStringList{"a.gif.xmp"};
        QTest::newRow("a GIF that has one") << QStringList{"a.gif.xmp"} << "a.gif" << QStringList{"a.gif.xmp"};
    }
    void whichSidecar() {
        QFETCH(QStringList, files);
        QFETCH(QString, photo);
        QFETCH(QStringList, written);
        Rig rig;
        rig.install();
        QStringList all = files;
        rig.photo(photo);
        for (const QString& name : files) {
            if (name.endsWith(".xmp")) QVERIFY(writeBytes(rig.file(name), sample("lightroom-attributes")));
            else rig.photo(name);
        }
        Client client;
        const WriteResult result = client.write({rig.file(photo)}, stars(1));
        QCOMPARE(result.written, 1);
        QStringList expected;
        for (const QString& name : written) expected << rig.file(name);
        QCOMPARE(result.photos.at(0).sidecars, expected);
        QCOMPARE(client.read(rig.file(photo)).rating(), std::optional<std::int8_t>(1));
        for (const QString& name : files) if (name.endsWith(".xmp") && !written.contains(name)) QCOMPARE(contentOf(rig.file(name)), sample("lightroom-attributes"));
        all << photo;
        for (const QString& name : written) if (!all.contains(name)) all << name;
        all.sort();
        QCOMPARE(entriesIn(rig.media()), all);
        QVERIFY(rig.photosAreUntouched());
    }
    void theOwnSidecarGivesTheMarks() {
        Rig rig;
        rig.install();
        const QString jpg = rig.photo("IMG.jpg"), raw = rig.photo("IMG.CR2");
        QVERIFY(writeBytes(rig.file("IMG.CR2.xmp"), sample("lightroom-attributes")));
        QVERIFY(writeBytes(rig.file("IMG.xmp"), sample("lightroom-attributes").replace("Red", "Blue")));
        Client client;
        const WriteResult result = client.write({jpg, raw}, stars(2));
        QCOMPARE(result.written, 2);
        QCOMPARE(result.photos.at(0).marks->label, xmp::Label::Blue);
        QCOMPARE(result.photos.at(1).marks->label, xmp::Label::Red);
        QCOMPARE(result.photos.at(1).sidecars, (QStringList{rig.file("IMG.CR2.xmp"), rig.file("IMG.xmp")}));
        QVERIFY(client.read(raw).marks == *result.photos.at(1).marks);
    }
    void aPhotoWithOneBadSidecar() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2");
        QVERIFY(writeBytes(rig.file("IMG.CR2.xmp"), sample("lightroom-attributes")));
        QVERIFY(writeBytes(rig.file("IMG.xmp"), "<broken"));
        Client client;
        const WriteResult result = client.write({photo}, stars(2));
        QCOMPARE(result.failed, 1);
        QCOMPARE(result.photos.at(0).code, SidecarCode::Refused);
        QCOMPARE(result.photos.at(0).sidecars, QStringList{rig.file("IMG.CR2.xmp")});
        QVERIFY(!result.photos.at(0).marks.has_value());                        // not the marks of a write that worked
        QVERIFY(contentOf(rig.file("IMG.CR2.xmp")).contains("xmp:Rating=\"2\""));
        QCOMPARE(contentOf(rig.file("IMG.xmp")), QByteArray("<broken"));
        QVERIFY(!client.read(photo).known);
    }
    void sidecarsThatDisagree_data() {
        QTest::addColumn<QByteArray>("own");
        QTest::addColumn<QByteArray>("shared");      // empty for none
        QTest::addColumn<QString>("doubts");
        Decoder decoder;
        xmp::Marks marks;
        const auto made = [&](const xmp::Edit& edit) { return decoder.edited({}, edit, &marks).value_or("<not made>"); };
        const auto rejectedFrom = [&](int before) { xmp::Edit edit = flag(xmp::Flag::Reject); edit.stars = before; return made(edit); };
        const QByteArray four = made(stars(4)), rejected = sidecarWith("xmp:Rating=\"-1\"");
        QTest::newRow("stars and other stars") << four << made(stars(2)) << "stars";
        QTest::newRow("a rejection and stars") << rejected << four << "stars flag";
        QTest::newRow("stars and a rejection") << four << rejected << "stars flag";
        QTest::newRow("a rejection of four stars, and four stars") << rejectedFrom(4) << four << "flag";
        QTest::newRow("a rejection and a pick") << rejected << made(flag(xmp::Flag::Pick)) << "flag";
        QTest::newRow("a pick and no pick") << made(flag(xmp::Flag::Pick)) << sidecarWith("xmpDM:pick=\"0\"") << "flag";
        QTest::newRow("two labels") << made(label("Red")) << made(label("Blue")) << "label";
        QTest::newRow("two labels of their own") << made(label("mine")) << made(label("yours")) << "label";
        QTest::newRow("the same") << four << four << "";
        QTest::newRow("both rejected") << rejected << rejected << "";
        QTest::newRow("both rejected, with other stars before") << rejectedFrom(4) << rejectedFrom(2) << "";
        QTest::newRow("both rejected, one with stars before") << rejectedFrom(4) << rejected << "";
        QTest::newRow("a rejection and a label") << rejected << made(label("Red")) << "";
        QTest::newRow("stars and a pick") << four << sidecarWith("xmpDM:pick=\"1\"") << "";
        QTest::newRow("only one") << four << QByteArray() << "";
    }
    void sidecarsThatDisagree() {
        QFETCH(QByteArray, own);
        QFETCH(QByteArray, shared);
        QFETCH(QString, doubts);
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2");
        QVERIFY(writeBytes(rig.file("IMG.CR2.xmp"), own));
        if (!shared.isEmpty()) QVERIFY(writeBytes(rig.file("IMG.xmp"), shared));
        Client client;
        const PhotoMarks before = client.read(photo);
        QVERIFY(before.known);
        QCOMPARE(doubtsIn(before), doubts);
        // A label settles only a doubt about the label. The result says the same as a read after it.
        const WriteResult result = client.write({photo}, label("Green"));
        QCOMPARE(result.failed, 0);
        const PhotoMarks after = client.read(photo);
        QCOMPARE(doubtsIn(after), doubts == "label" ? QString() : doubts);
        QCOMPARE(doubtsIn(result.photos.at(0)), doubtsIn(after));
        QVERIFY(*result.photos.at(0).marks == after.marks);
        QCOMPARE(result.photos.at(0).hasStars, after.hasStars);
        QCOMPARE(result.photos.at(0).hasFlag, after.hasFlag);
        QVERIFY(result.photos.at(0).hasLabel && after.hasLabel);
    }
    // One sidecar has the flag and the other one the stars. The photo has both, also in the grid, and keeps them through a rejection.
    void starsAndFlagCanBeInTwoSidecars_data() {
        QTest::addColumn<QByteArray>("own");
        QTest::addColumn<QByteArray>("shared");
        QTest::addColumn<bool>("pick");              // the pick is made here, or was in the sidecar before
        Decoder decoder;
        xmp::Marks marks;
        const auto made = [&](const xmp::Edit& edit) { return decoder.edited({}, edit, &marks).value_or("<not made>"); };
        QTest::newRow("the own one has the flag") << made(flag(xmp::Flag::Pick)) << made(stars(4)) << false;
        QTest::newRow("the shared one has the flag") << made(stars(4)) << made(flag(xmp::Flag::Pick)) << false;
        QTest::newRow("picked here, the own one has a label") << made(label("Red")) << made(stars(4)) << true;
    }
    void starsAndFlagCanBeInTwoSidecars() {
        QFETCH(QByteArray, own);
        QFETCH(QByteArray, shared);
        QFETCH(bool, pick);
        Rig rig;
        rig.install();
        Exif exif;
        exif.rating = 2;                             // would show if no sidecar had stars
        const QString photo = rig.photo("IMG.jpg", jpeg(QSize(9, 9), exifSegment(exif)));
        QVERIFY(writeBytes(rig.file("IMG.jpg.xmp"), own));
        QVERIFY(writeBytes(rig.file("IMG.xmp"), shared));
        const auto file = listedFile(photo);
        QVERIFY(file.has_value());
        Client client;
        letTheGridAsk(client.service);
        QCOMPARE(int(client.read(photo).rating().value_or(-9)), 4);
        if (pick) {
            const WriteResult result = client.write({photo}, flag(xmp::Flag::Pick));
            QCOMPARE(result.written, 1);
            QVERIFY(result.photos.at(0).hasStars && result.photos.at(0).hasFlag);
            QCOMPARE(result.photos.at(0).marks->stars, 4);
        }
        const PhotoMarks picked = client.read(photo);
        QVERIFY(picked.hasStars && picked.hasFlag);
        QVERIFY(picked.marks.flag == xmp::Flag::Pick);
        QCOMPARE(int(picked.rating().value_or(-9)), 4);
        QCOMPARE(doubtsIn(picked), QString());
        QCOMPARE(ratingInTheGrid(*file), 4);
        QCOMPARE(client.write({photo}, flag(xmp::Flag::Reject)).photos.at(0).marks->starsBeforeReject, 4);
        QCOMPARE(ratingInTheGrid(*file), -1);
        QCOMPARE(client.write({photo}, flag(xmp::Flag::None)).written, 1);
        QCOMPARE(int(client.read(photo).rating().value_or(-9)), 4);
        QCOMPARE(ratingInTheGrid(*file), 4);
        QVERIFY(rig.photosAreUntouched());
    }
    // Another program has rejected the photo in one of its sidecars only. Rejected here and unmarked, it shows the stars that are left.
    void aRejectionInOnlyOneSidecar_data() {
        QTest::addColumn<QByteArray>("own");
        QTest::addColumn<QByteArray>("shared");
        QTest::addColumn<int>("inside");             // -100 for none
        QTest::addColumn<int>("before");             // in the grid
        QTest::addColumn<int>("after");
        Decoder decoder;
        xmp::Marks marks;
        const auto made = [&](const xmp::Edit& edit) { return decoder.edited({}, edit, &marks).value_or("<not made>"); };
        QTest::newRow("the shared one, without stars") << made(flag(xmp::Flag::Pick)) << sidecarWith("xmp:Rating=\"-1\"") << 3 << 3 << 3;
        QTest::newRow("the own one, and the shared one has stars") << sidecarWith("xmpDM:pick=\"-1\"") << made(stars(4)) << -100 << -1 << 4;
    }
    void aRejectionInOnlyOneSidecar() {
        QFETCH(QByteArray, own);
        QFETCH(QByteArray, shared);
        QFETCH(int, inside);
        QFETCH(int, before);
        QFETCH(int, after);
        Rig rig;
        rig.install();
        Exif exif;
        exif.rating = inside;
        const QString photo = rig.photo("IMG.jpg", jpeg(QSize(9, 9), exifSegment(exif)));
        QVERIFY(writeBytes(rig.file("IMG.jpg.xmp"), own));
        QVERIFY(writeBytes(rig.file("IMG.xmp"), shared));
        const auto file = listedFile(photo);
        QVERIFY(file.has_value());
        Client client;
        letTheGridAsk(client.service);
        QCOMPARE(ratingInTheGrid(*file), before);
        QVERIFY(client.read(photo).flagInDoubt);
        QCOMPARE(client.write({photo}, flag(xmp::Flag::Reject)).photos.at(0).marks->starsBeforeReject, after);
        QCOMPARE(ratingInTheGrid(*file), -1);
        QCOMPARE(client.write({photo}, flag(xmp::Flag::None)).written, 1);
        QCOMPARE(ratingInTheGrid(*file), after);
        QVERIFY(rig.photosAreUntouched());
    }
    // The rejection contradicts itself in a form that can't be edited. That says nothing about the label.
    void aDoubtIsNotAboutTheOtherMark() {
        Rig rig;
        const QString photo = rig.photo("IMG.CR2");
        QByteArray document = sidecarWith("xmp:Rating=\"-1\" xmpDM:pick=\"-1\" xmp:Label=\"Red\"");
        document.replace("/></rdf:RDF>", "><xmpDM:good>false<!-- mine --></xmpDM:good></rdf:Description></rdf:RDF>");
        QVERIFY(document.contains("mine"));
        QVERIFY(writeBytes(rig.file("IMG.xmp"), document));
        Client client;
        const PhotoMarks said = client.read(photo);
        QVERIFY(said.known);
        QCOMPARE(doubtsIn(said), QStringLiteral("stars flag"));
        QCOMPARE(said.marks.label, xmp::Label::Red);
    }
    void aSidecarThatContradictsItself_data() {
        QTest::addColumn<QByteArray>("document");
        QTest::addColumn<QString>("doubts");
        const QByteArray list = sample("darktable-list"), attributes = sample("lightroom-attributes");
        QTest::newRow("rejected and picked") << QByteArray(attributes).replace("xmp:Rating=\"4\"", "xmp:Rating=\"-1\"") << "stars flag";
        QTest::newRow("two labels") << QByteArray(list).replace("xmp:Rating=\"-1\"", "xmp:Rating=\"-1\" xmp:Label=\"Red\"") << "label"; // the list says Blue
        QTest::newRow("both") << QByteArray(list).replace("xmp:Rating=\"-1\"", "xmp:Rating=\"-1\" xmp:Label=\"Red\" xmlns:xmpDM=\"http://ns.adobe.com/xmp/1.0/DynamicMedia/\" xmpDM:pick=\"1\"") << "stars flag label";
        QTest::newRow("nothing") << list << "";
    }
    void aSidecarThatContradictsItself() {
        QFETCH(QByteArray, document);
        QFETCH(QString, doubts);
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2");
        QVERIFY(writeBytes(rig.file("IMG.xmp"), document));
        Client client;
        const PhotoMarks before = client.read(photo);
        QVERIFY(before.known);
        QCOMPARE(doubtsIn(before), doubts);
        if (doubts == "label") QCOMPARE(before.rating(), std::optional<std::int8_t>(-1)); // the rejection isn't in doubt
        xmp::Edit edit = flag(xmp::Flag::Pick);                                 // settles it
        edit.label = "Green";
        const WriteResult result = client.write({photo}, edit);
        QCOMPARE(result.failed, 0);
        QCOMPARE(doubtsIn(result.photos.at(0)), QString());
        QCOMPARE(doubtsIn(client.read(photo)), QString());
    }
    // Rejected and unmarked again, a photo shows what it showed before, wherever that came from.
    void aRejectionKeepsWhatThePhotoShows_data() {
        QTest::addColumn<QByteArray>("own");
        QTest::addColumn<QByteArray>("shared");
        QTest::addColumn<int>("shown");
        QTest::addColumn<QString>("rejected");       // what is in doubt then
        QTest::addColumn<QString>("unmarked");       // and at the end
        Decoder decoder;
        xmp::Marks marks;
        const auto made = [&](int value, const QString& text) {
            xmp::Edit edit;
            if (value >= 0) edit.stars = value;
            if (!text.isEmpty()) edit.label = text;
            return decoder.edited({}, edit, &marks).value_or("<not made>");
        };
        QTest::newRow("only the shared one has stars") << made(-1, "Red") << made(4, {}) << 4 << "" << "";
        QTest::newRow("only the own one has stars") << made(4, {}) << made(-1, "Red") << 4 << "" << "";
        QTest::newRow("only the photo has stars") << made(-1, "Red") << made(-1, "Red") << 3 << "" << "";
        QTest::newRow("other stars") << made(4, {}) << made(2, {}) << 4 << "" << "stars";
        QTest::newRow("the own one says none") << made(0, {}) << made(4, {}) << 0 << "" << "stars";
        QTest::newRow("other labels") << made(4, "Red") << made(4, "Blue") << 4 << "label" << "label";
    }
    void aRejectionKeepsWhatThePhotoShows() {
        QFETCH(QByteArray, own);
        QFETCH(QByteArray, shared);
        QFETCH(int, shown);
        QFETCH(QString, rejected);
        QFETCH(QString, unmarked);
        Rig rig;
        rig.install();
        Exif exif;
        exif.rating = 3;                             // counts only where no sidecar has stars
        const QString photo = rig.photo("IMG.jpg", jpeg(QSize(9, 9), exifSegment(exif)));
        QVERIFY(writeBytes(rig.file("IMG.jpg.xmp"), own));
        QVERIFY(writeBytes(rig.file("IMG.xmp"), shared));
        Client client;
        QCOMPARE(int(client.read(photo).rating().value_or(3)), shown);
        WriteResult result = client.write({photo}, flag(xmp::Flag::Reject));
        QCOMPARE(result.written, 1);
        QCOMPARE(result.photos.at(0).sidecars.size(), 2);
        QCOMPARE(result.photos.at(0).marks->starsBeforeReject, shown);
        QCOMPARE(doubtsIn(result.photos.at(0)), rejected);
        QCOMPARE(client.read(photo).rating(), std::optional<std::int8_t>(-1));
        QCOMPARE(doubtsIn(client.read(photo)), rejected);
        result = client.write({photo}, flag(xmp::Flag::None));
        QCOMPARE(result.written, 1);
        QCOMPARE(int(client.read(photo).rating().value_or(-2)), shown);
        QCOMPARE(doubtsIn(client.read(photo)), unmarked);
        QVERIFY(rig.photosAreUntouched());
    }
    // A RAW file with stars in its own sidecar, and a JPEG with other stars inside. Both have the shared one, which has none.
    void aSharedSidecarGetsTheStarsOfThePhotoItSpeaksFor() {
        Rig rig;
        rig.install();
        Exif exif;
        exif.rating = 2;
        const QString raw = rig.photo("IMG.CR2"), jpg = rig.photo("IMG.jpg", jpeg(QSize(9, 9), exifSegment(exif)));
        Decoder decoder;
        xmp::Marks marks;
        QVERIFY(writeBytes(rig.file("IMG.CR2.xmp"), decoder.edited({}, stars(4), &marks).value()));
        QVERIFY(writeBytes(rig.file("IMG.xmp"), decoder.edited({}, label("Red"), &marks).value()));
        Client client;
        QCOMPARE(client.write({raw, jpg}, flag(xmp::Flag::Reject)).written, 2);
        QCOMPARE(client.write({raw, jpg}, flag(xmp::Flag::None)).written, 2);
        QCOMPARE(client.read(raw).rating(), std::optional<std::int8_t>(4));
        QCOMPARE(client.read(jpg).rating(), std::optional<std::int8_t>(2));
    }
    // The decoder ends whenever it is to read the other sidecar. That is what failed, and not the file.
    void aRejectionThatTheWorkerFailsIsSaidToBeSo() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2");
        QVERIFY(writeBytes(rig.file("IMG.CR2.xmp"), "old"));
        QVERIFY(writeBytes(rig.file("IMG.xmp"), "old"));
        qputenv("GLANCELOT_FAKE_WORKER", "ends when it reads");
        Client client(QCoreApplication::applicationFilePath());
        const WriteResult result = client.write({photo}, flag(xmp::Flag::Reject));
        QCOMPARE(result.photos.at(0).code, SidecarCode::WorkerFailed);
        QCOMPARE(contentOf(rig.file("IMG.CR2.xmp")), QByteArray("old"));
        QCOMPARE(contentOf(rig.file("IMG.xmp")), QByteArray("old"));
        QVERIFY(recordsOf(*rig.journal).empty());
    }
    // One sidecar has no stars, and the other one can't be read. So nobody knows which stars the rejection hides.
    void aRejectionNeedsToKnowTheOtherSidecar() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2");
        Decoder decoder;
        xmp::Marks marks;
        const QByteArray own = decoder.edited({}, label("Red"), &marks).value();
        QVERIFY(writeBytes(rig.file("IMG.CR2.xmp"), own));
        QVERIFY(writeBytes(rig.file("IMG.xmp"), "<broken"));
        Client client;
        const WriteResult result = client.write({photo}, flag(xmp::Flag::Reject));
        QCOMPARE(result.photos.at(0).code, SidecarCode::Refused);               // the reason of the one that is broken
        QCOMPARE(contentOf(rig.file("IMG.CR2.xmp")), own);
        QCOMPARE(contentOf(rig.file("IMG.xmp")), QByteArray("<broken"));
        QVERIFY(recordsOf(*rig.journal).empty());
    }
    void namesOfAllKinds_data() {
        QTest::addColumn<QString>("folder");
        QTest::addColumn<QString>("name");
        QTest::newRow("other scripts") << QString::fromUtf8("\xE5\x86\x99\xE7\x9C\x9F \xD1\x84\xD0\xBE\xD1\x82\xD0\xBE") << QString::fromUtf8("\xC3\xBC\xC3\x9F \xE6\x97\xA5\xE6\x9C\xAC \xF0\x9F\x93\xB7");
        QTest::newRow("a long path") << QStringList(4, QString(90, 'd')).join('/') << QString(90, 'n');
    }
    void namesOfAllKinds() {
        QFETCH(QString, folder);
        QFETCH(QString, name);
        Rig rig;
        rig.install();
        QVERIFY(QDir().mkpath(rig.file(folder)));
        const QString photo = rig.photo(folder + "/" + name + ".CR2"), sidecar = rig.file(folder + "/" + name + ".xmp");
        QVERIFY(QFile::exists(photo));
        QVERIFY(folder.size() < 200 || photo.size() > 400);
        Client client;
        QCOMPARE(client.write({photo}, stars(3)).written, 1);
        QCOMPARE(client.read(photo).rating(), std::optional<std::int8_t>(3));
        const WriteResult result = client.write({photo}, stars(4));             // now it replaces one
        QCOMPARE(result.written, 1);
        QCOMPARE(result.photos.at(0).sidecars, QStringList{sidecar});
        QCOMPARE(entriesIn(rig.file(folder)), (QStringList{name + ".CR2", name + ".xmp"}));
        QVERIFY(contentOf(sidecar).contains("Rating=\"4\""));
        QVERIFY(rig.photosAreUntouched());
    }
    void noSidecarForWhatIsNoPhoto() {
        Rig rig;
        rig.install();
        QVERIFY(QDir().mkpath(rig.file("album")));
        QVERIFY(writeBytes(rig.file("a.xmp"), sample("lightroom-attributes")));
        Client client;
        const WriteResult result = client.write({rig.file("album"), rig.file("gone.CR2"), rig.file("a.xmp"), "relative.CR2"}, stars(1));
        QCOMPARE(result.photos.at(0).code, SidecarCode::Missing);
        QCOMPARE(result.photos.at(1).code, SidecarCode::Missing);
        QCOMPARE(result.photos.at(2).code, SidecarCode::BadPath);
        QCOMPARE(result.photos.at(3).code, SidecarCode::BadPath);
        QCOMPARE(entriesIn(rig.media()), (QStringList{"a.xmp", "album"}));
    }

    // ---- many photos, many keys ----
    void manyPhotosAreOneOperation() {
        Rig rig;
        rig.install();
        QStringList photos;
        for (int i = 0; i < 150; ++i) photos << rig.photo(QStringLiteral("p%1.CR2").arg(i, 3, 10, QLatin1Char('0')));
        QVERIFY(writeBytes(rig.file("p003.xmp"), "<broken"));
        QVERIFY(QFile::remove(photos.at(5)));
        rig.photos.erase("p005.CR2");
        photos << rig.photo("p007.jpg");             // shares p007.xmp
        Client client;
        const WriteResult result = client.write(photos, stars(3));
        QCOMPARE(client.results.size(), 1u);
        QCOMPARE(result.photos.size(), 151u);
        QCOMPARE(result.written, 149);
        QCOMPARE(result.failed, 2);
        QCOMPARE(result.photos.at(3).code, SidecarCode::Refused);
        QCOMPARE(result.photos.at(5).code, SidecarCode::Missing);
        QCOMPARE(result.photos.at(7).sidecars, result.photos.at(150).sidecars);
        QCOMPARE(contentOf(rig.file("p003.xmp")), QByteArray("<broken"));
        QVERIFY(contentOf(rig.file("p149.xmp")).contains("Rating"));
        const auto records = recordsOf(*rig.journal);
        QCOMPARE(records.size(), 1u);
        QCOMPARE(records[0].items.size(), 148u);
        QCOMPARE(records[0].summary.done, 148u);
        QCOMPARE(records[0].summary.state, State::Completed);
        QVERIFY(rig.photosAreUntouched());
    }
    void quickKeysBecomeOneWrite() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2");
        Client client(QStringLiteral(GLANCELOT_DECODER_PATH), kLong);            // it waits for the next key until the queue is finished
        QSignalSpy changed(&client.service, &SidecarService::pendingChanged);
        const quint64 id = client.service.write({photo}, stars(3));
        QVERIFY(id != 0);
        QCOMPARE(changed.size(), 1);                                            // at once, before anything is written
        QVERIFY(same(*client.service.pendingEdit(photo), stars(3)));
        QCOMPARE(client.service.write({photo}, stars(4)), id);
        QCOMPARE(client.service.write({photo}, label("Red")), id);
        QCOMPARE(client.service.write({photo}, stars(5)), id);
        QCOMPARE(sidecar::preview({}, *client.service.pendingEdit(photo)).stars, 5);
        QVERIFY(!QFile::exists(rig.file("IMG.xmp")));
        client.service.finishQueue();
        QTRY_COMPARE_WITH_TIMEOUT(client.results.size(), 1u, 60000);
        QCOMPARE(client.results[0].id, id);
        QCOMPARE(client.results[0].photos.at(0).marks->stars, 5);
        QCOMPARE(client.results[0].photos.at(0).marks->label, xmp::Label::Red);
        QVERIFY(!client.service.pendingEdit(photo).has_value());
        QCOMPARE(recordsOf(*rig.journal).size(), 1u);
        QCOMPARE(client.service.write({photo}, stars(1)), 0u);                  // closed
    }
    void anotherPhotoInBetweenKeepsTheOrder() {
        Rig rig;
        rig.install();
        const QString raw = rig.photo("IMG.CR2"), jpeg = rig.photo("IMG.jpg");
        Client client(QStringLiteral(GLANCELOT_DECODER_PATH), kLong);
        const quint64 first = client.service.write({raw}, stars(1)), second = client.service.write({jpeg}, stars(2)), third = client.service.write({raw}, stars(3));
        QVERIFY(first != second && second != third && first != third);
        QVERIFY(same(*client.service.pendingEdit(raw), stars(3)));
        client.service.finishQueue();
        QTRY_COMPARE_WITH_TIMEOUT(client.results.size(), 3u, 60000);
        QVERIFY(contentOf(rig.file("IMG.xmp")).contains("Rating=\"3\""));
        QCOMPARE(client.results[2].photos.at(0).marks->stars, 3);
        QCOMPARE(recordsOf(*rig.journal).size(), 3u);
    }
    void closingWritesWhatIsQueued() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2");
        SidecarService::Reader reader;
        {
            Client client(QStringLiteral(GLANCELOT_DECODER_PATH), kLong);
            QVERIFY(client.service.write({photo}, stars(3)) != 0);
            reader = client.service.reader();
        }
        QVERIFY(QFile::exists(rig.file("IMG.xmp")));
        QCOMPARE(recordsOf(*rig.journal).at(0).summary.state, State::Completed);
        QVERIFY(reader({photo}, {}).empty());        // it outlives the service and finds nothing
    }
    void closingInTheMiddleKeepsWhatIsDone() {
        Rig rig;
        rig.install();
        QStringList photos;
        const int batch = int(kMaxIntentBatch), all = batch + 2;
        for (int i = 0; i < all; ++i) {
            photos << rig.photo(QStringLiteral("p%1.CR2").arg(i, 4, 10, QLatin1Char('0')));
            QVERIFY(writeBytes(rig.file(QStringLiteral("p%1.xmp").arg(i, 4, 10, QLatin1Char('0'))), i < batch ? "old" : "hang"));
        }
        qputenv("GLANCELOT_FAKE_WORKER", "hangs at one");
        const QString log = rig.temp.filePath("starts");
        qputenv("GLANCELOT_FAKE_LOG", log.toUtf8());
        Client client(QCoreApplication::applicationFilePath(), 0, kLong, 100);
        QVERIFY(client.service.write(photos, stars(2)) != 0);
        QTRY_COMPARE_WITH_TIMEOUT(int(contentOf(log).count("rewrite")), batch + 1, 60000); // the first batch is written, and the next photo hangs
        client.service.finishQueue();
        QTRY_COMPARE_WITH_TIMEOUT(client.results.size(), 1u, 60000);
        QCOMPARE(client.results[0].written, batch);
        QCOMPARE(client.results[0].failed, 2);
        QCOMPARE(client.results[0].photos.back().code, SidecarCode::Cancelled);
        QCOMPARE(contentOf(rig.file(QStringLiteral("p%1.xmp").arg(batch, 4, 10, QLatin1Char('0')))), QByteArray("hang"));
        QCOMPARE(entriesIn(rig.media()).size(), 2 * all);                       // and nothing temporary
        const auto records = recordsOf(*rig.journal);
        QCOMPARE(records.size(), 1u);
        QCOMPARE(records[0].summary.state, State::Cancelled);
        QCOMPARE(records[0].summary.done, quint32(batch));
        QVERIFY(!client.service.writesPending());
    }
    void pendingWritesAreAnnounced() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2");
        Client client(QStringLiteral(GLANCELOT_DECODER_PATH), kLong);
        QVERIFY(!client.service.writesPending());
        std::vector<std::pair<bool, std::size_t>> told; // and how many results had come by then
        connect(&client.service, &SidecarService::writesPendingChanged, &client.service, [&] { told.push_back({client.service.writesPending(), client.results.size()}); });
        QVERIFY(client.service.write({photo}, stars(3)) != 0);
        QVERIFY(client.service.writesPending());
        QVERIFY(client.service.write({photo}, stars(4)) != 0);
        QVERIFY(client.service.write({rig.photo("b.CR2")}, stars(4)) != 0);
        QCOMPARE(told.size(), 1u);                                              // only when it changes
        client.service.finishQueue();
        QTRY_VERIFY_WITH_TIMEOUT(!client.service.writesPending(), 60000);
        QCOMPARE(client.results.size(), 2u);
        QCOMPARE(told.size(), 2u);
        QVERIFY(told[0] == std::make_pair(true, std::size_t(0)));
        QVERIFY(told[1] == std::make_pair(false, std::size_t(2)));
    }
    void senselessEditsAreNotQueued() {
        Client client;
        QCOMPARE(client.service.write({}, stars(3)), 0u);
        QCOMPARE(client.service.write({"/a.CR2"}, {}), 0u);
        QCOMPARE(client.service.write({"/a.CR2"}, stars(6)), 0u);
        QCOMPARE(client.service.write({"/a.CR2"}, stars(-1)), 0u);
        QCOMPARE(client.service.write({"/a.CR2"}, label(QString(300, 'x'))), 0u);
        QVERIFY(!client.service.pendingEdit("/a.CR2").has_value());
    }
    void photosInTheQueueHaveALimit() {
        Rig rig;
        rig.install();
        sidecar::Options options{QStringLiteral(GLANCELOT_DECODER_PATH), kLong, kLong, 0, 30000, kLong};
        options.maxQueuedPhotos = 3;
        const QString a = rig.photo("a.CR2"), b = rig.photo("b.CR2"), c = rig.photo("c.CR2"), d = rig.photo("d.CR2");
        {
            sidecar::Options slow = options;
            slow.settleMs = kLong;                   // nothing leaves the queue
            SidecarService service(nullptr, slow);
            const quint64 first = service.write({a, b}, stars(1));
            QVERIFY(first != 0);
            QCOMPARE(service.write({c, d}, stars(1)), 0u);
            QVERIFY(!service.pendingEdit(c).has_value());
            QCOMPARE(service.write({a, b}, stars(2)), first);                   // one that joins needs no room
            QVERIFY(service.write({c}, stars(1)) != 0);
            QCOMPARE(service.write({d}, stars(1)), 0u);
        }
        QVERIFY(QFile::exists(rig.file("c.xmp")) && !QFile::exists(rig.file("d.xmp")));
        options.settleMs = 150;
        SidecarService service(nullptr, options);
        QSignalSpy finished(&service, &SidecarService::finished);
        QVERIFY(service.write({a, b, c, d}, stars(3)) != 0);                    // a single request is never too large
        QTRY_COMPARE_WITH_TIMEOUT(int(finished.size()), 1, 60000);
        QVERIFY(service.write({a, b}, stars(4)) != 0);                          // and what is written makes room
        QVERIFY(service.write({c}, stars(4)) != 0);
        QTRY_COMPARE_WITH_TIMEOUT(int(finished.size()), 3, 60000);
    }
    // What the user sees at once is what the file says later, and joined key presses say what single ones would have.
    void previewAndJoinedEditsMatchTheEngine() {
        xmp::Edit rejectWithStars = flag(xmp::Flag::Reject);
        rejectWithStars.stars = 2;
        const std::vector<xmp::Edit> edits{stars(0), stars(3), flag(xmp::Flag::None), flag(xmp::Flag::Pick), flag(xmp::Flag::Reject), rejectWithStars, label("Red"), label("mine"), label("")};
        Decoder decoder;
        QByteArray lightroomReject = sample("lightroom-attributes");            // rejected, and the stars still show
        lightroomReject.replace("xmpDM:pick=\"1\"", "xmpDM:pick=\"-1\"").replace("xmpDM:good=\"true\"", "xmpDM:good=\"false\"");
        for (const QByteArray& start : {QByteArray(), sample("lightroom-attributes"), sample("darktable-list"), lightroomReject}) {
            const auto read = decoder.ask({{"op", "read"}}, start);
            QVERIFY(read && read->value("refusal").toString() == "none");
            const auto shown = protocol::toMarks(read->value("marks"));
            QVERIFY(shown.has_value());
            for (std::size_t a = 0; a < edits.size(); ++a) for (std::size_t b = 0; b < edits.size(); ++b) {
                const QByteArray where = QByteArray::number(int(a)) + " then " + QByteArray::number(int(b)) + " on " + start.left(80);
                xmp::Marks one, two, joined;
                const auto first = decoder.edited(start, edits[a], &one);
                QVERIFY2(first, where.constData());
                QVERIFY2(one == sidecar::preview(*shown, edits[a]), where.constData());
                QVERIFY2(decoder.edited(*first, edits[b], &two), where.constData());
                const xmp::Edit both = sidecar::combined(edits[a], edits[b]);
                QVERIFY2(decoder.edited(start, both, &joined), where.constData());
                QVERIFY2(joined == two, where.constData());
                QVERIFY2(sidecar::preview(*shown, both) == two, where.constData());
            }
        }
    }
    // Nobody asked for stars here: a rejection comes or goes. What the sidecar has in the end, for both halves of a pair.
    void starsThatNobodyAskedFor_data() {
        QTest::addColumn<QByteArray>("rawFile");
        QTest::addColumn<QByteArray>("jpgFile");
        QTest::addColumn<QByteArray>("own");         // IMG.CR2.xmp, empty for none
        QTest::addColumn<QByteArray>("shared");
        QTest::addColumn<QStringList>("keys");
        QTest::addColumn<int>("rawStars");           // -9: no sidecar says any
        QTest::addColumn<int>("jpgStars");
        Exif exif;
        exif.rating = 4;
        Decoder decoder;
        xmp::Marks marks;
        const auto made = [&](const xmp::Edit& edit) { return decoder.edited({}, edit, &marks).value_or("<not made>"); };
        const auto rejectedFrom = [&](int before) { xmp::Edit edit = flag(xmp::Flag::Reject); edit.stars = before; return made(edit); };
        const QByteArray none, raw = tiffBlock({}), plain = jpeg(QSize(9, 9)), four = tiffBlock(exif), rejected = rejectedInside();
        QTest::newRow("X and U on the JPEG, the RAW has 4 inside") << four << plain << none << none << QStringList{"jpg X", "jpg U"} << 4 << 4;
        QTest::newRow("X on the JPEG, U on the RAW, which has 4 inside") << four << plain << none << none << QStringList{"jpg X", "raw U"} << 4 << 4;
        QTest::newRow("P on a JPEG that is rejected inside, the RAW has 4 inside") << four << rejected << none << none << QStringList{"jpg P"} << 4 << 4;
        QTest::newRow("P on a RAW with 4 inside, the JPEG is rejected inside") << four << rejected << none << none << QStringList{"raw P"} << 4 << 4;
        QTest::newRow("P on the RAW, the JPEG is rejected inside") << raw << rejected << none << none << QStringList{"raw P"} << 0 << 0;
        QTest::newRow("U on a JPEG that is rejected inside") << raw << rejected << none << none << QStringList{"jpg U"} << 0 << 0;
        QTest::newRow("P where nothing is rejected") << four << plain << none << none << QStringList{"jpg P"} << -9 << -9;
        QTest::newRow("the sidecar keeps 3") << four << plain << none << rejectedFrom(3) << QStringList{"jpg P"} << 3 << 3;
        QTest::newRow("the sidecar says there were none") << four << plain << none << rejectedFrom(0) << QStringList{"raw U"} << 0 << 0;
        QTest::newRow("another program's rejection doesn't say") << four << plain << none << sidecarWith("xmp:Rating=\"-1\" xmp:CreatorTool=\"Other\"") << QStringList{"jpg U"} << 4 << 4;
        QTest::newRow("X on another program's rejection, and U") << four << plain << none << sidecarWith("xmp:Rating=\"-1\" xmp:CreatorTool=\"Other\"") << QStringList{"jpg X", "jpg U"} << 4 << 4;
        QTest::newRow("the RAW has 5 in its own sidecar, and keeps them there") << raw << plain << made(stars(5)) << none << QStringList{"jpg X", "jpg U"} << 5 << -9;
        QTest::newRow("5 in the RAW's own, 3 in the shared one, P on the RAW") << raw << rejected << made(stars(5)) << made(stars(3)) << QStringList{"raw P"} << 5 << 3;
        QTest::newRow("a label in the RAW's own, which has 4 inside") << four << plain << made(label("Red")) << none << QStringList{"jpg X", "jpg U"} << 4 << 4;
    }
    void starsThatNobodyAskedFor() {
        QFETCH(QByteArray, rawFile);
        QFETCH(QByteArray, jpgFile);
        QFETCH(QByteArray, own);
        QFETCH(QByteArray, shared);
        QFETCH(QStringList, keys);
        QFETCH(int, rawStars);
        QFETCH(int, jpgStars);
        Rig rig;
        rig.install();
        const QString raw = rig.photo("IMG.CR2", rawFile), jpg = rig.photo("IMG.jpg", jpgFile);
        if (!own.isEmpty()) QVERIFY(writeBytes(rig.file("IMG.CR2.xmp"), own));
        if (!shared.isEmpty()) QVERIFY(writeBytes(rig.file("IMG.xmp"), shared));
        Client client;
        for (const QString& key : std::as_const(keys)) {
            const bool onRaw = key.startsWith("raw");
            const WriteResult result = client.write({onRaw ? raw : jpg}, flag(key.endsWith('X') ? xmp::Flag::Reject : key.endsWith('P') ? xmp::Flag::Pick : xmp::Flag::None));
            QCOMPARE(result.written, 1);
            // The result has the other half as a read after it does.
            QCOMPARE(result.halves.size(), std::size_t(1));
            const PhotoMarks& half = result.halves.front();
            QCOMPARE(directory_scan::keyFor(half.photo), directory_scan::keyFor(onRaw ? jpg : raw));
            const PhotoMarks read = client.read(onRaw ? jpg : raw);
            QVERIFY(half.known && read.known && half.marks == read.marks && half.sidecars == read.sidecars);
            QVERIFY(half.hasStars == read.hasStars && half.hasFlag == read.hasFlag && half.hasLabel == read.hasLabel);
            QCOMPARE(doubtsIn(half), doubtsIn(read));
        }
        QCOMPARE(int(client.read(raw).rating().value_or(-9)), rawStars);
        QCOMPARE(int(client.read(jpg).rating().value_or(-9)), jpgStars);
        if (rawStars == 5 && jpgStars == -9) { // it is as it was, and the shared one says nothing against it
            QCOMPARE(contentOf(rig.file("IMG.CR2.xmp")), own);
            QCOMPARE(doubtsIn(client.read(raw)), QString());
        }
        QCOMPARE(client.read(jpg).marks.flag, keys.last().endsWith('P') ? xmp::Flag::Pick : xmp::Flag::None);
        if (shared.contains("CreatorTool")) QVERIFY(contentOf(rig.file("IMG.xmp")).contains("xmp:CreatorTool=\"Other\""));
        QVERIFY(rig.photosAreUntouched());
    }
    // Two RAW files of one name: each has a sidecar of its own, and the stars of the one are nothing to the other.
    void photosThatShareNoSidecarShareNoStars() {
        Rig rig;
        rig.install();
        Exif exif;
        exif.rating = 4;
        const QString one = rig.photo("IMG.NEF"), other = rig.photo("IMG.CR2", tiffBlock(exif));
        Client client;
        for (const auto value : {xmp::Flag::Reject, xmp::Flag::None}) {
            const WriteResult result = client.write({one}, flag(value));
            QCOMPARE(result.written, 1);
            QVERIFY(result.halves.empty());
        }
        QCOMPARE(client.read(one).rating(), std::optional<std::int8_t>(0));
        QVERIFY(client.read(other).sidecars.isEmpty());
    }
    // A file that is only online, or that another program has locked, may have stars. Nothing may say that it has none.
    void whatCantBeReadIsNoZero_data() {
        QTest::addColumn<QByteArray>("rawFile");     // empty for none
        QTest::addColumn<QByteArray>("jpgFile");
        QTest::addColumn<QByteArray>("shared");
        QTest::addColumn<QString>("closed");         // the one that can't be read
        QTest::addColumn<QStringList>("keys");
        QTest::addColumn<int>("rating");             // what the sidecar says in the end, -9 for nothing
        QTest::addColumn<bool>("told");
        Exif exif;
        exif.rating = 4;
        const QByteArray none, raw = tiffBlock({}), plain = jpeg(QSize(9, 9)), four = tiffBlock(exif), rejected = rejectedInside();
        const QByteArray theirs = sidecarWith("xmp:Rating=\"-1\" xmp:CreatorTool=\"Other\"");
        QTest::newRow("X") << four << plain << none << "raw" << QStringList{"jpg X"} << -1 << false;
        QTest::newRow("X on both") << four << plain << none << "raw" << QStringList{"both X"} << -1 << false;
        QTest::newRow("X, and X on that photo") << four << plain << none << "raw" << QStringList{"jpg X", "raw X"} << -1 << false;
        QTest::newRow("another program's rejection, X on that photo") << none << plain << theirs << "jpg" << QStringList{"jpg X"} << -1 << false;
        QTest::newRow("a rejection without a rating, X on that photo") << none << plain << sidecarWith("xmpDM:pick=\"-1\" xmp:CreatorTool=\"Other\"") << "jpg" << QStringList{"jpg X"} << -1 << false;
        QTest::newRow("the RAW's own sidecar, X and U") << raw << plain << none << "own" << QStringList{"jpg X", "jpg U"} << -9 << false;
        QTest::newRow("X, and U when it can be read") << four << plain << none << "raw" << QStringList{"jpg X", "open", "jpg U"} << 4 << false;
        QTest::newRow("X, and X again when it can be read, and U") << four << plain << none << "raw" << QStringList{"jpg X", "open", "jpg X", "jpg U"} << 4 << false;
        QTest::newRow("X, and U when it can be read and has none") << raw << plain << none << "raw" << QStringList{"jpg X", "open", "jpg U"} << 0 << false;
        QTest::newRow("X and U") << four << plain << none << "raw" << QStringList{"jpg X", "jpg U"} << -9 << false;
        QTest::newRow("X and P") << four << plain << none << "raw" << QStringList{"jpg X", "jpg P"} << -9 << false;
        QTest::newRow("another program's rejection, U") << four << plain << theirs << "raw" << QStringList{"jpg U"} << -9 << false;
        QTest::newRow("another program's rejection, P") << four << plain << theirs << "raw" << QStringList{"jpg P"} << -9 << false;
        QTest::newRow("another program's rejection, U on that photo") << none << jpeg(QSize(9, 9), exifSegment(exif)) << theirs << "jpg" << QStringList{"jpg U"} << -9 << false;
        QTest::newRow("another program's rejection, P on that photo") << none << jpeg(QSize(9, 9), exifSegment(exif)) << theirs << "jpg" << QStringList{"jpg P"} << -9 << false;
        QTest::newRow("P on a photo that may be rejected inside") << none << rejected << none << "jpg" << QStringList{"jpg P"} << -9 << false;
        QTest::newRow("the JPEG is rejected inside, P") << four << rejected << none << "raw" << QStringList{"jpg P"} << 0 << true;
        QTest::newRow("the JPEG is rejected inside, X and U") << four << rejected << none << "raw" << QStringList{"jpg X", "jpg U"} << 0 << true;
    }
    void whatCantBeReadIsNoZero() {
        QFETCH(QByteArray, rawFile);
        QFETCH(QByteArray, jpgFile);
        QFETCH(QByteArray, shared);
        QFETCH(QString, closed);
        QFETCH(QStringList, keys);
        QFETCH(int, rating);
        QFETCH(bool, told);
        if (!InUse::works()) QSKIP("this account can read every file");
        Rig rig;
        rig.install();
        const QString raw = rawFile.isEmpty() ? QString() : rig.photo("IMG.CR2", rawFile), jpg = rig.photo("IMG.jpg", jpgFile);
        if (!shared.isEmpty()) QVERIFY(writeBytes(rig.file("IMG.xmp"), shared));
        if (closed == "own") QVERIFY(writeBytes(rig.file("IMG.CR2.xmp"), sidecarWith("xmp:Rating=\"5\"")));
        auto use = std::make_unique<InUse>(closed == "raw" ? raw : closed == "own" ? rig.file("IMG.CR2.xmp") : jpg, false);
        Client client;
        xmp::Flag last{};
        for (const QString& key : std::as_const(keys)) {
            if (key == "open") { use.reset(); continue; }
            last = key.endsWith('X') ? xmp::Flag::Reject : key.endsWith('P') ? xmp::Flag::Pick : xmp::Flag::None;
            const QStringList photos = key.startsWith("both") ? QStringList{raw, jpg} : QStringList{key.startsWith("raw") ? raw : jpg};
            const WriteResult result = client.write(photos, flag(last));
            QCOMPARE(result.failed, 0);
            QCOMPARE(result.photos.at(0).starsUnread, told && key == keys.last());
            for (const PhotoMarks& half : result.halves) QCOMPARE(half.rating(), client.read(half.photo).rating());
        }
        const PhotoMarks said = client.read(jpg);
        QVERIFY(said.known);
        QCOMPARE(int(said.rating().value_or(-9)), rating);
        QCOMPARE(said.marks.flag, last);
        const QByteArray file = contentOf(rig.file("IMG.xmp"));
        QCOMPARE(file.contains("RatingBeforeReject=\"-1\""), last == xmp::Flag::Reject); // "not known"
        QCOMPARE(file.contains("xmp:Rating="), rating != -9);
        if (last != xmp::Flag::Reject) QVERIFY(!file.contains("Rating=\"-1\"") && !file.contains("pick=\"-1\"")); // no program finds a rejection
        if (!shared.isEmpty()) QVERIFY(file.contains("xmp:CreatorTool=\"Other\""));
        use.reset();
        if (rating == -9 && closed != "own") {       // what is inside shows again
            letTheGridAsk(client.service);
            const auto photo = listedFile(closed == "raw" ? raw : jpg);
            QVERIFY(photo);
            QCOMPARE(ratingInTheGrid(*photo), jpgFile == rejectedInside() ? -1 : 4);
        }
        QVERIFY(rig.photosAreUntouched());
    }
    // The header was read, and a rating inside can still be there: nobody looks for one in this format, or it is further behind. Such a
    // photo is rejected like any other. The sidecar says "not known", and no 0 is left at the end. There is nothing to tell either.
    void whatNobodyLooksIntoIsNoZero_data() {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<bool>("theirs");            // another program has rejected it
        QTest::addColumn<QString>("keys");           // "J": on the JPEG beside it
        Writer late{true, QByteArray("II")};          // the packet begins behind the part that is read
        late.number(42, 2); late.number(8, 4); late.number(1, 2);
        const QByteArray packet = "<x xmp:Rating=\"4\"/>";
        late.number(0x02BC, 2); late.number(1, 2); late.number(quint32(packet.size()), 4); late.number(70000, 4); late.number(0, 4);
        const QList<std::tuple<const char*, const char*, QByteArray>> files{
            {"CR3", "IMG.CR3", QByteArray("\0\0\0\x18" "ftypcrx \0\0\0\1crx isom", 24) + packet},
            {"XMP behind the limit", "IMG.CR2", late.out.leftJustified(70000, '\0') + packet},
            {"damaged", "IMG.CR2", tiffBlock({}).left(12)}};
        for (const auto& [what, name, bytes] : files)
            for (const auto& [keys, theirs] : {std::pair("X U", false), std::pair("X P", false), std::pair("U", true), std::pair("P", true), std::pair("X U", true), std::pair("JX JU", false)})
                QTest::addRow("%s, %s%s", what, theirs ? "another program's rejection, " : "", keys) << QString(name) << bytes << theirs << QString(keys);
    }
    void whatNobodyLooksIntoIsNoZero() {
        QFETCH(QString, name);
        QFETCH(QByteArray, bytes);
        QFETCH(bool, theirs);
        QFETCH(QString, keys);
        Rig rig;
        rig.install();
        const QString photo = rig.photo(name, bytes), jpg = keys.startsWith('J') ? rig.photo("IMG.jpg", jpeg(QSize(9, 9))) : QString();
        QVERIFY(!readMetaKeys(photo, {}).ratingKnown);
        if (theirs) QVERIFY(writeBytes(rig.file("IMG.xmp"), sidecarWith("xmp:Rating=\"-1\" xmp:CreatorTool=\"Other\"")));
        Client client;
        for (const QString& key : keys.split(' ')) {
            const auto value = key.endsWith('X') ? xmp::Flag::Reject : key.endsWith('P') ? xmp::Flag::Pick : xmp::Flag::None;
            const WriteResult result = client.write({key.startsWith('J') ? jpg : photo}, flag(value));
            QCOMPARE(result.photos.at(0).code, SidecarCode::Written);
            QVERIFY(!result.photos.at(0).starsUnread);
            const QByteArray file = contentOf(rig.file("IMG.xmp"));
            QCOMPARE(file.contains("RatingBeforeReject=\"-1\""), value == xmp::Flag::Reject);
            QCOMPARE(file.contains("xmp:Rating="), value == xmp::Flag::Reject);
            QCOMPARE(file.contains("CreatorTool"), theirs);
            QCOMPARE(client.read(photo).marks.flag, value);
            QVERIFY(value == xmp::Flag::Reject || !client.read(photo).rating());
        }
        QVERIFY(rig.photosAreUntouched());
    }
    // Another program is saving the RAW file's own sidecar, with 4 stars. The JPEG is rejected inside, so a pick for both needs a number
    // in the shared one. Written now, that would be a 0.
    void aPickWaitsForTheStarsThatAreBeingSaved() {
        Rig rig;
        rig.install();
        const QString raw = rig.photo("IMG.CR2"), jpg = rig.photo("IMG.jpg", rejectedInside()), other = rig.photo("b.CR2");
        Decoder decoder;
        xmp::Marks marks;
        QVERIFY(writeBytes(rig.file("IMG.xmp"), decoder.edited({}, label("Red"), &marks).value_or(QByteArray())));
        QVERIFY(writeBytes(rig.file("IMG.CR2.xmp"), ""));
        Client client;
        QVERIFY(client.service.write({raw, jpg}, flag(xmp::Flag::Pick)) != 0 && client.service.write({other}, stars(1)) != 0);
        QVERIFY(client.finished(1));                 // so the first one has looked and waits
        QVERIFY(writeBytes(rig.file("IMG.CR2.xmp"), sample("lightroom-attributes")));
        QVERIFY(client.finished(2));
        QCOMPARE(client.results[1].written, 2);
        for (const QString& photo : {raw, jpg}) {
            QCOMPARE(client.read(photo).rating(), std::optional<std::int8_t>(4));
            QCOMPARE(client.read(photo).marks.flag, xmp::Flag::Pick);
        }
        QVERIFY(rig.photosAreUntouched());
    }
    void aRejectionKeepsTheStarsInsideThePhoto() {
        Rig rig;
        rig.install();
        Exif exif;
        exif.rating = 4;
        const QString photo = rig.photo("IMG.jpg", jpeg(QSize(9, 9), exifSegment(exif)));
        Client client;
        QCOMPARE(client.write({photo}, flag(xmp::Flag::Reject)).photos.at(0).marks->starsBeforeReject, 4);
        QCOMPARE(client.read(photo).rating(), std::optional<std::int8_t>(-1));
        QCOMPARE(client.write({photo}, flag(xmp::Flag::None)).photos.at(0).marks->stars, 4);
        QCOMPARE(client.write({photo}, stars(2)).written, 1);                   // from now on the sidecar has stars, and they count
        QCOMPARE(doubtsIn(client.read(photo)), QString());                      // the 4 inside the photo contradict nobody
        QCOMPARE(client.write({photo}, flag(xmp::Flag::Reject)).photos.at(0).marks->starsBeforeReject, 2);
        QVERIFY(rig.photosAreUntouched());
    }

    void aLabelLeavesTheStarsInsideThePhoto() {
        Rig rig;
        rig.install();
        Exif exif;
        exif.rating = 4;
        const QString photo = rig.photo("IMG.jpg", jpeg(QSize(9, 9), exifSegment(exif)));
        Client client;
        const WriteResult labelled = client.write({photo}, label("Red"));
        QCOMPARE(labelled.written, 1);
        QVERIFY(labelled.photos.at(0).hasLabel);
        QVERIFY(!labelled.photos.at(0).hasStars);    // so the 4 inside the photo count, and not the 0 in `marks`
        QVERIFY(!labelled.photos.at(0).hasFlag);
        QVERIFY(client.write({photo}, stars(0)).photos.at(0).hasStars);         // 0 stars, said by the sidecar
    }
    void aRejectionNeedsToKnowTheStars() {
        if (!InUse::works()) QSKIP("this account can read every file");
        Rig rig;
        rig.install();
        Exif exif;
        exif.rating = 4;
        const QByteArray rated = jpeg(QSize(9, 9), exifSegment(exif));
        const QString photo = rig.photo("IMG.jpg", rated), other = rig.photo("own.jpg", rated);
        QVERIFY(writeBytes(rig.file("own.xmp"), sample("lightroom-attributes"))); // has 4 stars of its own
        Client client;
        {
            const InUse first(photo, false), second(other, false);
            const WriteResult result = client.write({photo, other}, flag(xmp::Flag::Reject));
            QCOMPARE(result.photos.at(0).code, SidecarCode::Unreadable);
            QVERIFY(!result.photos.at(0).help.isEmpty());
            QVERIFY(!QFile::exists(rig.file("IMG.xmp")));
            QCOMPARE(result.photos.at(1).code, SidecarCode::Written);           // nothing inside the photo matters there
            QCOMPARE(result.photos.at(1).marks->starsBeforeReject, 4);
            QVERIFY(result.photos.at(1).help.isEmpty());
            QCOMPARE(client.write({photo}, label("Red")).written, 1);           // only a rejection has to know
        }
        QCOMPARE(client.write({photo}, flag(xmp::Flag::Reject)).photos.at(0).marks->starsBeforeReject, 4);
        QVERIFY(rig.photosAreUntouched());
    }
    void aDamagedPhotoCanBeRejected() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.jpg", QByteArray("\xFF\xD8\xFF\xD9", 4));
        QCOMPARE(int(readMetaKeys(photo, {}).state), int(MetaState::Failed));   // as for one that can't be opened
        Client client;
        const WriteResult result = client.write({photo}, flag(xmp::Flag::Reject));
        QCOMPARE(result.photos.at(0).code, SidecarCode::Written);
        QCOMPARE(client.read(photo).rating(), std::optional<std::int8_t>(-1));
        QVERIFY(contentOf(rig.file("IMG.xmp")).contains("RatingBeforeReject=\"-1\"")); // another program may find stars in it
    }

    // ---- what the grid shows ----
    // The list is read while a write replaces one of its sidecars. What marksRead() says after finished() is not older.
    void aReadThatAWriteOvertakes_data() {
        QTest::addColumn<bool>("existed");
        QTest::newRow("a sidecar") << true;
        QTest::newRow("a new sidecar") << false;
    }
    void aReadThatAWriteOvertakes() {
        QFETCH(bool, existed);
        Rig rig;
        rig.install();
        const QString a = rig.photo("a.CR2"), b = rig.photo("b.CR2"), log = rig.temp.filePath("starts");
        if (existed) QVERIFY(writeBytes(rig.file("a.xmp"), "old"));
        QVERIFY(writeBytes(rig.file("b.xmp"), "wait"));
        qputenv("GLANCELOT_FAKE_WORKER", "holds");
        qputenv("GLANCELOT_FAKE_LOG", log.toUtf8());
        Client client(QCoreApplication::applicationFilePath());
        std::vector<PhotoMarks> said;
        connect(&client.service, &SidecarService::marksRead, &client.service, [&](quint64, const std::vector<PhotoMarks>& marks) { said = marks; });
        QVERIFY(client.service.read({a, b}) != 0);
        const int reads = existed ? 2 : 1;
        QTRY_COMPARE_WITH_TIMEOUT(int(contentOf(log).count("read")), reads, 60000); // the first photo has been read, and the second waits
        QCOMPARE(client.write({a}, stars(2)).written, 1);
        QVERIFY(said.empty());
        QVERIFY(writeBytes(log + ".go", "go"));
        QTRY_COMPARE_WITH_TIMEOUT(said.size(), 2u, 60000);
        QVERIFY(said[0].known && said[0].hasStars);
        QCOMPARE(said[0].marks.stars, 2);
        QCOMPARE(int(contentOf(log).count("read")), reads + 1);                 // only that one again
    }
    // It is written again during every attempt to read it. After five of them the answer is that nobody knows.
    void aPhotoThatIsWrittenAgainAndAgainIsUnknown() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2"), log = rig.temp.filePath("starts");
        QVERIFY(writeBytes(rig.file("IMG.xmp"), "old"));
        qputenv("GLANCELOT_FAKE_WORKER", "holds each read");
        qputenv("GLANCELOT_FAKE_LOG", log.toUtf8());
        Client client(QCoreApplication::applicationFilePath());
        std::vector<PhotoMarks> said;
        connect(&client.service, &SidecarService::marksRead, &client.service, [&](quint64, const std::vector<PhotoMarks>& marks) { said = marks; });
        QVERIFY(client.service.read({photo}) != 0);
        for (int round = 1; round <= 5; ++round) {
            QTRY_COMPARE_WITH_TIMEOUT(int(contentOf(log).count("read")), round, 60000);
            QVERIFY(said.empty());
            QCOMPARE(client.write({photo}, stars(round % 5)).written, 1);
            QVERIFY(writeBytes(log + ".go" + QString::number(round), "go"));
        }
        QTRY_COMPARE_WITH_TIMEOUT(said.size(), 1u, 60000);
        QVERIFY(!said[0].known);
        QCOMPARE(int(contentOf(log).count("read")), 5);
    }
    void whatSidecarsSay() {
        Rig rig;
        const QStringList photos{rig.photo("none.CR2"), rig.photo("four.CR2"), rig.photo("nine.CR2"), rig.photo("rejected.CR2")};
        QVERIFY(writeBytes(rig.file("four.xmp"), sample("lightroom-attributes")));
        QVERIFY(writeBytes(rig.file("nine.xmp"), sample("lightroom-attributes").replace("xmp:Rating=\"4\"", "xmp:Rating=\"9\"")));
        QVERIFY(writeBytes(rig.file("rejected.xmp"), sample("darktable-list")));
        Client client;
        std::vector<PhotoMarks> said;
        connect(&client.service, &SidecarService::marksRead, &client.service, [&](quint64, const std::vector<PhotoMarks>& marks) { said = marks; });
        QVERIFY(client.service.read(photos) != 0);
        QTRY_COMPARE_WITH_TIMEOUT(said.size(), 4u, 60000);
        QVERIFY(std::all_of(said.begin(), said.end(), [](const PhotoMarks& m) { return m.known; }));
        QVERIFY(!said[0].rating().has_value() && said[0].sidecars.isEmpty());
        QCOMPARE(said[1].rating(), std::optional<std::int8_t>(4));
        QCOMPARE(said[1].marks.label, xmp::Label::Red);
        QVERIFY(!said[2].rating().has_value());      // no program means nine stars
        QCOMPARE(said[3].rating(), std::optional<std::int8_t>(-1));
    }
    // As a RatingOverlay asks: photo by photo, on another thread's behalf.
    void singleReadsShareAListing() {
        Rig rig;
        rig.install();
        QStringList photos;
        for (int i = 0; i < 40; ++i) {
            photos << rig.photo(QStringLiteral("p%1.CR2").arg(i, 3, 10, QLatin1Char('0')));
            QVERIFY(writeBytes(rig.file(QStringLiteral("p%1.xmp").arg(i, 3, 10, QLatin1Char('0'))), "old"));
        }
        const QString log = rig.temp.filePath("starts");
        qputenv("GLANCELOT_FAKE_WORKER", "good");
        qputenv("GLANCELOT_FAKE_LOG", log.toUtf8());
        Client client(QCoreApplication::applicationFilePath());
        for (const QString& photo : photos) QVERIFY(client.read(photo).rating().has_value());
        const auto before = contentOf(log).count("list");
        QVERIFY2(before <= 10, qPrintable(QString::number(before)));            // one, and another for every two seconds
        QVERIFY(client.read(photos[0]).known);
        QCOMPARE(client.write({photos[0]}, stars(2)).written, 1);               // lists the folder itself
        QVERIFY(client.read(photos[0]).known);
        QVERIFY(contentOf(log).count("list") >= before + 2);                    // and the next read does, too
    }
    void aNewSidecarIsSeenAtOnce() {
        Rig rig;
        const QString first = rig.photo("a.CR2"), second = rig.photo("b.CR2");
        QVERIFY(writeBytes(rig.file("a.xmp"), sample("lightroom-attributes")));
        Client client;
        QCOMPARE(client.read(first).rating(), std::optional<std::int8_t>(4));   // the folder is listed now
        QVERIFY(writeBytes(rig.file("b.xmp"), sample("lightroom-attributes")));
        QCOMPARE(client.read(second).rating(), std::optional<std::int8_t>(4));
        QVERIFY(writeBytes(rig.file("b.CR2.xmp"), sample("darktable-list")));   // the photo's own comes first
        QCOMPARE(client.read(second).rating(), std::optional<std::int8_t>(-1));
        QVERIFY(QFile::remove(rig.file("b.CR2.xmp")));
        QCOMPARE(client.read(second).rating(), std::optional<std::int8_t>(4));
    }
    void aRatingOutOfRangeCountsAsNone_data() {
        QTest::addColumn<int>("overlay");
        QTest::addColumn<int>("shown");
        for (const int good : {-1, 0, 5}) QTest::addRow("%d", good) << good << good;
        for (const int bad : {-2, 6, 100, -128}) QTest::addRow("%d", bad) << bad << 2;
    }
    void aRatingOutOfRangeCountsAsNone() {
        QFETCH(int, overlay);
        QFETCH(int, shown);
        Rig rig;
        Exif exif;
        exif.rating = 2;
        const QString photo = rig.photo("IMG.jpg", jpeg(QSize(9, 9), exifSegment(exif)));
        const auto file = listedFile(photo);
        QVERIFY(file.has_value());
        setRatingOverlay([overlay](const QString&) { return std::optional(std::int8_t(overlay)); });
        QVERIFY(loadMetaKeys({*file}, MetaPass::Window, {}, [](const QString&) {}));
        const auto keys = knownMetaKeys(file->key, file->size, file->modified);
        QVERIFY(keys.has_value());
        QCOMPARE(keys->rating, std::optional(std::int8_t(shown)));
    }
    void whatWasReadBeforeAnInvalidationIsNotStored() {
        auto& cache = MetadataKeyCache::instance();
        MetaKeys keys;
        keys.state = MetaState::Ready;
        const std::uint64_t before = cache.stamp();
        cache.invalidate("/x/a.jpg");
        QVERIFY(!cache.store("/x/a.jpg", 1, 1, keys, before));
        QVERIFY(!cache.find("/x/a.jpg", 1, 1).has_value());
        QVERIFY(cache.store("/x/b.jpg", 1, 1, keys, before));                   // another photo
        QVERIFY(cache.store("/x/a.jpg", 1, 1, keys, cache.stamp()));            // read after it
        const std::uint64_t then = cache.stamp();
        cache.invalidate("/x/c.jpg");
        constexpr int many = 10000;                                             // more than it remembers one by one
        for (int i = 0; i < many; ++i) cache.invalidate(QStringLiteral("/x/%1.jpg").arg(i));
        QVERIFY(!cache.store("/x/c.jpg", 1, 1, keys, then));
        QVERIFY(cache.store("/x/c.jpg", 1, 1, keys, cache.stamp()));
    }
    void aSidecarWrittenWhileTheGridReads() {
        Rig rig;
        Exif exif;
        exif.rating = 2;
        const QString photo = rig.photo("IMG.jpg", jpeg(QSize(9, 9), exifSegment(exif)));
        const auto file = listedFile(photo);
        QVERIFY(file.has_value());
        int asked = 0;
        setRatingOverlay([&](const QString&) -> std::optional<std::int8_t> { // the sidecar says 4, and then it is gone
            if (++asked > 1) return std::nullopt;
            MetadataKeyCache::instance().invalidate(file->key);
            return std::int8_t(4);
        });
        QVERIFY(loadMetaKeys({*file}, MetaPass::Window, {}, [](const QString&) {}));
        QCOMPARE(asked, 2);
        const auto keys = knownMetaKeys(file->key, file->size, file->modified);
        QVERIFY(keys.has_value());
        QCOMPARE(keys->rating, std::optional(std::int8_t(2)));                  // the one inside the photo, not the first answer
    }
    void aPhotoThatIsWrittenAgainAndAgainStaysUnread() {
        Rig rig;
        const auto file = listedFile(rig.photo("IMG.jpg", jpeg(QSize(9, 9))));
        QVERIFY(file.has_value());
        int asked = 0, done = 0;
        setRatingOverlay([&](const QString&) -> std::optional<std::int8_t> { ++asked; MetadataKeyCache::instance().invalidate(file->key); return std::int8_t(4); });
        (void)loadMetaKeys({*file}, MetaPass::Window, {}, [&](const QString&) { ++done; });
        QCOMPARE(asked, 5);
        QCOMPARE(done, 1);
        QVERIFY(!knownMetaKeys(file->key, file->size, file->modified).has_value());
    }
    // Two passes want the same photo. The second one waits for its turn and then finds what the first one stored. Storing that again could
    // bring an old rating back after an invalidation.
    void whatAnotherPassHasReadIsNotStoredAgain() {
        Rig rig;
        const auto file = listedFile(rig.photo("IMG.jpg", jpeg(QSize(9, 9))));
        QVERIFY(file.has_value());
        setRatingOverlay([](const QString&) { return std::optional(std::int8_t(3)); });
        auto& cache = MetadataKeyCache::instance();
        QVERIFY(loadMetaKeys({*file}, MetaPass::Window, {}, [](const QString&) {}));
        const auto keys = knownMetaKeys(file->key, file->size, file->modified);
        QVERIFY(keys.has_value() && hasRating(*keys));
        cache.invalidate(file->key);
        std::optional<std::uint64_t> stored;
        glancelot::detail::MetaReadSeam seam;
        seam.drive = [&](const QString&) {           // asked at the start of the wait, so after the first look into the cache
            if (!stored) { cache.store(file->key, file->size, file->modified, *keys); stored = cache.stamp(); }
            return QStringLiteral("a drive");
        };
        glancelot::detail::setMetaReadSeam(seam);
        int done = 0;
        QVERIFY(loadMetaKeys({*file}, MetaPass::Window, {}, [&](const QString&) { ++done; }));
        QCOMPARE(done, 1);
        QVERIFY(stored.has_value());
        QCOMPARE(cache.stamp(), *stored);            // every store and every invalidation counts one up
        QVERIFY(knownMetaKeys(file->key, file->size, file->modified) == keys);
    }
    void aWriteMakesTheRowReadAgain() {
        Rig rig;
        rig.install();
        const QString photo = rig.photo("IMG.CR2"), key = directory_scan::keyFor(photo);
        MetaKeys old;
        old.state = MetaState::Ready;
        MetadataKeyCache::instance().store(key, 1, 1, old);
        QVERIFY(MetadataKeyCache::instance().find(key, 1, 1).has_value());
        Client client;
        QCOMPARE(client.write({photo}, stars(3)).written, 1);
        QVERIFY(!MetadataKeyCache::instance().find(key, 1, 1).has_value());
    }
};

int main(int argc, char** argv) {
#ifdef Q_OS_WIN
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
    QCoreApplication app(argc, argv);
    if (argc == 2 && QByteArray(argv[1]) == protocol::kArgument) return fakeWorker();
    if (argc > 1 && QByteArray(argv[1]) == "--serve") return viewerThatIsKilled(app.arguments());
    SidecarWriteTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "sidecar_write_tests.moc"
