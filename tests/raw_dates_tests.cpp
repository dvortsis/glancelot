// RAW-DATES: the date taken in CR3, RAF, ORF and RW2 files, in the keys that sort a folder and in the information panel.
// Every file here is built byte by byte from public descriptions of the formats. No camera wrote one of them.
#include "glancelot/io_scheduler.hpp"
#include "glancelot/metadata_parser.hpp"
#include "glancelot/navigation.hpp"
#include "fs_revision.hpp"
#include "meta_roles_test_support.hpp"
#include "metadata_raw_date.hpp"
#include <QDateTime>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <optional>

using namespace glancelot;
namespace {
const QByteArray kDate = "2026:03:29 02:30:05"; // in the hour that summer time skips in Europe
const QSize kOther(1600, 1200);                 // of the JPEG beside the photo, which isn't the photo's
qint64 wallTime() { return QDateTime(QDate(2026, 3, 29), QTime(2, 30, 5), QTimeZone::UTC).toMSecsSinceEpoch(); }

// ---- TIFF
struct Entry { quint16 tag; quint16 type; quint32 count; quint32 value; QByteArray data; };
Entry ascii(quint16 tag, const QByteArray& text) { return {tag, 2, quint32(text.size() + 1), 0, text + '\0'}; }
Entry number(quint16 tag, quint32 value) { return {tag, 4, 1, value, {}}; }
QList<Entry> dates(const Exif& exif) {
    QList<Entry> all;
    if (!exif.date.isEmpty()) all << ascii(0x9003, exif.date);
    if (!exif.offset.isEmpty()) all << ascii(0x9011, exif.offset);
    if (!exif.subsecond.isEmpty()) all << ascii(0x9291, exif.subsecond);
    return all;
}
// A directory that stands at `at`, with its longer values right behind it.
QByteArray directoryAt(quint32 at, const QList<Entry>& entries, bool little) {
    Writer w{little, {}};
    QByteArray data;
    const quint32 dataAt = at + 2 + quint32(entries.size()) * 12 + 4;
    w.number(quint32(entries.size()), 2);
    for (const Entry& entry : entries) {
        w.number(entry.tag, 2); w.number(entry.type, 2); w.number(entry.count, 4);
        if (entry.data.size() > 4) { w.number(dataAt + quint32(data.size()), 4); data += entry.data; }
        else if (!entry.data.isEmpty()) w.out += entry.data.leftJustified(4, '\0');
        else w.number(entry.value, 4);
    }
    w.number(0, 4);
    return w.out + data;
}
// A block with one directory.
QByteArray block(const QList<Entry>& entries, bool little = true, quint32 first = 8) {
    Writer w{little, little ? QByteArray("II") : QByteArray("MM")};
    w.number(42, 2); w.number(first, 4);
    return w.out + directoryAt(8, entries, little);
}
const QByteArray kSensor(300, 'R');

// ---- CR3: boxes
QByteArray sized(quint32 size, const QByteArray& type) { Writer w{false, {}}; w.number(size, 4); return w.out + type; }
QByteArray box(const QByteArray& type, const QByteArray& content) { return sized(quint32(content.size() + 8), type) + content; }
const QByteArray kCanon = QByteArray::fromHex("85c0b687820f11e08111f4ce462b6a48");
QByteArray fileType() { return box("ftyp", QByteArray("crx \0\0\0\1crx isom", 16)); }
QByteArray camera(const QByteArray& content) { return box("uuid", kCanon + content); }
QByteArray cr3Of(const QByteArray& inMovie) { return fileType() + box("moov", inMovie) + box("mdat", kSensor); }
// CMT1 has the time of the last change, which is no date taken.
QByteArray cr3(const QByteArray& exif) {
    return cr3Of(camera(box("CNCV", "CanonCR3_001/00.09.00/00.00.00") + box("CMT1", block({ascii(0x0132, "2001:01:01 00:00:00")})) + box("CMT2", exif) + box("THMB", QByteArray(40, '\0')))
                 + box("mvhd", QByteArray(20, '\0')));
}

// ---- RAF: a header and a JPEG
QByteArray raf(const QByteArray& picture, std::optional<quint32> at = {}, std::optional<quint32> size = {}, int place = 148) {
    Writer w{false, QByteArray("FUJIFILMCCD-RAW 0201FF000000").leftJustified(84, '\0')};
    w.number(at.value_or(quint32(place)), 4); w.number(size.value_or(quint32(picture.size())), 4);
    return w.out.leftJustified(place, '\0') + picture + kSensor;
}

// ---- ORF: TIFF with another signature
QByteArray orf(const char* signature, const QByteArray& tiff) { return QByteArray(signature, 4) + tiff.mid(4) + kSensor; }

// ---- RW2: a little-endian directory at 0x18 with numbers of its own, the camera's JPEG (0x002E) and an Exif directory
struct Rw2 {
    QList<Entry> own;     // the Exif directory; none if empty
    QByteArray jpeg;      // none if empty
    std::optional<quint32> exifAt{}, jpegAt{}; // instead of the right place
};
QByteArray rw2(const Rw2& parts) {
    // Tags 1 to 7 are about the sensor here. In a GPS directory they would be a position.
    QList<Entry> main{{1, 7, 4, 0, "0340"}, number(2, 6000), number(3, 4000), number(4, 8), number(5, 8), number(6, 3976), number(7, 5976)};
    const quint32 start = 0x18, ownAt = start + 2 + quint32(main.size() + 2) * 12 + 4;
    const QByteArray own = parts.own.isEmpty() ? QByteArray() : directoryAt(ownAt, parts.own, true);
    main << Entry{0x002E, 7, quint32(parts.jpeg.size()), parts.jpegAt.value_or(ownAt + quint32(own.size())), {}}
         << number(0x8769, parts.exifAt.value_or(parts.own.isEmpty() ? 0 : ownAt));
    Writer w{true, QByteArray("IIU\0", 4)};
    w.number(start, 4);
    return w.out.leftJustified(start, '\0') + directoryAt(start, main, true) + own + parts.jpeg + kSensor;
}

struct File { const char* name; QByteArray bytes; };
// The same date in each format. What else the Exif block of the JPEG or the ORF says must not show.
QList<File> files(Exif exif) {
    Exif more = exif;
    more.size = kOther; more.orientation = 6; more.rating = 4;
    const QByteArray picture = jpeg(kOther, exifSegment(more));
    Exif big = more, little = more;
    big.little = false; little.little = true;
    return {{"photo.cr3", cr3(block(dates(exif), exif.little))}, {"photo.raf", raf(picture)},
            {"photo.orf", exif.little ? orf("IIRO", tiffBlock(little, kOther)) : orf("MMOR", tiffBlock(big, kOther))},
            {"photo.rw2", rw2({dates(exif), picture})}};
}
Exif dated() { Exif exif; exif.date = kDate; exif.subsecond = "25"; exif.offset = "-03:30"; return exif; }
bool dateIs(const std::optional<detail::RawDate>& found, const Exif& exif) { return found && !found->damaged && found->text == exif.date && found->subsecond == exif.subsecond && found->offset == exif.offset; }
qsizetype dateRows(const MetadataRecord& record) { return std::count_if(record.items.cbegin(), record.items.cend(), [](const auto& item) { return item.key == QStringLiteral("Exif.Photo.DateTimeOriginal"); }); }
}

