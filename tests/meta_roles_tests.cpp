#include "glancelot/directory_entry_model.hpp"
#include "glancelot/directory_listing.hpp"
#include "glancelot/io_scheduler.hpp"
#include "glancelot/settings_file.hpp"
#include "glancelot/viewer_controller.hpp"
#include "budget_assert.hpp"
#include "meta_roles_test_support.hpp"
#include "../src/core/link_policy.hpp"
#include "perf_enum_test_support.hpp"
#include "settings_policy.hpp"
#include <QBuffer>
#include <QDeadlineTimer>
#include <QGuiApplication>
#include <QImage>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtConcurrent/QtConcurrentRun>
#include <limits>
#include <QtTest>
#include <algorithm>
#include <chrono>

// A2, docs/contracts/META-ROLES.md: the header reader, its cache, and the two sorts in every place that lists a folder.
using namespace glancelot;
namespace {
namespace fs = std::filesystem;
constexpr int kWait = 15000;
fs::path native(const QString& path) { return directory_scan::nativePath(path); }
qint64 wall(const char* text) { return QDateTime::fromString(QString(text), "yyyy-MM-dd HH:mm:ss.zzz").toUTC().isValid() ? QDateTime(QDate::fromString(QString(text).left(10), "yyyy-MM-dd"), QTime::fromString(QString(text).mid(11), "HH:mm:ss.zzz"), QTimeZone::UTC).toMSecsSinceEpoch() : -1; }
QByteArray day(int number) { return QString("2026:03:%1 10:00:00").arg(number, 2, 10, QChar('0')).toLatin1(); }
QStringList namesOf(const std::vector<fs::path>& files) { QStringList names; for (const auto& file : files) names << directory_scan::displayPath(file.filename()); return names; }
QStringList namesOf(const DirectoryEntryModel& model) { QStringList names; for (int i = 0; i < model.count(); ++i) if (model.kindAt(i) == "image") names << model.pathAt(i).section('/', -1); return names; }
// A little-endian TIFF with one directory of LONG values. The value of an XMP entry (0x02BC) is an offset from the packet, which is there twice.
QByteArray directory(const QList<QPair<quint16, quint32>>& entries, const QByteArray& packet) {
    Writer w{true, "II"}; w.number(42, 2); w.number(8, 4); w.number(quint32(entries.size()), 2);
    const quint32 data = 8 + 2 + quint32(entries.size()) * 12 + 4;
    for (const auto& [tag, value] : entries) { w.number(tag, 2); w.number(tag == 0x02BC ? 1 : 4, 2); w.number(tag == 0x02BC ? quint32(packet.size()) : 1, 4); w.number(tag == 0x02BC ? data + value : value, 4); }
    w.number(0, 4);
    return w.out + packet + QByteArray(64, ' ') + packet;
}
// Photos whose capture order is the reverse of their names, except for p5, which has no date.
struct Folder {
    QTemporaryDir dir;
    QString path;
    explicit Folder(int photos = 6) : path(dir.path()) {
        for (int i = 1; i <= photos; ++i) add(QString("p%1.jpg").arg(i), i == 5 ? QByteArray() : day(20 - i), QSize(100 * i, 100));
        for (int i = 1; i <= photos; ++i) settle(QString("p%1.jpg").arg(i));
    }
    // Windows brings a folder's own copy of a new file's size and time up to date later, and that would look like an edit. A fixed
    // time and one read do it now.
    void settle(const QString& name) const {
        std::error_code error;
        fs::last_write_time(native(dir.filePath(name)), fs::file_time_type::clock::now() - std::chrono::hours(1), error);
        QFile file(dir.filePath(name));
        if (error || !file.open(QIODevice::ReadOnly) || file.readAll().isEmpty()) qFatal("could not settle a test photo");
    }
    void add(const QString& name, const QByteArray& date, QSize size = QSize(100, 100)) const {
        Exif exif; exif.date = date;
        if (!writeFile(dir.filePath(name), jpeg(size, exifSegment(exif)))) qFatal("could not write a test photo");
    }
    QStringList sorted(const SortSpec& sort, bool* partial = nullptr) const { return namesOf(sortedImageFiles(native(path), sort, {}, nullptr, partial)); }
};
QString state(const DirectoryEntryModel& model, int row) { return model.data(model.index(row), DirectoryEntryModel::MetaStateRole).toString(); }
QStringList states(const DirectoryEntryModel& model) { QStringList all; for (int i = 0; i < model.count(); ++i) all << state(model, i); return all; }
const SortSpec kCaptured{SortKey::Captured}, kDimensions{SortKey::Dimensions};
const QStringList kByDate{"p6.jpg", "p4.jpg", "p3.jpg", "p2.jpg", "p1.jpg", "p5.jpg"}, kByName{"p1.jpg", "p2.jpg", "p3.jpg", "p4.jpg", "p5.jpg", "p6.jpg"};
struct Grid {
    DirectoryEntryModel model;
    explicit Grid(const QString& folder, const QString& key = "captured", bool descending = false) {
        model.setSort(key, descending); model.setActive(true); model.setDirectory(folder);
    }
    bool settled() const { return !model.loading() && !model.arriving() && !model.sortPending(); }
    bool settle() { return QTest::qWaitFor([&] { return settled(); }, kWait); }
};
#ifdef Q_OS_WIN
// Any program may set this flag, and Windows then fetches nothing. The files stay ordinary ones.
bool setRemote(const QString& path, bool remote) { return SetFileAttributesW(native(path).c_str(), remote ? FILE_ATTRIBUTE_OFFLINE : FILE_ATTRIBUTE_NORMAL); }
#endif
// Another date in the same number of bytes, with the old modified time: nothing in a listing shows it.
bool editUnseen(const Folder& folder, const QString& name, const QByteArray& date, QSize size) {
    const auto path = native(folder.dir.filePath(name));
    std::error_code error;
    const auto time = fs::last_write_time(path, error); const auto bytes = fs::file_size(path, error);
    folder.add(name, date, size);
    fs::last_write_time(path, time, error);
    return !error && fs::file_size(path, error) == bytes && fs::last_write_time(path, error) == time;
}
qsizetype distinct(QStringList paths) { paths.removeDuplicates(); return paths.size(); }
struct ConfigDir {
    QByteArray before = qgetenv("GLANCELOT_CONFIG_DIR"); bool had = qEnvironmentVariableIsSet("GLANCELOT_CONFIG_DIR");
    explicit ConfigDir(const QString& path) { qputenv("GLANCELOT_CONFIG_DIR", path.toUtf8()); }
    ~ConfigDir() { if (had) qputenv("GLANCELOT_CONFIG_DIR", before); else qunsetenv("GLANCELOT_CONFIG_DIR"); }
};
// Background slots in use by something else.
struct BusySlots {
    QList<quint64> ids;
    explicit BusySlots(const QString& path) { for (auto id = allocateIoJobId(); IoScheduler::instance().tryAdmit(id, JobPriority::Prefetch, 1, path); id = allocateIoJobId()) ids << id; }
    ~BusySlots() { release(); }
    void release() { for (const auto id : std::exchange(ids, {})) IoScheduler::instance().release(id); }
};
}

class MetaRolesTests : public QObject {
    Q_OBJECT
private slots:
    void init() {
        IoScheduler::instance().reset();
        installSortKeyReader(); MetadataKeyCache::instance().clear(); detail::forgetSortKeys(); detail::setMetaReadSeam({}); setRatingOverlay({});
    }

