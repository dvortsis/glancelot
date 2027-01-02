#pragma once
// C1B: ratings, flags and labels into XMP sidecars (docs/contracts/OPERATION-JOURNAL.md, META-05). The XMP is parsed and edited by the
// decoder process (src/worker/sidecar_protocol.hpp); this side reads and writes the files, each write recorded in the operation journal
// with the earlier content kept there. Without a journal nothing is written. A photo itself is never opened for writing.
#include "xmp_engine.hpp" // Marks and Edit. Its functions are not linked into the viewer, on purpose
#include <QObject>
#include <QString>
#include <QStringList>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>
#include <vector>

namespace glancelot {
namespace sidecar {
enum class Code : std::uint8_t {
    Written,
    Unchanged,       // the sidecar says so already
    WrittenOverEdit, // written, but another program saved the sidecar in the same moment. `detail` is the file that has its version
    Unconfirmed,     // written, but the drive didn't confirm it: it reported an error for this folder, now or earlier in this run of the
                     // app, or it couldn't be asked. What this service didn't write itself is kept beside it. That goes by itself only when
                     // the next writes of this service follow on this one without a gap, and one of them is confirmed. Otherwise it
                     // stays for the person, in the window for kept files. WriteResult::note is what to show; nothing needs to be
                     // shown for the photo
    Changed,         // a save conflict: another program changed, made or removed the sidecar since it was read, or it is empty and may
                     // be in the middle of a save (`help` is set then). Nothing was written
    Missing,         // the photo isn't there
    BadPath,         // not a photo's full path, or one that ends in a dot or a space
    NotAFile,        // the sidecar is a link or a folder
    ReadOnly,        // the sidecar is write-protected
    Unreadable,      // the folder or a sidecar can't be read, or none of the photos for a rejection that has to keep their stars (`help` is set)
    Refused,         // the sidecar can't be edited safely; `detail` is xmp::refusalName
    Unrecorded,      // the journal can't record the change; WriteResult::why says more. Nothing was written
    WorkerFailed,    // the worker process ended, hung or answered nonsense. Nothing was written
    Failed,          // the disk refused. The sidecar is as it was, or `detail` says where it is
    Cancelled,
    WrittenNotChecked, // written, but the file that was replaced is still there and can't be read, so nobody knows whether another
                       // program saved it in the same moment. `detail` is that file
};
constexpr bool landed(Code code) {
    return code == Code::Written || code == Code::Unchanged || code == Code::WrittenOverEdit || code == Code::WrittenNotChecked || code == Code::Unconfirmed;
}

struct PhotoResult {
    QString photo;               // as it was passed
    Code code{Code::Cancelled};  // of several sidecars, the first failure
    QString detail{};            // for logs and tests, not for the user
    QStringList sidecars{};      // the files that have the new marks
    std::optional<xmp::Marks> marks{}; // what they say now, when `code` is landed(). The same as a PhotoMarks read after it
    bool hasStars{}, hasFlag{}, hasLabel{};                // about `marks`, as in PhotoMarks
    bool starsInDoubt{}, flagInDoubt{}, labelInDoubt{};    // the same
    QString help{};              // for the user, translated: what helps when the code alone doesn't say it. Mostly empty
    bool starsUnread{};          // `marks` has 0 stars because a rejection inside a file had to end, and nobody can tell the other half's stars
};
struct PhotoMarks {
    QString photo;
    bool known{};                // false when a sidecar is there and can't be read now, or is empty and may be in the middle of a save
    QStringList sidecars{};
    xmp::Marks marks{};
    bool hasStars{}, hasFlag{}, hasLabel{}; // otherwise what is inside the photo still counts
    // The photo's sidecars disagree about this mark, or one contradicts itself; `marks` has what the first one says. Two rejections
    // agree, whatever stars they hide. What is inside the photo is never compared: a sidecar that says something else wins.
    bool starsInDoubt{}, flagInDoubt{}, labelInDoubt{};
    bool starsElsewhere{};       // a rejected photo has stars in another of its sidecars than the one that `marks` has the stars of
    // For a RatingOverlay: -1 for a rejected photo, 0 to 5, or empty.
    std::optional<std::int8_t> rating() const {
        if (hasFlag && marks.flag == xmp::Flag::Reject) return std::int8_t(-1);
        return hasStars ? std::optional(std::int8_t(marks.stars)) : std::nullopt;
    }
};
struct WriteResult {
    quint64 id{};
    int written{}, unchanged{}, failed{};   // photos
    QString why{};               // for Unrecorded: the reason that mutation_journal::unrecordedText explains
    QString note{};              // for the user, translated: these marks are saved, but the drive reported an error. Once for each folder as
                                 // long as the app runs, and one folder in each result
    std::vector<PhotoResult> photos{};      // in the order they were passed
    // Photos that weren't passed and share a sidecar that now has the edit: the JPEG of a RAW file, or the other way round. As read after
    // the write.
    std::vector<PhotoMarks> halves{};
};
struct Options {
    QString program{};           // the decoder; empty for the one beside the app
    int deadlineMs{15000};       // for reading or editing one sidecar
    int listMs{30000};           // for listing a folder
    int settleMs{150};           // how long a new edit waits for the next key press
    int idleMs{30000};           // how long an idle worker process stays
    int closeMs{5000};           // what queued writes get when the app closes, with what finishing() takes
    int momentMs{2000};          // what the empty sidecars of one write get, all together, for the program that may be saving them
    int maxQueuedPhotos{100000}; // in all writes that wait or run, and as many in reads. A single request is always taken
    std::function<void()> beforeReadForTesting{}; // on the reading thread, before each read
    int listingMs{2000};         // how long a listing serves reads of a few photos when no SidecarPass has it
    int restMs{2000};            // a sidecar that had changed less than this before it was read is read again, whatever its time says
};
// All photos of a folder, read in portions with one reader(pass): the folder is listed for the first portion, and the others go by that
// listing. Reads of a few photos there use it as well, for as long as the pass lives, and check what it says of their sidecars. A listing
// that is too old is made again: after changed(), after a write of this app, when the helper process had to start again or listed another
// folder, and when a sidecar that it names is gone. What else comes or goes meanwhile isn't noticed, so whoever hears of it calls changed()
// and reads those photos again. A write never uses it, and neither does a `strict` read. Any thread.
class SidecarPass {
public:
    void changed() { from_ = std::chrono::steady_clock::now().time_since_epoch().count(); }
    bool covers(std::chrono::steady_clock::time_point listing) const { return listing.time_since_epoch().count() >= from_; } // that began then
    // What the sidecars said, so that a pass that reads a folder again opens only those that aren't as they were: another size, time or
    // number on the disk. Only for its portions, and not for a `strict` read. For the reading thread.
    struct Memory;
    mutable std::shared_ptr<Memory> memory;
private:
    std::atomic<std::chrono::steady_clock::rep> from_{std::chrono::steady_clock::now().time_since_epoch().count()};
};
// Test-only: true makes the sync of that new sidecar fail, as a full disk does.
using SyncFault = bool (*)(const QString& path);
inline std::atomic<SyncFault> syncFaultForTesting{nullptr};

// What the user sees at once: `shown` with an edit that isn't written yet. The same rules as xmp::rewrite.
xmp::Marks preview(xmp::Marks shown, const xmp::Edit& edit);
// One edit with the effect of two, one after the other.
xmp::Edit combined(xmp::Edit first, const xmp::Edit& then);
}

// GUI thread. Calls return at once, and all work with files and with the worker process runs on two threads of its own.
//
// For a rating key: show preview(marks, *pendingEdit(photo)) for as long as there is a pending edit. write() makes one, so the key shows
// at once; finished() brings the marks as written, or a failure, and then the pending edit is gone and the old marks show again.
//
// An answer is never older than a write whose finished() came before it: what this app wrote while it was reading is read again.
//
// Writes run in the order of the calls. One with an empty sidecar, which another program may be saving, waits Options::momentMs for it,
// and the later ones go on meanwhile, so its finished() can come after theirs. A later one that could share a sidecar with any of its
// photos still waits for it, so for each photo the results come in the order of the calls.
class SidecarService final : public QObject {
    Q_OBJECT
    // Whether a write is waiting or running. For closing: wait until it is false, or finishQueue().
    Q_PROPERTY(bool writesPending READ writesPending NOTIFY writesPendingChanged)
public:
    static constexpr int kMaxPhotos = 50000;   // in one write
    static constexpr int kMaxQueued = 4096;    // writes that wait or run, and as many reads
    explicit SidecarService(QObject* parent = nullptr, sidecar::Options options = {});
    ~SidecarService() override;                // finishQueue()

