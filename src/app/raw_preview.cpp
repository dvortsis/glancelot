#include "glancelot/raw_preview.hpp"
#include "name_guard.hpp"
#include "shared_file_read.hpp"
#include <QFile>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QSet>
#include <algorithm>
#include <cstring>
#include <optional>
#include <utility>
#include <vector>

namespace glancelot {

namespace {

inline quint16 readU16LE(const uchar* p) { return static_cast<quint16>(p[0] | (p[1] << 8)); }
inline quint16 readU16BE(const uchar* p) { return static_cast<quint16>((p[0] << 8) | p[1]); }
inline quint32 readU32LE(const uchar* p) { return static_cast<quint32>(p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24)); }
inline quint32 readU32BE(const uchar* p) { return static_cast<quint32>((p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]); }

struct TiffReader {
    const uchar* data{nullptr};
    qint64 size{0};
    bool isLittleEndian{true};

    bool canRead(qint64 offset, qint64 len) const {
        return offset >= 0 && len >= 0 && (offset + len) <= size;
    }

    quint16 u16(qint64 offset) const {
        if (!canRead(offset, 2)) return 0;
        return isLittleEndian ? readU16LE(data + offset) : readU16BE(data + offset);
    }

    quint32 u32(qint64 offset) const {
        if (!canRead(offset, 4)) return 0;
        return isLittleEndian ? readU32LE(data + offset) : readU32BE(data + offset);
    }
};

// Far more than ordinary files need: a RAW file has some ten directories, a preview's size stands in its first headers.
constexpr int kMaxDirectories = 256;
constexpr int kMaxEntries = 16384;
constexpr int kMaxDirectoryEntries = 1024;
// Larger than any camera's preview.
constexpr qint64 kMaxPreviewBytes = 512 * 1024 * 1024;
// For all previews of a file together: steps through their headers, and bytes searched in vain for their ends.
constexpr qint64 kMaxHeaderSteps = 64 * 1024 * 1024;
constexpr qint64 kMaxMissedBytes = 512 * 1024 * 1024;

struct Preview {
    qint64 offset{0};
    qint64 length{0};
    int width{0};
    int height{0};
};

// Looks through a file's embedded previews and keeps the largest: by pixels, then by bytes, then the first.
class PreviewSearch {
public:
    PreviewSearch(const uchar* data, qint64 size) : m_data(data), m_size(size) {}

    // The TIFF directories, each read once. What isn't one doesn't count towards the limits.
    void readDirectories(const TiffReader& tiff, qint64 first) {
        QSet<qint64> visited;
        std::vector<qint64> pending{first}; // the next one last
        int directories = 0;
        int entries = 0;
        while (!pending.empty() && directories < kMaxDirectories) {
            const qint64 directory = pending.back();
            pending.pop_back();
            if (directory <= 0 || !tiff.canRead(directory, 2) || visited.contains(directory)) continue;
            visited.insert(directory);
            if (!isDirectory(tiff, directory)) continue;
            ++directories;
            readDirectory(tiff, directory, entries, pending);
        }
    }

    // Every JPEG picture of at least 64 by 64 pixels, at any position. Sensor data can hold the first bytes of one by
    // chance, but then its headers don't follow each other. So pictures with gaps between them are the second choice.
    void scan() {
        scan(true);
        if (!m_best && m_startsWithoutSize) scan(false);
    }

    const std::optional<Preview>& best() const { return m_best; }

private:
    void scan(bool unbroken) {
        const uchar* const data = m_data;
        const qint64 last = m_size - 1024; // no picture starts here or later
        qint64 pos = 0;
        while (pos < last && m_missedBytes < kMaxMissedBytes) {
            // A picture starts with FF D8 FF.
            if (data[pos] != 0xFF) {
                const void* next = std::memchr(data + pos, 0xFF, size_t(last - pos));
                if (!next) return;
                pos = static_cast<const uchar*>(next) - data;
            }
            if (data[pos + 1] == 0xFF) { // a run of them, as in overexposed areas: no memchr for each byte
                pos += readU32LE(data + pos) == 0xFFFFFFFF && readU32LE(data + pos + 4) == 0xFFFFFFFF ? 7 : 1;
                continue;
            }
            if (data[pos + 1] == 0xD8 && data[pos + 2] == 0xFF) {
                const qint64 limit = std::min(m_size, pos + 32 * 1024 * 1024); // at most 32 MB per preview
                Preview preview{pos};
                const qint64 header = readSize(pos, limit - pos, preview, unbroken);
                if (header == 0) m_startsWithoutSize = true;
                if (header > 0 && preview.width >= 64 && preview.height >= 64) {
                    // The first end marker after the header
                    const qint64 from = pos + std::max<qint64>(1024, header - 2);
                    qint64 end = from;
                    while (end + 1 < limit && !(m_data[end] == 0xFF && m_data[end + 1] == 0xD9)) ++end;
                    if (end + 1 < limit) {
                        preview.length = end + 2 - pos;
                        keep(preview);
                        pos = end + 2;
                        continue;
                    }
                    m_missedBytes += std::max<qint64>(0, end - from);
                }
            }
            pos += 2;
        }
    }