    // ---- The reader
    void readsTheHeader_data() {
        QTest::addColumn<QByteArray>("bytes"); QTest::addColumn<int>("state"); QTest::addColumn<qint64>("captured"); // -1: none
        QTest::addColumn<int>("offset"); QTest::addColumn<QSize>("size"); QTest::addColumn<int>("rating");           // -100: none
        const auto row = [](const char* name, const QByteArray& bytes, MetaState state, qint64 captured = -1, QSize size = QSize(0, 0), int rating = -100, int offset = -100) {
            QTest::newRow(name) << bytes << int(state) << captured << offset << size << rating;
        };
        const auto ready = MetaState::Ready;
        const QSize size(400, 300), turned(300, 400);
        const QByteArray date = "2026:03:29 02:30:05"; // in the hour that summer time skips in Europe
        const auto at = wall("2026-03-29 02:30:05.000");
        Exif dated; dated.date = date;
        Exif all = dated; all.subsecond = "25"; all.offset = "-03:30";
        row("a date with fraction and offset", jpeg(size, exifSegment(all)), ready, at + 250, size, -100, -210);
        Exif big = all; big.little = false;
        row("big-endian", jpeg(size, exifSegment(big)), ready, at + 250, size, -100, -210);
        row("no metadata", jpeg(size), ready, -1, size);
        for (int orientation : {1, 3, 6, 8, 5}) {
            Exif e; e.orientation = orientation;
            row(qPrintable(QString("orientation %1").arg(orientation)), jpeg(size, exifSegment(e)), ready, -1, orientation < 5 ? size : turned);
        }
        for (const char* bad : {"0000:00:00 00:00:00", "    :  :     :  :  ", "2026:02:30 10:00:00", "2026:03:01 24:00:00", "2026:03"}) {
            Exif e; e.date = bad;
            row(qPrintable(QString("no date: '%1'").arg(bad)), jpeg(size, exifSegment(e)), ready, -1, size);
        }
        for (int rating : {-1, 0, 3, 5}) {
            Exif e; e.rating = rating;
            row(qPrintable(QString("EXIF rating %1").arg(rating)), jpeg(size, exifSegment(e)), ready, -1, size, rating);
        }
        Exif outOfRange; outOfRange.rating = 99;
        row("EXIF rating 99", jpeg(size, exifSegment(outOfRange)), ready, -1, size);
        Exif two; two.rating = 2;
        row("XMP rating as an attribute", jpeg(size, xmpSegment("<rdf:Description xmp:RatingX=\"1\" xmp:Rating = '4'/>")), ready, -1, size, 4);
        row("XMP rating as an element, before EXIF's", jpeg(size, exifSegment(two) + xmpSegment("<xmp:Rating>-1</xmp:Rating>")), ready, -1, size, -1);
        row("XMP rating that is no number", jpeg(size, exifSegment(two) + xmpSegment("<xmp:Rating></xmp:Rating> xmp:Rating")), ready, -1, size, 2);
        QImage picture(size, QImage::Format_RGB32); picture.fill(Qt::darkCyan);
        for (const char* format : {"png", "tiff", "webp", "bmp"}) {
            QByteArray bytes; QBuffer buffer(&bytes); buffer.open(QIODevice::WriteOnly);
            // A small one: libtiff writes the directory after the pixels, and only the first 64 KiB are read.
            if (picture.scaled(40, 30).save(&buffer, format)) row(format, bytes, ready, -1, QSize(40, 30));
        }
        row("TIFF with a date", tiffBlock(all, size), ready, at + 250, size, -100, -210);
        row("GIF", QByteArray("GIF89a\x90\1\x2C\1\0\0\0", 13), ready, -1, size);
        const auto chunk = [](const QByteArray& type, const QByteArray& data) { Writer w{false, {}}; w.number(quint32(data.size()), 4); return w.out + type + data + QByteArray(4, '\0'); };
        Writer ihdr{false, {}}; ihdr.number(400, 4); ihdr.number(300, 4);
        Exif png = dated; png.orientation = 6;
        row("PNG with eXIf and XMP", QByteArray("\x89PNG\r\n\x1A\n", 8) + chunk("IHDR", ihdr.out + QByteArray("\x08\2\0\0\0", 5)) + chunk("eXIf", tiffBlock(png))
            + chunk("iTXt", QByteArray("XML:com.adobe.xmp\0\0\0\0\0", 22) + "<x xmp:Rating=\"5\"/>"), ready, at, turned, 5);
        // An editor resized these and left the camera's numbers in EXIF.
        const QByteArray old = tiffBlock(dated, QSize(6000, 4000));
        row("PNG with an old size in EXIF", QByteArray("\x89PNG\r\n\x1A\n", 8) + chunk("IHDR", ihdr.out + QByteArray("\x08\2\0\0\0", 5)) + chunk("eXIf", old), ready, at, size);
        const auto part = [](const QByteArray& type, const QByteArray& data) { Writer w; w.number(quint32(data.size()), 4); return type + w.out + data + QByteArray(data.size() % 2, '\0'); };
        Writer canvas; canvas.number(8, 4); canvas.number(399, 3); canvas.number(299, 3);
        const QByteArray webp = "WEBP" + part("VP8X", canvas.out) + part("EXIF", old);
        Writer riff; riff.number(quint32(webp.size()), 4);
        row("WebP with an old size in EXIF", "RIFF" + riff.out + webp, ready, at, size);
        row("JPEG with an old size in EXIF, the frame past the limit", jpeg(size, segment(0xE1, QByteArray("Exif\0\0", 6) + old) + segment(0xE2, QByteArray(40 * 1024, 'x')) + segment(0xE2, QByteArray(40 * 1024, 'x'))), ready, at);
        const QByteArray padded = "WEBP" + part("VP8X", canvas.out) + part("ICCP", "odd") + part("EXIF", old);
        Writer longer; longer.number(quint32(padded.size()), 4);
        row("WebP with a chunk of odd length", "RIFF" + longer.out + padded, ready, at, size);
        // Each block has one XMP packet, and a directory some dozens of entries. Only the first packet and the first 1,024 entries count.
        const QByteArray rated = "<x xmp:Rating=\"5\"/>", plain = QByteArray("<x a=\"1\"/>").leftJustified(rated.size());
        row("two XMP packets, the rating in the first", directory({{0x0100, 400}, {0x0101, 300}, {0x02BC, 0}, {0x02BC, 1}}, rated), ready, -1, size, 5);
        row("two XMP packets, the rating in the second", directory({{0x0100, 400}, {0x0101, 300}, {0x02BC, 0}, {0x02BC, quint32(plain.size())}}, plain).replace(QByteArray(64, ' ') + plain, rated), ready, -1, size);
        QList<QPair<quint16, quint32>> many(1022, {0x9999, 0});
        many << QPair<quint16, quint32>{0x0100, 400} << QPair<quint16, quint32>{0x0101, 300} << QPair<quint16, quint32>{0x0101, 9};
        row("a directory of 1,025 entries", directory(many, rated), ready, -1, size);
        // Damage: nothing from such a file is trusted.
        const QByteArray good = jpeg(size, exifSegment(dated));
        row("a truncated APP1", good.left(60), MetaState::Failed);
        Exif cyclic = dated; cyclic.fault = Exif::ExifIsMain;
        row("a cyclic directory", jpeg(size, exifSegment(cyclic)), MetaState::Failed);
        Exif outside = dated; outside.fault = Exif::MainOutside;
        row("a directory outside the block", jpeg(size, exifSegment(outside)), MetaState::Failed);
        outside.fault = Exif::DateOutside;
        row("a date outside the block", jpeg(size, exifSegment(outside)), MetaState::Failed);
        row("a JPEG without a frame", QByteArray("\xFF\xD8\xFF\xD9", 4), MetaState::Failed);
        row("no picture", "hello, world", MetaState::Unavailable);
        row("an empty file", "", MetaState::Unavailable);
        // The read limit: what is behind it doesn't count, whatever it says, and is no damage.
        const QByteArray filler = segment(0xE2, QByteArray(50 * 1024, 'x'));
        row("metadata of 100 KiB before the date", jpeg(size, filler + filler + exifSegment(dated)), MetaState::Unavailable);
        Exif sized = dated; sized.size = size; sized.orientation = 6;
        row("the frame past the limit, with the camera's numbers", jpeg(QSize(9, 9), exifSegment(sized) + filler + filler), ready, at, turned);
        row("an EXIF block across the limit", jpeg(size, filler + segment(0xE1, QByteArray("Exif\0\0", 6) + tiffBlock(dated) + QByteArray(30 * 1024, ' '))), ready, at);
    }
    void readsTheHeader() {
        QFETCH(QByteArray, bytes); QFETCH(int, state); QFETCH(qint64, captured); QFETCH(int, offset); QFETCH(QSize, size); QFETCH(int, rating);
        QTemporaryDir dir;
        const QString path = dir.filePath("photo.jpg"); // the bytes decide, not the name
        QVERIFY(writeFile(path, bytes));
        const auto keys = readMetaKeys(path, {});
        QCOMPARE(int(keys.state), state);
        QCOMPARE(keys.captureTime.value_or(-1), captured);
        QCOMPARE(int(keys.captureOffsetMinutes.value_or(-100)), offset);
        QCOMPARE(QSize(int(keys.pixelWidth), int(keys.pixelHeight)), size);
        QCOMPARE(int(keys.rating.value_or(-100)), rating);
        // A byte past the limit never changes the answer.
        QVERIFY(writeFile(path, bytes.leftJustified(MetaKeys::kMaxReadBytes, '\0') + "a"));
        const auto one = readMetaKeys(path, {});
        QVERIFY(writeFile(path, bytes.leftJustified(MetaKeys::kMaxReadBytes, '\0') + jpeg(QSize(7, 7), exifSegment({.date = "2001:01:01 00:00:00"}))));
        QVERIFY(bytes.size() > MetaKeys::kMaxReadBytes || readMetaKeys(path, {}) == one);
    }
    // Whether "no rating" means that there is none. Whoever writes a rating beside the photo relies on it.
    void whetherTheRatingIsKnown_data() {
        QTest::addColumn<QByteArray>("bytes"); QTest::addColumn<bool>("known"); QTest::addColumn<int>("rating"); // -100: none
        QTest::addColumn<int>("stars");         // OwnStars: what the file says about them, C2B
        const auto row = [](const char* name, const QByteArray& bytes, bool known, int rating = -100, std::optional<OwnStars> stars = {}) {
            QTest::newRow(name) << bytes << known << rating << int(stars.value_or(rating > 0 ? OwnStars::Some : OwnStars::None));
        };
        constexpr auto unreadable = OwnStars::Unreadable, notSearched = OwnStars::NotSearched;
        const QSize size(400, 300);
        Exif rated, odd, dated;
        rated.rating = 3; odd.rating = 99; dated.date = "2026:03:01 10:00:00";
        const QByteArray filler = segment(0xE2, QByteArray(50 * 1024, 'x')), five = "<x xmp:Rating=\"5\"/>";
        const auto chunk = [](const QByteArray& type, const QByteArray& data) { Writer w{false, {}}; w.number(quint32(data.size()), 4); return w.out + type + data + QByteArray(4, '\0'); };
        const auto png = [&](const QByteArray& chunks) { return QByteArray("\x89PNG\r\n\x1A\n", 8) + chunk("IHDR", QByteArray("\0\0\1\x90\0\0\1\x2C\x08\2\0\0\0", 13)) + chunks + chunk("IEND", {}); };
        const auto part = [](const QByteArray& type, const QByteArray& data) { Writer w; w.number(quint32(data.size()), 4); return type + w.out + data + QByteArray(data.size() % 2, '\0'); };
        const auto webp = [&](const QByteArray& parts) { Writer w; w.number(quint32(parts.size() + 4), 4); return "RIFF" + w.out + "WEBP" + parts; };
        const auto text = [](const QByteArray& packet) { return QByteArray("XML:com.adobe.xmp\0\0\0\0\0", 22) + packet; };
        row("JPEG, none", jpeg(size, exifSegment(dated) + xmpSegment("<x/>")), true);
        row("JPEG, EXIF", jpeg(size, exifSegment(rated)), true, 3);
        row("JPEG, XMP, and the frame past the limit", jpeg(size, xmpSegment(five) + filler + filler), true, 5);
        row("TIFF, none", tiffBlock(dated), true);
        row("TIFF, EXIF", tiffBlock(rated), true, 3);
        row("TIFF, its Exif directory behind the limit", directory({{0x0100, 400}, {0x8769, 70000}}, {}).leftJustified(80000, '\0'), true);
        row("PNG, none", png(chunk("IDAT", "x")), true);
        row("PNG, XMP behind the pixels", png(chunk("IDAT", "x") + chunk("iTXt", text(five))), true, 5);
        row("WebP, none", webp(part("VP8L", "12345")), true);
        row("WebP, XMP behind the pixels", webp(part("VP8L", "12345") + part("XMP ", five)), true, 5);

        row("CR3, a damaged one", QByteArray("\0\0\0\x18" "ftypcrx \0\0\0\1crx isom", 24) + five, false, -100, unreadable);
        row("RAF, a damaged one", "FUJIFILMCCD-RAW " + five, false, -100, unreadable);
        row("ORF, a damaged one", QByteArray("IIRO\x08\0\0\0", 8) + five, false, -100, unreadable);
        row("GIF", QByteArray("GIF89a\x90\1\x2C\1\0\0\0", 13) + five, false);
        row("no picture", "hello, world", false, -100, notSearched);
        row("JPEG, XMP behind the limit", jpeg(size, exifSegment(rated) + filler + filler + xmpSegment(five)), false, 3);
        row("JPEG, the frame past the limit", jpeg(size, filler + filler), false, -100, unreadable);
        row("JPEG, a long XMP packet in two parts", jpeg(size, xmpSegment("<x/>") + segment(0xE1, QByteArray("http://ns.adobe.com/xmp/extension/\0", 35) + five)), false, -100, unreadable);
        row("JPEG, another prefix", jpeg(size, xmpSegment("<x xap:Rating=\"5\"/>")), false, -100, unreadable);
        row("JPEG, no whole number", jpeg(size, xmpSegment("<x xmp:Rating=\"3.5\"/>")), false, -100, unreadable);
        QByteArray wide;
        for (const char c : five) wide += QByteArray(1, c) + '\0';
        row("TIFF, XMP as UTF-16", directory({{0x0100, 400}, {0x02BC, 0}}, five).replace(five, wide.left(five.size())), false, -100, unreadable);
        row("JPEG, EXIF 99", jpeg(size, exifSegment(odd)), false, -100, unreadable);
        row("JPEG, a damaged one", QByteArray("\xFF\xD8\xFF\xD9", 4), false, -100, unreadable);
        row("TIFF, only a percentage", directory({{0x0100, 400}, {0x4749, 80}}, {}), false, -100, unreadable);
        row("TIFF, its directory behind the limit", QByteArray("II*\0\x70\x11\1\0", 8).leftJustified(80000, '\0'), false, -100, unreadable); // at 70000
        row("PNG, XMP past the limit", png(chunk("IDAT", QByteArray(70 * 1024, 'x')) + chunk("iTXt", text(five))), false);
        row("PNG, compressed XMP", png(chunk("iTXt", QByteArray("XML:com.adobe.xmp\0\1\0\0\0", 22) + "zzz")), false, -100, unreadable);
        row("PNG, as ImageMagick's text", png(chunk("zTXt", QByteArray("Raw profile type xmp\0\0", 22) + "zzz")), false, -100, unreadable);
        row("WebP, XMP past the limit", webp(part("VP8L", QByteArray(70 * 1024, 'x')) + part("XMP ", five)), false);

        // C2B: whether it has stars that can't be read, or nobody looked, or nothing points to any.
        const auto header = [&](const char* start, int length) { return QByteArray(start).leftJustified(length, '\0') + five; };
        row("CR3", QByteArray("\0\0\0\x18" "ftypcrx \0\0\0\1crx isom\0\0\0\x1B" "free", 32) + five, false, -100, notSearched);
        row("RAF", header("FUJIFILMCCD-RAW 0201", 92), false, -100, notSearched);
        row("ORF", header("IIRO\x08", 14), false, -100, notSearched);
        row("RW2", header("IIU", 4).first(4) + header("\x08", 10), false, -100, notSearched);
        Exif none, rejected;
        none.rating = 0; rejected.rating = -1;
        row("JPEG, EXIF 0", jpeg(size, exifSegment(none)), true, 0);
        row("JPEG, EXIF 0 and an XMP rating that is no whole number", jpeg(size, exifSegment(none) + xmpSegment("<x xmp:Rating=\"3.5\"/>")), false, 0, unreadable);
        row("JPEG, a rejection", jpeg(size, exifSegment(rejected)), true, -1);
        row("JPEG, a rejection in XMP, and stars in EXIF", jpeg(size, exifSegment(rated) + xmpSegment("<x xmp:Rating=\"-1\"/>")), true, -1, OwnStars::Some);
        row("JPEG, a rejection in XMP, and 99 in EXIF", jpeg(size, exifSegment(odd) + xmpSegment("<x xmp:Rating=\"-1\"/>")), true, -1, unreadable);
        row("JPEG, a rejection in XMP and in EXIF", jpeg(size, exifSegment(rejected) + xmpSegment("<x xmp:Rating=\"-1\"/>")), true, -1);
        const QByteArray wideProfile(70 * 1024, 'x');
        row("PNG, the pixels past the limit", png(chunk("iCCP", wideProfile) + chunk("IDAT", "x")), false, -100, unreadable);
        row("PNG, a text across the limit", png(chunk("IDAT", "x") + chunk("iTXt", text(wideProfile + five))), false, -100, unreadable);
        const auto announces = [&](char what) { return part("VP8X", QByteArray(1, what) + QByteArray("\0\0\0\x8F\1\0\x2B\1\0", 9)) + part("VP8L", wideProfile); };
        row("WebP, its XMP announced and past the limit", webp(announces(4) + part("XMP ", five)), false, -100, unreadable);
        row("WebP, its EXIF announced and past the limit", webp(announces(8) + part("EXIF", tiffBlock(rated))), false, -100, unreadable);
        row("WebP, nothing announced", webp(announces(16)), false);
    }
    void whetherTheRatingIsKnown() {
        QFETCH(QByteArray, bytes); QFETCH(bool, known); QFETCH(int, rating); QFETCH(int, stars);
        QTemporaryDir dir;
        const QString path = dir.filePath("photo.jpg");
        QVERIFY(writeFile(path, bytes));
        const auto keys = readMetaKeys(path, {});
        QCOMPARE(keys.ratingKnown, known);
        QCOMPARE(int(keys.rating.value_or(-100)), rating);
        QCOMPARE(int(keys.ownRating.value_or(-100)), rating);
        QCOMPARE(int(keys.ownStars), stars);
    }
    void everyCutOfAHeaderIsSafe() {
        Exif exif; exif.date = "2026:03:01 10:00:00"; exif.offset = "+01:00"; exif.subsecond = "123"; exif.rating = 3; exif.orientation = 6;
        const QByteArray whole = jpeg(QSize(40, 30), exifSegment(exif) + xmpSegment("<x xmp:Rating=\"5\"/>"));
        QTemporaryDir dir;
        const QString path = dir.filePath("cut.jpg");
        for (int size = 0; size < whole.size() - 2; ++size) {
            QVERIFY(writeFile(path, whole.left(size)));
            const auto keys = readMetaKeys(path, {});
            // Up to the end of the frame the file is damaged; before the second byte it is nothing.
            if (size < whole.size() - 12) QVERIFY2(keys.state == (size < 2 ? MetaState::Unavailable : MetaState::Failed) && !keys.captureTime && !keys.pixelWidth, qPrintable(QString::number(size)));
        }
    }
    void aStoppedReadKeepsAnOrdinaryHeader() {
        const Folder folder(1);
        const QList<QPair<quint16, quint32>> many(1000, {0x0100, 400});
        QVERIFY(writeFile(folder.dir.filePath("many.tif"), directory(many, {})));
        ReadGate gate;
        for (const auto& [name, state] : {std::pair("p1.jpg", MetaState::Ready), std::pair("many.tif", MetaState::Unrequested)}) {
            std::stop_source stop;
            gate.onRead([&](const QString&) { stop.request_stop(); }); // the file is being opened
            QCOMPARE(int(readMetaKeys(folder.dir.filePath(name), stop.get_token()).state), int(state));
        }
        gate.onRead({});
    }
    void aMissingFileFails() { const auto keys = readMetaKeys("/no/such/photo.jpg", {}); QCOMPARE(int(keys.state), int(MetaState::Failed)); QVERIFY(!keys.ratingKnown); QCOMPARE(int(keys.ownStars), int(OwnStars::Unreadable)); }

