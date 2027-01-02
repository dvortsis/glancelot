#pragma once
// EN-12: one decoder worker session (glancelot-decoder), shared by the viewer's decode and prefetch paths.
// Internal to src/app; not a shared contract. The wire protocol is the worker's (src/worker/main.cpp):
// argv [path], [--tier, fit, --edge, N, path], [--tier, preview, path] or [--source-revision, path], then
// newline-delimited JSON with phase probe -> {"key"} -> decoded -> "ok", or revision, or error. This class owns the process, the 64 KiB control-message cap,
// the TransferSegment, the I/O admission lease, the hard deadline, crash handling and the generation
// fence. What a result means (cache, status, display) stays with the caller's handlers.
#include "glancelot/contracts.hpp"
#include "glancelot/io_scheduler.hpp"
#include "io_job_lease.hpp"
#include "transfer_segment.hpp" // and windows.h
#include "../worker/decode_protocol.hpp"
#include <QImage>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QSize>
#include <QThreadPool>
#include <QStringList>
#include <QTimer>
#include <algorithm>
#include <functional>
#include <memory>
#include <optional>

namespace glancelot::detail {
class DecoderAhead;

// Why a session ended before a result. Callers map these to their own text (the decode path) or drop the
// request silently (prefetch).
enum class DecodeFailure {
    ControlLimit,       // more than kMaxControlBytes of unterminated or buffered control output
    InvalidResponse,    // a line that is not a JSON object
    ProtocolMismatch,   // the worker is of another version (src/worker/decode_protocol.hpp)
    WorkerError,        // phase "error"; detail is the worker's fixed English message
    InvalidRevision,    // revision mode: not a "revision" reply with a valid token
    InvalidAllocation,  // probe geometry or byte count out of bounds, or a second probe
    Headroom,           // the caller's memory check refused the probe
    Admission,          // IoScheduler refused the lease
    TransferBuffer,     // the shared transfer segment could not be created; detail is its error
    InvalidSourceToken, // decoded without a valid sourceToken
    InvalidTier,        // a tier, edge or source size other than what was asked for and admitted
    InvalidGeometry,    // decoded geometry does not match the admitted buffer
    UnknownResponse,    // any other phase
};

class DecodeClient {
public:
    static constexpr qsizetype kMaxControlBytes=glancelot::detail::kMaxControlBytes;
    static constexpr qint64 kMaxEdge=kMaxPictureSide;
    static constexpr qint64 kMaxPixelBytes=kMaxPictureBytes;
    static constexpr int kDefaultDeadlineMs=15000;
    static constexpr qint64 kCopyInPlaceBytes=8LL*1024*1024; // a larger picture is copied on a thread of its own
    // One decode holds the picture up to four times: the decoder's source and converted buffers, the transfer segment and
    // the viewer's copy. The opened photo may also have the picture on screen beside it, so the largest allowed picture can
    // always replace another one of that size.
    static constexpr quint64 kBuffersPerDecode=4;
    static constexpr quint64 kPrefetchAllowance=kBuffersPerDecode*quint64(kMaxPixelBytes);
    static constexpr quint64 kOpenAllowance=(kBuffersPerDecode+1)*quint64(kMaxPixelBytes);

    // What a decode takes: the pixels of its picture, once in each buffer, and what the codec keeps beside them.
    struct Need {
        qint64 bytes{},held{};
        quint64 total() const { return quint64(bytes)*kBuffersPerDecode+quint64(held); }
    };

    // One worker launch. workerArguments() is the one place that maps a request to argv.
    struct Request {
        QString file;
        quint64 generation{};                 // fenced against the client's generation source
        JobPriority priority{JobPriority::Foreground};
        bool revisionOnly{};                  // --source-revision: reply with the source token only
        bool admitBeforeStart{};              // reserve a zero-byte lease before launch; refusal fails the request
        QString program;                      // empty: glancelot-decoder next to the application
        QStringList leadingArguments;         // test seams, placed before the worker's own arguments
        DecodeTier tier{DecodeTier::Full};
        int edge{};                           // Fit and a scaled Preview: the bucket (isFitBucket). 0: not scaled
        DecoderAhead* ahead{};                // takes the decoder that waits there, if any, and has the next one started. Scaled only
    };
    // What a probe says about the photo, already checked against the request.
    struct Probe {
        QSize size;           // of the tier that was asked for, as displayed
        QSize sourceSize;     // of the whole photo, as displayed (of the whole preview for a RAW file)
        bool scales{};        // the codec scales while it decodes, so a smaller tier costs less than the whole photo
        qint64 held{};        // what the codec keeps of the file in any tier
    };
    struct Result {
        QImage pixels;        // an owned sRGB copy of the transfer segment; null if that copy failed
        QString sourceToken;  // validated; may be empty (an unproven revision)
        QJsonObject message;  // the worker's decoded message (e.g. "color")
        DecodeTier tier{DecodeTier::Full}; // the tier that was admitted
        int edge{};           // its bucket; 0: not scaled, so this is the last tier of the photo
        QSize sourceSize;     // see Probe
        int pictures{};       // 1, or 2 for two or more: an animation or pages. 0: not known
        qint64 held{};        // see Probe
    };
    // Every handler runs only for the current request: same generation, same process. After a handler that
    // can end the session (failed, timedOut, revision, decoded, processError, exited) the client touches
    // nothing more of that session, so a handler may cancel() or start() again.
    struct Handlers {
        std::function<void()> outputReady;                          // every readyRead, before the fence
        std::function<void(QProcess*)> started;
        // A scaled tier only: true to have the same worker decode the whole photo instead. The memory check, the lease and the
        // transfer segment that follow are then for the whole photo. No request is ever lowered.
        std::function<bool(const Probe&)> raiseToFull;
        std::function<bool(const Need&,quint64 allowance)> fits;    // memory headroom for a probe; false fails it
        std::function<void(DecodeFailure,const QString& detail)> failed;
        std::function<void()> timedOut;
        std::function<void(QProcess::ProcessError)> processError;
        std::function<void(int code,QProcess::ExitStatus)> exited;  // the process has been released already
        std::function<void(const QString& sourceToken)> revision;
        std::function<void(Result)> decoded;                        // call acknowledge() to release the worker
    };

