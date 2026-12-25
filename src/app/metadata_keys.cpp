#include "metadata_keys.hpp"
#include "fs_revision.hpp"
#include "io_job_lease.hpp"
#include "metadata_payload.hpp"
#include "shared_file_read.hpp"
#include "glancelot/raw_preview.hpp"
#include <QCache>
#include <QHash>
#include <QMutex>
#include <QScopeGuard>
#include <QThreadPool>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <utility>

namespace glancelot {
namespace {
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

// ---- The header reader. Every offset is 64-bit, and has() never adds before it compares, so nothing in a file can wrap.
struct Bytes {
    const uchar* data{};
    qint64 size{};
    bool little{};
    bool has(qint64 at, qint64 count) const { return at >= 0 && count >= 0 && at <= size && count <= size - at; }
    Bytes part(qint64 at, qint64 count) const { return has(at, count) ? Bytes{data + at, count, little} : Bytes{}; }
    bool startsWith(const char* text, qint64 count) const { return has(0, count) && std::memcmp(data, text, std::size_t(count)) == 0; }
    quint32 number(qint64 at, int count, bool fromLittle) const {
        quint32 value = 0;
        if (has(at, count)) for (int i = 0; i < count; ++i) value |= quint32(data[at + i]) << 8 * (fromLittle ? i : count - 1 - i);
        return value;
    }
    quint16 u16(qint64 at) const { return quint16(number(at, 2, little)); }
    quint32 u32(qint64 at) const { return number(at, 4, little); }
};
struct Found {
    std::stop_token stop;
    MetaKeys keys;
    std::uint32_t width{}, height{};         // as stored
    std::uint32_t exifWidth{}, exifHeight{}; // what the camera wrote, for a JPEG whose own size is past the read limit
    int orientation{1};
    std::optional<std::int8_t> exifRating, xmpRating;
    bool recognised{}, damaged{}, stopped{};
};

// `count` digits at `at`, or -1.
int digits(const Bytes& text, qint64 at, int count) {
    if (!text.has(at, count)) return -1;
    int value = 0;
    for (int i = 0; i < count; ++i) {
        if (text.data[at + i] < '0' || text.data[at + i] > '9') return -1;
        value = value * 10 + (text.data[at + i] - '0');
    }
    return value;
}
// "2026:12:24 18:30:05". Cameras without a set clock write zeros or spaces, which is no date.
std::optional<std::int64_t> wallClock(const Bytes& text) {
    using namespace std::chrono;
    if (!text.has(0, 19)) return std::nullopt;
    const auto separator = [&](qint64 at, char wanted) { return text.data[at] == uchar(wanted); };
    if (!separator(4, ':') || !separator(7, ':') || !separator(10, ' ') || !separator(13, ':') || !separator(16, ':')) return std::nullopt;
    const int y = digits(text, 0, 4), mo = digits(text, 5, 2), d = digits(text, 8, 2), h = digits(text, 11, 2), mi = digits(text, 14, 2), s = digits(text, 17, 2);
    if (y < 1 || mo < 1 || d < 1 || h < 0 || h > 23 || mi < 0 || mi > 59 || s < 0 || s > 59) return std::nullopt;
    const year_month_day date{year(y), month(unsigned(mo)), day(unsigned(d))};
    if (!date.ok()) return std::nullopt;
    return duration_cast<milliseconds>(sys_days(date).time_since_epoch() + hours(h) + minutes(mi) + seconds(s)).count();
}
// "+09:00"
std::optional<std::int16_t> offsetMinutes(const Bytes& text) {
    if (!text.has(0, 6) || (text.data[0] != '+' && text.data[0] != '-') || text.data[3] != ':') return std::nullopt;
    const int h = digits(text, 1, 2), m = digits(text, 4, 2);
    if (h < 0 || h > 14 || m < 0 || m > 59) return std::nullopt;
    return std::int16_t((text.data[0] == '-' ? -1 : 1) * (h * 60 + m));
}
std::optional<std::int8_t> ratingFrom(int value) {
    return value >= -1 && value <= 5 ? std::optional(std::int8_t(value)) : std::nullopt;
}
// xmp:Rating as an attribute or an element, by its usual prefix. Not an XML parser: the culling code reads the marks it edits
// with xmp::read, and this only has to be right for packets that programs write.
void readXmp(const Bytes& packet, Found& found) {
    const QByteArrayView text(reinterpret_cast<const char*>(packet.data), packet.size);
    constexpr QByteArrayView name("xmp:Rating");
    for (qsizetype at = text.indexOf(name); at >= 0 && !found.xmpRating; at = text.indexOf(name, at + 1)) {
        if (at == 0 || !(text[at - 1] == '<' || QByteArrayView(" \t\r\n").contains(text[at - 1]))) continue;
        QByteArrayView rest = text.sliced(at + name.size()).first(std::min<qsizetype>(32, text.size() - at - name.size())).trimmed();
        if (text[at - 1] == '<') {
            if (!rest.startsWith('>')) continue;
            rest = rest.sliced(1);
            rest = rest.first(std::max<qsizetype>(0, rest.indexOf('<')));
        } else {
            if (!rest.startsWith('=')) continue;
            rest = rest.sliced(1).trimmed();
            if (rest.isEmpty() || (rest[0] != '"' && rest[0] != '\'')) continue;
            const char quote = rest[0];
            rest = rest.sliced(1);
            rest = rest.first(std::max<qsizetype>(0, rest.indexOf(quote)));
        }
        bool ok = false;
        const int value = rest.trimmed().toInt(&ok);
        if (ok) found.xmpRating = ratingFrom(value);
    }
}
// One EXIF or TIFF block. `whole` is false if the read limit cut it, and then what is out of reach is unknown, not damaged.
// `picture`: the block is the file itself, so its size tags are the picture's. Inside another format they are often out of date.
void readTiff(Bytes tiff, bool whole, bool picture, Found& found) {
    if (tiff.startsWith("II*\0", 4)) tiff.little = true;
    else if (!tiff.startsWith("MM\0*", 4)) return;
    const auto outOfReach = [&] { found.damaged = found.damaged || whole; };
    // Where an entry's value is: in the entry itself if it fits there.
    const auto value = [&](qint64 entry, int unit) {
        const qint64 count = qint64(tiff.u32(entry + 4)) * unit;
        const Bytes bytes = count <= 4 ? tiff.part(entry + 8, count) : tiff.part(tiff.u32(entry + 8), count);
        if (count > 0 && !bytes.data) outOfReach();
        return bytes;
    };
    // SHORT or LONG, one value
    const auto number = [&](qint64 entry) { return tiff.u16(entry + 2) == 3 ? tiff.u16(entry + 8) : tiff.u16(entry + 2) == 4 ? tiff.u32(entry + 8) : 0U; };
    constexpr int kMaxEntries = 1024; // programs write some dozens
    bool xmpRead = false;             // one packet per block
    const qint64 main = tiff.u32(4);
    qint64 exif = 0;
    std::optional<std::int64_t> captured;
    int subsecond = 0;
    // Two directories at most, so a cycle cannot loop: the main one, and the Exif directory it names.
    for (const bool inExif : {false, true}) {
        const qint64 directory = inExif ? exif : main;
        if (inExif && directory == 0) break;
        if (inExif && directory == main) { found.damaged = true; break; }
        if (!tiff.has(directory, 2)) { outOfReach(); break; }
        for (int i = 0, count = std::min<int>(tiff.u16(directory), kMaxEntries); i < count; ++i) {
            // Not for an ordinary header: that is done at once, and what has been read is kept.
            if (i % 256 == 255 && found.stop.stop_requested()) { found.stopped = true; return; }
            const qint64 entry = directory + 2 + qint64(i) * 12;
            if (!tiff.has(entry, 12)) { outOfReach(); break; }
            const auto tag = tiff.u16(entry);
            if (!inExif) {
                if (picture && tag == 0x0100) found.width = number(entry);
                else if (picture && tag == 0x0101) found.height = number(entry);
                else if (tag == 0x0112) found.orientation = int(number(entry));
                else if (tag == 0x02BC) { if (!std::exchange(xmpRead, true)) readXmp(value(entry, 1), found); }
                else if (tag == 0x4746 && tiff.u16(entry + 2) == 3) found.exifRating = ratingFrom(std::int16_t(tiff.u16(entry + 8)));
                else if (tag == 0x8769) exif = tiff.u32(entry + 8);
            } else {
                if (tag == 0x9003) captured = wallClock(value(entry, 1));
                else if (tag == 0x9011) found.keys.captureOffsetMinutes = offsetMinutes(value(entry, 1));
                else if (tag == 0x9291) {
                    const Bytes text = value(entry, 1);
                    int scale = 100;
                    subsecond = 0;
                    for (qint64 at = 0; at < std::min<qint64>(3, text.size) && digits(text, at, 1) >= 0; ++at, scale /= 10) subsecond += digits(text, at, 1) * scale;
                } else if (tag == 0xA002) found.exifWidth = number(entry);
                else if (tag == 0xA003) found.exifHeight = number(entry);
            }
        }
    }
    if (captured) found.keys.captureTime = *captured + subsecond;
}
void readJpeg(const Bytes& file, qint64 fileSize, Found& found) {
    qint64 at = 2;
    while (file.has(at, 4)) {
        if (file.data[at] != 0xFF) { ++at; continue; }
        const uchar marker = file.data[at + 1];
        if (marker == 0xFF) { ++at; continue; } // padding
        if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD8)) { at += 2; continue; }
        if (marker == 0xDA || marker == 0xD9) { found.damaged = true; return; } // pixels, or the end, and no size before it
        const qint64 length = file.number(at + 2, 2, false);
        if (length < 2 || length > fileSize - at - 2) { found.damaged = true; return; }
        const bool whole = file.has(at + 2, length);
        const Bytes payload = file.part(at + 4, whole ? length - 2 : file.size - at - 4);
        if (marker == 0xE1 && payload.startsWith("Exif\0\0", 6)) readTiff(payload.part(6, payload.size - 6), whole, false, found);
        else if (marker == 0xE1 && payload.startsWith("http://ns.adobe.com/xap/1.0/\0", 29)) readXmp(payload.part(29, payload.size - 29), found);
        else if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC && payload.has(0, 5)) {
            found.height = payload.number(1, 2, false); found.width = payload.number(3, 2, false);
            return; // metadata comes before the frame
        }
        at += 2 + length;
    }
    if (file.size == fileSize) { found.damaged = true; return; } // the file ends inside its header
    // The frame is past the read limit, behind large metadata. The camera's own numbers describe the same stored picture.
    found.width = found.exifWidth; found.height = found.exifHeight;
}
void readPng(const Bytes& file, qint64 fileSize, Found& found) {
    for (qint64 at = 8; file.has(at, 8);) {
        const qint64 length = file.number(at, 4, false);
        const Bytes type = file.part(at + 4, 4);
        at += 8;
        const bool whole = file.has(at, length), metadata = type.startsWith("IHDR", 4) || type.startsWith("eXIf", 4);
        if (metadata && length > fileSize - at) { found.damaged = true; return; }
        const Bytes payload = file.part(at, whole ? length : file.size - at);
        if (type.startsWith("IHDR", 4)) { found.width = payload.number(0, 4, false); found.height = payload.number(4, 4, false); }
        else if (type.startsWith("eXIf", 4)) readTiff(payload, whole, false, found);
        else if (type.startsWith("iTXt", 4) && payload.startsWith("XML:com.adobe.xmp\0\0", 19)) readXmp(payload, found); // uncompressed
        else if (type.startsWith("IEND", 4)) return;
        at += length + 4;
    }
}
void readWebp(const Bytes& file, qint64 fileSize, Found& found) {
    for (qint64 at = 12; file.has(at, 8);) {
        const Bytes type = file.part(at, 4);
        const qint64 length = file.number(at + 4, 4, true);
        at += 8;
        const bool whole = file.has(at, length);
        if (type.startsWith("EXIF", 4) && length > fileSize - at) { found.damaged = true; return; }
        const Bytes payload = file.part(at, whole ? length : file.size - at);
        if (type.startsWith("VP8X", 4) && payload.has(0, 10)) { found.width = payload.number(4, 3, true) + 1; found.height = payload.number(7, 3, true) + 1; }
        else if (type.startsWith("VP8 ", 4) && payload.has(0, 10) && !found.width) { found.width = payload.number(6, 2, true) & 0x3FFF; found.height = payload.number(8, 2, true) & 0x3FFF; }
        else if (type.startsWith("VP8L", 4) && payload.has(0, 5) && !found.width) {
            const quint32 bits = payload.number(1, 4, true);
            found.width = (bits & 0x3FFF) + 1; found.height = ((bits >> 14) & 0x3FFF) + 1;
        } else if (type.startsWith("EXIF", 4)) readTiff(payload.startsWith("Exif\0\0", 6) ? payload.part(6, payload.size - 6) : payload, whole, false, found);
        else if (type.startsWith("XMP ", 4)) readXmp(payload, found);
        at += length + length % 2;
    }
}
MetaKeys parseHeader(const QByteArray& header, qint64 fileSize, bool raw, std::stop_token cancel) {
    const Bytes file{reinterpret_cast<const uchar*>(header.constData()), header.size()};
    Found found;
    found.stop = cancel;
    found.recognised = true;
    if (file.startsWith("\xFF\xD8", 2)) readJpeg(file, fileSize, found);
    else if (file.startsWith("\x89PNG\r\n\x1A\n", 8)) readPng(file, fileSize, found);
    else if (file.startsWith("RIFF", 4) && file.part(8, 4).startsWith("WEBP", 4)) readWebp(file, fileSize, found);
    else if (file.startsWith("II*\0", 4) || file.startsWith("MM\0*", 4)) {
        readTiff(file, header.size() == fileSize, true, found);
        if (raw) { // the main directory of a RAW file often describes a small preview
            const QSize photo = detail::rawPhotoSize(header);
            found.width = photo.isValid() ? photo.width() : 0; found.height = photo.isValid() ? photo.height() : 0;
        }
    } else if (file.startsWith("GIF87a", 6) || file.startsWith("GIF89a", 6)) { found.width = file.number(6, 2, true); found.height = file.number(8, 2, true); }
    else if (file.startsWith("BM", 2) && file.has(14, 12)) {
        const bool old = file.number(14, 4, true) == 12;
        found.width = file.number(18, old ? 2 : 4, true);
        const auto height = old ? std::int32_t(file.number(20, 2, true)) : std::int32_t(file.number(22, 4, true)); // negative: rows from the top
        found.height = height < 0 ? 0U - std::uint32_t(height) : std::uint32_t(height);
    } else found.recognised = false;

    MetaKeys keys;
    if (found.stopped) return keys;
    if (found.damaged) { keys.state = MetaState::Failed; return keys; }
    keys = found.keys;
    // Larger values are no picture's size, and the roles are ints.
    if (found.width >= 1 && found.height >= 1 && found.width <= 1000000 && found.height <= 1000000) {
        const bool turned = found.orientation >= 5 && found.orientation <= 8;
        keys.pixelWidth = turned ? found.height : found.width;
        keys.pixelHeight = turned ? found.width : found.height;
    }
    keys.rating = found.xmpRating ? found.xmpRating : found.exifRating;
    if (!keys.captureTime) keys.captureOffsetMinutes.reset();
    keys.state = keys.captureTime || keys.pixelWidth || keys.rating ? MetaState::Ready : MetaState::Unavailable;
    return keys;
}