    // ---- The cache
    void theCacheIsBoundedAndKnowsItsRevision() {
        auto& cache = MetadataKeyCache::instance();
        MetaKeys keys; keys.state = MetaState::Ready; keys.pixelWidth = keys.pixelHeight = 5;
        cache.store("a", 10, 20, keys);
        QCOMPARE(cache.find("a", 10, 20), std::optional(keys));
        QVERIFY(!cache.find("a", 11, 20) && !cache.find("a", 10, 21) && !cache.find("b", 10, 20));
        cache.invalidate("a");
        QVERIFY(!cache.find("a", 10, 20));
        cache.store("oldest", 1, 1, keys); cache.store("used", 1, 1, keys);
        for (std::size_t i = 0; i < MetadataKeyCache::kMaxEntries - 1; ++i) { if (i == 5) QVERIFY(cache.find("used", 1, 1)); cache.store(QString::number(i), 1, 1, keys); }
        QCOMPARE(cache.size(), MetadataKeyCache::kMaxEntries);
        QVERIFY(cache.find("used", 1, 1)); QVERIFY(!cache.find("oldest", 1, 1));
    }

    // ---- The order
    void theOrderItself() {
        const auto meta = [](std::optional<int> captured, quint32 w = 0, quint32 h = 0) {
            FileMeta m; m.known = true; m.capturedKnown = captured.has_value(); m.captured = captured.value_or(0); m.pixelWidth = w; m.pixelHeight = h; m.dimensionsKnown = w > 0; return m;
        };
        for (const bool descending : {false, true}) {
            const SortSpec captured{SortKey::Captured, descending}, dimensions{SortKey::Dimensions, descending};
            const auto before = [](const SortSpec& sort, const char* a, const FileMeta& ma, const char* b, const FileMeta& mb) {
                const bool forward = fileSortBefore(sort, a, ma, b, mb), back = fileSortBefore(sort, b, mb, a, ma);
                return forward && !back;
            };
            QVERIFY(before(captured, descending ? "a" : "b", meta(descending ? 2 : 1), descending ? "b" : "a", meta(descending ? 1 : 2)));
            QVERIFY(before(captured, "z", meta(1), "a", meta({})));                 // missing is last both ways
            QVERIFY(before(captured, "p2", meta(1), "p10", meta(1)));               // a tie is by natural name both ways
            QVERIFY(before(captured, "p2", meta({}), "p10", meta({})));
            const auto little = meta({}, 30, 10), large = meta({}, 20, 20), wide = meta({}, 60, 10), tall = meta({}, 10, 60);
            QVERIFY(before(dimensions, "a", descending ? large : little, "b", descending ? little : large)); // by area
            QVERIFY(before(dimensions, "b", descending ? wide : tall, "a", descending ? tall : wide));     // then by width
            QVERIFY(before(dimensions, "z", little, "a", meta({}))); QVERIFY(before(dimensions, "p2", little, "p10", little));
            const auto huge = meta({}, 70000, 70000), other = meta({}, 60000, 60000); // 4.9 * 10^9 needs more than 32 bits
            QVERIFY(before(dimensions, "a", descending ? huge : other, "b", descending ? other : huge));
        }
    }
    void withoutAReaderTheOrderIsNatural() {
        const Folder folder;
        setDefaultSortKeyReader({});
        bool partial = true;
        for (const auto key : {SortKey::Captured, SortKey::Dimensions}) for (const bool descending : {false, true}) QCOMPARE(folder.sorted({key, descending}, &partial), kByName);
        QVERIFY(!partial);
    }
    void everyListingHasTheSameOrder_data() {
        QTest::addColumn<QString>("key"); QTest::addColumn<bool>("descending"); QTest::addColumn<QStringList>("expected");
        QTest::newRow("captured") << "captured" << false << kByDate;
        QTest::newRow("captured, reversed") << "captured" << true << QStringList{"p1.jpg", "p2.jpg", "p3.jpg", "p4.jpg", "p6.jpg", "p5.jpg"};
        QTest::newRow("dimensions") << "dimensions" << false << kByName;
        QTest::newRow("dimensions, reversed") << "dimensions" << true << QStringList{"p6.jpg", "p5.jpg", "p4.jpg", "p3.jpg", "p2.jpg", "p1.jpg"};
    }
    void everyListingHasTheSameOrder() {
        QFETCH(QString, key); QFETCH(bool, descending); QFETCH(QStringList, expected);
        const Folder folder;
        QVERIFY(QDir(folder.path).mkdir("a folder")); QVERIFY(writeFile(folder.dir.filePath("z.txt"), "x"));
        const SortSpec sort{key == "captured" ? SortKey::Captured : SortKey::Dimensions, descending};
        QCOMPARE(folder.sorted(sort), expected);
        const auto listing = listDirectory(native(folder.path), sort);
        std::vector<fs::path> images;
        for (const auto& entry : listing.entries) if (entry.kind == EntryKind::Image) images.push_back(entry.path);
        QCOMPARE(namesOf(images), expected); QVERIFY(!listing.sortPartial);
        Grid grid(folder.path, key, descending);
        QVERIFY(grid.settle());
        QCOMPARE(namesOf(grid.model), expected); QVERIFY(!grid.model.sortPartial());
        QCOMPARE(grid.model.kindAt(0), QString("folder")); QCOMPARE(grid.model.pathAt(grid.model.count() - 1).section('/', -1), QString("z.txt")); // no key: last
        Navigator navigator; std::error_code error;
        navigator.setSort(sort);
        QVERIFY(navigator.open(native(folder.dir.filePath(expected.first())), error));
        QStringList stepped{expected.first()};
        while (const auto next = navigator.step(1)) stepped << directory_scan::displayPath(next->filename());
        QCOMPARE(stepped, expected);
    }
    void equalValuesGoByName_data() { QTest::addColumn<bool>("descending"); QTest::newRow("up") << false; QTest::newRow("down") << true; }
    void equalValuesGoByName() {
        QFETCH(bool, descending);
        const Folder folder(0);
        // More than a sort keeps in order by itself, listed by the system in another order than the natural one.
        QStringList expected;
        for (int i = 1; i <= 60; ++i) { expected << QString("p%1.jpg").arg(i); folder.add(expected.last(), i % 3 ? day(5) : QByteArray()); }
        std::stable_partition(expected.begin(), expected.end(), [](const QString& name) { return QStringView(name).sliced(1).chopped(4).toInt() % 3 != 0; });
        const SortSpec sort{SortKey::Captured, descending};
        QCOMPARE(folder.sorted(sort), expected);
        std::vector<fs::path> listed;
        for (const auto& entry : listDirectory(native(folder.path), sort).entries) listed.push_back(entry.path);
        QCOMPARE(namesOf(listed), expected);
        Grid grid(folder.path, "captured", descending); QVERIFY(grid.settle());
        QCOMPARE(namesOf(grid.model), expected);
    }
    void aStepIntoAnotherFolderKeepsTheOrder() {
        QTemporaryDir root;
        for (const char* name : {"a", "b"}) {
            QVERIFY(QDir(root.path()).mkdir(name));
            for (int i = 1; i <= 3; ++i) { Exif e; e.date = day(20 - i); QVERIFY(writeFile(root.filePath(QString("%1/p%2.jpg").arg(name).arg(i)), jpeg(QSize(9, 9), exifSegment(e)))); }
        }
        std::error_code error;
        Navigator navigator; navigator.setSort(kCaptured); navigator.setBoundary(BoundaryMode::ContinueTree);
        QVERIFY(navigator.open(native(root.filePath("a/p1.jpg")), error)); QVERIFY(navigator.setRoot(native(root.path())));
        Navigator ahead = navigator, jump = navigator; // as lookahead and a folder jump copy it
        for (auto* each : {&navigator, &ahead}) {
            const auto next = each->step(1);
            QVERIFY(next); QCOMPARE(*next, native(root.filePath("b/p3.jpg"))); QCOMPARE(namesOf(each->snapshot().files), (QStringList{"p3.jpg", "p2.jpg", "p1.jpg"}));
        }
        QVERIFY(jump.folder(1)); QCOMPARE(jump.snapshot().current, native(root.filePath("b/p1.jpg"))); // a jump lands on the natural first photo (NAV-02)
        QCOMPARE(namesOf(jump.snapshot().files), (QStringList{"p3.jpg", "p2.jpg", "p1.jpg"}));
    }
    void aDeletedPhotoKeepsItsPlace() {
        const Folder folder;
        Navigator navigator; std::error_code error; navigator.setSort(kCaptured);
        QVERIFY(navigator.open(native(folder.dir.filePath("p3.jpg")), error)); QVERIFY(QFile::remove(folder.dir.filePath("p3.jpg")));
        const auto next = navigator.step(1);
        QVERIFY(next); QCOMPARE(directory_scan::displayPath(next->filename()), QString("p2.jpg"));
    }

