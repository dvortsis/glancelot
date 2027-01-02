#include <QCoreApplication>
#include <QColorSpace>
#include <QFile>
#include <QImageReader>
#include <QPainter>
#include <QLibraryInfo>
#include <QBuffer>
#include <QElapsedTimer>
#include "glancelot/contracts.hpp"
#include "glancelot/raw_preview.hpp" 
#include <QJsonArray>
#include "../app/diagnostics.hpp"
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>
#include <QDateTime>
#include "../app/fs_source_token.hpp"
#include "../core/link_policy.hpp"
#include "../app/hdr_color_range.hpp"
#include "../app/shared_file_read.hpp"
#include "../app/transfer_segment.hpp"
#include "animation_reader.hpp"
#include "capabilities.hpp"
#include "decode_protocol.hpp"
#include "picture_count.hpp"
#include "picture_end.hpp"
#include "picture_reader.hpp"
#include "sidecar_server.hpp"
#include "srgb_pixels.hpp"
#ifdef Q_OS_WIN
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#endif

namespace {
void send(const QJsonObject& value) {
    const auto line = QJsonDocument(value).toJson(QJsonDocument::Compact) + '\n';
    std::fwrite(line.constData(), 1, static_cast<size_t>(line.size()), stdout);
    std::fflush(stdout);
}
// A message of the photo protocol: like every one of them, it names the protocol's version.
void reply(QJsonObject value) { value["protocol"] = glancelot::detail::kDecodeProtocolVersion; send(value); }
int fail(const QString& message) { reply({{"phase", "error"}, {"error", message}}); return 1; }
// For what goes wrong once the size is announced: a file that was written meanwhile isn't a damaged one, and the viewer
// tries it again (workerCanPass). Without a known first revision, the message says what went wrong.
int failDecode(const QString& path, const fs_watch::Revision& initial, const QString& message) {
    return fail(initial.known && initial != fs_watch::probe(fs_watch::native(path)) ? "Source revision changed while decoding; retry when the writer finishes." : message);
}
using glancelot::detail::openSharedRead;
QString openedVersion; // of the file that is asked for: a person has opened it, and it has kept its mark
QString versionOf(const QString& path) { return fs_watch::contentVersion(fs_watch::native(path)); }
bool onlineOnly(const QString& path) { return glancelot::detail::isOnlineOnly(fs_watch::native(path)) && (openedVersion.isEmpty() || openedVersion != versionOf(path)); }

// Reading a file whose content is only online downloads it. The system says when a part is here, or why it can't be had. Nobody
// can tell it to give up, so the viewer ends this process for that.
int fetchFile(const QString& path) {
    constexpr int kPart = 256 * 1024, kSayEveryMs = 250;
    const auto failed = [](const char* reason) { reply({{"phase", "error"}, {"error", "The content of this file can't be fetched."}, {"reason", reason}}); return 1; };
    QByteArray part(kPart, Qt::Uninitialized);
    QElapsedTimer said;
    qint64 done = 0, total = 0;
    const auto say = [&] {
        if (said.isValid() && said.elapsed() < kSayEveryMs) return;
        said.start();
        reply({{"phase", "fetching"}, {"bytes", double(done)}, {"total", double(total)}});
    };
#ifdef Q_OS_WIN
    const auto why = [&failed](DWORD error) {
        switch (error) {
        case ERROR_CLOUD_FILE_PROVIDER_NOT_RUNNING: case ERROR_CLOUD_FILE_PROVIDER_TERMINATED: return failed("program");
        case ERROR_CLOUD_FILE_AUTHENTICATION_FAILED: return failed("account");
        case ERROR_CLOUD_FILE_NETWORK_UNAVAILABLE: case ERROR_NETWORK_UNREACHABLE: case ERROR_HOST_UNREACHABLE: case ERROR_BAD_NETPATH: return failed("connection");
        case ERROR_CLOUD_FILE_REQUEST_TIMEOUT: case ERROR_SEM_TIMEOUT: return failed("time");
        case ERROR_CLOUD_FILE_ACCESS_DENIED: case ERROR_CLOUD_FILE_REQUEST_CANCELED: case ERROR_CLOUD_FILE_REQUEST_ABORTED: case ERROR_ACCESS_DENIED: return failed("refused");
        case ERROR_DISK_FULL: case ERROR_HANDLE_DISK_FULL: return failed("space");
        default: return failed("other");
        }
    };
    const HANDLE file = CreateFileW(glancelot::detail::systemPath(fs_watch::native(path)).c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) return why(GetLastError());
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size)) return why(GetLastError()); // the process ends, and the handle with it
    total = size.QuadPart;
    for (DWORD read = 1; read > 0; done += read) {
        say();
        if (!ReadFile(file, part.data(), DWORD(part.size()), &read, nullptr)) return why(GetLastError());
    }
    CloseHandle(file);
