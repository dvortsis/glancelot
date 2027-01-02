// ADOBE-RGB-EXIF: cameras name Adobe RGB (1998) in a JPEG file in two places of the EXIF data, and put no profile in it.
#include "decoder_process.hpp"
#include "../src/worker/decode_protocol.hpp"
#include "../src/worker/picture_reader.hpp"
#include <QBuffer>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>
#include <algorithm>
#include <memory>

using namespace glancelot;

namespace {
QByteArray number(quint32 value, int bytes, bool big) {
    QByteArray out;
    for (int n = 0; n < bytes; ++n) out += char(value >> 8 * (big ? bytes - 1 - n : n));
    return out;
}
struct Exif {
    quint32 space = 0xFFFF;
    QByteArray index{"R03\0", 4};
    bool big = false, indexFirst = false;
    quint32 details = 26, interoperability = 56; // where the directories are said to be
    quint32 entries = 2;                         // of the one with the colour space, as it says

    QByteArray bytes() const {
        const auto entry = [&](quint32 tag, quint32 type, quint32 count, const QByteArray& value) { return number(tag, 2, big) + number(type, 2, big) + number(count, 4, big) + value.leftJustified(4, '\0'); };
        const QByteArray colours = entry(0xA001, 3, 1, number(space, 2, big)), way = entry(0xA005, 4, 1, number(interoperability, 4, big));
        return (big ? "MM" : "II") + number(42, 2, big) + number(8, 4, big)
            + number(1, 2, big) + entry(0x8769, 4, 1, number(details, 4, big)) + number(0, 4, big)          // at 8
            + number(entries, 2, big) + (indexFirst ? way + colours : colours + way) + number(0, 4, big)     // at 26
            + number(1, 2, big) + entry(1, 2, quint32(index.size()), index) + number(0, 4, big);             // at 56
    }
};
QByteArray segment(char marker, const QByteArray& data) { return QByteArray("\xFF") + marker + number(quint32(data.size() + 2), 2, true) + data; }
QByteArray exifSegment(const QByteArray& exif) { return segment('\xE1', QByteArray("Exif\0\0", 6) + exif); }
// One colour, so that the JPEG format changes nothing worth speaking of. It is in the range of both colour spaces.
QByteArray jpeg(const QByteArray& segments, QImage::Format format = QImage::Format_RGB32, const QColorSpace& profile = {}) {
    QImage image(64, 48, QImage::Format_RGB32);
    image.fill(QColor(120, 150, 90));
    if (format != image.format()) image.convertTo(format);
    if (profile.isValid()) image.setColorSpace(profile);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    return image.save(&buffer, "JPEG", 100) ? bytes.insert(2, segments) : QByteArray();
}
QImage fromAdobe(QImage image) {
    image.setColorSpace(QColorSpace::AdobeRgb);
    image.convertToColorSpace(QColorSpace::SRgb, QImage::Format_RGBA8888);
    return image;
}
// The largest difference between two colours; 999 for another size.
int difference(const QImage& a, const QImage& b) {
    if (a.isNull() || a.size() != b.size()) return 999;
    int most = 0;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x) {
            const QRgb p = a.pixel(x, y), q = b.pixel(x, y);
            most = qMax(most, qMax(qAbs(qRed(p) - qRed(q)), qMax(qAbs(qGreen(p) - qGreen(q)), qAbs(qBlue(p) - qBlue(q)))));
        }
    return most;
}
}

class AdobeRgbTests final : public QObject {
    Q_OBJECT
    QTemporaryDir folder;
    QString write(const QString& name, const QByteArray& bytes) const {
        QFile file(folder.filePath(name));
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() ? file.fileName() : QString();
    }

private slots:
    void initTestCase() { QVERIFY(folder.isValid()); }