    // ---- One pass per folder
    void laterListingsReadNothing() {
        const Folder folder;
        ReadGate gate;
        QCOMPARE(folder.sorted(kCaptured), kByDate); QCOMPARE(gate.reads(), 6);
        Navigator navigator; std::error_code error; navigator.setSort(kDimensions);
        QVERIFY(navigator.open(native(folder.dir.filePath("p1.jpg")), error)); while (navigator.step(1)) {}
        Grid grid(folder.path); QVERIFY(grid.settle());
        QCOMPARE(gate.reads(), 6);
        MetadataKeyCache::instance().clear(); // the pass has its own record
        QCOMPARE(folder.sorted(kCaptured), kByDate); QCOMPARE(gate.reads(), 6);
        folder.add("p1.jpg", day(1)); folder.add("p7.jpg", day(2), QSize(1000, 2));
        QCOMPARE(folder.sorted(kCaptured), (QStringList{"p1.jpg", "p7.jpg", "p6.jpg", "p4.jpg", "p3.jpg", "p2.jpg", "p5.jpg"}));
        QCOMPARE(gate.reads(), 8);
    }
    void photosAreReadInNameOrder_data() { QTest::addColumn<int>("by"); QTest::newRow("grid") << 0; QTest::newRow("listing") << 1; QTest::newRow("traversal") << 2; }
    void photosAreReadInNameOrder() { // so that a partial order doesn't depend on the file system or on who lists first
        QFETCH(int, by);
        const Folder folder(0);
        folder.add("p1.jpg", day(20)); folder.add("p2.jpg", day(19)); folder.add("p10.jpg", day(1));
        const SeamScope source(nullptr);
        directory_scan::testSeam.tuning.patienceMs = 600000;
        directory_scan::testSeam.enumerator = [](const fs::path& directory, bool hidden, std::stop_token cancel, std::size_t limit, const directory_scan::Sink& sink) {
            std::vector<DirectoryEntry> found;
            const auto outcome = directory_scan::enumerate(directory, hidden, cancel, limit, [&](DirectoryEntry&& entry) { found.push_back(std::move(entry)); return true; });
            std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return naturalLess(b.path, a.path); }); // the worst order
            for (auto& entry : found) if (!sink(std::move(entry))) break;
            return outcome;
        };
        ReadGate gate(false, 2); gate.allow(2);
        QStringList order;
        std::optional<Grid> grid;
        if (by == 0) { grid.emplace(folder.path); QVERIFY(grid->settle()); order = namesOf(grid->model); }
        else if (by == 1) { for (const auto& entry : listDirectory(native(folder.path), kCaptured).entries) order << directory_scan::displayPath(entry.path.filename()); }
        else order = folder.sorted(kCaptured);
        QCOMPARE(order, (QStringList{"p2.jpg", "p1.jpg", "p10.jpg"}));
        QCOMPARE(gate.paths().first(2), (QStringList{folder.dir.filePath("p1.jpg"), folder.dir.filePath("p2.jpg")}));
    }
    void oneFileTimeIsOneTime() {
        const auto second = std::chrono::floor<std::chrono::seconds>(fs::file_time_type::clock::now().time_since_epoch());
        const auto ticks = std::int64_t(std::chrono::duration_cast<fs::file_time_type::duration>(second).count());
        const std::int64_t offsets[]{-1, 0, 1}; // around a millisecond's end, where a conversion that wavers shows
        for (const auto offset : offsets) for (int i = 0; i < 2000; ++i)
            QCOMPARE(directory_scan::modifiedMs({ticks + offset, 1, true}) % 1000, offset < 0 ? 999 : 0);
    }
    void theGridAndTraversalShareAPass() {
        const Folder folder;
        ReadGate gate(false, 3);
        Grid grid(folder.path);
        QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 1, kWait);
        bool partial = false;
        auto traversal = QtConcurrent::run([&] { return folder.sorted(kCaptured, &partial); });
        QTRY_COMPARE_WITH_TIMEOUT(detail::listingsWaiting(), 2, kWait);
        gate.allow(3);
        QTRY_VERIFY_WITH_TIMEOUT(traversal.isFinished(), kWait); QVERIFY(grid.settle());
        const QStringList expected{"p3.jpg", "p2.jpg", "p1.jpg", "p4.jpg", "p5.jpg", "p6.jpg"}; // p4 to p6 were not read
        QCOMPARE(traversal.result(), expected); QCOMPARE(namesOf(grid.model), expected);
        QVERIFY(partial && grid.model.sortPartial());
    }
    void aPartialOrderChangesOnceMore() {
        const Folder folder;
        ReadGate gate(false, 2);
        gate.allow(2);
        Grid grid(folder.path); QVERIFY(grid.settle());
        const QStringList partial{"p2.jpg", "p1.jpg", "p3.jpg", "p4.jpg", "p5.jpg", "p6.jpg"};
        QCOMPARE(namesOf(grid.model), partial); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 3, kWait); // p3, in the background
        // Two more are read, and something else learns the date of p6. Steps and refreshes still agree with the grid.
        gate.allow(2); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 5, kWait);
        const auto listed = listDirectory(native(folder.path), {});
        MetaKeys keys; keys.captureTime = 1; keys.state = MetaState::Ready;
        for (const auto& entry : listed.entries) if (entry.path.filename() == "p6.jpg") MetadataKeyCache::instance().store(directory_scan::keyFor(folder.dir.filePath("p6.jpg")), entry.meta.size, entry.meta.modified, keys);
        Navigator navigator; std::error_code error; navigator.setSort(kCaptured);
        QVERIFY(navigator.open(native(folder.dir.filePath("p2.jpg")), error)); while (navigator.step(1)) {}
        QCOMPARE(namesOf(navigator.snapshot().files), partial); QVERIFY(navigator.sortPartial());
        grid.model.refresh(); QVERIFY(grid.settle());
        QCOMPARE(namesOf(grid.model), partial); QVERIFY(grid.model.sortPartial());
        grid.model.select(2);
        QSignalSpy resets(&grid.model, &QAbstractItemModel::modelReset), layouts(&grid.model, &QAbstractItemModel::layoutChanged);
        gate.open();
        QTRY_VERIFY_WITH_TIMEOUT(!grid.model.sortPartial() && grid.settled(), kWait);
        QCOMPARE(namesOf(grid.model), kByDate); QCOMPARE(resets.count(), 0); QCOMPARE(layouts.count(), 1); QCOMPARE(gate.reads(), 5);
        QCOMPARE(grid.model.pathAt(grid.model.cursorRow()).section('/', -1), QString("p3.jpg")); QCOMPARE(grid.model.selectedCount(), 1);
        QVERIFY(navigator.step(1)); QCOMPARE(directory_scan::displayPath(navigator.snapshot().current.filename()), QString("p4.jpg")); QCOMPARE(namesOf(navigator.snapshot().files), kByDate); QVERIFY(!navigator.sortPartial());
    }
    void aCancelledListingLeavesTheRestToTheReader() {
        const Folder folder;
        ReadGate gate;
        Grid grid(folder.path); QVERIFY(grid.settle()); QCOMPARE(gate.reads(), 6);
        std::vector<fs::path> files; std::vector<FileMeta> meta;
        for (const auto& entry : listDirectory(native(folder.path), {}).entries) { files.push_back(entry.path); meta.push_back(entry.meta); }
        QVERIFY(editUnseen(folder, "p1.jpg", day(1), QSize(100, 100)));
        refreshSortKeys(folder.path);
        std::stop_source stop; stop.request_stop();
        readSortKeys(files, meta, stop.get_token()); // it has noted that everything is to be read again, and then ends
        QTRY_COMPARE_WITH_TIMEOUT(namesOf(grid.model), (QStringList{"p1.jpg", "p6.jpg", "p4.jpg", "p3.jpg", "p2.jpg", "p5.jpg"}), kWait);
        QCOMPARE(gate.reads(), 12);
    }
    void aWaitingListingLooksAgain() {
        const Folder folder;
        ReadGate gate(false, 100, 600000); gate.allow(1);
        bool partial = true;
        auto first = QtConcurrent::run([&] { return folder.sorted(kCaptured, &partial); });
        QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 2, kWait); // p1 is known, p2 is being read
        refreshSortKeys(folder.path);
        bool otherPartial = true;
        auto second = QtConcurrent::run([&] { return folder.sorted(kCaptured, &otherPartial); }); // it forgets p1 for both
        QTRY_VERIFY_WITH_TIMEOUT(detail::listingsWaiting() == 2 || first.isFinished(), kWait);
        gate.open();
        QTRY_VERIFY_WITH_TIMEOUT(first.isFinished() && second.isFinished(), kWait);
        QCOMPARE(first.result(), kByDate); QCOMPARE(second.result(), kByDate); QVERIFY(!partial && !otherPartial);
        QCOMPARE(gate.reads(), 7); // p1 twice
    }
    void aNewPhotoGoesBeforeTheRestOfTheFolder() {
        const Folder folder;
        ReadGate gate(false, 2); gate.allow(2);
        Grid grid(folder.path); QVERIFY(grid.settle()); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 3, kWait);
        folder.add("p7.jpg", day(1)); grid.model.refresh(); QVERIFY(grid.settle());
        gate.allow(1); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 4, kWait);
        QCOMPARE(gate.paths().last(), folder.dir.filePath("p7.jpg"));
    }
    void anotherFolderStartsWithoutTheOldState() {
        const Folder folder, elsewhere;
        ReadGate gate(false, 2); gate.allow(2);
        Grid grid(folder.path); QVERIFY(grid.settle()); QVERIFY(grid.model.sortPartial());
        grid.model.setDirectory(elsewhere.path); QVERIFY(!grid.model.sortPartial());
    }
    void aKeyDoesNotCutAQuickFolderShort() {
        const Folder folder;
        ReadGate gate(false);
        gate.change([](detail::MetaReadSeam& seam) { seam.folderMs = seam.graceMs = 600000; });
        bool partial = true;
        auto landing = QtConcurrent::run([&] { const SortKeyScope scope; return folder.sorted(kCaptured, &partial); });
        QTRY_COMPARE_WITH_TIMEOUT(detail::listingsWaiting(), 1, kWait);
        endSortKeyWait(); gate.open();
        QTRY_VERIFY_WITH_TIMEOUT(landing.isFinished(), kWait);
        QCOMPARE(landing.result(), kByDate); QVERIFY(!partial);
    }
    void theBackgroundStopsWhenNobodyShowsTheFolder() {
        const Folder folder, elsewhere(1);
        ReadGate gate(false, 2);
        gate.allow(2);
        Grid grid(folder.path); QVERIFY(grid.settle()); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 3, kWait);
        grid.model.setDirectory(elsewhere.path);
        gate.open(); QVERIFY(grid.settle());
        QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().activeJobCount(), 0, kWait);
        QCOMPARE(gate.reads(), 4); // p3, which was being read, and the photo elsewhere
        gate.close(); gate.allow(2); gate.forget();
        grid.model.setDirectory(folder.path); QVERIFY(grid.settle()); // a first order again, made of the three known and two more
        QCOMPARE(namesOf(grid.model), (QStringList{"p4.jpg", "p3.jpg", "p2.jpg", "p1.jpg", "p5.jpg", "p6.jpg"})); QVERIFY(grid.model.sortPartial());
        QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 3, kWait);
        grid.model.setSort("name", false); QVERIFY(grid.settle()); QVERIFY(!grid.model.sortPartial());
        gate.open(); QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().activeJobCount(), 0, kWait);
        grid.model.setSort("dimensions", false); QVERIFY(grid.settle());
        QCOMPARE(namesOf(grid.model), kByName); QCOMPARE(gate.reads(), 3); QVERIFY(!grid.model.sortPartial());
    }
    void aFolderThatShowsKeepsItsRecord() {
        const Folder folder, elsewhere;
        ReadGate gate(false, 2);
        gate.allow(2);
        Grid grid(folder.path); QVERIFY(grid.settle()); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 3, kWait);
        QVERIFY(sortKeysShown(folder.path));
        // Bigger folders than all records together may hold, listed one after the other.
        detail::setMetaReadSeam({.folderFiles = 0});
        for (int visit = 0; visit < 3; ++visit) {
            std::vector<std::filesystem::path> files; std::vector<FileMeta> meta;
            const auto root = std::filesystem::path(elsewhere.path.toStdU16String()) / std::to_string(visit);
            for (std::size_t i = 0; i <= MetadataKeyCache::kMaxEntries / 2; ++i) { files.push_back(root / (std::to_string(i) + ".jpg")); meta.push_back({.modified = 1, .size = 1, .known = true}); }
            QVERIFY(!readSortKeys(files, meta, {}));
        }
        QVERIFY(sortKeysShown(folder.path));
        QVERIFY(!sortKeysShown(elsewhere.path + "/0")); QVERIFY(sortKeysShown(elsewhere.path + "/2")); // the records nobody uses are bounded
        QCOMPARE(folder.sorted(kCaptured), namesOf(grid.model)); QCOMPARE(gate.reads(), 3); // no new pass
    }
    void aRefreshThatIsCutShortKeepsTheNameOrder() {
        const Folder folder(12), elsewhere(0);
        ReadGate gate(true, 2);
        Grid grid(folder.path); QVERIFY(grid.settle()); QTRY_VERIFY_WITH_TIMEOUT(!grid.model.sortPartial() && grid.settled(), kWait);
        folder.add("p0.jpg", day(20)); folder.settle("p0.jpg"); // the first by name, and the last that the record gets to know
        grid.model.refresh(); QVERIFY(grid.settle()); QTRY_VERIFY_WITH_TIMEOUT(!grid.model.sortPartial() && grid.settled(), kWait);
        gate.close(); gate.forget();
        refreshSortKeys(folder.path); grid.model.refresh(); QVERIFY(grid.settle());
        QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 1, kWait); // F5: read again in the background
        grid.model.setDirectory(elsewhere.path); QVERIFY(grid.settle());
        gate.allow(3);
        QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().activeJobCount(), 0, kWait);
        grid.model.setDirectory(folder.path); QVERIFY(grid.settle()); // p0 is known, and two more are read
        QCOMPARE(namesOf(grid.model).first(3), (QStringList{"p2.jpg", "p1.jpg", "p0.jpg"})); QVERIFY(grid.model.sortPartial());
        QCOMPARE(gate.paths().first(3), (QStringList{folder.dir.filePath("p0.jpg"), folder.dir.filePath("p1.jpg"), folder.dir.filePath("p2.jpg")}));
    }
    void aFirstOrderSortsWhatWasQueuedBefore() {
        const Folder folder(12), elsewhere(0);
        ReadGate gate(false, 2);
        gate.allow(2);
        Grid grid(folder.path); QVERIFY(grid.settle()); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 3, kWait); // p3, in the background
        folder.add("p20.jpg", day(1)); folder.settle("p20.jpg");
        grid.model.refresh(); QVERIFY(grid.settle()); // p20 goes before the rest of the folder that shows
        grid.model.setDirectory(elsewhere.path); QVERIFY(grid.settle());
        gate.allow(3);
        QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().activeJobCount(), 0, kWait); // p3 is in, and nobody wants more
        grid.model.setDirectory(folder.path); QVERIFY(grid.settle());
        QCOMPARE(gate.paths().mid(3, 2), (QStringList{folder.dir.filePath("p4.jpg"), folder.dir.filePath("p5.jpg")}));
    }
    void anUnchangedFolderAnnouncesNoChange() {
        const Folder folder(40);
        Grid grid(folder.path, "name"); QVERIFY(grid.settle());
        QSignalSpy changes(&grid.model, &QAbstractItemModel::dataChanged);
        for (int i = 0; i < 20; ++i) { grid.model.refresh(); QVERIFY(grid.settle()); }
        QCOMPARE(changes.count(), 0);
    }
    void aRefreshReadsTheFolderAgain() {
        const Folder folder, other;
        ReadGate gate;
        Grid grid(folder.path); QVERIFY(grid.settle()); QCOMPARE(namesOf(grid.model), kByDate);
        grid.model.requestMetadata(0, 5);
        QCOMPARE(other.sorted(kCaptured), kByDate); QCOMPARE(gate.reads(), 12);
        QVERIFY(editUnseen(folder, "p1.jpg", day(1), QSize(100, 100)));
        grid.model.refresh(); QVERIFY(grid.settle()); // as after a change in the folder
        QCOMPARE(namesOf(grid.model), kByDate); QCOMPARE(gate.reads(), 12);
        gate.close(); gate.forget();
        refreshSortKeys(folder.path); grid.model.refresh(); QVERIFY(grid.settle());
        QCOMPARE(namesOf(grid.model), kByDate); QVERIFY(!grid.model.sortPartial()); // the order stays until the new one is whole
        gate.open();
        QTRY_COMPARE_WITH_TIMEOUT(namesOf(grid.model), (QStringList{"p1.jpg", "p6.jpg", "p4.jpg", "p3.jpg", "p2.jpg", "p5.jpg"}), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(states(grid.model).count("ready"), 6, kWait);
        QCOMPARE(gate.reads(), 6);
        QCOMPARE(other.sorted(kCaptured), kByDate); QCOMPARE(gate.reads(), 6); // that folder is still known
    }
    void onlyTheRefreshCommandReadsAgain() {
        const Folder folder;
        QImage picture(32, 24, QImage::Format_RGB32); picture.fill(Qt::darkCyan); // one that opens
        QVERIFY(picture.save(folder.dir.filePath("p2.jpg"), "JPEG"));
        const QTemporaryDir config; const ConfigDir scope(config.path());
        ReadGate gate;
        ViewerController viewer; viewer.setSortKey("captured"); viewer.open(folder.dir.filePath("p2.jpg"));
        const QStringList order{"p6.jpg", "p4.jpg", "p3.jpg", "p1.jpg", "p2.jpg", "p5.jpg"};
        QTRY_COMPARE_WITH_TIMEOUT(namesOf(viewer.snapshot().files), order, kWait); QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady(), kWait);
        gate.forget();
        folder.add("p7.jpg", day(2)); // the watcher sees this one
        QTRY_COMPARE_WITH_TIMEOUT(namesOf(viewer.snapshot().files), QStringList("p7.jpg") + order, kWait);
        for (const auto& path : gate.paths()) QVERIFY2(path.endsWith("p7.jpg"), qPrintable(path));
        gate.forget();
        viewer.trigger("refresh");
        QTRY_COMPARE_WITH_TIMEOUT(distinct(gate.paths()), 7, kWait);
    }