#else
    QFile file;
    if (!openSharedRead(file, path)) return failed("other");
    total = file.size();
    for (qint64 read = 1; read > 0; done += read) {
        say();
        read = file.read(part.data(), part.size());
        if (read < 0) return failed("other");
    }
#endif
    reply({{"phase", "fetched"}, {"kept", onlineOnly(path) ? versionOf(path) : QString()}});
    return 0;
}

// Thumbnail server protocol. Requests: one JSON line {"id":N,"path":"...","edge":E} on stdin. With "alone":true it is
// the only large one now. Without that, a photo that takes more than others may meanwhile isn't decoded yet, and the
// reply is {"id":N,"phase":"large","held":H}: the viewer asks again once there is room for it.
// {"id":N,"phase":"takes","bytes":B} may come first: what the codec is about to hold, for the viewer to count.
// Replies on stdout: {"id":N,"phase":"error","error":"..."} or {"id":N,"phase":"thumb","width":W,"height":H,"bytes":B}
// followed by exactly B bytes of tightly packed RGBA8888 (B == W*H*4, W,H <= edge <= 256).
constexpr int kMaxEdge = 256, kMinEdge = 16;
constexpr size_t kMaxRequestBytes = 131072;

bool readRequestLine(QByteArray& line) {
    line.clear();
    char chunk[4096];
    while (std::fgets(chunk, sizeof(chunk), stdin)) {
        line += chunk;
        if (size_t(line.size()) > kMaxRequestBytes) return false;
        if (line.endsWith('\n')) return true;
    }
    return false;
}

void sendThumbnailError(qint64 id, const QString& message) {
    send({{"id", double(id)}, {"phase", "error"}, {"error", message}});
}

using glancelot::detail::kMaxPictureBytes;
using glancelot::detail::kMaxPictureSide;
qint64 bytesOf(const QSize& size) { return qint64(size.width()) * size.height() * 4; }

// The largest source that a decode may start from, by the size of its pixels. A scaled one has a limit per kind of format: a
// codec that scales while it decodes never holds the whole picture, the others do. The first is for 268 megapixels, more than
// any camera has. A JPEG file that the codec has to keep as a whole (jpegHeld) takes up to 8 bytes per pixel for that, so its
// limit is half of it.
constexpr qint64 kFitMaxSourceBytesScaling = 4 * kMaxPictureBytes, kFitMaxSourceBytesBuffered = 2 * kMaxPictureBytes;
constexpr qint64 kFitMaxSourceBytesWhole = kMaxPictureBytes;
qint64 maxSourceBytes(glancelot::DecodeTier tier, bool scales, bool buffered) {
    if (tier != glancelot::DecodeTier::Fit) return kMaxPictureBytes;
    return !scales ? kFitMaxSourceBytesWhole : buffered ? kFitMaxSourceBytesBuffered : kFitMaxSourceBytesScaling;
}