// ---- Tests' seam
struct SeamHolder { std::mutex mutex; std::shared_ptr<const detail::MetaReadSeam> seam = std::make_shared<detail::MetaReadSeam>(); };
SeamHolder& seamHolder() { static auto* holder = new SeamHolder; return *holder; }
std::shared_ptr<const detail::MetaReadSeam> seam() { const std::scoped_lock lock(seamHolder().mutex); return seamHolder().seam; }

// ---- Reading in turns
// One header read at a time in the whole process, so on storage with two background slots one stays free for thumbnails. Where
// there is one slot, a thumbnail that was refused gets the next turn. A turn covers the files read in a few milliseconds:
// each release wakes everything that waits for a slot, and a release per file would do that thousands of times a second.
// A read that hangs on a dead network share must not hold up anything else: a turn that is long overdue is taken away together
// with its slot, also when nobody here waits for one, because thumbnails do. A drive with two such reads gets no more until one
// returns, so there are never more than two stuck threads for each.
constexpr auto kTurn = std::chrono::milliseconds(8);
constexpr auto kRetry = std::chrono::milliseconds(15);
constexpr int kHungPerDrive = 2;
std::atomic_bool thumbnailRefused{};
struct Gate {
    std::mutex mutex;
    std::condition_variable_any changed, checked;
    std::uint64_t holder{}, last{}; // holder 0: free
    Clock::time_point since;
    std::shared_ptr<detail::IoJobLease> lease; // the holder's slot
    QString drive;                             // and where it reads
    QHash<std::uint64_t, QString> hung;        // the reads whose turn was taken away, by drive
    bool watched{};
    int windows{}; // the readers for rows on screen that wait
};
Gate& gate() { static auto* only = new Gate; return *only; }
// The drive or share, from the path alone: asking the system could hang as well. Off Windows, where a disk is usually mounted.
QString driveOf(const QString& path) {
    if (const auto test = seam(); test->drive) return test->drive(path);
#ifdef Q_OS_WIN
    return path.section('/', 0, path.startsWith("//") ? 3 : 0).toCaseFolded();
#else
    return path.section('/', 0, path.startsWith("/run/") ? 5 : path.startsWith("/media/") ? 3 : path.startsWith("/mnt/") ? 2 : 1);
#endif
}
// Under the gate's lock. Whether the turn was overdue and has been taken away; the slot goes back when `slot` does, without the lock.
bool takeOverdue(Gate& shared, std::shared_ptr<detail::IoJobLease>& slot) {
    if (!shared.holder || Clock::now() - shared.since <= std::chrono::milliseconds(seam()->overdueMs)) return false;
    shared.hung.insert(std::exchange(shared.holder, 0), shared.drive);
    slot = std::move(shared.lease);
    return true;
}
// Sleeps from one turn's limit to the next, on a thread of its own, and ends when nothing is read.
void watchTurns() {
    auto& shared = gate();
    std::unique_lock lock(shared.mutex);
    while (shared.holder) {
        shared.checked.wait_until(lock, shared.since + std::chrono::milliseconds(seam()->overdueMs) + std::chrono::milliseconds(1));
        if (std::shared_ptr<detail::IoJobLease> slot; takeOverdue(shared, slot)) {
            lock.unlock();
            slot.reset(); shared.changed.notify_all();
            lock.lock();
        }
    }
    shared.watched = false;
}
QThreadPool& watcher() { static auto* pool = [] { auto* made = new QThreadPool; made->setMaxThreadCount(1); return made; }(); return *pool; }
class ReadTurn {
public:
    // `window`: for the rows on screen, which go before a pass over a folder.
    explicit ReadTurn(bool window = false) : window_(window) {}
    ~ReadTurn() { end(); }
    // Waits for a turn unless one is running. False if stopped or late.
    bool take(const QString& path, std::stop_token stop, std::optional<Clock::time_point> deadline) {
        if (id_ && Clock::now() < until_) return !stop.stop_requested();
        end();
        auto& shared = gate();
        const QString drive = driveOf(path);
        std::unique_lock lock(shared.mutex);
        bool yield = thumbnailRefused.exchange(false);
        bool counted = false; // among the windows that go first. Not while its own drive is dead: that would hold up every other.
        const auto count = [&](bool now) { if (counted != now) { shared.windows += now ? 1 : -1; counted = now; } };
        const auto leave = qScopeGuard([&] { count(false); }); // still under the lock
        for (;;) {
            if (stop.stop_requested() || (deadline && Clock::now() >= *deadline)) return false;
            if (std::shared_ptr<detail::IoJobLease> slot; takeOverdue(shared, slot)) {
                lock.unlock();
                slot.reset(); shared.changed.notify_all();
                lock.lock();
                continue;
            }
            const bool usable = std::count(shared.hung.cbegin(), shared.hung.cend(), drive) < kHungPerDrive;
            count(window_ && usable);
            if (!yield && (window_ || !shared.windows) && !shared.holder && usable) {
                if (auto slot = detail::admitIoJob(JobPriority::Metadata, MetaKeys::kMaxReadBytes, path)) {
                    shared.lease = std::move(slot); shared.drive = drive;
                    shared.since = Clock::now(); until_ = shared.since + kTurn; shared.holder = id_ = ++shared.last;
                    if (!std::exchange(shared.watched, true)) watcher().start(watchTurns);
                    return true;
                }
            }
            // A refusal is tried again by time as well as after a turn: admissionAvailable waits for the GUI thread.
            const auto holder = shared.holder;
            shared.changed.wait_for(lock, stop, kRetry, [&] { return holder && shared.holder != holder; });
            yield = false;
        }
    }
    void end() {
        if (!id_) return;
        auto& shared = gate();
        std::shared_ptr<detail::IoJobLease> slot;
        { const std::scoped_lock lock(shared.mutex); if (shared.holder == id_) slot = std::move(shared.lease); }
        slot.reset(); // before the turn, or the next one is refused
        { const std::scoped_lock lock(shared.mutex); if (shared.holder == id_) shared.holder = 0; else shared.hung.remove(id_); }
        id_ = 0;
        shared.changed.notify_all();
    }
private:
    std::uint64_t id_{};
    bool window_{};
    Clock::time_point until_;
};