#ifdef Q_OS_WIN
    void remoteFilesAreRecognised() {
        for (const DWORD flag : {FILE_ATTRIBUTE_OFFLINE, FILE_ATTRIBUTE_RECALL_ON_OPEN, FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS}) QVERIFY(detail::contentIsRemote(flag | FILE_ATTRIBUTE_ARCHIVE));
        QVERIFY(!detail::contentIsRemote(FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN));
    }
    void aRemotePhotoIsNotRead() {
        const Folder folder; const QString p6 = folder.dir.filePath("p6.jpg");
        QVERIFY(setRemote(p6, true));
        ReadGate gate;
        const QStringList without{"p4.jpg", "p3.jpg", "p2.jpg", "p1.jpg", "p5.jpg", "p6.jpg"};
        Grid grid(folder.path); QVERIFY(grid.settle());
        grid.model.requestMetadata(0, 5); grid.model.requestAllMetadata(); QTRY_VERIFY_WITH_TIMEOUT(!grid.model.metadataPending(), kWait);
        QCOMPARE(namesOf(grid.model), without); QVERIFY(!grid.model.sortPartial()); QVERIFY(!grid.model.metadataPartial());
        QCOMPARE(state(grid.model, 5), QString("unavailable")); QCOMPARE(gate.reads(), 5);
        bool partial = true;
        QCOMPARE(folder.sorted(kCaptured, &partial), without); QVERIFY(!partial);
        std::vector<FileMeta> meta;
        sortedImageFiles(native(folder.path), kCaptured, {}, &meta);
        QCOMPARE(meta.size(), std::size_t(6)); QVERIFY(meta.back().remote && !meta.front().remote);
        const auto entries = listDirectory(native(folder.path), kCaptured).entries;
        std::vector<fs::path> listed;
        for (const auto& entry : entries) listed.push_back(entry.path);
        QCOMPARE(namesOf(listed), without); QVERIFY(entries.back().meta.remote && !entries.front().meta.remote);
        // Its content comes to this computer, and the next listing has it read.
        QVERIFY(setRemote(p6, false));
        grid.model.refresh(); QTRY_COMPARE_WITH_TIMEOUT(namesOf(grid.model), kByDate, kWait);
        QCOMPARE(gate.reads(), 6);
        // It goes again. What was read stays, also after a refresh that the user asked for.
        QVERIFY(setRemote(p6, true));
        refreshSortKeys(folder.path); grid.model.refresh();
        QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 11, kWait); QVERIFY(grid.settle());
        QCOMPARE(namesOf(grid.model), kByDate); QCOMPARE(folder.sorted(kCaptured), kByDate);
        QTRY_COMPARE_WITH_TIMEOUT(states(grid.model).count("ready"), 6, kWait);
        QCOMPARE(gate.reads(), 11);
        QVERIFY(setRemote(p6, false));
    }
    void aPhotoThatGoesRemoteBeforeItsTurnIsNotRead() {
        const Folder folder; const QString p6 = folder.dir.filePath("p6.jpg");
        ReadGate gate(false);
        Grid grid(folder.path); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 1, kWait);
        QVERIFY(setRemote(p6, true));
        gate.open(); QVERIFY(grid.settle());
        QCOMPARE(namesOf(grid.model).last(), QString("p6.jpg")); QVERIFY(!grid.model.sortPartial()); QVERIFY(!gate.paths().contains(p6)); QCOMPARE(gate.reads(), 5);
        QVERIFY(setRemote(p6, false));
    }
    void beingRemoteIsNoChangeOfTheFile() {
        const Folder folder; const QString p6 = folder.dir.filePath("p6.jpg");
        Grid grid(folder.path, "name"); QVERIFY(grid.settle());
        const QString thumbnail = grid.model.thumbnailSource(5, 256);
        const auto listed = [&] { return QString("%1 bytes, %2").arg(grid.model.data(grid.model.index(5), DirectoryEntryModel::SizeRole).toLongLong()).arg(grid.model.data(grid.model.index(5), DirectoryEntryModel::ModifiedRole).toString()); };
        const QString before = listed();
        QSignalSpy changes(&grid.model, &QAbstractItemModel::dataChanged), resets(&grid.model, &QAbstractItemModel::modelReset), removed(&grid.model, &QAbstractItemModel::rowsRemoved);
        for (const bool remote : {true, false}) {
            QVERIFY(setRemote(p6, remote)); grid.model.refresh(); QVERIFY(grid.settle());
            QTRY_COMPARE_WITH_TIMEOUT(state(grid.model, 5), QString(remote ? "unavailable" : "unrequested"), kWait);
        }
        QCOMPARE(resets.count() + removed.count(), 0); QCOMPARE(grid.model.thumbnailSource(5, 256), thumbnail);
        QCOMPARE(listed(), before); // if this fails, the listing had another size or time for the file
        QCOMPARE(changes.count(), 2);
        for (const auto& change : changes) { const auto roles = change[2].value<QList<int>>(); QVERIFY(roles.contains(DirectoryEntryModel::MetaStateRole) && !roles.contains(DirectoryEntryModel::ModifiedRole)); }
    }