// What the codec keeps of a JPEG file that it collects as a whole before it gives any pixels: a progressive one, or one with
// its colours in scans of their own. 0 for the others. The markers in front of the first scan say so: two bytes for each
// value of each colour, in whole blocks. A file with anything unusual there counts as one, with the most that it can be.
qint64 jpegHeld(QIODevice& source, const QSize& stored) {
    using glancelot::detail::bytesAt;
    const qint64 most = 2 * bytesOf(stored); // four colours of full size
    const auto look = [&]() -> qint64 {
        int colours = 0;
        bool progressive = false;
        qint64 at = 2, held = most;
        for (int segments = 0; segments < 4096; ++segments) {
            const QByteArray head = bytesAt(source, at, 4);
            if (head.isEmpty() || uchar(head[0]) != 0xFF) return most;
            const int marker = uchar(head[1]);
            if (marker == 0xFF) { // any number of these may stand in front of a marker
                ++at;
                continue;
            }
            if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) { // these have no length
                at += 2;
                continue;
            }
            if (marker == 0xDA) {
                const QByteArray first = bytesAt(source, at + 4, 1);
                return progressive || colours == 0 || first.isEmpty() || uchar(first[0]) < colours ? held : 0;
            }
            const bool frame = marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC;
            if (frame) {
                const QByteArray start = bytesAt(source, at + 4, 6); // depth, height, width, number of colours
                if (start.isEmpty()) return most;
                progressive = marker != 0xC0 && marker != 0xC1 && marker != 0xC9;
                colours = uchar(start[5]);
                const QByteArray parts = bytesAt(source, at + 10, 3 * colours); // of each: name, blocks across and down, table
                int across = 1, down = 1, blocks = 0;
                for (qsizetype part = 1; part < parts.size(); part += 3) {
                    const int wide = uchar(parts[part]) >> 4, high = uchar(parts[part]) & 15;
                    across = (std::max)(across, wide);
                    down = (std::max)(down, high);
                    blocks += wide * high;
                }
                const auto groups = [](int side, int blocksInOne) { return (qint64(side) + 8 * blocksInOne - 1) / (8 * blocksInOne); };
                held = blocks > 0 ? groups(stored.width(), across) * groups(stored.height(), down) * blocks * 128 : most;
            } else if (marker != 0xC4 && marker != 0xCC && marker != 0xDB && marker != 0xDD && marker != 0xFE && (marker < 0xE0 || marker > 0xEF)) {
                return most;
            }
            at += 2 + (std::max)(2, int(qFromBigEndian<quint16>(head.constData() + 2)));
        }
        return most;
    };
    const qint64 position = source.pos();
    const qint64 held = look();
    source.seek(position);
    return (std::min)(held, glancelot::detail::kMaxHeldBytes);
}

// The most that the codec may keep of a file while other thumbnails are made. And the largest picture that it may hold then,
// in a format that isn't scaled while it is read: two photos of 24 megapixels still go side by side.
constexpr qint64 kHeldBesideOthers = 64LL * 1024 * 1024, kWholeBesideOthers = 128LL * 1024 * 1024;
constexpr qint64 kWorthCounting = 16LL * 1024 * 1024; // less than this isn't told to the viewer
// What the codec holds of a file for its thumbnail, which has the same limits, because it is scaled as well. `alone`: more than
// others may meanwhile. Nothing if the file is over the limits. The markers of a JPEG are only looked at if it matters.
struct ThumbnailNeed { qint64 held{}; bool alone{}; };
std::optional<ThumbnailNeed> thumbnailNeed(const QImageReader& reader, QIODevice& source, const QSize& stored) {
    if (stored.isEmpty() || stored.width() > kMaxPictureSide || stored.height() > kMaxPictureSide) return std::nullopt;
    const bool scales = reader.format() == "jpeg";
    const qint64 whole = bytesOf(stored), kept = scales && 2 * whole > kWorthCounting ? jpegHeld(source, stored) : 0;
    if (whole > maxSourceBytes(glancelot::DecodeTier::Fit, scales, kept > 0)) return std::nullopt;
    return scales ? ThumbnailNeed{kept, kept > kHeldBesideOthers} : ThumbnailNeed{whole, whole > kWholeBesideOthers};
}
void sendThumbnailTakes(qint64 id, qint64 bytes) {
    if (bytes > kWorthCounting) send({{"id", double(id)}, {"phase", "takes"}, {"bytes", double((std::min)(bytes, kMaxPictureBytes))}});
}