    // owner parents the process and is the context of every connection; retireIoProcess() disconnects it.
    // generation reads the caller's current generation for the fence.
    DecodeClient(QObject* owner,std::function<quint64()> generation,std::function<void()> ioChanged={});
    DecodeClient(const DecodeClient&)=delete;
    DecodeClient& operator=(const DecodeClient&)=delete;

    void setDeadline(int milliseconds) { deadline.setInterval(milliseconds); }
    // Safe at any time, also from inside a handler: a session that is still live is retired first, as cancel() does.
    void start(Request request,Handlers handlers);
    // Retires the process (kill; the lease and transfer segment are held until it has stopped, then released
    // runs on the owner's thread) and clears this session's buffers. No-op for the process when none runs.
    void cancel(std::function<void()> released={});
    void stopDeadline() { deadline.stop(); }
    void acknowledge();

    bool active() const { return process!=nullptr; }
    bool owns(const QProcess* candidate) const { return candidate&&candidate==process; }
    QPointer<QProcess> runningProcess() const { return process; }
    quint64 generation() const { return request.generation; }
    qint64 admitted() const { return admittedShare; } // its share of the scheduler's memory
    std::weak_ptr<IoJobLease> booked() const { return lease; }     // to give back what a worker booked that can't be ended
    Need need() const { return {admittedBytes,admittedHeld}; }     // of the admitted decode; nothing if there is none

    static QString defaultProgram();
    static QStringList workerArguments(const Request& request);
    struct MemoryFigures { quint64 total,available,committable; }; // physical, physical free now, commit left to this process
    // Held: the cap is for the pictures, so what a codec keeps beside them comes on top of it, as far as the PC has it.
    static quint64 memoryAllowance(JobPriority priority,qint64 held=0);
    // Without figures (not Windows) only the cap applies.
    static quint64 memoryAllowance(JobPriority priority,const std::optional<MemoryFigures>& memory,qint64 held=0);
#ifdef GLANCELOT_FS_WATCH_TESTING
    static inline std::optional<MemoryFigures> testMemory; // replaces the PC's own figures
#endif
    static std::optional<QString> responseSourceToken(const QJsonObject& message);

private:
    bool current(const QProcess* candidate) const { return owns(candidate)&&request.generation==currentGeneration(); }
    void launch(bool takeWaiting);
    bool replaceWaiting(const QProcess* candidate);
    void fail(DecodeFailure failure,const QString& detail={});
    void readOutput(QProcess* candidate);
    void deliver(Result result);
    bool probe(QProcess* candidate,const QJsonObject& message);

    QObject* owner;
    std::function<quint64()> currentGeneration;
    std::function<void()> ioChanged;
    Request request;
    // Shared so a handler that starts the next request never destroys the handler that is running.
    std::shared_ptr<const Handlers> handlers=std::make_shared<Handlers>();
    QProcess* process{};
    // DECODER-AHEAD. What became of the decoder that waited: this session has it and has heard nothing from it yet, or has its
    // answers, or it ended without one and a fresh decoder has its request.
    enum class Waited { None, Silent, Answered, Replaced } waited{Waited::None};
    std::shared_ptr<IoJobLease> lease;
    std::shared_ptr<TransferSegment> transfer;
    quint64 session{};                 // names one start(): a copy that ends after its session is dropped
    bool copying{};                    // the worker is done and its pixels are on the way out of the transfer segment
    std::function<void()> ended;       // the worker's exit, held until the copy is delivered
    QThreadPool copyThread;
    qint64 admittedBytes{},admittedHeld{},admittedShare{};
    DecodeTier admittedTier{DecodeTier::Full};
    int admittedEdge{};
    QSize admittedSource;
    QSize admittedSize;                // of the picture itself
    int pictures{};
    QByteArray output;
    QTimer deadline;
};

// Here, because the thumbnail service asks too, and is also built without decode_client.cpp.
inline quint64 DecodeClient::memoryAllowance(JobPriority priority,const std::optional<MemoryFigures>& memory,qint64 held) {
    const bool opened=priority==JobPriority::Foreground;
    const quint64 cap=(opened?kOpenAllowance:kPrefetchAllowance)+quint64(held);
    if(!memory)return cap;
    quint64 room=memory->available*4/10;
    // Windows frees physical memory for a program that needs it (standby pages, other programs' idle ones), so little free
    // memory at this moment must not refuse the photo the user opened. What can still be committed is the real limit.
    if(opened)room=(std::max)(room,(std::min)(memory->total/4,memory->committable/2));
    return (std::min)(cap,room);
}

inline quint64 DecodeClient::memoryAllowance(JobPriority priority,qint64 held) {
    std::optional<MemoryFigures> memory;
#ifdef Q_OS_WIN
    MEMORYSTATUSEX status{};status.dwLength=sizeof(status);
    if(GlobalMemoryStatusEx(&status))memory=MemoryFigures{status.ullTotalPhys,status.ullAvailPhys,status.ullAvailPageFile};
#endif
#ifdef GLANCELOT_FS_WATCH_TESTING
    if(testMemory)memory=testMemory;
#endif
    return memoryAllowance(priority,memory,held);
}
}