#endif
    void theBackgroundMakesWay() {
        const Folder folder, other;
        ReadGate gate(false, 2);
        gate.allow(2);
        Grid grid(folder.path); QVERIFY(grid.settle()); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 3, kWait);
        const auto photo = allocateIoJobId();
        QVERIFY(IoScheduler::instance().tryAdmit(photo, JobPriority::Foreground, 1, folder.path)); // a photo is being opened
        gate.open();
        QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().activeJobCount(), 1, kWait);
        gate.forget();
        QCOMPARE(other.sorted(kCaptured).size(), 6); // somebody waits for this one, so it goes on
        for (const auto& path : gate.paths()) QVERIFY2(path.startsWith(other.path), qPrintable(path));
        QVERIFY(grid.model.sortPartial());
        IoScheduler::instance().release(photo);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.model.sortPartial() && grid.settled(), kWait); QCOMPARE(namesOf(grid.model), kByDate);
    }
    void aStepReadsNothing() {
        const Folder folder;
        ReadGate gate;
        QCOMPARE(folder.sorted(kCaptured), kByDate); QCOMPARE(gate.reads(), 6);
        folder.add("p7.jpg", day(1));
        {
            const SortKeyScope step(folder.path);
            QCOMPARE(folder.sorted(kCaptured), QStringList(kByDate) << "p7.jpg"); QCOMPARE(gate.reads(), 6); // no place yet
        }
        QCOMPARE(folder.sorted(kCaptured), QStringList("p7.jpg") + kByDate); QCOMPARE(gate.reads(), 7);
    }
    void aFileThatComesLaterGetsItsPlace() {
        const Folder folder;
        ReadGate gate(false, 2);
        gate.allow(2);
        Grid grid(folder.path); QVERIFY(grid.settle()); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 3, kWait);
        folder.add("p0.jpg", day(1)); folder.add("p1.jpg", day(28)); // new, and changed: p1 keeps the place it had
        grid.model.refresh(); QVERIFY(grid.settle());
        QCOMPARE(namesOf(grid.model), (QStringList{"p2.jpg", "p1.jpg", "p0.jpg", "p3.jpg", "p4.jpg", "p5.jpg", "p6.jpg"}));
        gate.open(); QTRY_VERIFY_WITH_TIMEOUT(!grid.model.sortPartial() && grid.settled(), kWait);
        QCOMPARE(namesOf(grid.model), (QStringList{"p0.jpg", "p6.jpg", "p4.jpg", "p3.jpg", "p2.jpg", "p1.jpg", "p5.jpg"}));
        folder.add("p7.jpg", day(2)); grid.model.refresh(); QVERIFY(grid.settle()); // the whole order shows: read at once
        QCOMPARE(grid.model.pathAt(1).section('/', -1), QString("p7.jpg")); QVERIFY(!grid.model.sortPartial());
    }
    void theBudgetHoldsOnEveryStorage_data() {
        QTest::addColumn<int>("type");
        QTest::newRow("SSD") << int(StorageDeviceType::Ssd); QTest::newRow("hard disk") << int(StorageDeviceType::Rotational); QTest::newRow("network") << int(StorageDeviceType::Network);
    }
    void theBudgetHoldsOnEveryStorage() {
        QFETCH(int, type);
        const Folder folder;
        IoScheduler::instance().setPathOverride(folder.path, StorageDeviceType(type));
        ReadGate gate(true, kFolderKeyFiles, 150);
        BusySlots busy(folder.path); // waiting for a slot uses the time
        QVERIFY(!busy.ids.isEmpty());
        Grid grid(folder.path); QVERIFY(grid.settle());
        QCOMPARE(namesOf(grid.model), kByName); QVERIFY(grid.model.sortPartial()); QCOMPARE(gate.reads(), 0);
        busy.release();
        QTRY_VERIFY_WITH_TIMEOUT(!grid.model.sortPartial() && grid.settled(), kWait); QCOMPARE(namesOf(grid.model), kByDate);
        QCOMPARE(gate.reads(), 6); QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().activeJobCount(), 0, kWait);
    }

    // ---- Next and previous
    void stepsGoOnWhileANewOrderIsRead() {
        const Folder folder;
        const QTemporaryDir config; const ConfigDir scope(config.path());
        // C2A: the culling bar wants the rating of each photo that opens, and reads it before the order's turn. It finds them here, and
        // so only the order reads.
        std::vector<MetaFile> shown;
        for (int i = 1; i <= 4; ++i) {
            const QString path = folder.dir.filePath(QString("p%1.jpg").arg(i));
            const fs::directory_entry entry(native(path));
            shown.push_back({path, directory_scan::keyFor(path), entry.file_size(), std::int64_t(entry.last_write_time().time_since_epoch().count())});
        }
        QVERIFY(loadMetaKeys(shown, MetaPass::Folder, {}, [](const QString&) {}));
        ReadGate gate(false, 1, 600000);
        ViewerController viewer; viewer.open(folder.dir.filePath("p1.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(!viewer.navigating() && viewer.snapshot().files.size() == 6, kWait);
        viewer.setSortKey("captured"); QVERIFY(viewer.status().contains("date taken"));
        for (int i = 2; i <= 4; ++i) { viewer.next(); QTRY_VERIFY_WITH_TIMEOUT(!viewer.navigating() && viewer.filePath().endsWith(QString("p%1.jpg").arg(i)), kWait); }
        QCOMPARE(namesOf(viewer.snapshot().files), kByName); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 1, kWait);
        gate.allow(1); // the first order: what is known by date, then p5, which has none, and p6, which is unread
        const QStringList partial{"p4.jpg", "p3.jpg", "p2.jpg", "p1.jpg", "p5.jpg", "p6.jpg"};
        QTRY_COMPARE_WITH_TIMEOUT(namesOf(viewer.snapshot().files), partial, kWait); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 2, kWait);
        viewer.next(); QTRY_VERIFY_WITH_TIMEOUT(!viewer.navigating() && viewer.filePath().endsWith("p3.jpg"), kWait);
        QCOMPARE(namesOf(viewer.snapshot().files), partial);
        gate.open(); // and the whole one, with nothing asked for
        QTRY_COMPARE_WITH_TIMEOUT(namesOf(viewer.snapshot().files), kByDate, kWait);
        QVERIFY(viewer.filePath().endsWith("p3.jpg")); QCOMPARE(gate.reads(), 2);
    }
    void theStatusSaysWhenTheOrderIsWhole() {
        const Folder folder;
        QImage picture(32, 24, QImage::Format_RGB32); picture.fill(Qt::darkCyan); // one that opens: the viewer tries a damaged one again, and says so
        QVERIFY(picture.save(folder.dir.filePath("p1.jpg"), "JPEG")); folder.settle("p1.jpg");
        const QTemporaryDir config; const ConfigDir scope(config.path());
        ReadGate gate(false, 1, 600000);
        ViewerController viewer; viewer.open(folder.dir.filePath("p1.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(!viewer.navigating() && viewer.imageReady() && viewer.snapshot().files.size() == 6, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 1, kWait); // C2A: p1's own rating, for the culling bar. The order needs only p2 then
        viewer.setSortKey("captured"); gate.allow(2);
        QTRY_VERIFY_WITH_TIMEOUT(!viewer.navigating() && viewer.snapshot().files.front().filename() == "p2.jpg", kWait);
        QVERIFY2(viewer.status().startsWith("Sorting by date taken"), qPrintable(viewer.status()));
        gate.open(); QTRY_VERIFY2_WITH_TIMEOUT(viewer.status().startsWith("Sorted by date taken"), qPrintable(viewer.status()), kWait);
    }
    void theWholeOrderKeepsALaterStatus() {
        const Folder folder;
        QImage picture(32, 24, QImage::Format_RGB32); picture.fill(Qt::darkCyan);
        QVERIFY(picture.save(folder.dir.filePath("p1.jpg"), "JPEG")); folder.settle("p1.jpg");
        const QTemporaryDir config; const ConfigDir scope(config.path());
        ReadGate gate(false, 1, 600000);
        ViewerController viewer; viewer.open(folder.dir.filePath("p1.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(!viewer.navigating() && viewer.imageReady() && viewer.snapshot().files.size() == 6, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 1, kWait); // C2A: p1's own rating, for the culling bar. The order needs only p2 then
        viewer.setSortKey("captured"); gate.allow(2);
        QTRY_VERIFY_WITH_TIMEOUT(!viewer.navigating() && viewer.snapshot().files.front().filename() == "p2.jpg", kWait);
        viewer.setBinding("next", "Escape"); const auto later = viewer.status(); QVERIFY2(!later.startsWith("Sort"), qPrintable(later));
        gate.open(); QTRY_COMPARE_WITH_TIMEOUT(namesOf(viewer.snapshot().files).first(), QString("p6.jpg"), kWait); QTRY_VERIFY_WITH_TIMEOUT(!viewer.navigating(), kWait);
        QCOMPARE(viewer.status(), later);
    }
    void aKeyEndsTheWaitForAnotherFolder_data() { QTest::addColumn<bool>("step"); QTest::newRow("a key press") << false; QTest::newRow("next") << true; }
    void aKeyEndsTheWaitForAnotherFolder() {
        QFETCH(bool, step);
        const Folder first(1), folder;
        const QTemporaryDir config; const ConfigDir scope(config.path());
        ReadGate gate(true, kFolderKeyFiles, 600000);
        ViewerController viewer; viewer.setSortKey("captured"); viewer.open(first.dir.filePath("p1.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(!viewer.navigating() && viewer.snapshot().files.size() == 1, kWait);
        gate.close(); gate.forget();
        viewer.open(folder.dir.filePath("p1.jpg")); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 1, kWait);
        gate.allow(2); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 3, kWait);
        QVERIFY(viewer.navigating());
        QKeyEvent key(QEvent::ShortcutOverride, Qt::Key_Escape, Qt::NoModifier);
        if (step) viewer.next(); else QCoreApplication::sendEvent(&viewer, &key);
        QTRY_VERIFY_WITH_TIMEOUT(!viewer.navigating(), kWait);
        QCOMPARE(namesOf(viewer.snapshot().files), (QStringList{"p2.jpg", "p1.jpg", "p3.jpg", "p4.jpg", "p5.jpg", "p6.jpg"}));
        QVERIFY(viewer.filePath().endsWith(step ? "p3.jpg" : "p1.jpg")); QCOMPARE(gate.reads(), 3);
        gate.open(); QTRY_COMPARE_WITH_TIMEOUT(namesOf(viewer.snapshot().files), kByDate, kWait);
    }
    void oneReadAtATimeLeavesASlotForThumbnails() {
        const Folder folder, other;
        IoScheduler::instance().setPathOverride(folder.path, StorageDeviceType::Ssd); IoScheduler::instance().setPathOverride(other.path, StorageDeviceType::Ssd);
        ReadGate gate(false);
        auto first = QtConcurrent::run([&] { return folder.sorted(kCaptured); }), second = QtConcurrent::run([&] { return other.sorted(kCaptured); });
        QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 1, kWait);
        const auto id = allocateIoJobId();
        QVERIFY(IoScheduler::instance().tryAdmit(id, JobPriority::Thumbnail, 1, folder.path)); IoScheduler::instance().release(id);
        QCOMPARE(gate.reads(), 1); QCOMPARE(IoScheduler::instance().activeJobCount(), 1);
        gate.open();
        QTRY_VERIFY_WITH_TIMEOUT(first.isFinished() && second.isFinished(), kWait);
        QCOMPARE(first.result(), kByDate); QCOMPARE(second.result(), kByDate);
    }
    void aRefusedThumbnailGoesNext() {
        const Folder folder;
        IoScheduler::instance().setPathOverride(folder.path, StorageDeviceType::Network); // one background slot
        ReadGate gate(false, kFolderKeyFiles, 600000);
        auto pass = QtConcurrent::run([&] { return folder.sorted(kCaptured); });
        int served = 0;
        for (int read = 1; read <= 5; ++read) {
            QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), read, kWait);
            const auto id = allocateIoJobId();
            QVERIFY(!IoScheduler::instance().tryAdmit(id, JobPriority::Thumbnail, 1, folder.path)); // refused: a header is being read
            gate.allow(1);
            bool admitted = false;
            QDeadlineTimer deadline(kWait);
            while (!admitted && gate.reads() == read && !deadline.hasExpired()) admitted = IoScheduler::instance().tryAdmit(id, JobPriority::Thumbnail, 1, folder.path);
            if (admitted) { ++served; IoScheduler::instance().release(id); }
        }
        gate.open(); QTRY_VERIFY_WITH_TIMEOUT(pass.isFinished(), kWait); QCOMPARE(pass.result(), kByDate);
        QVERIFY2(served >= 3, qPrintable(QString("%1 of 5").arg(served))); // a busy machine may keep this thread from asking in time
    }
    void aHungReadHoldsUpItsOwnFolderOnly() {
        const Folder hung, folder;
        ReadGate gate(false, kFolderKeyFiles, kFolderKeyMs, 50);
        for (const auto& each : {hung.path, folder.path}) IoScheduler::instance().setPathOverride(each, StorageDeviceType::Ssd);
        auto stuck = QtConcurrent::run([&] { return hung.sorted(kCaptured); });
        QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 1, kWait);
        auto pass = QtConcurrent::run([&] { return folder.sorted(kCaptured); });
        for (int read = 2; read <= 7; ++read) {
            QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), read, kWait);
            gate.allow(folder.path);
        }
        QTRY_VERIFY_WITH_TIMEOUT(pass.isFinished(), kWait); QCOMPARE(pass.result(), kByDate); QVERIFY(!stuck.isFinished());
        gate.open(); QTRY_VERIFY_WITH_TIMEOUT(stuck.isFinished(), kWait); QCOMPARE(stuck.result(), kByDate);
    }
    void aHungReadDoesNotFollowTheGrid() {
        const Folder hung, second, folder;
        ReadGate gate(false, kFolderKeyFiles, kFolderKeyMs, 50, [good = folder.path](const QString& path) { return path.startsWith(good) ? "good" : "bad"; });
        for (const auto& each : {hung.path, second.path, folder.path}) IoScheduler::instance().setPathOverride(each, StorageDeviceType::Network);
        Grid grid(hung.path, "name"); QVERIFY(grid.settle());
        grid.model.requestMetadata(0, 5); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 1, kWait);
        grid.model.setDirectory(second.path); QVERIFY(grid.settle());
        grid.model.requestMetadata(0, 5); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 2, kWait);
        grid.model.setDirectory(folder.path); QVERIFY(grid.settle());
        grid.model.requestMetadata(0, 5);
        for (int i = 0; i < 6; ++i) gate.allow(folder.path);
        QTRY_COMPARE_WITH_TIMEOUT(states(grid.model).count("ready"), 6, kWait);
        QCOMPARE(gate.reads(), 8);
        QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().activeJobCount(), 0, kWait); // the first two still hang, without a slot
    }
    void aHungReadGivesItsSlotBack() {
        const Folder hung, folder;
        for (const auto& each : {hung.path, folder.path}) IoScheduler::instance().setPathOverride(each, StorageDeviceType::Network); // one background slot
        ReadGate gate(false, kFolderKeyFiles, 600000, 200);
        auto stuck = QtConcurrent::run([&] { return hung.sorted(kCaptured); });
        QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 1, kWait);
        const auto thumbnail = [&] { const auto id = allocateIoJobId(); const bool admitted = IoScheduler::instance().tryAdmit(id, JobPriority::Thumbnail, 1, folder.path); if (admitted) IoScheduler::instance().release(id); return admitted; };
        QTRY_VERIFY_WITH_TIMEOUT(thumbnail(), kWait); // though no other header is wanted
        QVERIFY(!stuck.isFinished()); QCOMPARE(IoScheduler::instance().activeJobCount(), 0);
        auto pass = QtConcurrent::run([&] { return folder.sorted(kCaptured); });
        for (int i = 0; i < 6; ++i) gate.allow(folder.path);
        QTRY_VERIFY_WITH_TIMEOUT(pass.isFinished(), kWait); QCOMPARE(pass.result(), kByDate); QVERIFY(!stuck.isFinished());
        gate.open(); QTRY_VERIFY_WITH_TIMEOUT(stuck.isFinished(), kWait); QCOMPARE(stuck.result(), kByDate);
        QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().activeJobCount(), 0, kWait);
    }
    void aDriveHasTwoHungReadsAtMost() {
        const Folder first, second, third, elsewhere;
        ReadGate gate(false, kFolderKeyFiles, 600000, 50, [&](const QString& path) { return path.startsWith(elsewhere.path) ? "good" : "bad"; });
        QList<QFuture<QStringList>> stuck;
        for (const auto* folder : {&first, &second}) {
            stuck << QtConcurrent::run([folder] { return folder->sorted(kCaptured); });
            QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), int(stuck.size()), kWait);
        }
        QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().activeJobCount(), 0, kWait);
        stuck << QtConcurrent::run([&] { return third.sorted(kCaptured); });
        Grid grid(third.path, "name"); QVERIFY(grid.settle());
        grid.model.requestMetadata(0, 5); // photos on screen go first, but not when their drive is dead
        for (int i = 0; i < 6; ++i) gate.allow(elsewhere.path);
        auto good = QtConcurrent::run([&] { return elsewhere.sorted(kCaptured); });
        QTRY_VERIFY_WITH_TIMEOUT(good.isFinished(), kWait); QCOMPARE(good.result(), kByDate);
        QCOMPARE(gate.reads(), 8); // none for the third folder
        gate.allow(first.path); // one read returns
        QTRY_VERIFY_WITH_TIMEOUT(gate.reads() > 8, kWait);
        gate.open(); for (auto& each : stuck) { QTRY_VERIFY_WITH_TIMEOUT(each.isFinished(), kWait); QCOMPARE(each.result(), kByDate); }
    }
    void aCancelledPassHandsOver() {
        const Folder folder;
        ReadGate gate(false);
        std::stop_source stop, waiting;
        auto owner = QtConcurrent::run([&] { return sortedImageFiles(native(folder.path), kCaptured, stop.get_token()); });
        QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 1, kWait);
        auto impatient = QtConcurrent::run([&] { return sortedImageFiles(native(folder.path), kCaptured, waiting.get_token()); });
        auto follower = QtConcurrent::run([&] { return folder.sorted(kCaptured); });
        waiting.request_stop(); // a waiting listing can be cancelled while the other still reads
        QTRY_VERIFY_WITH_TIMEOUT(impatient.isFinished(), kWait); QVERIFY(impatient.result().empty()); QVERIFY(!owner.isFinished());
        gate.allow(2); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 3, kWait);
        stop.request_stop(); gate.open();
        QTRY_VERIFY_WITH_TIMEOUT(owner.isFinished() && follower.isFinished(), kWait);
        QVERIFY(owner.result().empty()); QCOMPARE(follower.result(), kByDate);
        QCOMPARE(gate.reads(), 6);
    }
    void aFileThatChangesDuringThePassIsNotUsed() {
        const Folder folder;
        ReadGate gate;
        gate.onRead([&](const QString& path) { if (path.endsWith("p6.jpg") && gate.pathsUnlocked() == 6) folder.add("p6.jpg", day(28), QSize(12345, 1)); });
        QCOMPARE(folder.sorted(kCaptured), (QStringList{"p4.jpg", "p3.jpg", "p2.jpg", "p1.jpg", "p5.jpg", "p6.jpg"}));
        QCOMPARE(folder.sorted(kCaptured), (QStringList{"p4.jpg", "p3.jpg", "p2.jpg", "p1.jpg", "p6.jpg", "p5.jpg"})); // the new listing reads it
        QCOMPARE(gate.reads(), 7);
    }
#ifdef Q_OS_WIN
    void anotherSpellingOfTheFolderIsTheSamePass() {
        const Folder folder;
        QVERIFY(QDir(folder.path).mkdir("a long folder name"));
        const QString longPath = folder.path + "/a long folder name";
        Exif e; e.date = day(3); QVERIFY(writeFile(longPath + "/p1.jpg", jpeg(QSize(9, 9), exifSegment(e))));
        wchar_t shortName[MAX_PATH]{};
        const auto length = GetShortPathNameW(native(longPath).c_str(), shortName, MAX_PATH);
        if (!length || !QString::fromWCharArray(shortName).contains('~')) QSKIP("This drive has no short names.");
        const QString shortPath = QDir::fromNativeSeparators(QString::fromWCharArray(shortName));
        ReadGate gate;
        std::error_code error; Navigator navigator; navigator.setSort(kCaptured);
        QVERIFY(navigator.open(native(shortPath + "/p1.jpg"), error));
        Grid grid(shortPath); QVERIFY(grid.settle());
        QCOMPARE(gate.reads(), 1);
    }