// Without a picture and an error, `held` says why it isn't decoded yet.
QImage makeThumbnail(qint64 id, const QString& path, int edge, bool alone, qint64& held, QString& error) {
    if (onlineOnly(path)) { error = glancelot::detail::kOnlineOnly; return {}; }
    if (glancelot::RawPreviewExtractor::isRawExtension(path)) {
        const auto rawResult = glancelot::RawPreviewExtractor::extractPreview(path);
        if (!rawResult.success) {
            error = "RAW preview extraction failed: " + rawResult.error;
            return {};
        }
        QBuffer buffer;
        buffer.setData(rawResult.jpegData);
        if (!buffer.open(QIODevice::ReadOnly)) { error = "Cannot open preview buffer."; return {}; }
        QImageReader reader;
        reader.setAutoTransform(true);
        if (!glancelot::detail::selectFormat(reader, buffer)) { error = "Unsupported preview format."; return {}; }
        const QSize stored = reader.size();
        const auto need = thumbnailNeed(reader, buffer, stored);
        if (!need) { error = "Invalid or unsupported preview dimensions."; return {}; }
        if (!alone && need->alone) { held = need->held; return {}; }
        if (!alone) sendThumbnailTakes(id, need->held + rawResult.jpegData.size());
        const double factor = (std::min)(1.0, double(edge) / (std::max)(stored.width(), stored.height()));
        if (factor < 1.0)
            reader.setScaledSize(QSize((std::max)(1, int(std::lround(stored.width() * factor))), (std::max)(1, int(std::lround(stored.height() * factor)))));
        QImage image = glancelot::detail::readPage(reader);
        if (image.isNull()) { error = "Preview decode failed: " + reader.errorString(); return {}; }
        if ((std::max)(image.width(), image.height()) > edge)
            image = image.scaled(edge, edge, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        if (!image.colorSpace().isValid()) image.setColorSpace(QColorSpace::SRgb);
        glancelot::detail::keepHdrColorsInRange(image);
        image.convertToColorSpace(QColorSpace::SRgb, QImage::Format_RGBA8888);
        return image;
    }

    const auto initial = glancelot::detail::fileStamp(path);
    QFile source;
    if (!openSharedRead(source, path)) { error = "Cannot read this file."; return {}; }
    QImageReader reader;
    reader.setAutoTransform(true);
    if (!glancelot::detail::selectFormat(reader, source)) { error = "Unsupported format for thumbnails."; return {}; }
    // Scale in the stored orientation; the EXIF transform is applied after decoding, so the final
    // aspect ratio is correct even when the orientation swaps the axes.
    const QSize stored = reader.size();
    const auto need = thumbnailNeed(reader, source, stored);
    if (!need) { error = "Invalid or unsupported image dimensions."; return {}; }
    if (!alone && need->alone) { held = need->held; return {}; }
    if (!alone) sendThumbnailTakes(id, need->held);
    const double factor = (std::min)(1.0, double(edge) / (std::max)(stored.width(), stored.height()));
    if (factor < 1.0)
        reader.setScaledSize(QSize((std::max)(1, int(std::lround(stored.width() * factor))), (std::max)(1, int(std::lround(stored.height() * factor)))));
    QImage image = glancelot::detail::withPlainClearPixels(reader, glancelot::detail::readImage(reader));
    source.close();
    if (!initial.file || glancelot::detail::fileStamp(path) != initial) { error = "File changed while decoding."; return {}; }
    if (image.isNull()) { error = "Image decode failed: " + reader.errorString(); return {}; }
    if ((std::max)(image.width(), image.height()) > edge)
        image = image.scaled(edge, edge, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (!image.colorSpace().isValid()) image.setColorSpace(QColorSpace::SRgb);
    glancelot::detail::keepHdrColorsInRange(image);
    image.convertToColorSpace(QColorSpace::SRgb, QImage::Format_RGBA8888);
    if (image.isNull() || image.format() != QImage::Format_RGBA8888 || image.width() > edge || image.height() > edge) {
        error = "Cannot convert thumbnail pixels."; return {};
    }
    return image;
}

int thumbnailServer() {
#ifdef Q_OS_WIN
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    QImageReader::setAllocationLimit(256);
    QByteArray line;
    while (readRequestLine(line)) {
        QJsonParseError parse;
        const auto request = QJsonDocument::fromJson(line, &parse).object();
        const qint64 id = request.value("id").toInteger(-1);
        if (parse.error != QJsonParseError::NoError || id < 0) return 2;
        const QString path = request.value("path").toString();
        openedVersion = request.value("opened").toString(); // of this file only
        const int edge = request.value("edge").toInt();
        if (path.isEmpty() || edge < kMinEdge || edge > kMaxEdge) { sendThumbnailError(id, "Invalid thumbnail request."); continue; }
        QString error;
        qint64 held = 0;
        const auto seen = fs_watch::seenMessage(fs_watch::probe(fs_watch::native(path))); // before it is read, so never a newer file
        const QImage image = makeThumbnail(id, path, edge, request.value("alone").toBool(), held, error);
        if (held > 0) { send({{"id", double(id)}, {"phase", "large"}, {"held", double(held)}}); continue; }
        if (image.isNull()) { sendThumbnailError(id, error); continue; }
        const qint64 bytes = qint64(image.width()) * image.height() * 4;
        send({{"id", double(id)}, {"phase", "thumb"}, {"width", image.width()}, {"height", image.height()}, {"bytes", double(bytes)}, {"seen", seen}});
        for (int y = 0; y < image.height(); ++y) std::fwrite(image.constScanLine(y), 1, size_t(image.width()) * 4, stdout);
        std::fflush(stdout);
    }
    return 0;
}

// One photo at one tier (docs/contracts/DECODE-TIER.md).
struct PhotoRequest {
    glancelot::DecodeTier tier{glancelot::DecodeTier::Full};
    int edge{}; // Fit, or a scaled Preview: no side of the result is longer. 0: not scaled
    QString path;
};

// argv: [path] is Full, [--tier fit --edge N path] is Fit, [--tier preview path] is the whole preview of a RAW file and
// [--tier preview --edge N path] the same preview scaled. Nothing else is a request.
std::optional<PhotoRequest> photoRequest(const QStringList& arguments) {
    using glancelot::DecodeTier;
    if (arguments.size() == 1 && !arguments[0].startsWith("--")) return PhotoRequest{DecodeTier::Full, 0, arguments[0]};
    if (arguments.size() == 3 && arguments[0] == "--tier" && arguments[1] == "preview") return PhotoRequest{DecodeTier::Preview, 0, arguments[2]};
    if (arguments.size() == 5 && arguments[0] == "--tier" && (arguments[1] == "fit" || arguments[1] == "preview") && arguments[2] == "--edge") {
        bool number = false;
        const int edge = arguments[3].toInt(&number);
        if (number && glancelot::detail::isFitBucket(edge)) return PhotoRequest{arguments[1] == "fit" ? DecodeTier::Fit : DecodeTier::Preview, edge, arguments[4]};
    }
    return std::nullopt;
}

// The JPEG codec scales by whole eighths. It takes the next larger ones and rounds the size up; Qt does the rest.
int eighthsFor(const QSize& stored, const QSize& target) {
    const double ratio = (std::max)(double(target.width()) / stored.width(), double(target.height()) / stored.height());
    return std::clamp(int(std::ceil(8 * ratio)), 1, 8);
}

// The size of a scaled decode in the stored orientation: exactly the edge, so that the result has every pixel that a view of
// that size shows. The codec's own picture has to stay within the limit of one picture, so of a very large photo the result
// can be a little smaller than that.
QSize fitSize(const QSize& stored, int edge, bool scales) {
    if ((std::max)(stored.width(), stored.height()) <= edge) return stored;
    const QSize target = stored.scaled(edge, edge, Qt::KeepAspectRatio).expandedTo({1, 1});
    if (!scales) return target;
    const int wanted = eighthsFor(stored, target);
    int eighths = wanted;
    while (eighths > 1 && bytesOf({(stored.width() * eighths + 7) / 8, (stored.height() * eighths + 7) / 8}) > kMaxPictureBytes) --eighths;
    return eighths == wanted ? target : QSize(stored.width() * eighths / 8, stored.height() * eighths / 8).expandedTo({1, 1});
}

// How much wider and higher than the photo the pixels of a scaled JPEG are. The codec scales by whole eighths, which Qt chooses
// as here, and rounds the size up: 3997 pixels at five eighths are 2498.125, for which it gives 2499. Scaled on to its target,
// such a picture would be up to a pixel out of place at the far side, and the photo would move when its full detail comes.
// 1 by 1 for every size that divides, as nearly all cameras' sizes do.
QSizeF scaledExcess(const QSize& stored, const QSize& target) {
    const int eighths = eighthsFor(stored, target);
    const auto excess = [eighths](int length) { return double((length * eighths + 7) / 8) * 8 / (double(length) * eighths); };
    return {excess(stored.width()), excess(stored.height())};
}

// Stretches such a picture, already turned upright, so that the photo ends where the picture ends. The side that stays in place
// is the photo's stored left and top.
QImage withoutExcess(const QImage& image, QSizeF excess, QImageIOHandler::Transformations turned) {
    bool right = turned.testFlag(QImageIOHandler::TransformationMirror), bottom = turned.testFlag(QImageIOHandler::TransformationFlip);
    if (turned.testFlag(QImageIOHandler::TransformationRotate90)) { // clockwise, after the mirroring: left goes up, top goes right
        const bool left = !right;
        right = !bottom;
        bottom = !left;
        excess.transpose();
    }
    const QSizeF size(image.width() * excess.width(), image.height() * excess.height());
    QImage result(image.size(), image.format());
    QPainter painter(&result);
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(QRectF({right ? image.width() - size.width() : 0, bottom ? image.height() - size.height() : 0}, size), image);
    painter.end();
    result.setColorSpace(image.colorSpace());
    return result;
}

int decodePhoto(const PhotoRequest& requested) {
    using glancelot::DecodeTier;
    const QString& path = requested.path;
    if (onlineOnly(path)) return fail(glancelot::detail::kOnlineOnly);
    const auto initialRevision=fs_watch::probe(fs_watch::native(path));
    const auto initialToken=fs_watch::sourceToken(initialRevision);
    const bool raw = glancelot::detail::isRawFile(path);
    // A RAW file is shown through the JPEG inside it, which is its Preview and never the whole photo.
    if (requested.tier == DecodeTier::Preview && !raw) return fail("This file has no preview to decode.");
    if (requested.tier == DecodeTier::Fit && raw) return fail("A RAW file has no scaled decode.");

    QFile file;
    QBuffer preview;
    qint64 extractUs = 0;
    const auto initial = glancelot::detail::fileStamp(path);
    if (raw) {
        QElapsedTimer timer;
        timer.start();
        const auto extracted = glancelot::RawPreviewExtractor::extractPreview(path);
        extractUs = timer.nsecsElapsed() / 1000;
        if (!extracted.success) return fail("RAW preview extraction failed: " + extracted.error);
        preview.setData(extracted.jpegData);
        if (!preview.open(QIODevice::ReadOnly)) return fail("Cannot open preview data buffer.");
    } else if (!openSharedRead(file, path)) return fail("Cannot read this file. Check that it exists and is accessible.");
    QIODevice& source = raw ? static_cast<QIODevice&>(preview) : file;

    QImageReader::setAllocationLimit(256);
    QImageReader reader;
    reader.setAutoTransform(true);
    const QByteArray first = source.peek(32);
    const bool signature = glancelot::detail::hasSignature(first);
    const auto cutShort = [&] { return !raw && glancelot::detail::fileEndsEarly(glancelot::detail::formatsByFirstBytes(first).value(0), source); };
    const auto refuse = [&](const QString& why) { return failDecode(path, initialRevision, "Image decode failed: " + (cutShort() ? QString(glancelot::detail::kEndsEarly) : why)); };
    if (!glancelot::detail::selectFormat(reader, source)) {
        if (raw) return fail("Unsupported RAW preview format.");
        if (signature) return refuse("its header is damaged.");
        // The pictures of an icon are looked at before this, and the file can be replaced meanwhile.
        return failDecode(path, initialRevision, "This alpha supports JPEG, PNG, GIF, WebP, TIFF, BMP, TGA, and ICO images.");
    }
    const QSize stored = reader.size();
    if (stored.isEmpty()) return raw ? failDecode(path, initialRevision, "RAW preview has no valid size.") : refuse(glancelot::detail::kNoValidSize);
    if (stored.width() > kMaxPictureSide || stored.height() > kMaxPictureSide)
        return fail(raw ? "RAW preview exceeds 32768 pixels on one side." : "Image exceeds 32768 pixels on one side.");
    const bool scales = reader.format() == "jpeg";
    const auto transformation = glancelot::detail::transformation(reader);
    const auto facts = glancelot::detail::factsOf(reader, transformation);
    const bool turned = transformation.testFlag(QImageIOHandler::TransformationRotate90);
    const auto oriented = [turned](const QSize& size) { return turned ? size.transposed() : size; };
    const qint64 sourceBytes = bytesOf(stored);
    const qint64 held = scales ? jpegHeld(source, stored) : 0;
    if (sourceBytes > maxSourceBytes(requested.tier, scales, held > 0))
        return fail(raw ? "RAW preview exceeds the 256 MiB decoded-image limit." : "Image exceeds the 256 MiB decoded-image limit.");

    DecodeTier tier = requested.tier;
    bool scaled = requested.edge > 0;
    QSize target = scaled ? fitSize(stored, requested.edge, scales) : stored;
    // Of a RAW file this is the size of the preview, the largest picture the viewer can show of it.
    const QSize sourceSize = facts.size;
    const auto describe = [&](QJsonObject message, const QSize& size) {
        message["tier"] = QString::fromLatin1(glancelot::decodeTierName(tier).data());
        message["width"] = size.width(); message["height"] = size.height();
        message["sourceWidth"] = sourceSize.width(); message["sourceHeight"] = sourceSize.height();
        message["format"] = facts.format; message["orientation"] = facts.orientation;
        message["final"] = !scaled;
        if (raw) message["extractUs"] = double(extractUs);
        return message;
    };
    reply(describe({{"phase", "probe"}, {"bytes", double(bytesOf(target))}, {"held", double(held)}, {"scales", scales},
        {"pictures", raw ? 1 : glancelot::detail::oneOrSeveral(reader, source)}}, oriented(target)));

    char request[4096]{};
    if (!std::fgets(request, sizeof(request), stdin)) return fail("Decode was cancelled before memory admission.");
    QJsonParseError parseError;
    const auto configuration = QJsonDocument::fromJson(QByteArray(request), &parseError).object();
    if (parseError.error != QJsonParseError::NoError || configuration.value("key").toString().isEmpty()) return fail("Invalid shared-memory admission request.");
    if (configuration.contains("tier")) {
        // The viewer may raise a scaled request once it knows the size, for which it has admitted the memory: a Fit to
        // Full, and a scaled preview to the whole preview.
        const auto whole = raw ? DecodeTier::Preview : DecodeTier::Full;
        if (!scaled || configuration.value("tier").toString() != glancelot::decodeTierName(whole).data()) return fail("Invalid tier in the admission request.");
        if (sourceBytes > maxSourceBytes(whole, scales, false)) return fail("Image exceeds the 256 MiB decoded-image limit.");
        tier = whole;
        scaled = false;
        target = stored;
    }
    const qint64 capacity = bytesOf(target);
    glancelot::detail::TransferSegment transfer(configuration.value("key").toString());
    if (!transfer.attach() || transfer.size() < capacity) return fail("Cannot attach admitted pixel transfer buffer.");
    if (target != stored) reader.setScaledSize(target); // in the stored orientation; the reader turns the result
    using glancelot::detail::ColourNote;
    auto note = ColourNote::None;
    QImage image;
    bool incomplete = false; // part of the picture isn't in the file
    {
        const glancelot::detail::CodecMessages messages;
        image = raw ? glancelot::detail::readPage(reader, &note) : glancelot::detail::withPlainClearPixels(reader, glancelot::detail::readImage(reader, &note));
        incomplete = !raw && messages.sayItEndsEarly(); // of a RAW file this is only the preview, and the photo itself can be whole
    }
    if (image.isNull()) {
        if (raw) return failDecode(path, initialRevision, "RAW preview decode failed: " + reader.errorString());
        return refuse(incomplete ? QString(glancelot::detail::kEndsEarly) : reader.errorString());
    }
    if (facts.format == "GIF" || facts.format == "BMP") incomplete = incomplete || cutShort(); // their readers say nothing
    source.close();
    if (!raw && (!initial.file || glancelot::detail::fileStamp(path) != initial)) return fail("File changed while decoding; retry when the writer finishes.");
    const bool tagged = glancelot::detail::toSrgb(image) && note != ColourNote::AdobeRgb;
    if (image.isNull() || image.format() != QImage::Format_RGBA8888) return failDecode(path, initialRevision, "Cannot convert source pixels to the SDR working format.");
    if (scales && target != stored) {
        const QSizeF excess = scaledExcess(stored, target);
        if (excess != QSizeF(1, 1)) image = withoutExcess(image, excess, transformation);
    }
    const qint64 bytes = qint64(image.width()) * image.height() * 4;
    if (bytes > transfer.size() || bytes != capacity) return failDecode(path, initialRevision, "Decoded dimensions exceed the admitted transfer.");
    // No lock: the parent maps the buffer but reads it only after the "decoded" message below, so nothing races.
    auto* output = static_cast<unsigned char*>(transfer.data());
    for (int y=0; y<image.height(); ++y) std::memcpy(output+qint64(y)*image.width()*4, image.constScanLine(y), size_t(image.width())*4);
    const auto finalRevision=fs_watch::probe(fs_watch::native(path));
    if(initialRevision.known&&initialRevision!=finalRevision)
        return fail("Source revision changed while decoding; retry when the writer finishes.");
    const auto verifiedToken=initialRevision==finalRevision?initialToken:QString{};
    reply(describe({{"phase", "decoded"}, {"stride", image.width()*4}, {"tagged", tagged}, {"incomplete", incomplete},
        {"color", tagged ? "Embedded profile converted to sRGB" : note == ColourNote::AdobeRgb ? glancelot::detail::kAdobeRgbByExif
            : raw ? "RAW embedded preview sRGB" : note == ColourNote::PlainInk ? glancelot::detail::kPlainInk : "Untagged source assumed sRGB"},
        {"sourceToken",verifiedToken},
        {"seen",initialRevision==finalRevision?fs_watch::seenMessage(finalRevision):QJsonObject{}},
        {"fileStamp", QStringLiteral("%1:%2").arg(initial.size).arg(initial.modified.toMSecsSinceEpoch())}}, image.size()));
    // Parent copies the immutable pixels before acknowledging. No original file handle is held here.
    if (!std::fgets(request, sizeof(request), stdin)) return 1;
    return 0;
}

// The pictures of one animation, or the pages of one document, for as long as the viewer has it open (animation_reader.hpp).
// Each request is a line, and each answer one with the id of its request. The end of stdin ends the process.
int animationServer(const QString& path) {
    if (onlineOnly(path)) return fail(glancelot::detail::kOnlineOnly);
    QImageReader::setAllocationLimit(256);
    glancelot::detail::AnimationReader reader(path);
    char line[4096]{};
    while (std::fgets(line, sizeof(line), stdin)) {
        QJsonParseError parseError;
        const auto request = QJsonDocument::fromJson(QByteArray(line), &parseError).object();
        if (parseError.error != QJsonParseError::NoError) return fail("Invalid animation request.");
        QJsonObject answer = reader.answer(request);
        answer["id"] = request.value("id");
        reply(std::move(answer));
    }
    return 0;
}

// DECODER-AHEAD. It loads the codecs and waits for its one request. Before that it knows no file, and after it it ends like any
// other decoder. Without a request it ends with the viewer, which closes its input.
int decodeAhead() {
    QImageReader::supportedImageFormats();
    QByteArray line;
    if (!readRequestLine(line)) return 0;
    const auto values = QJsonDocument::fromJson(line).object().value("arguments").toArray();
    QStringList arguments;
    for (const auto& value : values) {
        if (!value.isString()) return fail("Invalid request.");
        arguments << value.toString();
    }
    if (arguments.value(0) == "--opened") { openedVersion = arguments.value(1); arguments = arguments.mid(2); } // as in readOpened()
    const auto request = photoRequest(arguments);
    if (!request || request->edge <= 0 || !QDir::isAbsolutePath(request->path)) return fail("Invalid request.");
    return decodePhoto(*request);
}
// [--opened version] before a path, as above, or before --animation and one: a file that a person has opened and that has kept its mark.
int readOpened(const QStringList& arguments) {
    openedVersion = arguments.value(0);
    const QStringList asked = arguments.mid(1);
    if (asked.value(0) == "--animation") return asked.size() == 2 && QDir::isAbsolutePath(asked.at(1)) ? animationServer(asked.at(1)) : fail("Expected an absolute source path.");
    const auto request = photoRequest(asked);
    return request ? decodePhoto(*request) : fail("Expected one image path.");
}
}

int main(int argc, char** argv) {
#ifdef Q_OS_WIN
    SetDllDirectoryW(L""); // libraries come from the app and from Windows, as in app/main.cpp
#endif
    glancelot::detail::showOnlineOnlyFiles();
    const glancelot::diagnostics::Session diagnostics(glancelot::diagnostics::Process::Decoder);
    QCoreApplication app(argc, argv);
    QCoreApplication::setLibraryPaths({QLibraryInfo::path(QLibraryInfo::PluginsPath)}); // the plugins that ship with the app, whatever QT_PLUGIN_PATH says
    if (app.arguments().size() == 2 && app.arguments().at(1) == "--capabilities") { reply(glancelot::detail::capabilities()); return 0; } // D2
    if (app.arguments().size() == 2 && app.arguments().at(1) == "--thumbnail-server") return thumbnailServer();
    if (app.arguments().size() == 2 && app.arguments().at(1) == QLatin1String(glancelot::detail::sidecar_protocol::kArgument)) return glancelot::sidecar_server::run(); // C1B
    if (app.arguments().size() >= 2 && app.arguments().at(1) == "--source-revision") {
        if(app.arguments().size()!=3||!QDir::isAbsolutePath(app.arguments().at(2)))return fail("Expected an absolute source path.");
        reply({{"phase","revision"},{"sourceToken",fs_watch::probeSourceToken(app.arguments().at(2))}});
        return 0;
    }
    if (app.arguments().size() >= 2 && app.arguments().at(1) == "--animation") {
        if (app.arguments().size() != 3 || !QDir::isAbsolutePath(app.arguments().at(2))) return fail("Expected an absolute source path.");
        return animationServer(app.arguments().at(2));
    }
    if (app.arguments().size() == 2 && app.arguments().at(1) == QLatin1String(glancelot::detail::kAheadArgument)) return decodeAhead();
    if (app.arguments().size() >= 2 && app.arguments().at(1) == "--fetch") {
        if (app.arguments().size() != 3 || !QDir::isAbsolutePath(app.arguments().at(2))) return fail("Expected an absolute source path.");
        return fetchFile(app.arguments().at(2));
    }
    if (app.arguments().value(1) == "--opened") return readOpened(app.arguments().mid(2));
    const auto request = photoRequest(app.arguments().mid(1));
    if (!request) return fail("Expected one image path.");
    return decodePhoto(*request);
}