    // Reads the picture's size from its headers. Returns the length of what it read, or 0 if it found no size.
    // Unbroken: each header must follow right after the one before.
    qint64 readSize(qint64 offset, qint64 length, Preview& preview, bool unbroken = false) {
        const uchar* data = m_data + offset;
        if (length < 4 || data[0] != 0xFF || data[1] != 0xD8) return 0;
        qint64 pos = 2;
        while (pos + 4 < length && m_headerSteps < kMaxHeaderSteps) {
            ++m_headerSteps;
            if (data[pos] != 0xFF) {
                if (unbroken) break;
                ++pos;
                continue;
            }
            const uchar marker = data[pos + 1];
            if (marker == 0xD9 || marker == 0xDA) break; // EOI or Start of Scan
            if (marker == 0xFF || marker == 0x00) {
                if (unbroken && marker == 0x00) break;
                pos += unbroken ? 1 : 2; // any number of FF may stand before a marker
                continue;
            }

            const quint16 segment = readU16BE(data + pos + 2);
            if (segment < 2 || pos + 2 + segment > length) break;

            // SOF0 (baseline), SOF1 (extended), SOF2 (progressive)
            if ((marker == 0xC0 || marker == 0xC1 || marker == 0xC2) && segment >= 7) {
                preview.height = readU16BE(data + pos + 5);
                preview.width = readU16BE(data + pos + 7);
                return preview.width > 0 && preview.height > 0 ? pos + 2 + segment : 0;
            }
            pos += 2 + segment;
        }
        return 0;
    }

    void keep(const Preview& preview) {
        if (preview.width <= 0 || preview.height <= 0) return; // sensor data can be stored as a kind of JPEG too, which has no size here
        const auto rank = [](const Preview& p) { return std::pair(qint64(p.width) * p.height, p.length); };
        if (!m_best || rank(*m_best) < rank(preview)) m_best = preview;
    }

    void checkPreview(qint64 offset, qint64 length) {
        if (offset < 0 || length < 1024 || length > kMaxPreviewBytes || length > m_size - offset) return;
        if (m_data[offset] != 0xFF || m_data[offset + 1] != 0xD8) return;
        Preview preview{offset, length};
        readSize(offset, length, preview);
        keep(preview);
    }

    // The values of an entry, at most `most`; empty if they aren't 16-bit or 32-bit numbers. Up to four bytes of values
    // stand in the entry itself, more of them elsewhere.
    static std::vector<qint64> values(const TiffReader& tiff, qint64 entry, quint32 most) {
        const quint16 type = tiff.u16(entry + 2);
        const quint32 count = tiff.u32(entry + 4);
        const int bytes = type == 3 ? 2 : type == 4 || type == 13 ? 4 : 0; // SHORT, LONG, IFD
        std::vector<qint64> found;
        if (bytes == 0) return found;
        const qint64 at = qint64(count) * bytes <= 4 ? entry + 8 : qint64(tiff.u32(entry + 8));
        for (quint32 n = 0; n < std::min(count, most) && tiff.canRead(at + n * bytes, bytes); ++n)
            found.push_back(bytes == 2 ? tiff.u16(at + n * bytes) : tiff.u32(at + n * bytes));
        return found;
    }

    // Other data than a directory nearly always has a length that doesn't fit, or types that don't exist.
    static bool isDirectory(const TiffReader& tiff, qint64 directory) {
        const int entries = tiff.u16(directory), looked = std::min(entries, 8);
        if (!tiff.canRead(directory, 2 + qint64(entries) * 12)) return false;
        int known = 0;
        for (int n = 0; n < looked; ++n) {
            const quint16 type = tiff.u16(directory + 2 + n * 12 + 2);
            known += type >= 1 && type <= 13;
        }
        return known * 2 >= looked;
    }

    void readDirectory(const TiffReader& tiff, qint64 directory, int& entries, std::vector<qint64>& pending) {
        const int numEntries = tiff.u16(directory);
        qint64 jpegOffset = 0;
        qint64 jpegLen = 0;
        std::vector<qint64> linked;

        for (int i = 0; i < std::min(numEntries, kMaxDirectoryEntries) && entries < kMaxEntries; ++i, ++entries) {
            const qint64 entry = directory + 2 + i * 12;
            const auto value = [&] { // a picture in several strips isn't a preview
                const auto found = values(tiff, entry, 2);
                return found.size() == 1 ? found.front() : 0;
            };
            const quint16 tag = tiff.u16(entry);
            if (tag == 0x0201) { // JPEGInterchangeFormat
                jpegOffset = value();
            } else if (tag == 0x0202) { // JPEGInterchangeFormatLength
                jpegLen = value();
            } else if (tag == 0x0111) { // StripOffsets
                if (jpegOffset == 0) jpegOffset = value();
            } else if (tag == 0x0117) { // StripByteCounts
                if (jpegLen == 0) jpegLen = value();
            } else if (tag == 0x014A && tiff.u32(entry + 4) < 20) { // SubIFDs
                const auto found = values(tiff, entry, 19);
                linked.insert(linked.end(), found.begin(), found.end());
            }
        }

        if (jpegOffset > 0 && jpegLen > 0) checkPreview(jpegOffset, jpegLen);

        // The linked directories in their order, then the one after this.
        const qint64 next = directory + 2 + qint64(numEntries) * 12;
        if (tiff.canRead(next, 4)) pending.push_back(tiff.u32(next));
        pending.insert(pending.end(), linked.rbegin(), linked.rend());
    }