    // One edit for all these photos: one operation in the journal and one finished(). Photos that share a sidecar, as RAW and JPEG do,
    // write it once. While the last write is still waiting, another one for the same photos joins it and gets the same id, so quick key
    // presses become one write of the last value. 0, with nothing queued, for an edit or a list that makes no sense, a full queue
    // (kMaxQueued, Options::maxQueuedPhotos), or an app that is closing.
    // Pass only what was asked for. Stars that nobody asked for are found out when the sidecar is written, from what it says then, for
    // both photos if a RAW file and its JPEG share it:
    //  - A rejection keeps the stars that the photo shows, from another sidecar or from inside. If they can't be read, it is refused.
    //  - A pick or Flag::None on a rejected photo brings the stars back that the sidecar keeps, else the ones inside either photo. If one
    //    of them is rejected inside and has none, it writes 0, or the rejection inside would go on. If they can't be read, no stars.
    //  - Stars inside the other photo that can't be read are left out. They are often only online, and that is no reason to refuse.
    quint64 write(const QStringList& photos, const xmp::Edit& edit);
    std::optional<xmp::Edit> pendingEdit(const QString& photo) const;
    bool writesPending() const;
    // What the sidecars of these photos say; marksRead() brings the answer. `strict`: for a decision about files, such as which of them go.
    // It always lists the folder itself, however few photos there are. Who has an IMG.xmp depends on the files around it, and an earlier
    // listing can be wrong about that without any sign of it.
    quint64 read(const QStringList& photos, bool strict = false);
    // The same for a worker thread, which waits for the answer; for a RatingOverlay. It may outlive the service, and then finds
    // nothing. An empty answer when it was cancelled; what is still to be read for it is left then, so that it holds up nobody.
    using Reader = std::function<std::vector<sidecar::PhotoMarks>(const QStringList& photos, std::stop_token cancel)>;
    // `strict` as in read(), and not together with a pass. Only a few photos of which none has a sidecar now are answered without a listing.
    Reader reader(std::shared_ptr<const sidecar::SidecarPass> pass = {}, bool strict = false) const;
    // Asks for what is still to come with finishing(), writes what is queued, for at most Options::closeMs, and takes nothing more. It
    // runs by itself when the app quits.
    void finishQueue();
signals:
    void finishing();                          // once, while write() still takes something: whoever holds writes back gives them now
    void finished(const glancelot::sidecar::WriteResult& result);
    void pendingChanged(const QStringList& photos);
    void writesPendingChanged();               // after finished() and pendingChanged()
    void marksRead(quint64 id, const std::vector<glancelot::sidecar::PhotoMarks>& marks);
private:
    void tellPending();
    struct Private;
    std::unique_ptr<Private> d;
};
}