// Whether the file is still the one that was listed. Checked after the read, so a change before or during it is seen.
bool unchanged(const fs::path& path, const FileMeta& listed) {
    std::error_code error;
    const fs::directory_entry entry(path, error);
    if (error) return false;
    const auto size = entry.file_size(error);
    if (error) return false;
    const auto modified = std::int64_t(entry.last_write_time(error).time_since_epoch().count());
    if (error) return false;
    if (size == listed.size && modified == listed.modified) return true;
#ifdef Q_OS_WIN
    // A safeguard without a test, because NTFS can't show it: a folder's list may differ from the file itself, for example in a rounded or an older time on a network share, and
    // the listing came from there. Without this such a photo would be read at every listing and never be known.
    WIN32_FIND_DATAW data{};
    const HANDLE find = FindFirstFileExW(path.c_str(), FindExInfoBasic, &data, FindExSearchNameMatch, nullptr, 0);
    if (find == INVALID_HANDLE_VALUE) return false;
    FindClose(find);
    return ((std::uint64_t(data.nFileSizeHigh) << 32) | data.nFileSizeLow) == listed.size &&
        std::int64_t((std::uint64_t(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime) == listed.modified;
#else
    return false;
#endif
}

// ---- One pass per folder
struct SortRecord {
    std::uintmax_t size{};
    std::int64_t modified{}, captured{};
    std::uint32_t width{}, height{};
    bool capturedKnown{}, unread{};
};
struct FolderPass {
    std::unordered_map<fs::path::string_type, SortRecord> files; // by name; only the running pass touches it
    bool running{}, resume{};
    std::uint64_t used{};
};
struct Passes {
    std::mutex mutex;
    std::condition_variable_any changed;
    QHash<QString, std::shared_ptr<FolderPass>> folders;
    std::uint64_t clock{};
    int waiting{};
};
Passes& passes() { static auto* all = new Passes; return *all; }
// Keeps the records of the folders used last, up to the size of one largest listing in all. The newest always stays.
void trimPasses(Passes& all) {
    for (;;) {
        std::size_t total = 0;
        auto oldest = all.folders.end();
        for (auto it = all.folders.begin(); it != all.folders.end(); ++it) {
            if (it.value()->running) continue;
            total += it.value()->files.size() + 64; // an empty folder costs something too
            if (oldest == all.folders.end() || it.value()->used < oldest.value()->used) oldest = it;
        }
        if (total <= MetadataKeyCache::kMaxEntries || oldest == all.folders.end() || oldest.value()->used == all.clock) return;
        all.folders.erase(oldest);
    }
}
SortRecord recordOf(const FileMeta& listed, const MetaKeys& keys) {
    return {listed.size, listed.modified, keys.captureTime.value_or(0), keys.pixelWidth, keys.pixelHeight, keys.captureTime.has_value(), false};
}
bool fillFromPass(FolderPass& pass, bool resumed, const std::vector<fs::path>& files, std::vector<FileMeta>& meta, std::stop_token cancel) {
    const auto limits = seam();
    std::optional<QString> folder; // what only a file that is not in the record needs
    std::optional<Clock::time_point> deadline;
    const auto started = Clock::now();
    ReadTurn turn;
    int reads = 0;
    bool complete = true;
    for (std::size_t i = 0; i < files.size(); ++i) {
        if (cancel.stop_requested()) return true;
        auto& listed = meta[i];
        if (!listed.known) continue;
        const auto name = files[i].filename().native();
        const auto found = pass.files.find(name);
        const SortRecord* record = found != pass.files.end() && found->second.size == listed.size && found->second.modified == listed.modified
            && !(found->second.unread && resumed) ? &found->second : nullptr;
        if (!record) {
            if (!folder) {
                folder = fs_watch::display(files[i].parent_path());
                if (IoScheduler::instance().effectiveStorageType(*folder) != StorageDeviceType::Ssd) deadline = started + std::chrono::milliseconds(limits->slowFolderMs);
            }
            const QString path = fs_watch::display(files[i]), key = fs_watch::key(path);
            auto keys = MetadataKeyCache::instance().find(key, listed.size, listed.modified);
            if (!keys) {
                if (reads >= limits->folderFiles || (deadline && Clock::now() >= *deadline) || !turn.take(path, cancel, deadline)) {
                    if (cancel.stop_requested()) return true;
                    turn.end(); // the budget is over, and the rest only takes what is known
                    record = &(pass.files[name] = {.size = listed.size, .modified = listed.modified, .unread = true});
                } else {
                    ++reads;
                    keys = readMetaKeys(path, cancel);
                    if (cancel.stop_requested()) return true;
                    if (!unchanged(files[i], listed)) continue; // the listing that sees the change reads it again
                    MetadataKeyCache::instance().store(key, listed.size, listed.modified, *keys);
                }
            }
            if (keys) record = &(pass.files[name] = recordOf(listed, *keys));
        }
        if (record->unread) { complete = false; continue; }
        listed.capturedKnown = record->capturedKnown; listed.captured = record->captured;
        listed.dimensionsKnown = record->width > 0; listed.pixelWidth = record->width; listed.pixelHeight = record->height;
    }
    // Names that are gone. A folder's hidden photos are in one worker's list only, hence the room.
    if (pass.files.size() > 2 * files.size() + 64) {
        std::unordered_map<fs::path::string_type, SortRecord> kept;
        for (const auto& file : files) if (auto node = pass.files.extract(file.filename().native())) kept.insert(std::move(node));
        pass.files = std::move(kept);
    }
    return complete;
}
}

struct MetadataKeyCache::Private {
    struct Entry { std::uintmax_t size{}; std::int64_t modified{}; MetaKeys keys; };
    mutable QMutex mutex;
    mutable QCache<QString, Entry> entries{qsizetype(kMaxEntries)};
};
MetadataKeyCache::MetadataKeyCache() : d(new Private) {}
MetadataKeyCache& MetadataKeyCache::instance() { static MetadataKeyCache cache; return cache; }
std::optional<MetaKeys> MetadataKeyCache::find(const QString& pathKey, std::uintmax_t size, std::int64_t modified) const {
    const QMutexLocker lock(&d->mutex);
    const auto* entry = d->entries.object(pathKey);
    return entry && entry->size == size && entry->modified == modified ? std::optional(entry->keys) : std::nullopt;
}
void MetadataKeyCache::store(const QString& pathKey, std::uintmax_t size, std::int64_t modified, const MetaKeys& keys) {
    const QMutexLocker lock(&d->mutex);
    d->entries.insert(pathKey, new Private::Entry{size, modified, keys});
}
void MetadataKeyCache::invalidate(const QString& pathKey) { const QMutexLocker lock(&d->mutex); d->entries.remove(pathKey); }
void MetadataKeyCache::clear() { const QMutexLocker lock(&d->mutex); d->entries.clear(); }
std::size_t MetadataKeyCache::size() const { const QMutexLocker lock(&d->mutex); return std::size_t(d->entries.size()); }

namespace {
struct OverlayHolder { std::mutex mutex; std::shared_ptr<const RatingOverlay> overlay; std::atomic_uint32_t generation{}; };
OverlayHolder& overlayHolder() { static auto* holder = new OverlayHolder; return *holder; }
}
void setRatingOverlay(RatingOverlay overlay) {
    static std::uint32_t last = 0;
    auto next = overlay ? std::make_shared<const RatingOverlay>(std::move(overlay)) : nullptr;
    auto& holder = overlayHolder();
    const std::scoped_lock lock(holder.mutex);
    holder.overlay = std::move(next);
    holder.generation = holder.overlay ? ++last : 0;
}
bool hasRating(const MetaKeys& keys) { return keys.overlay == overlayHolder().generation; }
std::optional<MetaKeys> knownMetaKeys(const QString& key, std::uintmax_t size, std::int64_t modified) { return MetadataKeyCache::instance().find(key, size, modified); }
bool loadMetaKeys(const std::vector<MetaFile>& files, MetaPass pass, std::stop_token cancel, const std::function<void(const QString& key)>& done) {
    if (files.empty()) return true;
    const auto limits = seam();
    std::shared_ptr<const RatingOverlay> overlay;
    std::uint32_t generation = 0;
    { const std::scoped_lock lock(overlayHolder().mutex); overlay = overlayHolder().overlay; generation = overlayHolder().generation; }
    std::optional<Clock::time_point> deadline;
    const auto started = Clock::now();
    ReadTurn turn(pass == MetaPass::Window);
    auto& cache = MetadataKeyCache::instance();
    int reads = 0;
    bool complete = true;
    for (const auto& file : files) {
        if (cancel.stop_requested()) return true;
        auto keys = cache.find(file.key, file.size, file.modified);
        if (keys && keys->overlay == generation) { done(file.key); continue; }
        if (keys && keys->overlay) keys.reset(); // another overlay's rating replaced the embedded one
        if (pass == MetaPass::Folder) {
            if (!deadline && reads == 0 && IoScheduler::instance().effectiveStorageType(file.path.section('/', 0, -2)) != StorageDeviceType::Ssd)
                deadline = started + std::chrono::milliseconds(limits->slowFolderMs);
            if (reads >= limits->folderFiles || (deadline && Clock::now() >= *deadline)) { complete = false; continue; }
        }
        if (!turn.take(file.path, cancel, deadline)) {
            if (cancel.stop_requested()) return true;
            complete = false; continue;
        }
        ++reads;
        if (!keys) {
            // Another pass may have read it during the wait.
            keys = cache.find(file.key, file.size, file.modified);
            if (keys && keys->overlay && keys->overlay != generation) keys.reset();
            if (!keys) {
                keys = readMetaKeys(file.path, cancel);
                if (keys->state == MetaState::Unrequested) return true; // stopped
                const auto path = fs_watch::native(file.path);
                if (!unchanged(path, {file.modified, file.size, true})) { done(file.key); continue; }
            }
        }
        if (overlay && keys->overlay != generation) {
            if (const auto rating = (*overlay)(file.path)) { keys->rating = rating; keys->state = MetaState::Ready; }
            keys->overlay = generation;
        }
        cache.store(file.key, file.size, file.modified, *keys);
        done(file.key);
    }
    return complete;
}
MetaKeys readMetaKeys(const QString& path, std::stop_token cancel) {
    MetaKeys failed;
    failed.state = MetaState::Failed;
    if (cancel.stop_requested()) return {};
    if (const auto test = seam(); test->beforeRead) test->beforeRead(path);
    QFile file; // closed at once: a held file can't be replaced on Windows
    if (!detail::openSharedRead(file, path)) return failed;
    const qint64 size = file.size();
    const QByteArray header = file.read(MetaKeys::kMaxReadBytes);
    if (header.size() < std::min(size, MetaKeys::kMaxReadBytes)) return failed;
    file.close();
    return parseHeader(header, size, RawPreviewExtractor::isRawExtension(path), cancel);
}
bool readSortKeys(const std::vector<fs::path>& files, std::vector<FileMeta>& meta, std::stop_token cancel) {
    if (files.empty() || meta.size() != files.size()) return true;
    auto& all = passes();
    const QString folder = fs_watch::key(fs_watch::display(files.front().parent_path()));
    std::shared_ptr<FolderPass> pass;
    bool resumed = false;
    {
        std::unique_lock lock(all.mutex);
        auto& entry = all.folders[folder];
        if (!entry) entry = std::make_shared<FolderPass>();
        pass = entry;
        ++all.waiting;
        const bool mine = all.changed.wait(lock, cancel, [&] { return !pass->running; });
        --all.waiting;
        if (!mine) return true;
        pass->running = true; pass->used = ++all.clock;
        resumed = std::exchange(pass->resume, false);
    }
    const auto done = qScopeGuard([&] {
        {
            const std::scoped_lock lock(all.mutex);
            pass->running = false;
            if (resumed && cancel.stop_requested()) pass->resume = true; // whoever lists next goes on instead
            trimPasses(all);
        }
        all.changed.notify_all();
    });
    return fillFromPass(*pass, resumed, files, meta, cancel);
}
void resumeSortKeys(const QString& folder) {
    auto& all = passes();
    const std::scoped_lock lock(all.mutex);
    if (const auto found = all.folders.constFind(fs_watch::key(folder)); found != all.folders.constEnd()) found.value()->resume = true;
}
void installSortKeyReader() {
    static const auto connected = QObject::connect(&IoScheduler::instance(), &IoScheduler::admissionThrottled, [](quint64, JobPriority priority) {
        if (priority == JobPriority::Thumbnail) thumbnailRefused = true;
    });
    Q_UNUSED(connected);
    setDefaultSortKeyReader(readSortKeys);
}
void detail::setMetaReadSeam(MetaReadSeam seam) {
    auto next = std::make_shared<const MetaReadSeam>(std::move(seam));
    { const std::scoped_lock lock(seamHolder().mutex); seamHolder().seam = std::move(next); }
    const std::scoped_lock lock(gate().mutex);
    gate().checked.notify_all(); // it may sleep by the old limit
}
int detail::listingsWaiting() { const std::scoped_lock lock(passes().mutex); return passes().waiting; }
int detail::windowsWaiting() { const std::scoped_lock lock(gate().mutex); return gate().windows; }
void detail::forgetSortKeys() { const std::scoped_lock lock(passes().mutex); passes().folders.clear(); }
}
