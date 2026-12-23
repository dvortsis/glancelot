#include "glancelot/raw_preview.hpp"
#include <QFile>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QSet>
#include <algorithm>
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

    // The TIFF directories, each read once.
    void readDirectories(const TiffReader& tiff, qint64 first) {
        QSet<qint64> visited;
        std::vector<qint64> pending{first}; // the next one last
        int entries = 0;
        while (!pending.empty() && visited.size() < kMaxDirectories && entries < kMaxEntries) {
            const qint64 directory = pending.back();
            pending.pop_back();
            if (directory <= 0 || !tiff.canRead(directory, 2) || visited.contains(directory)) continue;
            visited.insert(directory);
            readDirectory(tiff, directory, entries, pending);
        }
    }

    // Every JPEG picture of at least 64 by 64 pixels, wherever it is.
    void scan() {
        qint64 pos = 0;
        qint64 missed = 0;
        while (pos + 1024 < m_size && missed < kMaxMissedBytes) {
            if (m_data[pos] == 0xFF && m_data[pos + 1] == 0xD8 && m_data[pos + 2] == 0xFF) {
                const qint64 limit = std::min(m_size, pos + 32 * 1024 * 1024); // at most 32 MB per preview
                Preview preview{pos};
                const qint64 header = readSize(pos, limit - pos, preview);
                if (header > 0 && preview.width >= 64 && preview.height >= 64) {
                    // The first end marker after the header
                    const qint64 from = pos + std::max<qint64>(1024, header - 2);
                    qint64 end = from;
                    while (end + 1 < limit && !(m_data[end] == 0xFF && m_data[end + 1] == 0xD9)) ++end;
                    if (end + 1 < limit) {
                        preview.length = end + 2 - pos;
                        keep(preview);
                        pos = end + 2;
                    } else {
                        missed += std::max<qint64>(0, end - from);
                    }
                }
            }
            pos += 2;
        }
    }

    const std::optional<Preview>& best() const { return m_best; }

private:
    // Reads the picture's size from its headers. Returns the length of what it read, or 0 if it found no size.
    qint64 readSize(qint64 offset, qint64 length, Preview& preview) {
        const uchar* data = m_data + offset;
        if (length < 4 || data[0] != 0xFF || data[1] != 0xD8) return 0;
        qint64 pos = 2;
        while (pos + 4 < length && m_headerSteps < kMaxHeaderSteps) {
            ++m_headerSteps;
            if (data[pos] != 0xFF) {
                ++pos;
                continue;
            }
            const uchar marker = data[pos + 1];
            if (marker == 0xD9 || marker == 0xDA) break; // EOI or Start of Scan
            if (marker == 0xFF || marker == 0x00) {
                pos += 2;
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
        const auto rank = [](const Preview& p) { return std::pair(qint64(p.width) * p.height, p.length); };
        if (!m_best || rank(*m_best) < rank(preview)) m_best = preview;
    }

    void checkPreview(qint64 offset, qint64 length) {
        if (offset < 0 || length < 1024 || offset + length > m_size) return;
        if (m_data[offset] != 0xFF || m_data[offset + 1] != 0xD8) return;
        Preview preview{offset, length};
        readSize(offset, length, preview);
        keep(preview);
    }

    void readDirectory(const TiffReader& tiff, qint64 directory, int& entries, std::vector<qint64>& pending) {
        const quint16 numEntries = tiff.u16(directory);
        qint64 entryOffset = directory + 2;
        qint64 jpegOffset = 0;
        qint64 jpegLen = 0;
        std::vector<qint64> linked;

        for (int i = 0; i < numEntries && entries < kMaxEntries; ++i, ++entries) {
            if (!tiff.canRead(entryOffset, 12)) break;
            const quint16 tag = tiff.u16(entryOffset);
            const quint16 type = tiff.u16(entryOffset + 2);
            const quint32 count = tiff.u32(entryOffset + 4);

            qint64 valOffset = entryOffset + 8;
            if (count > 1 || type == 3 || type == 4) valOffset = tiff.u32(entryOffset + 8);

            if (tag == 0x0201) { // JPEGInterchangeFormat
                jpegOffset = valOffset;
            } else if (tag == 0x0202) { // JPEGInterchangeFormatLength
                jpegLen = valOffset;
            } else if (tag == 0x0111) { // StripOffsets
                if (jpegOffset == 0) jpegOffset = valOffset;
            } else if (tag == 0x0117) { // StripByteCounts
                if (jpegLen == 0) jpegLen = valOffset;
            } else if (tag == 0x014A && count > 0 && count < 20) { // SubIFDs
                for (quint32 s = 0; s < count; ++s)
                    if (tiff.canRead(valOffset + s * 4, 4)) linked.push_back(tiff.u32(valOffset + s * 4));
            }
            entryOffset += 12;
        }

        if (jpegOffset > 0 && jpegLen > 0) checkPreview(jpegOffset, jpegLen);

        // The linked directories in their order, then the one after this.
        if (tiff.canRead(entryOffset, 4)) pending.push_back(tiff.u32(entryOffset));
        pending.insert(pending.end(), linked.rbegin(), linked.rend());
    }

    const uchar* m_data;
    qint64 m_size;
    qint64 m_headerSteps{0};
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

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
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
    if (best.offset + best.length > size || best.length <= 0) {
        result.error = QStringLiteral("Invalid embedded preview offset or bounds.");
        return result;
    }

    result.jpegData = QByteArray(reinterpret_cast<const char*>(data + best.offset), static_cast<int>(best.length));
    result.width = best.width;
    result.height = best.height;
    result.success = !result.jpegData.isEmpty();
    if (!result.success) {
        result.error = QStringLiteral("Extracted preview byte data is empty.");
    }
    return result;
}

} // namespace glancelot

