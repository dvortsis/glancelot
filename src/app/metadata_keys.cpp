#include "metadata_keys.hpp"
#include "fs_revision.hpp"
#include "io_job_lease.hpp"
#include "metadata_payload.hpp"
#include "metadata_raw_date.hpp"
#include "shared_file_read.hpp"
#include "../core/link_policy.hpp"
#include "../core/system_path.hpp"
#include "glancelot/raw_preview.hpp"
#include <QCache>
#include <QCoreApplication>
#include <QEvent>
#include <QHash>
#include <QMutex>
#include <QScopeGuard>
#include <QThreadPool>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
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
    bool unsearched{};                       // nobody looks for a rating in this format
    bool searched{}, hidden{};               // for a rating: everything was gone through to the end; but something there couldn't be read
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
// The digits behind the decimal point of a second, in milliseconds: "25" is 250.
int fraction(const Bytes& text) {
    int milliseconds = 0, scale = 100;
    for (qint64 at = 0; at < std::min<qint64>(3, text.size) && digits(text, at, 1) >= 0; ++at, scale /= 10) milliseconds += digits(text, at, 1) * scale;
    return milliseconds;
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
    // With another prefix, a value that is no whole number, or as UTF-16
    found.hidden = found.hidden || (!found.xmpRating && (text.contains("Rating") || text.contains(QByteArrayView("R\0a\0t", 5))));
}
// One EXIF or TIFF block. `whole` is false if the read limit cut it, and then what is out of reach is unknown, not damaged.
// `picture`: the block is the file itself, so its size tags are the picture's. Inside another format they are often out of date.
void readTiff(Bytes tiff, bool whole, bool picture, Found& found) {
    if (tiff.startsWith("II*\0", 4)) tiff.little = true;
    else if (!tiff.startsWith("MM\0*", 4)) { found.hidden = true; return; }
    bool inExif = false;              // the ratings are in the main directory
    const auto outOfReach = [&] { found.damaged = found.damaged || whole; found.hidden = found.hidden || !inExif; };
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
    for (const bool second : {false, true}) {
        inExif = second;
        const qint64 directory = inExif ? exif : main;
        if (inExif && directory == 0) break;
        if (inExif && directory == main) { found.damaged = true; break; }
        if (!tiff.has(directory, 2)) { outOfReach(); break; }
        found.hidden = found.hidden || (!inExif && tiff.u16(directory) > kMaxEntries);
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
                else if (tag == 0x02BC) { if (!std::exchange(xmpRead, true)) readXmp(value(entry, 1), found); else found.hidden = true; }
                else if (tag == 0x4746 && tiff.u16(entry + 2) == 3) { found.exifRating = ratingFrom(std::int16_t(tiff.u16(entry + 8))); found.hidden = found.hidden || !found.exifRating; }
                else if (tag == 0x4746 || (tag == 0x4749 && !found.exifRating)) found.hidden = true; // of another type, or only as a percentage
                else if (tag == 0x8769) exif = tiff.u32(entry + 8);
            } else {
                if (tag == 0x9003) captured = wallClock(value(entry, 1));
                else if (tag == 0x9011) found.keys.captureOffsetMinutes = offsetMinutes(value(entry, 1));
                else if (tag == 0x9291) subsecond = fraction(value(entry, 1));
                else if (tag == 0xA002) found.exifWidth = number(entry);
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
        else if (marker == 0xE1) found.hidden = true; // such as the rest of a long XMP packet
        else if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC && payload.has(0, 5)) {
            found.height = payload.number(1, 2, false); found.width = payload.number(3, 2, false);
            found.searched = true;
            return; // metadata comes before the frame
        }
        at += 2 + length;
    }
    if (file.size == fileSize) { found.damaged = true; return; } // the file ends inside its header
    // The frame is past the read limit, behind large metadata. The camera's own numbers describe the same stored picture.
    found.hidden = true;
    found.width = found.exifWidth; found.height = found.exifHeight;
}
void readPng(const Bytes& file, qint64 fileSize, Found& found) {
    bool pixels = false;
    for (qint64 at = 8; file.has(at, 8);) {
        const qint64 length = file.number(at, 4, false);
        const Bytes type = file.part(at + 4, 4);
        at += 8;
        const bool whole = file.has(at, length), metadata = type.startsWith("IHDR", 4) || type.startsWith("eXIf", 4);
        if (metadata && length > fileSize - at) { found.damaged = true; return; }
        const Bytes payload = file.part(at, whole ? length : file.size - at);
        pixels = pixels || type.startsWith("IDAT", 4);
        found.hidden = found.hidden || (!whole && type.part(1, 3).startsWith("TXt", 3)); // it may be the XMP packet
        if (type.startsWith("IHDR", 4)) { found.width = payload.number(0, 4, false); found.height = payload.number(4, 4, false); }
        else if (type.startsWith("eXIf", 4)) readTiff(payload, whole, false, found);
        else if (type.startsWith("iTXt", 4) && payload.startsWith("XML:com.adobe.xmp\0\0", 19)) readXmp(payload, found); // uncompressed
        else if (payload.startsWith("XML:com.adobe.xmp", 17) || payload.startsWith("Raw profile type ", 17)) found.hidden = true; // ImageMagick's text
        else if (type.startsWith("IEND", 4)) { found.searched = true; return; }
        at += length + 4;
    }
    found.hidden = found.hidden || !pixels; // the metadata goes on. What may come behind the pixels, nothing points to
}
void readWebp(const Bytes& file, qint64 fileSize, Found& found) {
    bool all = file.size == fileSize;
    int announced = 0; // EXIF 8, XMP 4: the header says that they come, and they haven't yet
    for (qint64 at = 12; file.has(at, 8);) {
        const Bytes type = file.part(at, 4);
        const qint64 length = file.number(at + 4, 4, true);
        at += 8;
        const bool whole = file.has(at, length);
        all = all && whole;
        if (type.startsWith("EXIF", 4) && length > fileSize - at) { found.damaged = true; return; }
        const Bytes payload = file.part(at, whole ? length : file.size - at);
        if (type.startsWith("VP8X", 4) && payload.has(0, 10)) {
            found.width = payload.number(4, 3, true) + 1; found.height = payload.number(7, 3, true) + 1;
            announced = payload.data[0] & 12;
        }
        else if (type.startsWith("VP8 ", 4) && payload.has(0, 10) && !found.width) { found.width = payload.number(6, 2, true) & 0x3FFF; found.height = payload.number(8, 2, true) & 0x3FFF; }
        else if (type.startsWith("VP8L", 4) && payload.has(0, 5) && !found.width) {
            const quint32 bits = payload.number(1, 4, true);
            found.width = (bits & 0x3FFF) + 1; found.height = ((bits >> 14) & 0x3FFF) + 1;
        } else if (type.startsWith("EXIF", 4)) {
            readTiff(payload.startsWith("Exif\0\0", 6) ? payload.part(6, payload.size - 6) : payload, whole, false, found);
            announced &= ~8;
        } else if (type.startsWith("XMP ", 4)) {
            readXmp(payload, found);
            if (whole) announced &= ~4;
        }
        at += length + length % 2;
    }
    found.searched = all;
    found.hidden = found.hidden || (!all && announced);
}
// Only the date: the JPEG beside a RAW photo has a size of its own, which isn't the photo's.
void readRawDate(const detail::RawDate& date, Found& found) {
    found.unsearched = true;
    const auto bytes = [](const QByteArray& text) { return Bytes{reinterpret_cast<const uchar*>(text.constData()), text.size()}; };
    found.damaged = date.damaged;
    const auto captured = wallClock(bytes(date.text));
    if (!captured) return;
    found.keys.captureTime = *captured + fraction(bytes(date.subsecond));
    found.keys.captureOffsetMinutes = offsetMinutes(bytes(date.offset));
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
        found.searched = true;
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
    } else if (const auto date = detail::rawDate(header, fileSize)) readRawDate(*date, found); // CR3, RAF, ORF, RW2
    else { found.recognised = false; found.unsearched = true; }

    MetaKeys keys;
    if (found.stopped) return keys;
    if (found.damaged) { keys.state = MetaState::Failed; keys.ownStars = OwnStars::Unreadable; return keys; }
    keys = found.keys;
    // Larger values are no picture's size, and the roles are ints.
    if (found.width >= 1 && found.height >= 1 && found.width <= 1000000 && found.height <= 1000000) {
        const bool turned = found.orientation >= 5 && found.orientation <= 8;
        keys.pixelWidth = turned ? found.height : found.width;
        keys.pixelHeight = turned ? found.width : found.height;
    }
    keys.rating = keys.ownRating = found.xmpRating ? found.xmpRating : found.exifRating;
    keys.ratingKnown = found.xmpRating || (found.searched && !found.hidden);
    // XMP that rejects the photo says nothing about its stars. EXIF may still have them, or a rating that can't be read.
    const bool stars = keys.rating.value_or(0) > 0 || (found.xmpRating.value_or(0) < 0 && found.exifRating.value_or(0) > 0);
    keys.ownStars = stars ? OwnStars::Some : found.hidden && found.xmpRating.value_or(-1) < 0 ? OwnStars::Unreadable
        : found.unsearched ? OwnStars::NotSearched : OwnStars::None;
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
// Who goes first: the rows on screen, then a folder that somebody waits for, then what runs in the background. That also stays
// out of the way of a photo that is being opened.
enum class Rank : std::size_t { Window, Order, Background };
struct Gate {
    std::mutex mutex;
    std::condition_variable_any changed, checked;
    std::uint64_t holder{}, last{}; // holder 0: free
    Clock::time_point since;
    std::shared_ptr<detail::IoJobLease> lease; // the holder's slot
    QString drive;                             // and where it reads
    QHash<std::uint64_t, QString> hung;        // the reads whose turn was taken away, by drive
    bool watched{};
    std::array<int, 3> waiting{};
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
    ~ReadTurn() { end(); }
    // Waits for a turn unless one is running. False as soon as `wanted` is, which is asked every few milliseconds.
    bool take(const QString& path, Rank rank, const std::function<bool()>& wanted) {
        const auto photoOpening = [&] { return rank == Rank::Background && IoScheduler::instance().activeForegroundJobs() > 0; };
        if (id_ && Clock::now() < until_ && !photoOpening()) return wanted();
        end();
        auto& shared = gate();
        const QString drive = driveOf(path);
        std::unique_lock lock(shared.mutex);
        bool yield = thumbnailRefused.exchange(false);
        bool counted = false; // among those who go before the lower ranks. Not while its own drive is dead: that would hold up every other.
        const auto count = [&](bool now) { if (counted != now) { shared.waiting[std::size_t(rank)] += now ? 1 : -1; counted = now; } };
        const auto leave = qScopeGuard([&] { count(false); }); // still under the lock
        for (;;) {
            if (!wanted()) return false;
            bool first = !yield && !photoOpening();
            for (std::size_t other = 0; other < std::size_t(rank); ++other) first = first && !shared.waiting[other];
            if (std::shared_ptr<detail::IoJobLease> slot; takeOverdue(shared, slot)) {
                lock.unlock();
                slot.reset(); shared.changed.notify_all();
                lock.lock();
                continue;
            }
            const bool usable = std::count(shared.hung.cbegin(), shared.hung.cend(), drive) < kHungPerDrive;
            count(usable);
            if (first && !shared.holder && usable) {
                if (auto slot = detail::admitIoJob(JobPriority::Metadata, MetaKeys::kMaxReadBytes, path)) {
                    shared.lease = std::move(slot); shared.drive = drive;
                    shared.since = Clock::now(); until_ = shared.since + kTurn; shared.holder = id_ = ++shared.last;
                    if (!std::exchange(shared.watched, true)) watcher().start(watchTurns);
                    return true;
                }
            }
            // A refusal is tried again by time as well as after a turn: admissionAvailable waits for the GUI thread.
            const auto holder = shared.holder;
            shared.changed.wait_for(lock, kRetry, [&] { return holder && shared.holder != holder; });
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
    Clock::time_point until_;
};

// Whether the file is still the one that was listed. Checked after the read, so a change before or during it is seen.
bool unchanged(const fs::path& path, const FileMeta& listed) {
    std::error_code error;
    const fs::directory_entry entry(detail::systemPath(path), error);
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
    const HANDLE find = FindFirstFileExW(detail::systemPath(path).c_str(), FindExInfoBasic, &data, FindExSearchNameMatch, nullptr, 0);
    if (find == INVALID_HANDLE_VALUE) return false;
    FindClose(find);
    return ((std::uint64_t(data.nFileSizeHigh) << 32) | data.nFileSizeLow) == listed.size &&
        std::int64_t((std::uint64_t(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime) == listed.modified;
#else
    return false;
#endif
}

// Asked just before a file is opened: a sync program may have taken its content away since it was listed.
bool remoteNow([[maybe_unused]] const QString& path) {
#ifdef Q_OS_WIN
    const auto attributes = GetFileAttributesW(detail::systemPath(fs_watch::native(path)).c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && detail::contentIsRemote(attributes);
#else
    return false;
#endif
}

// ---- One reader per folder
struct SortRecord {
    std::uintmax_t size{};
    std::int64_t modified{}, captured{};
    std::uint32_t width{}, height{};
    bool capturedKnown{}, unread{};
    // Not read because the content isn't here. `late`: that was seen only when it was about to be read, and no listing has said so
    // yet. Once one has, a listing that finds the content here has it read.
    bool remote{}, late{};
    bool of(const FileMeta& listed) const { return size == listed.size && modified == listed.modified && (!remote || late || listed.remote); }
};
// One photo of a folder: what every listing sees, and what has been read since and shows with the rest.
struct SortEntry {
    SortRecord shown, next;
    FileMeta wanted;
    bool shows{};
    enum State : std::uint8_t { Settled, Queued, Read } state{Settled};
};
bool sameFile(const FileMeta& a, const FileMeta& b) { return a.size == b.size && a.modified == b.modified; }
SortRecord recordOf(const FileMeta& listed, const MetaKeys& keys) {
    return {listed.size, listed.modified, keys.captureTime.value_or(0), keys.pixelWidth, keys.pixelHeight, keys.captureTime.has_value(), false};
}
SortRecord remoteRecord(const FileMeta& listed) {
    SortRecord record{.size = listed.size, .modified = listed.modified};
    record.remote = true; record.late = !listed.remote;
    return record;
}
}
struct FolderPass {
    // Held while a whole folder is gone through, which takes a tenth of a second and more for 100,000 photos. So the GUI thread
    // never takes it: it uses what doesn't need it, below.
    std::mutex mutex;
    QString key, folder;          // never change
    std::unordered_map<fs::path::string_type, SortEntry> files; // by name
    std::deque<fs::path::string_type> queue;
    bool reading{};               // the reader runs
    int reads{};
    std::optional<Clock::time_point> started, deadline; // of the first order
    std::uint64_t orders{};       // how often everything that was read showed
    // Changed under the lock, and read anywhere:
    std::atomic_size_t queued{}, read{}; // entries in these states; a file being read is still queued
    std::atomic_bool shows{};     // the first order is out
    std::atomic_int waiting{}, landing{};
    // From the GUI thread, without the lock:
    std::atomic_int leases{};
    std::atomic_bool left{};      // the last lease ended before everything showed; catchUp() does the rest
    std::atomic_bool again{};     // everything is to be read again, from the next listing on
    std::atomic_bool hurry{};     // a landing's wait is to end
    std::uint64_t used{};         // guarded by Passes

    // Whoever waits notes rings() before looking at the state, and then can't miss a change. This lock is never held for long.
    std::uint64_t rings() { const std::scoped_lock lock(bell); return rung; }
    void ring() { { const std::scoped_lock lock(bell); ++rung; } changed.notify_all(); }
    void waitForRing(std::uint64_t seen, Clock::time_point until, std::stop_token cancel) {
        std::unique_lock lock(bell);
        changed.wait_until(lock, cancel, until, [&] { return rung != seen; });
    }
    // Everything below is under the lock.
    void catchUp() { if (left.exchange(false) && shows && (queued || read)) hide(); }
    void show(SortEntry& entry) {
        if (entry.state == SortEntry::Read) { entry.shown = entry.next; entry.state = SortEntry::Settled; --read; }
        else if (entry.state == SortEntry::Queued && !(entry.shows && entry.shown.of(entry.wanted))) {
            if (!entry.shows) entry.shown = {}; // a photo that was edited keeps its place until it has been read again
            entry.shown.size = entry.wanted.size; entry.shown.modified = entry.wanted.modified; entry.shown.unread = true;
            entry.shown.remote = entry.shown.late = false;
        }
        entry.shows = true;
    }
    void showAll() {
        for (auto& [name, entry] : files) show(entry);
        shows = true; started.reset(); deadline.reset(); ++orders;
        ring();
    }
    // Nobody shows the folder any more. The next one to do so gets a first order again, made of all that is known by then.
    void hide() {
        for (auto& [name, entry] : files) {
            if (entry.state == SortEntry::Settled) { entry.next = entry.shown; entry.state = SortEntry::Read; ++read; }
            entry.shows = false;
        }
        shows = false;
    }
    void readAgain() {
        if (shows && !leases) hide(); // nothing would bring a new order in
        for (auto& [name, entry] : files) {
            if (entry.state == SortEntry::Queued) continue;
            if (entry.state == SortEntry::Read) --read;
            entry.state = SortEntry::Settled;
            // An order that shows stays, and is replaced when all are in. Else the listing starts anew.
            if (shows && entry.shows && !entry.shown.remote) { entry.state = SortEntry::Queued; ++queued; queue.push_back(name); }
        }
        ++orders; ring(); // whoever waits looks at its files once more
    }
    // What is to be read, in the order of `names`: `first`, then the others, then what only another listing has seen.
    void sortQueue(const std::vector<fs::path::string_type>& first, const std::vector<fs::path::string_type>& names) {
        if (queue.empty()) return;
        std::deque<fs::path::string_type> sorted;
        std::unordered_set<const SortEntry*> placed;
        const auto place = [&](const fs::path::string_type& name) {
            const auto found = files.find(name);
            if (found != files.end() && found->second.state == SortEntry::Queued && placed.insert(&found->second).second) sorted.push_back(name);
        };
        for (const auto& name : first) place(name);
        for (const auto& name : names) place(name);
        for (const auto& name : queue) place(name);
        queue = std::move(sorted);
    }
private:
    std::mutex bell;
    std::condition_variable_any changed;
    std::uint64_t rung{};
};
namespace {
struct Passes {
    std::mutex mutex; // never held for long, and never together with a pass's own
    QHash<QString, std::shared_ptr<FolderPass>> folders;
    std::uint64_t clock{};
};
Passes& passes() { static auto* all = new Passes; return *all; }
std::atomic_int landings{};
std::atomic_bool closing{};
// Never destroyed: a reader stuck in the system can outlive static objects.
QThreadPool& readers() { static auto* pool = [] { auto* made = new QThreadPool; made->setMaxThreadCount(8); return made; }(); return *pool; }
// Keeps the records of the folders used last, up to the size of one largest listing in all. One in use always stays.
// Returns what goes, for discard().
std::vector<std::shared_ptr<FolderPass>> trimPasses(Passes& all) {
    std::vector<std::shared_ptr<FolderPass>> dropped;
    for (;;) {
        std::size_t total = 0;
        auto oldest = all.folders.end();
        for (auto it = all.folders.begin(); it != all.folders.end(); ++it) {
            if (it.value().use_count() > 1) continue;
            total += it.value()->files.size() + 64; // an empty folder costs something too
            if (oldest == all.folders.end() || it.value()->used < oldest.value()->used) oldest = it;
        }
        if (total <= MetadataKeyCache::kMaxEntries || oldest == all.folders.end() || oldest.value()->used == all.clock) return dropped;
        dropped.push_back(std::move(oldest.value()));
        all.folders.erase(oldest);
    }
}
// Frees a large record on a worker: that takes longer than a frame.
template <class Record> void discard(Record record) { readers().start([record = std::move(record)]() mutable { record = {}; }); }
std::shared_ptr<FolderPass> passOf(const QString& folder, const QString& key) {
    auto& all = passes();
    std::vector<std::shared_ptr<FolderPass>> dropped;
    std::shared_ptr<FolderPass> pass;
    {
        const std::scoped_lock lock(all.mutex);
        dropped = trimPasses(all);
        auto& kept = all.folders[key];
        if (!kept) { kept = std::make_shared<FolderPass>(); kept->folder = folder; kept->key = key; }
        kept->used = ++all.clock;
        pass = kept;
    }
    if (!dropped.empty()) discard(std::move(dropped));
    return pass;
}
}
struct SortKeyLeases { // GUI thread
    static std::vector<SortKeyLease*>& all() { static auto* held = new std::vector<SortKeyLease*>; return *held; }
    static void complete(const QString& folder) {
        for (auto* lease : std::vector(all())) // a call may end another lease
            if (std::find(all().begin(), all().end(), lease) != all().end() && lease->folder_ == folder) lease->complete_();
    }
};
namespace {
// The background part is through, and everything it read shows at once. Under the pass's lock.
void finishOrder(FolderPass& pass) {
    pass.catchUp();
    if (!pass.shows || !pass.leases || pass.waiting || pass.queued || !pass.read) return;
    pass.showAll();
    QMetaObject::invokeMethod(&IoScheduler::instance(), [key = pass.key] { SortKeyLeases::complete(key); }, Qt::QueuedConnection);
}
void readFolder(const std::shared_ptr<FolderPass>& pass) {
    ReadTurn turn;
    auto& cache = MetadataKeyCache::instance();
    std::unique_lock lock(pass->mutex);
    // Whether somebody waits for more, and whether the rest may go on behind everything else.
    const auto waited = [&] { return !closing && pass->waiting > 0 && (pass->shows || pass->reads < seam()->folderFiles); };
    const auto background = [&] { return !closing && pass->waiting == 0 && pass->leases > 0 && pass->shows; };
    for (pass->catchUp(); !pass->queue.empty() && (waited() || background()); pass->catchUp()) {
        const auto name = std::move(pass->queue.front());
        pass->queue.pop_front();
        auto found = pass->files.find(name);
        if (found == pass->files.end() || found->second.state != SortEntry::Queued) continue;
        const bool order = waited();
        const FileMeta wanted = found->second.wanted;
        const QString path = pass->folder + (pass->folder.endsWith('/') ? "" : "/") + fs_watch::display(fs::path(name)), key = fs_watch::key(path);
        lock.unlock();
        const std::uint64_t since = cache.stamp();
        auto keys = cache.find(key, wanted.size, wanted.modified);
        bool taken = true, read = false, remote = false;
        if (keys) turn.end(); // no slot is held for what is known. Never under the pass's lock: a turn's wait takes both.
        if (!keys) {
            taken = turn.take(path, order ? Rank::Order : Rank::Background, [&] { const std::scoped_lock again(pass->mutex); return order ? waited() : background(); });
            if (taken) keys = cache.find(key, wanted.size, wanted.modified); // another reader may have been here meanwhile
            if (taken && !keys && (remote = remoteNow(path))) {
                keys = cache.find(key, wanted.size, wanted.modified, true);
                if (keys) { cache.store(key, wanted.size, wanted.modified, *keys, since); remote = false; } else keys = MetaKeys{};
            }
            else if (taken && !keys) {
                keys = readMetaKeys(path, {});
                read = true;
                if (unchanged(fs_watch::native(path), wanted)) cache.store(key, wanted.size, wanted.modified, *keys);
                else keys = MetaKeys{}; // the listing that sees the change has it read again
            }
        }
        lock.lock();
        pass->reads += read;
        found = pass->files.find(name);
        if (found != pass->files.end() && found->second.state == SortEntry::Queued) {
            auto& entry = found->second;
            if (taken && sameFile(entry.wanted, wanted)) { entry.next = remote ? remoteRecord(wanted) : recordOf(wanted, *keys); entry.state = SortEntry::Read; --pass->queued; ++pass->read; }
            else pass->queue.push_front(name); // for later, or changed once more
        }
        pass->ring();
        if (pass->queue.empty() || !(waited() || background())) { lock.unlock(); turn.end(); lock.lock(); } // publishing takes a while
    }
    finishOrder(*pass);
    pass->reading = false;
}
// Under the pass's lock.
void startReader(const std::shared_ptr<FolderPass>& pass) {
    if (pass->reading || pass->queue.empty()) return;
    pass->reading = true;
    readers().start([pass] { readFolder(pass); });
}
struct Caller { bool navigation{}; QString stepIn; };
thread_local Caller caller;
// The order that shows, without waiting or reading, for a step inside the folder. A file that has just come has no place yet
// unless its keys are known; the refresh that follows every change gives it one.
bool fillFromShown(const FolderPass& pass, const std::vector<fs::path>& files, const std::vector<fs::path::string_type>& names, std::vector<FileMeta>& meta) {
    bool complete = true;
    for (std::size_t i = 0; i < files.size(); ++i) {
        auto& listed = meta[i];
        if (!listed.known) continue;
        const auto found = pass.files.find(names[i]);
        SortRecord record;
        if (found != pass.files.end() && found->second.shows) record = found->second.shown;
        else if (const auto keys = MetadataKeyCache::instance().find(fs_watch::key(fs_watch::display(files[i])), listed.size, listed.modified)) record = recordOf(listed, *keys);
        complete = complete && !record.unread;
        listed.capturedKnown = record.capturedKnown; listed.captured = record.captured;
        listed.dimensionsKnown = record.width > 0; listed.pixelWidth = record.width; listed.pixelHeight = record.height;
    }
    return complete;
}
class EndsWaits : public QObject {
public:
    using QObject::QObject;
    // A shortcut that matches is seen as ShortcutOverride only.
    bool eventFilter(QObject*, QEvent* event) override {
        if (event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride) endSortKeyWait();
        return false;
    }
};
}

struct MetadataKeyCache::Private {
    struct Entry { std::uintmax_t size{}; std::int64_t modified{}; MetaKeys keys; std::uint64_t stored{}; };
    mutable QMutex mutex;
    std::uint64_t clock{};
    QHash<QString, std::uint64_t> forgotten; // folders, and up to when
    QHash<QString, std::uint64_t> invalidated; // photos, and when. Only for what is being read at that moment, so it needs no history
    std::uint64_t oldest{};                  // what was read before this counts as invalidated, for whatever photo
    using Entries = QCache<QString, Entry>;
    std::shared_ptr<Entries> entries = std::make_shared<Entries>(qsizetype(kMaxEntries));
};
MetadataKeyCache::MetadataKeyCache() : d(new Private) {}
MetadataKeyCache& MetadataKeyCache::instance() { static MetadataKeyCache cache; return cache; }
std::optional<MetaKeys> MetadataKeyCache::find(const QString& pathKey, std::uintmax_t size, std::int64_t modified, bool remote) const {
    const QMutexLocker lock(&d->mutex);
    const auto* entry = d->entries->object(pathKey);
    if (!entry || entry->size != size || entry->modified != modified) return std::nullopt;
    if (!remote && !d->forgotten.isEmpty() && entry->stored <= d->forgotten.value(pathKey.left(pathKey.lastIndexOf('/')))) return std::nullopt;
    return entry->keys;
}
void MetadataKeyCache::store(const QString& pathKey, std::uintmax_t size, std::int64_t modified, const MetaKeys& keys) {
    const QMutexLocker lock(&d->mutex);
    d->entries->insert(pathKey, new Private::Entry{size, modified, keys, ++d->clock});
}
std::uint64_t MetadataKeyCache::stamp() const { const QMutexLocker lock(&d->mutex); return d->clock; }
bool MetadataKeyCache::store(const QString& pathKey, std::uintmax_t size, std::int64_t modified, const MetaKeys& keys, std::uint64_t readSince) {
    const QMutexLocker lock(&d->mutex);
    if (readSince < d->oldest || readSince < d->invalidated.value(pathKey)) return false;
    d->entries->insert(pathKey, new Private::Entry{size, modified, keys, ++d->clock});
    return true;
}
void MetadataKeyCache::forgetFolder(const QString& folderKey) {
    const QMutexLocker lock(&d->mutex);
    if (d->forgotten.size() >= 64) { // rare, and only costs reading again
        discard(std::exchange(d->entries, std::make_shared<Private::Entries>(qsizetype(kMaxEntries))));
        d->forgotten.clear();
    }
    d->forgotten.insert(folderKey.endsWith('/') ? folderKey.chopped(1) : folderKey, d->clock);
}
void MetadataKeyCache::invalidate(const QString& pathKey) {
    const QMutexLocker lock(&d->mutex);
    d->entries->remove(pathKey);
    if (d->invalidated.size() >= 4096) { d->invalidated.clear(); d->oldest = ++d->clock; } // only costs reading again
    d->invalidated.insert(pathKey, ++d->clock);
}
void MetadataKeyCache::clear() {
    const QMutexLocker lock(&d->mutex);
    d->entries->clear();
    d->forgotten.clear();
    d->invalidated.clear();
    d->oldest = ++d->clock;
}
std::size_t MetadataKeyCache::size() const { const QMutexLocker lock(&d->mutex); return std::size_t(d->entries->size()); }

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
std::optional<MetaKeys> knownMetaKeys(const QString& key, std::uintmax_t size, std::int64_t modified, bool remote) { return MetadataKeyCache::instance().find(key, size, modified, remote); }
bool loadMetaKeys(const std::vector<MetaFile>& files, MetaPass pass, std::stop_token cancel, const std::function<void(const QString& key)>& done) {
    if (files.empty()) return true;
    std::shared_ptr<const RatingOverlay> overlay;
    std::uint32_t generation = 0;
    { const std::scoped_lock lock(overlayHolder().mutex); overlay = overlayHolder().overlay; generation = overlayHolder().generation; }
    ReadTurn turn;
    auto& cache = MetadataKeyCache::instance();
    std::unordered_set<const MetaFile*> remote;
    for (const auto& file : files) {
        if (cancel.stop_requested()) return true;
        std::uint64_t since = cache.stamp();
        auto keys = cache.find(file.key, file.size, file.modified);
        if (keys && keys->overlay == generation) { done(file.key); continue; }
        if (keys && keys->overlay) keys.reset(); // another overlay's rating replaced the embedded one
        if (!turn.take(file.path, pass == MetaPass::Window ? Rank::Window : Rank::Background, [&] { return !cancel.stop_requested(); })) return true;
        if (!keys) {
            // Another pass may have read it during the wait.
            keys = cache.find(file.key, file.size, file.modified);
            if (keys && keys->overlay == generation) { done(file.key); continue; } // stored again, it could be older than an invalidation
            if (keys && keys->overlay) keys.reset();
            if (!keys && remoteNow(file.path)) {
                if (const auto kept = cache.find(file.key, file.size, file.modified, true)) cache.store(file.key, file.size, file.modified, *kept, since);
                remote.insert(&file); done(file.key); continue;
            }
            if (!keys) {
                keys = readMetaKeys(file.path, cancel);
                if (keys->state == MetaState::Unrequested) return true; // stopped
                const auto path = fs_watch::native(file.path);
                if (!unchanged(path, {file.modified, file.size, true})) { done(file.key); continue; }
            }
        }
        // A sidecar can be written between the overlay's answer and the store, and the answer is old then. It is asked again, and what
        // comes in between again and again leaves the photo unknown.
        const MetaKeys inside = *keys;
        for (int attempt = 0; attempt < 5; ++attempt) {
            if (attempt > 0 && cancel.stop_requested()) return true;
            since = cache.stamp();
            keys = inside;
            if (overlay && keys->overlay != generation) {
                // A number that is no rating counts as none, as it does inside a photo.
                const auto asked = (*overlay)(file.path);
                if (const auto rating = asked ? ratingFrom(*asked) : std::nullopt) { keys->rating = rating; keys->state = MetaState::Ready; }
                keys->overlay = generation;
            }
            if (cache.store(file.key, file.size, file.modified, *keys, since)) break;
        }
        done(file.key);
    }
    return pass == MetaPass::Window || std::all_of(files.begin(), files.end(), [&](const MetaFile& file) {
        const auto keys = cache.find(file.key, file.size, file.modified);
        return remote.contains(&file) || (keys && keys->state != MetaState::Failed);
    });
}
MetaKeys readMetaKeys(const QString& path, std::stop_token cancel) {
    MetaKeys failed;
    failed.state = MetaState::Failed;
    failed.ownStars = OwnStars::Unreadable;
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
    const QString folder = fs_watch::display(files.front().parent_path()), folderKey = fs_watch::key(folder);
    const auto pass = passOf(folder, folderKey);
    std::vector<fs::path::string_type> names(files.size());
    for (std::size_t i = 0; i < files.size(); ++i) if (meta[i].known) names[i] = files[i].filename().native();
    std::unique_lock lock(pass->mutex);
    pass->catchUp();
    if (pass->shows && caller.navigation && caller.stepIn == folderKey) return fillFromShown(*pass, files, names, meta);

    // However this ends, the rest is read if somebody holds a lease, and an order that is whole by now is published.
    const auto goOn = qScopeGuard([&] { startReader(pass); finishOrder(*pass); });
    bool again = pass->again.exchange(false);
    if (again) pass->readAgain();
    const auto lookUp = [&](std::size_t i) { return MetadataKeyCache::instance().find(fs_watch::key(fs_watch::display(files[i])), meta[i].size, meta[i].modified, meta[i].remote); };
    // What is known of the photos that don't show yet is looked up without the lock, because the path keys take time.
    std::vector<std::size_t> unseen;
    for (std::size_t i = 0; i < files.size(); ++i) {
        if (!meta[i].known) continue;
        const auto found = pass->files.find(names[i]);
        if (found == pass->files.end() || !found->second.shows || !found->second.shown.of(meta[i])) unseen.push_back(i);
    }
    std::vector<std::optional<std::optional<MetaKeys>>> looked(files.size());
    lock.unlock();
    for (const auto i : unseen) { if (cancel.stop_requested()) break; looked[i] = lookUp(i); }
    lock.lock();
    pass->catchUp();
    const auto patience = Clock::now() + std::chrono::milliseconds(kNewFileKeyMs);
    const auto limits = seam();
    std::vector<SortEntry*> entries(files.size()); // erased only while nobody waits
    std::vector<SortEntry*> mine;                  // those that don't show yet as they were listed
    for (bool settled = false; !settled;) {
        if (cancel.stop_requested()) return true;
        const bool first = !pass->shows;
        std::vector<fs::path::string_type> added;
        mine.clear();
        for (std::size_t i = 0; i < files.size(); ++i) {
            if (!meta[i].known) continue;
            FileMeta listed{meta[i].modified, meta[i].size, true};
            listed.remote = meta[i].remote;
            const auto& name = names[i];
            auto& entry = pass->files[name];
            entries[i] = &entry;
            if (listed.remote) entry.shown.late = entry.next.late = false;
            if (entry.shows && entry.shown.of(listed)) continue;
            if (!sameFile(entry.wanted, listed) || entry.state == SortEntry::Settled || (entry.state == SortEntry::Read && !entry.next.of(listed))) {
                entry.wanted = listed;
                if (entry.state == SortEntry::Read) { entry.state = SortEntry::Settled; --pass->read; }
                if (const auto keys = looked[i] ? *looked[i] : lookUp(i)) {
                    if (entry.state == SortEntry::Queued) --pass->queued;
                    entry.next = recordOf(listed, *keys); entry.state = SortEntry::Read; ++pass->read;
                } else if (listed.remote) {
                    if (entry.state == SortEntry::Queued) --pass->queued;
                    entry.next = remoteRecord(listed); entry.state = SortEntry::Read; ++pass->read;
                } else if (entry.state != SortEntry::Queued) { entry.state = SortEntry::Queued; ++pass->queued; added.push_back(name); }
            }
            mine.push_back(&entry);
        }
        // What joins a folder that shows goes before the rest of the folder.
        pass->queue.insert(first ? pass->queue.end() : pass->queue.begin(), added.begin(), added.end());
        // The photos that a first order gets to know are the first by name, whatever has queued them.
        if (first ? !pass->deadline : again) pass->sortQueue(first ? std::vector<fs::path::string_type>{} : added, names);
        again = false; looked.assign(files.size(), std::nullopt); // both are true once
        const auto open = [&] { return first ? pass->queued > 0 : std::any_of(mine.begin(), mine.end(), [](const SortEntry* entry) { return entry->state == SortEntry::Queued; }); };
        if (open()) {
            if (first && !pass->deadline) { pass->started = Clock::now(); pass->deadline = *pass->started + std::chrono::milliseconds(limits->folderMs); pass->reads = 0; pass->hurry = false; }
            const auto end = [&] {
                if (!first || !pass->deadline) return first ? Clock::now() : patience;
                // A folder that is read in a moment is not cut short by a held key.
                return pass->hurry ? std::min(*pass->deadline, *pass->started + std::chrono::milliseconds(limits->graceMs)) : *pass->deadline;
            };
            const auto orders = pass->orders;
            ++pass->waiting;
            if (caller.navigation) { ++pass->landing; ++landings; }
            startReader(pass);
            const auto over = [&] { return pass->orders != orders || !open() || Clock::now() >= end() || (first && pass->reads >= limits->folderFiles); };
            for (;;) {
                const auto rings = pass->rings();
                if (over() || cancel.stop_requested()) break;
                const auto until = end();
                lock.unlock();
                pass->waitForRing(rings, until, cancel);
                lock.lock();
            }
            --pass->waiting;
            if (caller.navigation) { --pass->landing; --landings; }
            if (cancel.stop_requested()) {
                if (!pass->waiting && !pass->shows) { pass->started.reset(); pass->deadline.reset(); }
                return true;
            }
            if (pass->orders != orders) continue; // another listing's wait ended first
        }
        if (first) pass->showAll(); else for (auto* entry : mine) pass->show(*entry);
        settled = true;
    }
    bool complete = true;
    for (std::size_t i = 0; i < files.size(); ++i) {
        if (!entries[i]) continue;
        const auto& record = entries[i]->shown;
        auto& listed = meta[i];
        listed.capturedKnown = record.capturedKnown; listed.captured = record.captured;
        listed.dimensionsKnown = record.width > 0; listed.pixelWidth = record.width; listed.pixelHeight = record.height;
        complete = complete && !record.unread;
    }
    // Names that are gone. A folder's hidden photos are in one worker's list only, hence the room.
    if (!pass->waiting && pass->files.size() > 2 * files.size() + 64) {
        const std::unordered_set<const SortEntry*> kept(entries.begin(), entries.end());
        std::erase_if(pass->files, [&](const auto& item) {
            if (kept.contains(&item.second)) return false;
            if (item.second.state == SortEntry::Queued) --pass->queued; else if (item.second.state == SortEntry::Read) --pass->read;
            return true;
        });
    }
    return complete;
}
SortKeyLease::SortKeyLease(const QString& folder, std::function<void()> complete)
    : folder_(fs_watch::key(folder)), complete_(std::move(complete)), pass_(passOf(fs_watch::display(fs_watch::native(folder)), folder_)) {
    SortKeyLeases::all().push_back(this);
    ++pass_->leases;
    // Also when everything has been read already but doesn't show yet: the reader may have ended before there was a lease.
    if (pass_->queued || pass_->read) readers().start([pass = pass_] { const std::scoped_lock lock(pass->mutex); pass->catchUp(); startReader(pass); finishOrder(*pass); });
}
SortKeyLease::~SortKeyLease() {
    std::erase(SortKeyLeases::all(), this);
    if (--pass_->leases == 0 && pass_->shows && (pass_->queued || pass_->read)) pass_->left = true;
}
SortKeyScope::SortKeyScope(const QString& stepIn) { caller = {true, stepIn.isEmpty() ? QString() : fs_watch::key(stepIn)}; }
SortKeyScope::~SortKeyScope() { caller = {}; }
void refreshSortKeys(const QString& folder) {
    const auto key = fs_watch::key(folder);
    MetadataKeyCache::instance().forgetFolder(key);
    auto& all = passes();
    std::shared_ptr<FolderPass> dropped;
    {
        const std::scoped_lock lock(all.mutex);
        const auto found = all.folders.find(key);
        if (found == all.folders.end()) return;
        if (found.value().use_count() > 1) { found.value()->again = true; return; }
        dropped = std::move(found.value());
        all.folders.erase(found);
    }
    discard(std::move(dropped));
}
void endSortKeyWait() {
    if (landings == 0) return;
    const std::scoped_lock all(passes().mutex);
    for (const auto& pass : passes().folders) {
        if (!pass->landing) continue;
        pass->hurry = true;
        pass->ring();
    }
}
bool sortKeysShown(const QString& folder) {
    std::shared_ptr<FolderPass> pass;
    { const std::scoped_lock lock(passes().mutex); pass = passes().folders.value(fs_watch::key(folder)); }
    return pass && pass->shows && !(pass->left && (pass->queued || pass->read));
}
void installSortKeyReader() {
    static const auto connected = QObject::connect(&IoScheduler::instance(), &IoScheduler::admissionThrottled, [](quint64, JobPriority priority) {
        if (priority == JobPriority::Thumbnail) thumbnailRefused = true;
    });
    Q_UNUSED(connected);
    if (auto* app = QCoreApplication::instance()) {
        static const EndsWaits* filter = [app] { auto* made = new EndsWaits(app); app->installEventFilter(made); return made; }();
        Q_UNUSED(filter);
        // Readers use the scheduler, which goes with the process. One that is stuck in the system is left behind.
        static const bool once = [] { qAddPostRoutine([] { closing = true; readers().waitForDone(1000); }); return true; }();
        Q_UNUSED(once);
    }
    setDefaultSortKeyReader(readSortKeys);
}
void detail::setMetaReadSeam(MetaReadSeam seam) {
    auto next = std::make_shared<const MetaReadSeam>(std::move(seam));
    { const std::scoped_lock lock(seamHolder().mutex); seamHolder().seam = std::move(next); }
    const std::scoped_lock lock(gate().mutex);
    gate().checked.notify_all(); // it may sleep by the old limit
}
int detail::listingsWaiting() {
    const std::scoped_lock all(passes().mutex);
    int waiting = 0;
    for (const auto& pass : passes().folders) waiting += pass->waiting;
    return waiting;
}
int detail::windowsWaiting() { const std::scoped_lock lock(gate().mutex); return gate().waiting[std::size_t(Rank::Window)]; }
void detail::forgetSortKeys() { const std::scoped_lock lock(passes().mutex); passes().folders.clear(); }
}