class RawDatesTests : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    QString place(const QString& name, const QByteArray& bytes) const {
        const QString path = dir.filePath(name);
        return writeFile(path, bytes) ? path : QString();
    }
private slots:
    void init() {
        IoScheduler::instance().reset();
        installSortKeyReader(); MetadataKeyCache::instance().clear(); detail::forgetSortKeys(); detail::setMetaReadSeam({}); setRatingOverlay({});
    }

    void readsTheDate_data() {
        QTest::addColumn<QString>("name"); QTest::addColumn<QByteArray>("bytes");
        for (const bool little : {true, false}) {
            Exif exif = dated(); exif.little = little;
            for (const File& file : files(exif)) QTest::addRow("%s, %s", file.name, little ? "little-endian" : "big-endian") << QString(file.name) << file.bytes;
        }
        QTest::newRow("ORF, the third signature") << "photo.orf" << orf("IIRS", tiffBlock(dated()));
        const QByteArray picture = jpeg(kOther, exifSegment(dated()));
        QTest::newRow("RAF, other segments and padding first") << "photo.raf" << raf(jpeg(kOther, segment(0xE0, "JFIF") + QByteArray("\xFF\xFF", 2) + segment(0xE1, "http://ns.adobe.com/xap/1.0/") + exifSegment(dated())));
        QTest::newRow("RW2, in the JPEG only") << "photo.rw2" << rw2({{}, picture});
        QTest::newRow("RW2, in the file's own directory only") << "photo.rw2" << rw2({dates(dated()), {}});
        Exif never; never.date = "0000:00:00 00:00:00"; never.subsecond = "99"; never.offset = "+09:00";
        QTest::newRow("RW2, zeros in the JPEG") << "photo.rw2" << rw2({dates(dated()), jpeg(kOther, exifSegment(never))});
        never.date = QByteArray(19, ' ');
        QTest::newRow("RW2, blanks in the JPEG") << "photo.rw2" << rw2({dates(dated()), jpeg(kOther, exifSegment(never))});
    }
    void readsTheDate() {
        QFETCH(QString, name); QFETCH(QByteArray, bytes);
        const QString path = place(name, bytes), photo = place("same.jpg", jpeg(QSize(40, 30), exifSegment(dated())));
        QVERIFY(!path.isEmpty() && !photo.isEmpty());
        const MetaKeys keys = readMetaKeys(path, {}), inJpeg = readMetaKeys(photo, {});
        QCOMPARE(int(keys.state), int(MetaState::Ready));
        QCOMPARE(keys.captureTime.value_or(-1), wallTime() + 250);
        QCOMPARE(int(keys.captureOffsetMinutes.value_or(-1000)), -210);
        QCOMPARE(keys.captureTime.value_or(-1), inJpeg.captureTime.value_or(-2)); // as in a JPEG
        QCOMPARE(keys.captureOffsetMinutes.value_or(-1000), inJpeg.captureOffsetMinutes.value_or(-2000));
        // The size and the rating beside the date are the small picture's. They stay unknown, as before.
        QCOMPARE(QSize(int(keys.pixelWidth), int(keys.pixelHeight)), QSize(0, 0));
        QVERIFY(!keys.rating);
        QVERIFY(!keys.ratingKnown); // only the date was looked for, so a mark first asks for the rating inside the photo

        const MetadataRecord record = MetadataParser::parse(path, 1), ofJpeg = MetadataParser::parse(photo, 1);
        QCOMPARE(record.dateTimeOriginal, QString::fromLatin1(kDate));
        QCOMPARE(record.dateTimeOriginal, ofJpeg.dateTimeOriginal);
        QCOMPARE(dateRows(record), 1);
        QVERIFY(record.hasMetadata);
        QVERIFY(!record.hasGps && record.storedWidth <= 0 && record.orientationCode == 1);
    }

    // Files that begin almost like one of the four belong to other readers, or to none.
    void otherFilesAreLeftAlone_data() {
        QTest::addColumn<QByteArray>("bytes");
        Exif big = dated(); big.little = false;
        const QByteArray little = tiffBlock(dated());
        QTest::newRow("TIFF, little-endian") << little;
        QTest::newRow("TIFF, big-endian") << tiffBlock(big);
        QTest::newRow("BigTIFF") << QByteArray("II+\0", 4) + little.mid(4);
        QTest::newRow("camera profile") << QByteArray("IIRC") + little.mid(4);
        QTest::newRow("HEIC") << cr3(block(dates(dated()))).replace("crx ", "heic");
    }
    void otherFilesAreLeftAlone() {
        QFETCH(QByteArray, bytes);
        QVERIFY(!detail::rawDate(bytes, bytes.size()));
    }

    void noDateIsNoGuess_data() {
        QTest::addColumn<QByteArray>("date"); QTest::addColumn<int>("rows");
        QTest::newRow("no date") << QByteArray() << 0;
        QTest::newRow("a clock that was never set") << QByteArray("0000:00:00 00:00:00") << 1;
        QTest::newRow("blanks") << QByteArray("                   ") << 0;
        QTest::newRow("a day that doesn't exist") << QByteArray("2026:02:30 10:00:00") << 1;
        QTest::newRow("cut short") << QByteArray("2026:03") << 1;
    }
    void noDateIsNoGuess() {
        QFETCH(QByteArray, date); QFETCH(int, rows);
        Exif exif = dated(); exif.date = date;
        for (const File& file : files(exif)) {
            const QString path = place(file.name, file.bytes);
            QVERIFY(!path.isEmpty());
            const MetaKeys keys = readMetaKeys(path, {});
            QVERIFY2(keys.state == MetaState::Unavailable && !keys.captureTime && !keys.captureOffsetMinutes, file.name);
            const MetadataRecord record = MetadataParser::parse(path, 1); // the panel shows what stands there, as for a JPEG
            QVERIFY2(record.dateTimeOriginal == QString::fromLatin1(date).trimmed() && dateRows(record) == rows, file.name);
        }
    }

    // The date, its fraction and its offset come from one block. The one in the JPEG comes first.
    void rw2BlocksAreNotMixed() {
        Exif own; own.date = "2020:01:01 00:00:00"; own.offset = "+09:00";
        Exif inJpeg; inJpeg.date = kDate; inJpeg.subsecond = "25";
        const QString path = place("mixed.rw2", rw2({dates(own), jpeg(kOther, exifSegment(inJpeg))}));
        const MetaKeys keys = readMetaKeys(path, {});
        QCOMPARE(keys.captureTime.value_or(-1), wallTime() + 250);
        QVERIFY(!keys.captureOffsetMinutes);
    }

    void everyCutIsSafe_data() {
        QTest::addColumn<QString>("name"); QTest::addColumn<QByteArray>("bytes");
        for (const bool little : {true, false}) {
            Exif exif = dated(); exif.little = little;
            for (const File& file : files(exif)) QTest::addRow("%s, %s", file.name, little ? "little-endian" : "big-endian") << QString(file.name) << file.bytes;
        }
    }
    void everyCutIsSafe() {
        QFETCH(QString, name); QFETCH(QByteArray, bytes);
        const Exif exif = dated();
        qsizetype enough = -1; // the bytes that the date needs
        for (qsizetype size = 0; size <= bytes.size(); ++size) {
            const QByteArray start = bytes.left(size), at = QByteArray::number(size);
            const auto cut = detail::rawDate(start, size);            // the file ends here
            const auto limited = detail::rawDate(start, bytes.size()); // the read limit is here, and the file goes on
            if (cut && !cut->text.isEmpty()) {
                QVERIFY2(dateIs(cut, exif), at.constData());
                if (enough < 0) enough = size;
            } else QVERIFY2(enough < 0, at.constData()); // once it is there it stays
            if (limited) {
                QVERIFY2(!limited->damaged, at.constData());
                QVERIFY2(limited->text.isEmpty() || limited->text == exif.date, at.constData());
                QVERIFY2(limited->subsecond.isEmpty() || limited->subsecond == exif.subsecond, at.constData());
                QVERIFY2(limited->offset.isEmpty() || limited->offset == exif.offset, at.constData());
            }
        }
        QVERIFY(enough > 0 && enough < bytes.size());
        // One byte less, and the header leads out of the file. That is damage, as in a JPEG.
        const auto broken = detail::rawDate(bytes.left(enough - 1), enough - 1);
        QVERIFY(broken && broken->damaged);
        QCOMPARE(int(readMetaKeys(place(name, bytes.left(enough - 1)), {}).state), int(MetaState::Failed));
        QCOMPARE(int(readMetaKeys(place(name, bytes.left(enough)), {}).state), int(MetaState::Ready));
    }

    void badHeaders_data() {
        QTest::addColumn<QString>("name"); QTest::addColumn<QByteArray>("bytes"); QTest::addColumn<int>("state");
        const auto row = [](const char* what, const char* name, const QByteArray& bytes, MetaState state) { QTest::newRow(what) << QString(name) << bytes << int(state); };
        const auto ready = MetaState::Ready, none = MetaState::Unavailable, failed = MetaState::Failed;
        const auto fault = [](Exif::Fault kind) { Exif exif = dated(); exif.fault = kind; return exif; };
        const QByteArray exif = block(dates(dated())), inCamera = camera(box("CMT2", exif)), sensor = box("mdat", kSensor);
        const auto wide = [](quint32 high, quint32 low) { Writer w{false, {}}; w.number(high, 4); w.number(low, 4); return w.out; };

        row("CR3, the box of another maker", "a.cr3", cr3Of(box("uuid", QByteArray(16, 'x') + box("CMT2", exif))), none);
        row("CR3, no Exif box", "a.cr3", cr3Of(camera(box("CMT1", exif))), none);
        row("CR3, an Exif box that is no TIFF", "a.cr3", cr3(QByteArray(100, 'x')), none);
        row("CR3, a box up to the end", "a.cr3", fileType() + sized(0, "moov") + inCamera, ready);
        row("CR3, a box smaller than its own start", "a.cr3", fileType() + sized(7, "moov") + inCamera, failed);
        row("CR3, a box that is too long", "a.cr3", fileType() + sized(0x7FFFFFFF, "moov") + inCamera, failed);
        row("CR3, a box longer than the one around it", "a.cr3", cr3Of(camera(sized(0xFFFFFFF0, "CMT2") + exif)), failed);
        row("CR3, a 64-bit length", "a.cr3", fileType() + sized(1, "moov") + wide(0, quint32(inCamera.size() + 16)) + inCamera + sensor, ready);
        row("CR3, a 64-bit length smaller than the box's start", "a.cr3", fileType() + sized(1, "moov") + wide(0, 15) + inCamera + sensor, failed);
        row("CR3, the largest 64-bit length", "a.cr3", fileType() + sized(1, "moov") + wide(0xFFFFFFFF, 0xFFFFFFFF) + inCamera + sensor, failed);
        row("CR3, a 64-bit length with the sign's bit", "a.cr3", fileType() + sized(1, "moov") + wide(0x80000000, 16) + inCamera + sensor, failed);
        row("CR3, the 64th box", "a.cr3", fileType() + box("free", {}).repeated(62) + box("moov", inCamera), ready);
        row("CR3, the 65th box", "a.cr3", fileType() + box("free", {}).repeated(63) + box("moov", inCamera), none);
        row("CR3, a directory out of the box", "a.cr3", cr3(block(dates(dated()), true, 0xFFFFFFF0)), failed);
        row("CR3, no directory", "a.cr3", cr3(block(dates(dated()), true, 0)), none);
        QByteArray entries = exif; entries[8] = char(0xFF); entries[9] = char(0xFF);
        row("CR3, more entries than the box has", "a.cr3", cr3(entries), failed);
        row("CR3, a date of 4 GB", "a.cr3", cr3(block({{0x9003, 2, 0xFFFFFFFF, 8, {}}})), failed);
        row("CR3, a date at the end of 32 bits", "a.cr3", cr3(block({{0x9003, 2, 20, 0xFFFFFFFF, {}}})), failed);
        row("CR3, the date is entry 1,024", "a.cr3", cr3(block(QList<Entry>(1023, number(0x0001, 0)) + dates(dated()).first(1))), ready);
        row("CR3, the date is entry 1,025", "a.cr3", cr3(block(QList<Entry>(1024, number(0x0001, 0)) + dates(dated()).first(1))), none);

        const QByteArray picture = jpeg(kOther, exifSegment(dated())), start("\xFF\xD8", 2);
        row("RAF, a picture far out of the file", "a.raf", raf(picture, 0xFFFFFFFF, 0xFFFFFFFF), failed);
        row("RAF, a picture at the end of the file", "a.raf", raf(picture, quint32(148 + picture.size() + kSensor.size())), failed);
        row("RAF, no picture at its place", "a.raf", raf(picture, 100), none);
        row("RAF, the header as the picture", "a.raf", raf(picture, 0), none);
        row("RAF, an empty picture", "a.raf", raf(picture, 148, 0), none);
        row("RAF, a picture longer than the file", "a.raf", raf(picture, 148, 0xFFFFFFFF), ready);
        row("RAF, a picture shorter than its Exif block", "a.raf", raf(picture, 148, 60), failed);
        row("RAF, a picture without Exif", "a.raf", raf(jpeg(kOther)), none);
        row("RAF, a picture that ends at once", "a.raf", raf(start + QByteArray("\xFF\xD9", 2)), none);
        row("RAF, no segment behind the start", "a.raf", raf(start + "no picture"), none);
        row("RAF, a segment without its own length", "a.raf", raf(start + QByteArray("\xFF\xE1\0\1", 4) + "Exif"), failed);
        row("RAF, a segment longer than the picture", "a.raf", raf(start + QByteArray("\xFF\xE1\xFF\xFF", 4) + QByteArray("Exif\0\0", 6) + exif), failed);
        row("RAF, only padding", "a.raf", raf(start + QByteArray(200, '\xFF')), failed);

        for (const auto& [what, kind] : {std::pair("that leads back to the main one", Exif::ExifIsMain), std::pair("with a date outside", Exif::DateOutside), std::pair("behind a main one outside", Exif::MainOutside)}) {
            row(qPrintable(QString("ORF, a directory %1").arg(what)), "a.orf", orf("IIRO", tiffBlock(fault(kind))), failed);
            row(qPrintable(QString("RAF, a directory %1").arg(what)), "a.raf", raf(jpeg(kOther, exifSegment(fault(kind)))), failed);
            row(qPrintable(QString("RW2, a directory %1, and no other date").arg(what)), "a.rw2", rw2({{}, jpeg(kOther, exifSegment(fault(kind)))}), failed);
            row(qPrintable(QString("RW2, a directory %1, and a good one").arg(what)), "a.rw2", rw2({dates(dated()), jpeg(kOther, exifSegment(fault(kind)))}), ready);
        }
        row("RW2, a picture out of the file, and no other date", "a.rw2", rw2({{}, picture, {}, 0xFFFFFFF0}), failed);
        row("RW2, a picture out of the file, and a good directory", "a.rw2", rw2({dates(dated()), picture, {}, 0xFFFFFFF0}), ready);
        row("RW2, the file as its own picture", "a.rw2", rw2({{}, picture, {}, 0}), none);
        row("RW2, a directory that leads back to the main one", "a.rw2", rw2({dates(dated()), {}, 0x18}), failed);
        row("RW2, a directory out of the file", "a.rw2", rw2({dates(dated()), {}, 0xFFFFFFF0}), failed);
        row("RW2, a main directory out of the file", "a.rw2", rw2({dates(dated()), {}}).replace(4, 4, "\xF0\xFF\xFF\xFF", 4), failed);
    }
    void badHeaders() {
        QFETCH(QString, name); QFETCH(QByteArray, bytes); QFETCH(int, state);
        const QString path = place(name, bytes);
        QVERIFY(!path.isEmpty());
        const bool ready = state == int(MetaState::Ready);
        const auto found = detail::rawDate(bytes, bytes.size());
        QVERIFY(found);
        QCOMPARE(found->text, ready ? kDate : QByteArray());
        QCOMPARE(found->damaged, state == int(MetaState::Failed));
        const MetaKeys keys = readMetaKeys(path, {});
        QCOMPARE(int(keys.state), state);
        QCOMPARE(keys.captureTime.has_value(), ready);
        QCOMPARE(MetadataParser::parse(path, 1).dateTimeOriginal, ready ? QString::fromLatin1(kDate) : QString());
    }

    // The keys come from the first 64 KiB. What is behind them is unknown, not damaged. The panel reads 256 KiB.
    void theReadLimitIsNoDamage_data() {
        QTest::addColumn<QString>("name"); QTest::addColumn<QByteArray>("bytes"); QTest::addColumn<bool>("sorted");
        const QByteArray picture = jpeg(kOther, exifSegment(dated())), much(1024 * 1024, 'R');
        const int limit = int(MetaKeys::kMaxReadBytes);
        QTest::newRow("RAF, the picture behind the limit") << "b.raf" << raf(picture, {}, {}, limit + 5000) << false;
        QTest::newRow("RAF, the Exif block across the limit") << "b.raf" << raf(picture, {}, {}, limit - 40) << false;
        QTest::newRow("RW2, the picture behind the limit, and a good directory") << "b.rw2" << rw2({dates(dated()), picture, {}, quint32(limit + 5000)}).leftJustified(limit + 9000, 'R') << true;
        QTest::newRow("CR3, the date behind the limit") << "b.cr3" << fileType() + box("free", QByteArray(limit, '\0')) + box("moov", camera(box("CMT2", block(dates(dated()))))) << false;
        for (const File& file : files(dated())) QTest::addRow("%s of more than a megabyte", file.name) << QString(file.name) << file.bytes + much << true;
    }
    void theReadLimitIsNoDamage() {
        QFETCH(QString, name); QFETCH(QByteArray, bytes); QFETCH(bool, sorted);
        const QString path = place(name, bytes);
        QVERIFY(!path.isEmpty());
        const MetaKeys keys = readMetaKeys(path, {});
        QCOMPARE(int(keys.state), int(sorted ? MetaState::Ready : MetaState::Unavailable));
        QCOMPARE(keys.captureTime.value_or(-1), sorted ? wallTime() + 250 : -1);
        QCOMPARE(MetadataParser::parse(path, 1).dateTimeOriginal, QString::fromLatin1(kDate));
    }

    // All four among others in one folder, each opened once.
    void aFolderIsSortedByDate() {
        QTemporaryDir folder;
        const auto on = [](int day) { Exif exif; exif.date = QString("2026:03:%1 10:00:00").arg(day, 2, 10, QChar('0')).toLatin1(); return exif; };
        const QList<std::pair<QString, QByteArray>> photos{
            {"a.cr3", files(on(6))[0].bytes}, {"b.raf", files(on(5))[1].bytes}, {"c.orf", files(on(4))[2].bytes}, {"d.rw2", files(on(3))[3].bytes},
            {"e.jpg", jpeg(kOther, exifSegment(on(2)))}, {"f.nef", tiffBlock(on(1), kOther)}, {"g.raf", files(Exif{})[1].bytes}};
        for (const auto& [name, bytes] : photos) {
            // A fixed time and one read: Windows brings a folder's own copy of a new file's size and time up to date later, which would look like an edit.
            std::error_code error;
            QVERIFY(writeFile(folder.filePath(name), bytes));
            const auto path = fs_watch::native(folder.filePath(name));
            std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now() - std::chrono::hours(1), error);
            QFile file(folder.filePath(name));
            QVERIFY(!error && file.open(QIODevice::ReadOnly) && !file.readAll().isEmpty());
        }
        ReadGate gate(true, kFolderKeyFiles, 600000); // a slow machine still reads them all before the order shows
        const auto names = [&](bool descending) {
            QStringList all;
            for (const auto& file : sortedImageFiles(fs_watch::native(folder.path()), {SortKey::Captured, descending})) all << fs_watch::display(file.filename());
            return all;
        };
        QCOMPARE(names(false), (QStringList{"f.nef", "e.jpg", "d.rw2", "c.orf", "b.raf", "a.cr3", "g.raf"}));
        QCOMPARE(names(true), (QStringList{"a.cr3", "b.raf", "c.orf", "d.rw2", "e.jpg", "f.nef", "g.raf"})); // without a date: last both ways
        QCOMPARE(gate.reads(), int(photos.size()));
    }
};
QTEST_MAIN(RawDatesTests)
#include "raw_dates_tests.moc"