#endif

    // ---- The grid while the keys are read
    void theOldOrderStaysUntilTheKeysAreIn() {
        const Folder folder;
        Grid grid(folder.path, "name"); QVERIFY(grid.settle()); QVERIFY(!grid.model.sortPending());
        ReadGate gate(false);
        QSignalSpy resets(&grid.model, &QAbstractItemModel::modelReset), layouts(&grid.model, &QAbstractItemModel::layoutChanged);
        grid.model.setSort("captured", false);
        QVERIFY(grid.model.sortPending());
        gate.allow(3); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 4, kWait);
        QCOMPARE(namesOf(grid.model), kByName); QVERIFY(grid.model.sortPending()); QCOMPARE(resets.count() + layouts.count(), 0);
        gate.open(); QVERIFY(grid.settle());
        QCOMPARE(namesOf(grid.model), kByDate); QCOMPARE(resets.count() + layouts.count(), 1); // the order changed once
    }
    void aNewerOrderDropsThePass() {
        const Folder folder;
        Grid grid(folder.path, "name"); QVERIFY(grid.settle());
        ReadGate gate(false);
        grid.model.setSort("captured", false); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 1, kWait);
        grid.model.setSort("name", true); QVERIFY(!grid.model.sortPending());
        QVERIFY(grid.settle()); // while the old pass is still held
        const QStringList reversed{"p6.jpg", "p5.jpg", "p4.jpg", "p3.jpg", "p2.jpg", "p1.jpg"};
        QCOMPARE(namesOf(grid.model), reversed);
        gate.open(); QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().activeJobCount(), 0, kWait);
        QCoreApplication::processEvents();
        QCOMPARE(namesOf(grid.model), reversed); QCOMPARE(gate.reads(), 1);
        grid.model.setSort("captured", false); grid.model.setActive(false);
        QVERIFY(!grid.model.sortPending()); QCOMPARE(grid.model.count(), 0);
    }
    void rowsShowWhileTheFirstKeysAreRead() { // R3-N9
        const Folder folder;
        const SeamScope tuning(nullptr); // no patience
        directory_scan::testSeam.tuning.minArrivalRows = 100000; directory_scan::testSeam.tuning.patienceMs = 1; directory_scan::testSeam.tuning.slowFloorMs = 600000; // so the listing itself shows nothing
        ReadGate gate(false);
        Grid grid(folder.path);
        QTRY_COMPARE_WITH_TIMEOUT(grid.model.count(), 6, kWait);
        QVERIFY(grid.model.arriving() && grid.model.sortPending()); QCOMPARE(namesOf(grid.model), kByName); QCOMPARE(gate.reads(), 1);
        gate.open(); QVERIFY(grid.settle()); QCOMPARE(namesOf(grid.model), kByDate);
    }
    void aQuickFolderShowsOneOrderOnly() {
        const Folder folder;
        const SeamScope tuning(nullptr);
        directory_scan::testSeam.tuning.minArrivalRows = 100000; directory_scan::testSeam.tuning.patienceMs = 600000; directory_scan::testSeam.tuning.slowFloorMs = 600000;
        ReadGate gate(false);
        Grid grid(folder.path);
        QStringList seen;
        QTimer frame; frame.setInterval(0); connect(&frame, &QTimer::timeout, this, [&] { const auto names = namesOf(grid.model).join(' '); if (!names.isEmpty() && !seen.contains(names)) seen << names; });
        frame.start();
        QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 1, kWait);
        QElapsedTimer held; held.start(); QTRY_VERIFY_WITH_TIMEOUT(held.elapsed() > 100, kWait); // sleep-ok: several of the model's ticks, in which nothing may show
        QCOMPARE(grid.model.count(), 0); // the rows are queued, but the patience isn't over
        gate.open(); QVERIFY(grid.settle()); QCoreApplication::processEvents();
        QCOMPARE(seen, QStringList{kByDate.join(' ')});
    }

    // ---- The roles
    void theRolesSayWhatIsKnown() {
        Folder folder(0);
        Exif exif; exif.date = "2026:03:29 12:30:05"; exif.subsecond = "25"; exif.rating = -1; exif.orientation = 6;
        QVERIFY(writeFile(folder.dir.filePath("a.jpg"), jpeg(QSize(400, 300), exifSegment(exif))));
        QVERIFY(writeFile(folder.dir.filePath("b.jpg"), jpeg(QSize(400, 300)))); QVERIFY(writeFile(folder.dir.filePath("c.jpg"), "no picture"));
        QVERIFY(writeFile(folder.dir.filePath("d.jpg"), "\xFF\xD8")); QVERIFY(writeFile(folder.dir.filePath("e.txt"), "x")); QVERIFY(QDir(folder.path).mkdir("folder"));
        ReadGate gate;
        Grid grid(folder.path, "name"); QVERIFY(grid.settle());
        const auto value = [&](int row, int role) { return grid.model.data(grid.model.index(row), role); };
        for (int row = 1; row <= 4; ++row) { QCOMPARE(state(grid.model, row), QString("unrequested")); QVERIFY(!value(row, DirectoryEntryModel::PixelWidthRole).isValid()); }
        QCOMPARE(gate.reads(), 0);
        grid.model.requestMetadata(0, 5);
        QTRY_COMPARE_WITH_TIMEOUT(states(grid.model), (QStringList{"unavailable", "ready", "ready", "unavailable", "failed", "unavailable"}), kWait);
        QCOMPARE(gate.reads(), 4); // not the folder, and not the text file
        QCOMPARE(value(1, DirectoryEntryModel::CaptureTimeRole).toDateTime(), QDateTime(QDate(2026, 3, 29), QTime(12, 30, 5, 250)));
        QCOMPARE(value(1, DirectoryEntryModel::PixelWidthRole), QVariant(300)); QCOMPARE(value(1, DirectoryEntryModel::PixelHeightRole), QVariant(400));
        QCOMPARE(value(1, DirectoryEntryModel::RatingRole), QVariant(-1));
        QVERIFY(!value(2, DirectoryEntryModel::CaptureTimeRole).isValid() && !value(2, DirectoryEntryModel::RatingRole).isValid());
        const auto names = grid.model.roleNames();
        for (const char* name : {"captureTime", "pixelWidth", "pixelHeight", "rating", "ownRating", "metaState"}) QVERIFY(names.values().contains(name));
    }
    void theWindowIsBoundedAndCentred() {
        const Folder folder(0);
        for (int i = 0; i < 600; ++i) QVERIFY(writeFile(folder.dir.filePath(QString("p%1.jpg").arg(i, 3, 10, QChar('0'))), jpeg(QSize(9, 9))));
        ReadGate gate(false);
        Grid grid(folder.path, "name"); QVERIFY(grid.settle());
        QSignalSpy changes(&grid.model, &QAbstractItemModel::dataChanged);
        grid.model.requestMetadata(700, 5000); // nothing of this folder
        QCOMPARE(states(grid.model).count("pending"), 0);
        const int huge = std::numeric_limits<int>::max();
        for (const auto& [first, last] : {std::pair(0, 599), std::pair(-10, 5000), std::pair(-huge, huge)}) {
            grid.model.requestMetadata(700, 5000); grid.model.requestMetadata(first, last);
            QCOMPARE(states(grid.model).count("pending"), DirectoryEntryModel::kMaxMetadataWindow);
            QCOMPARE(state(grid.model, 43), QString("unrequested")); QCOMPARE(state(grid.model, 44), QString("pending")); QCOMPARE(state(grid.model, 555), QString("pending")); QCOMPARE(state(grid.model, 556), QString("unrequested"));
        }
        // A storm: only the newest window is wanted.
        QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 1, kWait);
        for (int i = 0; i < 50; ++i) grid.model.requestMetadata(i * 10, i * 10 + 39);
        QCOMPARE(states(grid.model).count("pending"), 40);
        gate.open();
        QTRY_COMPARE_WITH_TIMEOUT(states(grid.model).mid(490, 40).count("ready"), 40, kWait);
        QCOMPARE(gate.reads(), 41); QCOMPARE(states(grid.model).count("pending"), 0); // the one that was being read, and the last window
        for (const auto& change : changes) QVERIFY(change[1].toModelIndex().row() - change[0].toModelIndex().row() < 64);
    }
    void aRowThatMovesKeepsItsOwn() {
        const Folder folder;
        ReadGate gate(false);
        Grid grid(folder.path, "name"); QVERIFY(grid.settle());
        grid.model.requestMetadata(2, 2); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 1, kWait);
        folder.add("p0.jpg", day(9), QSize(77, 7)); grid.model.refresh(); QTRY_COMPARE_WITH_TIMEOUT(grid.model.count(), 7, kWait); QVERIFY(grid.settle());
        gate.open();
        QTRY_COMPARE_WITH_TIMEOUT(state(grid.model, 3), QString("ready"), kWait); // p3, which was row 2
        QCOMPARE(grid.model.data(grid.model.index(3), DirectoryEntryModel::PixelWidthRole).toInt(), 300);
        QTRY_COMPARE_WITH_TIMEOUT(state(grid.model, 2), QString("ready"), kWait); // the window is still row 2, which is p2 now
        QCOMPARE(grid.model.data(grid.model.index(2), DirectoryEntryModel::PixelWidthRole).toInt(), 200);
        // A photo that changes has nothing until it is read again, which its place in the window sees to.
        folder.add("p2.jpg", day(1), QSize(4321, 5)); grid.model.refresh();
        QTRY_COMPARE_WITH_TIMEOUT(grid.model.data(grid.model.index(2), DirectoryEntryModel::PixelWidthRole).toInt(), 4321, kWait);
    }
    void aFileThatChangesWhileTheWindowReadsItIsNotUsed() {
        const Folder folder;
        ReadGate gate;
        gate.onRead([&](const QString& path) { if (path.endsWith("p3.jpg") && gate.pathsUnlocked() <= 6) folder.add("p3.jpg", day(28), QSize(4321, 5)); });
        Grid grid(folder.path, "name"); QVERIFY(grid.settle());
        grid.model.requestMetadata(0, 5);
        QTRY_COMPARE_WITH_TIMEOUT(states(grid.model).count("ready"), 5, kWait);
        QCOMPARE(gate.reads(), 6);
        QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().activeJobCount(), 0, kWait); QCoreApplication::processEvents();
        QVERIFY(state(grid.model, 2) != "ready"); QVERIFY(!grid.model.data(grid.model.index(2), DirectoryEntryModel::PixelWidthRole).isValid());
        gate.onRead({});
        grid.model.refresh(); // the listing that sees the change has it read again
        QTRY_COMPARE_WITH_TIMEOUT(grid.model.data(grid.model.index(2), DirectoryEntryModel::PixelWidthRole).toInt(), 4321, kWait);
    }
    void leavingTheFolderDropsTheWindow_data() { QTest::addColumn<bool>("hide"); QTest::newRow("another folder") << false; QTest::newRow("a hidden grid") << true; }
    void leavingTheFolderDropsTheWindow() {
        QFETCH(bool, hide);
        const Folder folder, other;
        ReadGate gate(false);
        Grid grid(folder.path, "name"); QVERIFY(grid.settle());
        grid.model.requestMetadata(0, 5); grid.model.requestAllMetadata(); QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 1, kWait); QVERIFY(grid.model.metadataPending());
        if (hide) grid.model.setActive(false); else grid.model.setDirectory(other.path);
        QVERIFY(!grid.model.metadataPending());
        if (hide) { grid.model.requestMetadata(0, 5); grid.model.requestAllMetadata(); QVERIFY(!grid.model.metadataPending()); } else QVERIFY(grid.settle());
        QSignalSpy changes(&grid.model, &QAbstractItemModel::dataChanged);
        gate.open(); QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().activeJobCount(), 0, kWait); QCoreApplication::processEvents();
        QCOMPARE(gate.reads(), 1); QCOMPARE(changes.count(), 0);
        if (!hide) QCOMPARE(states(grid.model).count("unrequested"), 6);
    }
    void aRefusedReadStaysPending() {
        const Folder folder;
        ReadGate gate;
        Grid grid(folder.path, "name"); QVERIFY(grid.settle());
        BusySlots busy(folder.path); QVERIFY(!busy.ids.isEmpty());
        QSignalSpy refused(&IoScheduler::instance(), &IoScheduler::admissionThrottled);
        grid.model.requestMetadata(0, 5);
        QTRY_VERIFY_WITH_TIMEOUT(refused.count() > 2, kWait);
        QCOMPARE(states(grid.model).count("pending"), 6); QCOMPARE(gate.reads(), 0);
        busy.release();
        QTRY_COMPARE_WITH_TIMEOUT(states(grid.model).count("ready"), 6, kWait);
    }
    void theWindowGoesBeforeAPassOverTheFolder() {
        const Folder folder(40), other(3);
        ReadGate gate(false);
        auto pass = QtConcurrent::run([&] { return folder.sorted(kCaptured); });
        QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 1, kWait);
        Grid grid(other.path, "name"); QVERIFY(grid.settle());
        grid.model.requestMetadata(0, 2);
        QTRY_VERIFY_WITH_TIMEOUT(detail::windowsWaiting() == 1, kWait);
        // Longer than a turn, so the pass has to ask for another one.
        QElapsedTimer held; held.start(); QTRY_VERIFY_WITH_TIMEOUT(held.elapsed() > 50, kWait); // sleep-ok: a turn is 8 ms of real time
        gate.allow(1);
        QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), 2, kWait); QVERIFY2(gate.paths().last().startsWith(other.path), qPrintable(gate.paths().last()));
        gate.open(); QTRY_COMPARE_WITH_TIMEOUT(states(grid.model).count("ready"), 3, kWait); QTRY_VERIFY_WITH_TIMEOUT(pass.isFinished(), kWait);
    }
    void aSortedFolderIsKnownWithoutAWindow() {
        const Folder folder;
        ReadGate gate;
        Grid grid(folder.path); QVERIFY(grid.settle());
        QCOMPARE(states(grid.model).count("ready"), 6); QCOMPARE(gate.reads(), 6);
        grid.model.requestMetadata(0, 5); grid.model.requestAllMetadata(); QTRY_VERIFY_WITH_TIMEOUT(!grid.model.metadataPending(), kWait);
        QCOMPARE(gate.reads(), 6);
    }

    // ---- The key pass
    void theKeyPassFillsTheFolderAndKeepsTheOrder_data() { QTest::addColumn<QString>("key"); for (const char* key : {"name", "modified", "size", "shuffle", "captured", "dimensions"}) QTest::newRow(key) << key; }
    void theKeyPassFillsTheFolderAndKeepsTheOrder() {
        QFETCH(QString, key);
        const Folder folder;
        ReadGate gate;
        Grid grid(folder.path, key); QVERIFY(grid.settle());
        const auto before = namesOf(grid.model);
        QSignalSpy moves(&grid.model, &QAbstractItemModel::layoutChanged), resets(&grid.model, &QAbstractItemModel::modelReset), changes(&grid.model, &DirectoryEntryModel::sortStateChanged);
        grid.model.requestAllMetadata(); QVERIFY(grid.model.metadataPending()); QCOMPARE(changes.count(), 1);
        for (int i = 0; i < 6; ++i) grid.model.requestMetadata(i, i); // scrolling discards nothing
        QTRY_VERIFY_WITH_TIMEOUT(!grid.model.metadataPending(), kWait);
        QCOMPARE(states(grid.model).count("ready"), 6); QVERIFY(!grid.model.metadataPartial());
        QCOMPARE(namesOf(grid.model), before); QCOMPARE(moves.count() + resets.count(), 0); QCOMPARE(gate.reads(), 6);
        MetadataKeyCache::instance().clear();
        grid.model.requestAllMetadata(); // the second one in a listing
        QVERIFY(!grid.model.metadataPending()); QCOMPARE(gate.reads(), 6);
    }
    void aKeyPassReadsTheWholeFolder() {
        const Folder folder;
        ReadGate gate(true, 4, 0); // the first order's budget is not the pass's
        Grid grid(folder.path, "name");
        grid.model.requestAllMetadata(); QVERIFY(grid.model.metadataPending()); // before the rows are there
        QTRY_VERIFY_WITH_TIMEOUT(!grid.model.metadataPending(), kWait);
        QVERIFY(!grid.model.metadataPartial()); QCOMPARE(gate.reads(), 6); QCOMPARE(states(grid.model).count("ready"), 6);
        // What can't be read is what makes it partial.
        QVERIFY(grid.settle()); QVERIFY(writeFile(folder.dir.filePath("p7.jpg"), "\xFF\xD8 no photo"));
        grid.model.refresh(); QVERIFY(grid.settle()); grid.model.requestAllMetadata();
        QTRY_VERIFY_WITH_TIMEOUT(!grid.model.metadataPending(), kWait); QVERIFY(grid.model.metadataPartial());
    }
    void aFilterReadsThePhotosItShows() {
        const Folder folder;
        ReadGate gate;
        Grid grid(folder.path, "name"); QVERIFY(grid.settle());
        grid.model.setFilter("p1"); grid.model.requestMetadata(0, 5);
        QTRY_COMPARE_WITH_TIMEOUT(states(grid.model), QStringList{"ready"}, kWait);
        grid.model.setFilter("p2"); // as many photos, so the view asks for nothing
        QTRY_COMPARE_WITH_TIMEOUT(states(grid.model), QStringList{"ready"}, kWait);
        QCOMPARE(gate.reads(), 2);
        grid.model.clearFilter(); QTRY_COMPARE_WITH_TIMEOUT(states(grid.model).count("ready"), 6, kWait);
    }
    void aKeyPassIncludesFilteredRows() {
        const Folder folder;
        ReadGate gate;
        Grid grid(folder.path, "name"); QVERIFY(grid.settle());
        grid.model.setFilter("p1"); QCOMPARE(grid.model.count(), 1);
        grid.model.requestAllMetadata(); QTRY_VERIFY_WITH_TIMEOUT(!grid.model.metadataPending(), kWait);
        grid.model.clearFilter(); QCOMPARE(states(grid.model).count("ready"), 6);
    }

    void theGuiThreadKeepsItsBudget_data() { QTest::addColumn<int>("rows"); QTest::newRow("10,000 rows") << 10000; QTest::newRow("100,000 rows") << 100000; }
    void theGuiThreadKeepsItsBudget() {
        QFETCH(int, rows);
        // Many rows and no files: their keys are known already, so results come as fast as they can be shown.
        const QTemporaryDir dir;
        FakeFolder fake; fake.total = rows;
        const SeamScope source(&fake, 2048);
        MetaKeys keys; keys.state = MetaState::Ready; keys.pixelWidth = keys.pixelHeight = 9;
        for (int i = 0; i < fake.total; ++i) MetadataKeyCache::instance().store(directory_scan::keyFor(dir.filePath(fake.name(i))), std::uintmax_t(i), i, keys);
        QList<double> worst;
        for (int round = 0; round < 3; ++round) { // the best of three: something else may hold up one
            Grid grid(dir.path(), "name"); QVERIFY(grid.settle()); QCOMPARE(grid.model.count(), fake.total);
            QSignalSpy changes(&grid.model, &QAbstractItemModel::dataChanged);
            double longest = 0; int window = 0;
            const auto measure = [&](const auto& work) { QElapsedTimer clock; clock.start(); work(); longest = std::max(longest, double(clock.nsecsElapsed()) / 1e6); };
            measure([&] { grid.model.requestAllMetadata(); });
            QElapsedTimer waited; waited.start(); // its own loop, so that every tick is measured
            while (grid.model.metadataPending() && waited.elapsed() < kWait) {
                measure([&] { grid.model.requestMetadata(window, window + 511); });
                window = (window + 512) % 9000;
                measure([] { QCoreApplication::processEvents(); });
            }
            QVERIFY(!grid.model.metadataPending());
            QVERIFY(changes.count() >= fake.total / 64); QCOMPARE(states(grid.model).count("ready"), fake.total);
            worst << longest;
        }
        const double best = *std::min_element(worst.begin(), worst.end());
        qInfo("%d rows: the longest GUI work was %.2f ms, best of three (%.2f, %.2f, %.2f)", rows, best, worst[0], worst[1], worst[2]);
        GLANCELOT_BUDGET_VERIFY2(best < 8, qPrintable(QString("%1 ms").arg(best)));
    }

    // The order and the folder change while another worker goes through 100,000 photos of that folder.
    void theGuiThreadWaitsForNoListing() {
        const QTemporaryDir dir;
        FakeFolder fake; fake.total = 100000;
        const SeamScope source(&fake, 2048);
        detail::setMetaReadSeam({.folderMs = 50}); // long enough that one listing waits while the other goes through the folder
        std::vector<fs::path> files; std::vector<FileMeta> meta;
        for (int i = 0; i < fake.total; ++i) { files.push_back(native(dir.filePath(fake.name(i)))); meta.push_back({.modified = i, .size = std::uintmax_t(i), .known = true}); }
        QList<double> worst;
        for (int round = 0; round < 3; ++round) { // the best of three: something else may hold up one
            Grid grid(dir.path(), "name"); QVERIFY(grid.settle());
            std::atomic_int listings{};
            std::stop_source stop;
            const auto list = [&, stop = stop.get_token()](int step) {
                auto changing = meta;
                const SortKeyScope landing({}); // a key press ends its wait
                while (!stop.stop_requested()) { for (auto& file : changing) file.modified += step; readSortKeys(files, changing, stop); ++listings; }
            };
            auto other = QtConcurrent::run([&] { list(1); }), another = QtConcurrent::run([&] { list(-1); }); // one goes through the folder while the other waits
            const auto end = qScopeGuard([&] { stop.request_stop(); other.waitForFinished(); another.waitForFinished(); });
            double longest = 0; QString what;
            const auto measure = [&](const char* name, const auto& work) {
                QElapsedTimer clock; clock.start(); work();
                if (const double took = double(clock.nsecsElapsed()) / 1e6; took > longest) { longest = took; what = name; }
            };
            QElapsedTimer waited; waited.start();
            for (int i = 0; (i < 200 || listings < 3) && waited.elapsed() < kWait; ++i) {
                measure("another order", [&] { grid.model.setSort(i % 2 ? "name" : "captured", false); });
                measure("a lease", [&] { const SortKeyLease lease(dir.path(), [] {}); });
                measure("a key press", [] { endSortKeyWait(); });
                measure("a question", [&] { sortKeysShown(dir.path()); });
                measure("F5", [&] { refreshSortKeys(dir.path()); });
                std::this_thread::yield();
            }
            measure("another folder", [&] { grid.model.setDirectory({}); });
            stop.request_stop(); other.waitForFinished(); another.waitForFinished();
            QVERIFY(!readSortKeys(files, meta, {})); // a large record that nobody uses, which other folders push out
            for (int folder = 0; folder < 3; ++folder) measure("a lease elsewhere", [&] { const SortKeyLease lease(dir.filePath(QString::number(folder)), [] {}); });
            QVERIFY(listings >= 3);
            worst << longest;
            qInfo("the longest GUI work was %.2f ms (%s)", longest, qPrintable(what));
        }
        const double best = *std::min_element(worst.begin(), worst.end());
        GLANCELOT_BUDGET_VERIFY2(best < 8, qPrintable(QString("%1 ms").arg(best)));
    }

    // ---- The sidecar's rating
    void theOverlayDecidesTheRating() {
        Folder folder(0);
        Exif exif; exif.rating = 2; exif.date = day(1);
        for (const char* name : {"a.jpg", "b.jpg"}) QVERIFY(writeFile(folder.dir.filePath(name), jpeg(QSize(9, 9), exifSegment(exif))));
        std::atomic_int asked{}, sidecar{5};
        setRatingOverlay([&](const QString& path) -> std::optional<std::int8_t> { ++asked; return path.endsWith("a.jpg") && sidecar >= 0 ? std::optional(std::int8_t(sidecar)) : std::nullopt; });
        const auto remove = qScopeGuard([] { setRatingOverlay({}); });
        const auto rating = [](const Grid& grid, int row) { return grid.model.data(grid.model.index(row), DirectoryEntryModel::RatingRole); };
        const auto own = [](const Grid& grid, int row) { return grid.model.data(grid.model.index(row), DirectoryEntryModel::OwnRatingRole); };
        ReadGate gate;
        Grid grid(folder.path); QVERIFY(grid.settle());
        QCOMPARE(asked.load(), 0); QVERIFY(!rating(grid, 0).isValid()); // the sort doesn't ask, and the embedded rating is not shown as final
        QVERIFY(grid.model.data(grid.model.index(0), DirectoryEntryModel::CaptureTimeRole).isValid());
        grid.model.requestMetadata(0, 1);
        QTRY_COMPARE_WITH_TIMEOUT(rating(grid, 0), QVariant(5), kWait); QTRY_COMPARE_WITH_TIMEOUT(rating(grid, 1), QVariant(2), kWait);
        QCOMPARE(gate.reads(), 2); QCOMPARE(asked.load(), 2);
        for (const int row : {0, 1}) QCOMPARE(own(grid, row), QVariant(2)); // what the file says stays apart from that (C2B)
        for (const int value : {1, -1}) { // a changed sidecar, and then none
            sidecar = value; MetadataKeyCache::instance().invalidate(directory_scan::keyFor(folder.dir.filePath("a.jpg"))); grid.model.requestMetadata(0, 1);
            QTRY_COMPARE_WITH_TIMEOUT(rating(grid, 0), QVariant(value < 0 ? 2 : value), kWait);
        }
        setRatingOverlay([](const QString&) { return std::optional(std::int8_t(4)); });
        QVERIFY(!rating(grid, 1).isValid());
        grid.model.requestAllMetadata(); QTRY_COMPARE_WITH_TIMEOUT(rating(grid, 1), QVariant(4), kWait);
    }

    // ---- Settings
    void theNewOrdersSurviveARestart_data() { QTest::addColumn<QString>("key"); QTest::newRow("captured") << "captured"; QTest::newRow("dimensions") << "dimensions"; }
    void theNewOrdersSurviveARestart() {
        QFETCH(QString, key);
        QTemporaryDir config;
        const auto before = qgetenv("GLANCELOT_CONFIG_DIR");
        qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        const auto restore = qScopeGuard([&] { if (before.isNull()) qunsetenv("GLANCELOT_CONFIG_DIR"); else qputenv("GLANCELOT_CONFIG_DIR", before); });
        {
            ViewerController viewer; viewer.setSortKey(key); QCOMPARE(viewer.sortKey(), key);
            const auto saved = [] { QJsonObject o; return readSettings(o).ok() ? o.value("sort").toObject().value("key").toString() : QString(); };
            QTRY_COMPARE_WITH_TIMEOUT(saved(), key, kWait);
        }
        { ViewerController viewer; QCOMPARE(viewer.sortKey(), key); viewer.setSortKey("made up"); QCOMPARE(viewer.sortKey(), key); }
        const QJsonObject saved{{"schema", 1}, {"sort", QJsonObject{{"key", key}}}}; // restoring a backup keeps it too
        const auto merged = recovery::policy::merge({{"schema", 1}}, saved, {});
        QVERIFY(merged.replacement); QCOMPARE(merged.replacement->value("sort").toObject().value("key").toString(), key);
        QCOMPARE(updateSettings([](QJsonObject& o) { o["sort"] = QJsonObject{{"key", "made up"}}; }).ok(), true);
        ViewerController viewer; QCOMPARE(viewer.sortKey(), QString("name")); // what an older build does with a key it doesn't know
    }
};
int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    MetaRolesTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "meta_roles_tests.moc"