    // Photo and thumbnail, and the preview of a RAW file, which has EXIF data of its own.
    void theColoursAreConverted_data() {
        QTest::addColumn<QByteArray>("segments");
        QTest::addColumn<QImage::Format>("format");
        QTest::newRow("usual") << exifSegment(Exif{}.bytes()) << QImage::Format_RGB32;
        QTest::newRow("the other byte order") << exifSegment(Exif{.big = true}.bytes()) << QImage::Format_RGB32;
        QTest::newRow("the index first") << exifSegment(Exif{.indexFirst = true}.bytes()) << QImage::Format_RGB32;
        QTest::newRow("behind other segments") << segment('\xE1', "http://ns.adobe.com/xap/1.0/") + segment('\xEC', "x") + exifSegment(Exif{}.bytes()) << QImage::Format_RGB32;
        QTest::newRow("grey") << exifSegment(Exif{}.bytes()) << QImage::Format_Grayscale8;
    }
    void theColoursAreConverted() {
        QFETCH(QByteArray, segments); QFETCH(QImage::Format, format);
        const QByteArray named = jpeg(segments, format), plain = jpeg({}, format);
        QVERIFY(!named.isEmpty());
        for (const bool raw : {false, true}) {
            const QString suffix = raw ? "dng" : "jpg";
            const QString path = write("named." + suffix, raw ? decoder_process::rawFile(named) : named), other = write("plain." + suffix, raw ? decoder_process::rawFile(plain) : plain);
            QVERIFY(!path.isEmpty() && !other.isEmpty());
            const auto photo = decoder_process::photo(path), before = decoder_process::photo(other);
            QVERIFY2(photo.ended && !photo.image.isNull(), qPrintable(photo.error)); QVERIFY(before.ended && !before.image.isNull());
            const QImage wanted = fromAdobe(before.image);
            if (format != QImage::Format_Grayscale8) QVERIFY(difference(before.image, wanted) > 10); // else this shows nothing
            QVERIFY2(difference(photo.image, wanted) <= 1, qPrintable(QString::number(difference(photo.image, wanted))));
            QCOMPARE(photo.message.value("color").toString(), QString(detail::kAdobeRgbByExif)); QCOMPARE(photo.message.value("tagged").toBool(true), false);
            QVERIFY(before.message.value("color").toString() != QLatin1String(detail::kAdobeRgbByExif));
            const auto thumb = decoder_process::thumbnail(path);
            QVERIFY2(thumb.ended && !thumb.image.isNull(), qPrintable(thumb.error));
            QVERIFY2(difference(thumb.image, wanted) <= 1, qPrintable(QString::number(difference(thumb.image, wanted))));
        }
    }
    void othersStay_data() {
        QTest::addColumn<QByteArray>("segments");
        QTest::newRow("no index") << exifSegment(Exif{.interoperability = 0}.bytes());
        QTest::newRow("the index of sRGB") << exifSegment(Exif{.index = QByteArray("R98\0", 4)}.bytes());
        QTest::newRow("the colour space sRGB") << exifSegment(Exif{.space = 1}.bytes());
        QTest::newRow("a shorter index") << exifSegment(Exif{.index = "R03"}.bytes());
        QTest::newRow("a profile that can't be read") << exifSegment(Exif{}.bytes()) + segment('\xE2', QByteArray("ICC_PROFILE\0\1\1nothing", 21));
        QTest::newRow("that profile first") << segment('\xE2', QByteArray("ICC_PROFILE\0\1\1nothing", 21)) + exifSegment(Exif{}.bytes());
        QTest::newRow("the directory is outside") << exifSegment(Exif{.details = 0xFFFFFFF0}.bytes());
        QTest::newRow("the directory is the header") << exifSegment(Exif{.details = 2}.bytes());
        QTest::newRow("the index leads back") << exifSegment(Exif{.interoperability = 26}.bytes());
        QTest::newRow("more entries than there are") << exifSegment(Exif{.index = QByteArray("R98\0", 4), .entries = 0xFFFF}.bytes());
        QTest::newRow("the segment ends early") << exifSegment(Exif{}.bytes().first(60));
    }
    void othersStay() {
        QFETCH(QByteArray, segments);
        const QString path = write("other.jpg", jpeg(segments)), plain = write("plain.jpg", jpeg({}));
        const auto photo = decoder_process::photo(path), before = decoder_process::photo(plain);
        QVERIFY2(photo.ended && !photo.image.isNull(), qPrintable(photo.error)); QVERIFY(before.ended && !before.image.isNull());
        QCOMPARE(difference(photo.image, before.image), 0);
        QCOMPARE(photo.message.value("color").toString(), before.message.value("color").toString());
        QCOMPARE(difference(decoder_process::thumbnail(path).image, decoder_process::thumbnail(plain).image), 0);
    }
    void aProfileWins() {
        const QByteArray segments = exifSegment(Exif{}.bytes());
        const auto both = decoder_process::photo(write("both.jpg", jpeg(segments, QImage::Format_RGB32, QColorSpace::DisplayP3)));
        const auto profile = decoder_process::photo(write("profile.jpg", jpeg({}, QImage::Format_RGB32, QColorSpace::DisplayP3)));
        QVERIFY(both.ended && !both.image.isNull() && profile.ended && !profile.image.isNull());
        QCOMPARE(both.message.value("tagged").toBool(), true); QCOMPARE(both.message.value("color").toString(), profile.message.value("color").toString());
        QCOMPARE(difference(both.image, profile.image), 0);
    }
    // Ink isn't red, green and blue, whatever the EXIF data says.
    void inkStays() {
        QImage ink(64, 48, QImage::Format_CMYK8888);
        for (int y = 0; y < ink.height(); ++y) std::fill_n(reinterpret_cast<quint32*>(ink.scanLine(y)), ink.width(), 0x00305070);
        QByteArray bytes; { QBuffer buffer(&bytes); buffer.open(QIODevice::WriteOnly); QVERIFY(ink.save(&buffer, "JPEG", 100)); }
        const auto named = decoder_process::photo(write("ink.jpg", QByteArray(bytes).insert(2, exifSegment(Exif{}.bytes())))), plain = decoder_process::photo(write("plain.jpg", bytes));
        QVERIFY(named.ended && !named.image.isNull() && plain.ended);
        QCOMPARE(named.message.value("color").toString(), QString(detail::kPlainInk)); QCOMPARE(difference(named.image, plain.image), 0);
    }
    // Cut at every place and with every byte changed, it is read within its own bounds.
    void noByteIsReadOutside() {
        const QByteArray whole = Exif{}.bytes();
        QVERIFY(detail::exifSaysAdobeRgb(whole));
        const auto look = [](const QByteArray& bytes) { // a place of exactly its size, which the sanitizers watch
            const auto exact = std::make_unique<char[]>(size_t(bytes.size()));
            std::copy(bytes.cbegin(), bytes.cend(), exact.get());
            return detail::exifSaysAdobeRgb(QByteArrayView(exact.get(), bytes.size()));
        };
        const qsizetype needed = whole.size() - 4; // the last number says that no directory follows
        for (qsizetype size = 0; size < needed; ++size) QVERIFY2(!look(whole.first(size)), qPrintable(QString::number(size)));
        QVERIFY(look(whole.first(needed)));
        for (qsizetype at = 0; at < whole.size(); ++at)
            for (const char value : {'\0', '\x01', '\x7F', '\xFF'}) { QByteArray changed = whole; changed[at] = value; look(changed); }
    }
};

QTEST_MAIN(AdobeRgbTests)
#include "adobe_rgb_tests.moc"
