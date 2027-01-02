// F4: libFuzzer target for what a decoder process says to the viewer. The decoder reads files that nobody vouches for, so the viewer trusts
// no answer. Built only with -DGLANCELOT_FUZZ=ON and clang, never part of ctest. Run, for example:
//   ipc_fuzz -max_len=65536 -max_total_time=60 corpus/ tests/fuzz/corpus/ipc
// The first byte chooses the reader and the request, the second how many bytes arrive at a time (0: all at once); the rest is the
// answer. No process is started. It stops not only on a crash but also when a reader lets something through that it must refuse.
//
// Compiled with -fno-access-control (cmake/SafetyTests.cmake): the readers get their bytes where the app's own code hands them over.
#include "animation_stream.hpp"
#include "decode_client.hpp"
#include "thumbnail_service.cpp" // for its private part; not in this program's list of sources
#include "../../src/worker/sidecar_protocol.hpp"
#include <QDir>
#include <cstdlib>

using namespace glancelot;
using detail::DecodeClient;

static void require(bool kept) { if (!kept) std::abort(); }

namespace {
constexpr qint64 kMostBytes = 1 << 20; // a picture above that costs time and shows nothing new

// A process that was never started and has an answer all the same, in pieces.
class Wire final : public QProcess {
public:
    Wire(QByteArray answer, qsizetype step) : rest(std::move(answer)), step(step > 0 ? step : rest.size()) { setOpenMode(ReadWrite); }
    bool arrive() {
        if (rest.isEmpty()) return false;
        here += rest.left(step);
        rest.remove(0, step);
        return true;
    }
    bool waitForReadyRead(int) override { return arrive(); }
    qint64 bytesAvailable() const override { return here.size() + QIODevice::bytesAvailable(); }
    bool canReadLine() const override { return here.contains('\n') || QIODevice::canReadLine(); }

protected:
    qint64 readData(char* data, qint64 most) override {
        const qint64 count = std::min<qint64>(most, here.size());
        std::memcpy(data, here.constData(), size_t(count));
        here.remove(0, count);
        return count;
    }
    qint64 writeData(const char*, qint64 count) override { return count; }

private:
    QByteArray rest, here;
    const qsizetype step;
};

void photo(const QByteArray& answer, int choice, qsizetype step) {
    QObject owner;
    Wire wire(answer, step);
    DecodeClient client(&owner, [] { return quint64(1); });
    DecodeClient::Handlers handlers;
    int results = 0;
    qint64 admitted = 0;
    const auto end = [&] { ++results; client.process = nullptr; }; // as cancel() does, without a process to end
    handlers.raiseToFull = [&](const DecodeClient::Probe& probe) {
        require(!probe.size.isEmpty() && !probe.sourceSize.isEmpty() && probe.held >= 0);
        return choice == 2;
    };
    handlers.fits = [&](const DecodeClient::Need& need, quint64) {
        require(need.bytes > 0 && need.bytes <= DecodeClient::kMaxPixelBytes && need.held >= 0);
        admitted = need.bytes;
        return need.bytes <= kMostBytes;
    };
    handlers.failed = [&](DecodeFailure, const QString&) { end(); };
    handlers.revision = [&](const QString&) { require(choice == 3); end(); };
    handlers.decoded = [&](DecodeClient::Result result) {
        require(admitted > 0 && result.pixels.sizeInBytes() == admitted && result.held >= 0);
        require(result.edge == 0 || std::max(result.pixels.width(), result.pixels.height()) <= result.edge);
        require(!result.sourceSize.isEmpty() && result.pictures >= 0 && result.pictures <= 2);
        end();
    };
    client.request.file = QDir::tempPath() + "/photo.jpg";
    client.request.generation = 1;
    client.request.revisionOnly = choice == 3;
    client.request.tier = choice == 1 || choice == 2 ? DecodeTier::Fit : DecodeTier::Full;
    client.request.edge = choice == 1 || choice == 2 ? kFitBucketMinEdge : 0;
    client.handlers = std::make_shared<const DecodeClient::Handlers>(std::move(handlers));
    client.process = &wire;
    while (client.process && wire.arrive()) client.readOutput(&wire);
    require(results <= 1);
    client.process = nullptr;
}

void thumbnail(const QByteArray& answer, int choice, qsizetype step) {
    ThumbnailService service(QString{});
    auto& part = *service.d;
    part.workerCount = 0; // a job that is put back stays there: no process starts
    const int edge = choice % 2 ? 32 : 256;
    int results = 0;
    QObject::connect(&service, &ThumbnailService::ready, &service, [&](quint64 id, const QImage& image) {
        require(id == 1 && !image.isNull() && image.width() <= edge && image.height() <= edge);
        ++results;
    });
    QObject::connect(&service, &ThumbnailService::failed, &service, [&](quint64, const QString&) { ++results; });
    const auto worker = std::make_shared<ThumbnailService::Private::Worker>();
    worker->busy = true;
    worker->job.id = 1;
    worker->job.path = QDir::tempPath() + "/photo.jpg";
    worker->job.edge = edge;
    worker->job.epoch = part.epoch;
    worker->job.held = choice / 2;
    part.workers.push_back(worker);
    if (step <= 0) step = answer.size();
    for (qsizetype at = 0; at < answer.size() && worker->busy; at += step) { // as its readyRead handler does
        worker->buffer += answer.mid(at, step);
        if (worker->buffer.size() > kMaxHeaderBytes + kMaxThumbBytes) { part.breakWorker(*worker, {}); break; }
        part.consume(*worker);
    }
    require(results <= 1);
    QCoreApplication::processEvents();
}

void animation(const QByteArray& answer, int choice, qsizetype step) {
    for (const auto& line : answer.split('\n')) // its reader takes up to 256 MB
        if (QJsonDocument::fromJson(line).object().value("bytes").toInteger() > kMostBytes) return;
    const std::atomic<bool> stop{false};
    detail::AnimationDecoder decoder(QDir::tempPath() + "/photo.gif", stop);
    decoder.m_process = std::make_unique<Wire>(answer, step);
    ++detail::AnimationTestHooks::processes; // as start() counts it; end() takes it off
    if (choice % 2) {
        const auto counted = decoder.count();
        require(!counted || counted->count >= (counted->done ? 1 : 0));
    }
    const bool keep = choice / 2 == 0;
    for (const int number : {0, 1, 2}) {
        const auto read = decoder.read(number, keep, [] { return true; });
        if (!read) { require(decoder.problem() != detail::AnimationProblem::None); break; }
        require(read->picture.delay > 0 && read->picture.delay <= detail::kMostDelay && (!read->held || *read->held >= 0));
        require(!read->end || (read->count >= 0 && read->count <= number));
        require(read->picture.image.isNull() || (keep && read->picture.image.sizeInBytes() <= kMostBytes));
    }
}

void sidecar(const QByteArray& answer) {
    namespace protocol = detail::sidecar_protocol;
    const auto message = QJsonDocument::fromJson(answer.left(answer.indexOf('\n'))).object();
    const auto bytes = protocol::bodyBytes(message);
    require(!bytes || (*bytes >= 0 && *bytes <= protocol::kMaxBodyBytes));
    if (const auto marks = protocol::toMarks(message.value("marks"))) {
        require(marks->stars >= 0 && marks->stars <= 5 && marks->labelText.size() <= xmp::kMaxLabelLength);
        require(protocol::toMarks(protocol::fromMarks(*marks)) == marks);
    }
    if (const auto edit = protocol::toEdit(message)) {
        require(!edit->stars || (*edit->stars >= 0 && *edit->stars <= 5));
        require(!edit->label || edit->label->size() <= xmp::kMaxLabelLength);
    }
}
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    static char name[] = "ipc_fuzz";
    static char* arguments[] = {name, nullptr};
    static int count = 1;
    static const auto* app = new QCoreApplication(count, arguments); // for the events below; until the end of the process
    Q_UNUSED(app)
    if (size < 2) return 0;
    const QByteArray answer(reinterpret_cast<const char*>(data) + 2, qsizetype(size) - 2);
    const int choice = data[0] / 4 % 4;
    switch (data[0] % 4) {
    case 0: photo(answer, choice, data[1]); break;
    case 1: thumbnail(answer, choice, data[1]); break;
    case 2: animation(answer, choice, data[1]); break;
    default: sidecar(answer);
    }
    QCoreApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); // no event loop runs, so nothing else frees these
    return 0;
}