    const uchar* m_data;
    qint64 m_size;
    qint64 m_headerSteps{0};
    qint64 m_missedBytes{0};
    bool m_startsWithoutSize{false};
    std::optional<Preview> m_best;
};

} // namespace

bool RawPreviewExtractor::isRawExtension(const QString& pathOrExtension) {
    QString ext = pathOrExtension;
    const int dot = ext.lastIndexOf(QLatin1Char('.'));
    if (dot != -1) {
        ext = ext.mid(dot);
    }
    ext = ext.toLower();
    if (!ext.startsWith(QLatin1Char('.'))) {
        ext.prepend(QLatin1Char('.'));
    }

    static const QStringList rawExts = {
        QStringLiteral(".dng"), QStringLiteral(".cr2"), QStringLiteral(".cr3"),
        QStringLiteral(".nef"), QStringLiteral(".nrw"), QStringLiteral(".arw"),
        QStringLiteral(".sr2"), QStringLiteral(".raf"), QStringLiteral(".orf"),
        QStringLiteral(".rw2"), QStringLiteral(".pef"), QStringLiteral(".iiq")
    };
    return rawExts.contains(ext);
}

RawPreviewResult RawPreviewExtractor::extractPreview(const QString& filePath) {
    RawPreviewResult result;
    QElapsedTimer timer;
    timer.start();

    QFileInfo info(filePath);
    if (!info.exists()) {
        result.error = QStringLiteral("File does not exist: %1").arg(filePath);
        return result;
    }

    // Opened by its name, the file can be mapped, and one of any size is searched whole. Through a handle Qt can't map it and only the
    // start is read, so that is only for a name that Qt would take for another one.
    QFile file(filePath);
    if (!(name_guard::ambiguous({filePath}) ? detail::openSharedRead(file, filePath) : file.open(QIODevice::ReadOnly))) {
        result.error = QStringLiteral("Cannot open file: %1").arg(filePath);
        return result;
    }

    // Map file if possible, or read into buffer (up to 256MB)
    const qint64 fileSize = file.size();
    if (fileSize < 16) {
        result.error = QStringLiteral("RAW file is too small or truncated.");
        return result;
    }

    uchar* mapped = file.map(0, fileSize);
    if (mapped) {
        result = extractPreviewFromData(mapped, fileSize);
        file.unmap(mapped);
    } else {
        const qint64 readLimit = std::min(fileSize, static_cast<qint64>(128 * 1024 * 1024));
        const QByteArray data = file.read(readLimit);
        result = extractPreviewFromData(reinterpret_cast<const uchar*>(data.constData()), data.size());
    }

    result.extractionTimeUs = timer.nsecsElapsed() / 1000;
    return result;
}

RawPreviewResult RawPreviewExtractor::extractPreviewFromData(const uchar* data, qint64 size) {
    RawPreviewResult result;
    if (!data || size < 16) {
        result.error = QStringLiteral("Input buffer is empty or too small.");
        return result;
    }

    PreviewSearch search(data, size);

    // 1. TIFF IFD parsing
    bool isTiff = false;
    bool isLE = true;
    if (size >= 8) {
        if (data[0] == 'I' && data[1] == 'I' && ((data[2] == 0x2A && data[3] == 0x00) || (data[2] == 0x55 && data[3] == 0x00))) {
            isTiff = true;
            isLE = true;
        } else if (data[0] == 'M' && data[1] == 'M' && data[2] == 0x00 && data[3] == 0x2A) {
            isTiff = true;
            isLE = false;
        }
    }

    if (isTiff) {
        TiffReader tiff;
        tiff.data = data;
        tiff.size = size;
        tiff.isLittleEndian = isLE;

        const quint32 firstIfd = tiff.u32(4);
        search.readDirectories(tiff, firstIfd);
    }

    // 2. If the directories give no preview (or for non-TIFF RAWs like CR3 / RAF), scan for embedded JPEGs
    if (!search.best()) {
        search.scan();
    }

    if (!search.best()) {
        result.error = QStringLiteral("No embedded preview found in RAW file.");
        return result;
    }

    const Preview& best = *search.best();
    if (best.length <= 0 || best.length > kMaxPreviewBytes || best.length > size - best.offset) {
        result.error = QStringLiteral("Invalid embedded preview offset or bounds.");
        return result;
    }

    result.jpegData = QByteArray(reinterpret_cast<const char*>(data + best.offset), static_cast<qsizetype>(best.length));
    result.width = best.width;
    result.height = best.height;
    result.success = !result.jpegData.isEmpty();
    if (!result.success) {
        result.error = QStringLiteral("Extracted preview byte data is empty.");
    }
    return result;
}

} // namespace glancelot

