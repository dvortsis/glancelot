// FMT-FIXTURES: every format and variant in tests/format-fixtures.json, decoded as the app does it. The files and the
// pixels to expect come from scripts/generate-fixture.py, which uses no image library. scripts/ci/check_capabilities.py
// holds docs/SUPPORTED-CAPABILITIES.md to the same list.
#include <QtTest>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QUuid>
#include "glancelot/animation_controller.hpp"
#include "glancelot/navigation.hpp"
#include "glancelot/raw_preview.hpp"
#include "transfer_segment.hpp"
#include "../src/worker/decode_protocol.hpp"

namespace {
constexpr int kDeadline = 20000;

struct Frame {
    QImage picture;
    int delay = 0;
};

struct Fixture {
    QString name;
    QString gap; // why the file is known not to be shown right; empty if it is
    QImage now;  // for a gap: the picture that is shown instead,
    QString photoError, thumbnailError; // or how it is refused
    int tolerance = 0;
    int tile = 0;
    QList<Frame> frames;
};

QByteArray contents(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QJsonObject nextMessage(QProcess& decoder) {
    QElapsedTimer timer;
    timer.start();
    while (!decoder.canReadLine() && timer.elapsed() < kDeadline)
        if (!decoder.waitForReadyRead(kDeadline)) break;
    return QJsonDocument::fromJson(decoder.readLine()).object();
}

struct Decoded {
    QImage image;
    QString error, colours;
    bool ended = false; // the process answered and ended by itself
};

// A photo: its size first, then the pixels through shared memory.
Decoded decodePhoto(const QString& path) {
    Decoded result;
    QProcess decoder;
    decoder.start(QStringLiteral(GLANCELOT_DECODER_PATH), {path});
    QJsonObject message = nextMessage(decoder);
    if (message.value("phase").toString() == "probe") {
        glancelot::detail::TransferSegment memory(QStringLiteral("glancelot-fixture-test-") + QUuid::createUuid().toString(QUuid::WithoutBraces));
        if (memory.create(message.value("bytes").toInteger())) {
            decoder.write(QJsonDocument(QJsonObject{{"key", memory.key()}}).toJson(QJsonDocument::Compact) + '\n');
            message = nextMessage(decoder);
            if (message.value("phase").toString() == "decoded")
                result.image = QImage(static_cast<const uchar*>(memory.constData()), message.value("width").toInt(), message.value("height").toInt(),
                                      QImage::Format_RGBA8888).copy();
        }
    }
    const QString phase = message.value("phase").toString();
    result.error = message.value("error").toString();
    result.colours = message.value("color").toString();
    decoder.write("\n");
    decoder.closeWriteChannel();
    result.ended = decoder.waitForFinished(kDeadline) && decoder.exitStatus() == QProcess::NormalExit
                   && decoder.exitCode() == (phase == "decoded" ? 0 : 1) && (phase == "decoded" || phase == "error");
    return result;
}

Decoded decodeThumbnail(const QString& path) {
    Decoded result;
    QProcess decoder;
    decoder.start(QStringLiteral(GLANCELOT_DECODER_PATH), {QStringLiteral("--thumbnail-server")});
    // No fixture is larger than the edge, so nothing is scaled.
    decoder.write(QJsonDocument(QJsonObject{{"id", 1}, {"path", path}, {"edge", 256}}).toJson(QJsonDocument::Compact) + '\n');
    decoder.closeWriteChannel();
    result.ended = decoder.waitForFinished(kDeadline) && decoder.exitStatus() == QProcess::NormalExit && decoder.exitCode() == 0;
    const QJsonObject message = QJsonDocument::fromJson(decoder.readLine()).object();
    const QByteArray pixels = decoder.readAll();
    result.error = message.value("error").toString();
    if (message.value("phase").toString() == "thumb" && pixels.size() == message.value("bytes").toInteger())
        result.image = QImage(reinterpret_cast<const uchar*>(pixels.constData()), message.value("width").toInt(), message.value("height").toInt(),
                              QImage::Format_RGBA8888).copy();
    return result;
}

// What a file holds, read from its own bytes and not from its name. A decoder goes by the same bytes, but it doesn't say
// what it found. Only what the names of the fixtures and variants speak of is read.
class Contents {
public:
    explicit Contents(const QByteArray& bytes) : m_bytes(bytes) {}

    QString facts(bool raw) const {
        if (raw) return rawFacts();
        if (starts("\xFF\xD8")) return "JPEG " + jpegFacts(0).join(", ");
        if (starts("\x89PNG\r\n\x1A\n")) return pngFacts();
        if (starts("BM")) return bmpFacts();
        if (starts("GIF")) return gifFacts();
        if (starts("RIFF") && at("WEBP", 8)) return webpFacts();
        if (starts("II") || starts("MM")) return tiffFacts();
        return QStringLiteral("unknown");
    }

private:
    bool at(QByteArrayView text, qsizetype place) const { return place + text.size() <= m_bytes.size() && QByteArrayView(m_bytes).sliced(place, text.size()) == text; }
    bool starts(QByteArrayView text) const { return at(text, 0); }
    // A number of up to four bytes; 0 past the end.
    quint32 number(qsizetype place, int bytes, bool bigEndian) const {
        quint32 value = 0;
        if (place < 0 || place + bytes > m_bytes.size()) return 0;
        for (int n = 0; n < bytes; ++n) value |= quint32(uchar(m_bytes[place + n])) << 8 * (bigEndian ? bytes - 1 - n : n);
        return value;
    }
    static QString size(quint32 width, quint32 height) { return QStringLiteral("%1x%2").arg(width).arg(height); }
    static QString bits(quint32 count) { return count == 1 ? QStringLiteral("1 bit") : QStringLiteral("%1 bits").arg(count); }
    static QString pictures(int count) { return count == 1 ? QStringLiteral("1 picture") : QStringLiteral("%1 pictures").arg(count); }

    // The orientation in EXIF data, or 0.
    quint32 orientation(qsizetype exif) const {
        const bool big = at("MM", exif);
        const qsizetype directory = exif + number(exif + 4, 4, big);
        for (quint32 n = 0; n < number(directory, 2, big); ++n)
            if (number(directory + 2 + n * 12, 2, big) == 0x112) return number(directory + 10 + n * 12, 2, big);
        return 0;
    }

    // The picture's size comes first. Empty if there is no JPEG picture here.
    QStringList jpegFacts(qsizetype place) const {
        QStringList facts;
        qsizetype pos = place + 2;
        for (; at("\xFF", pos) && !at("\xFF\xDA", pos) && !at("\xFF\xD9", pos); pos += 2 + number(pos + 2, 2, true)) {
            const quint32 marker = number(pos + 1, 1, true);
            if (at(QByteArrayView("Exif\0\0", 6), pos + 4)) facts << QStringLiteral("orientation %1").arg(orientation(pos + 10));
            if (at("ICC_PROFILE", pos + 4)) facts << QStringLiteral("profile");
            if (marker == 0xEE && at("Adobe", pos + 4)) facts << QStringLiteral("Adobe %1").arg(number(pos + 15, 1, true));
            if (marker == 0xC0 || marker == 0xC2) {
                const quint32 components = number(pos + 9, 1, true);
                QString kind = components == 1 ? "grey" : components == 3 ? "3 colours" : components == 4 ? "4 inks" : "unknown";
                if (components == 3) {
                    const quint32 first = number(pos + 11, 1, true), second = number(pos + 14, 1, true), third = number(pos + 17, 1, true);
                    if (first == 0x22 && second == 0x11 && third == 0x11) kind += ", half resolution";
                    else if (first != second || first != third) kind += ", another resolution";
                }
                facts = QStringList{size(number(pos + 7, 2, true), number(pos + 5, 2, true)), marker == 0xC0 ? "baseline" : "progressive", kind} + facts;
            }
        }
        return at("\xFF\xDA", pos) && facts.join(' ').contains("x") ? facts : QStringList();
    }

    QString pngFacts() const {
        const quint32 depth = number(24, 1, true), kind = number(25, 1, true);
        QStringList facts{size(number(16, 4, true), number(20, 4, true)),
                          QHash<quint32, QString>{{0, "grey"}, {2, "colour"}, {3, "palette"}, {4, "grey and alpha"}, {6, "colour and alpha"}}.value(kind, "unknown"), bits(depth)};
        if (number(28, 1, true)) facts << "interlaced";
        int frames = 0, announced = 0; // without its acTL chunk, the file is a plain PNG
        for (qsizetype pos = 8; pos + 12 <= m_bytes.size(); pos += 12 + number(pos, 4, true)) {
            if (at("tRNS", pos + 4)) facts << "transparency";
            if (at("iCCP", pos + 4)) facts << "profile";
            if (at("eXIf", pos + 4)) facts << QStringLiteral("orientation %1").arg(orientation(pos + 8));
            if (at("acTL", pos + 4)) announced = int(number(pos + 8, 4, true));
            if (at("fcTL", pos + 4)) ++frames;
        }
        if (frames != announced) facts << "unknown";
        if (frames) facts << pictures(frames);
        return (frames ? "APNG " : "PNG ") + facts.join(", ");
    }

    QString bmpFacts() const {
        const quint32 header = number(14, 4, false), depth = number(28, 2, false), compression = number(30, 4, false);
        const int height = int(number(22, 4, false));
        QStringList facts{size(number(18, 4, false), quint32(qAbs(height))), depth <= 8 ? "palette" : "colour", bits(depth)};
        if (compression == 1) facts << "run-length";
        else if (compression == 3) {
            QStringList masks;
            for (int n = 0; n < 4; ++n) masks << QString::number(n < 3 || header >= 56 ? number(54 + n * 4, 4, false) : 0, 16);
            facts << "masks " + masks.join(' ');
        } else if (compression) facts << "unknown";
        if (height < 0) facts << "top row first";
        return "BMP " + facts.join(", ");
    }

    QString gifFacts() const {
        const auto table = [&](qsizetype place) { const quint32 flags = number(place, 1, false); return flags & 0x80 ? 3 << ((flags & 7) + 1) : 0; };
        const auto afterBlocks = [&](qsizetype pos) {
            while (number(pos, 1, false)) pos += 1 + number(pos, 1, false);
            return pos + 1;
        };
        int frames = 0;
        bool interlaced = false, transparent = false;
        for (qsizetype pos = 13 + table(10); pos < m_bytes.size() && !at(";", pos);) {
            if (at("!", pos)) {
                if (at("\xF9", pos + 1) && number(pos + 3, 1, false) & 1) transparent = true;
                pos = afterBlocks(pos + 2);
            } else if (at(",", pos)) {
                ++frames;
                if (number(pos + 9, 1, false) & 0x40) interlaced = true;
                pos = afterBlocks(pos + 11 + table(pos + 9));
            } else return QStringLiteral("GIF, unknown");
        }
        return QString::fromLatin1(m_bytes.first(6)) + ' ' + size(number(6, 2, false), number(8, 2, false)) + ", " + pictures(frames)
               + (interlaced ? ", interlaced" : "") + (transparent ? ", transparent colour" : "");
    }

    QString webpFacts() const {
        QString canvas;
        QSet<QString> kinds;
        bool alpha = false;
        int frames = 0;
        for (qsizetype pos = 12; pos + 8 <= m_bytes.size();) {
            const quint32 length = number(pos + 4, 4, false);
            const qsizetype data = pos + 8;
            QString picture;
            if (at("VP8X", pos)) canvas = size(number(data + 4, 3, false) + 1, number(data + 7, 3, false) + 1);
            if (at("ALPH", pos)) alpha = true;
            if (at("VP8L", pos) && at("\x2F", data)) {
                const quint32 header = number(data + 1, 4, false);
                kinds << "lossless";
                alpha = alpha || (header >> 28 & 1);
                picture = size((header & 0x3FFF) + 1, (header >> 14 & 0x3FFF) + 1);
            }
            if (at("VP8 ", pos) && at("\x9D\x01\x2A", data + 3)) {
                kinds << "lossy";
                picture = size(number(data + 6, 2, false) & 0x3FFF, number(data + 8, 2, false) & 0x3FFF);
            }
            if (canvas.isEmpty()) canvas = picture;
            if (at("ANMF", pos)) ++frames;
            pos = data + (at("ANMF", pos) ? 16 : length + length % 2); // into a frame, past anything else
        }
        return "WebP " + canvas + ", " + (frames ? pictures(frames) + ", " : "") + (kinds.size() == 1 ? *kinds.begin() : "unknown") + (alpha ? " with alpha" : "");
    }

    // The values of a field in a TIFF directory; empty without the field.
    QList<quint32> field(qsizetype directory, quint32 tag) const {
        const bool big = starts("MM");
        QList<quint32> values;
        for (quint32 n = 0; n < number(directory, 2, big); ++n) {
            const qsizetype entry = directory + 2 + n * 12;
            if (number(entry, 2, big) != tag) continue;
            const quint32 type = number(entry + 2, 2, big), count = qMin(number(entry + 4, 4, big), 4096U);
            const int bytes = type == 3 ? 2 : type == 4 ? 4 : 1;
            const qsizetype place = count * bytes > 4 ? number(entry + 8, 4, big) : entry + 8;
            for (quint32 i = 0; i < count; ++i) values << number(place + i * bytes, bytes, big);
        }
        return values;
    }
    QList<qsizetype> chain() const {
        const bool big = starts("MM");
        QList<qsizetype> directories;
        for (qsizetype place = number(4, 4, big); place && directories.size() < 9; place = number(place + 2 + number(place, 2, big) * 12, 4, big)) directories << place;
        return directories;
    }

    QString tiffFacts() const {
        const bool big = starts("MM");
        QStringList pages;
        for (const qsizetype directory : chain()) {
            const auto value = [&](quint32 tag, quint32 otherwise) { return field(directory, tag).value(0, otherwise); };
            const QList<quint32> depths = field(directory, 258);
            QString kind = QHash<quint32, QString>{{0, "grey from white"}, {1, "grey"}, {2, "colour"}, {3, "palette"}, {5, "4 inks"}}.value(value(262, 99), "unknown");
            if (value(338, 0) == 2) kind += " and alpha";
            const quint32 samples = kind == "colour" ? 3 : kind == "colour and alpha" || kind == "4 inks" ? 4 : 1;
            QStringList facts{size(value(256, 0), value(257, 0)), kind, depths == QList<quint32>(samples, depths.value(0)) && value(277, 1) == samples ? bits(depths[0]) : "unknown"};
            facts << (value(322, 0) ? "tiles of " + size(value(322, 0), value(323, 0)) : QStringLiteral("%1 strips").arg(field(directory, 273).size()));
            facts << QHash<quint32, QString>{{1, "uncompressed"}, {5, "LZW"}, {8, "ZIP"}, {32773, "PackBits"}}.value(value(259, 1), "unknown");
            if (value(317, 1) == 2) facts << "differences";
            if (value(284, 1) == 2) facts << "planes";
            if (!field(directory, 34675).isEmpty()) facts << "profile";
            if (value(274, 1) != 1) facts << QStringLiteral("orientation %1").arg(value(274, 1));
            pages << facts.join(", ");
        }
        return QStringLiteral("TIFF %1, ").arg(big ? "MM" : number(2, 2, big) == 42 ? "II" : "unknown") + pages.join("; ");
    }

    // The preview in a RAW file's directory, with those of the linked directories in brackets.
    QString rawDirectory(qsizetype directory, int depth = 0) const {
        const auto value = [&](quint32 tag) { return field(directory, tag).value(0, 0); };
        const auto shown = [&](quint32 place) {
            const QStringList jpeg = jpegFacts(place);
            if (jpeg.isEmpty()) return QStringLiteral("unknown");
            return jpeg.first() + (jpeg.last().startsWith("orientation") ? ' ' + jpeg.last() : QString());
        };
        QString text = value(0x201) ? shown(value(0x201)) + " linked" : value(0x103) == 7 ? shown(value(0x111)) + " strip" : "none";
        QStringList inner;
        if (depth < 3)
            for (const quint32 place : field(directory, 0x14A) + field(directory, 0x8769)) inner << rawDirectory(place, depth + 1);
        return inner.isEmpty() ? text : text + " (" + inner.join(", ") + ')';
    }

    QString rawFacts() const {
        QStringList parts;
        QString kind;
        if (starts("II") || starts("MM")) {
            kind = QString::fromLatin1(m_bytes.first(2)) + ' ' + QString::number(number(2, 2, starts("MM")), 16) + (at("CR\x02", 8) ? " CR" : at("IIII", 8) ? " IIII" : "");
            QStringList directories;
            for (const qsizetype directory : chain()) directories << rawDirectory(directory);
            parts << directories.join(", ");
            if (parts.last().contains('x')) return "RAW " + kind + ": " + parts.last();
        } else kind = starts("FUJIFILMCCD-RAW") ? "FUJIFILM" : at("ftypcrx ", 4) ? "crx" : "unknown";
        QStringList found;
        for (qsizetype place = m_bytes.indexOf("\xFF\xD8\xFF"); place >= 0; place = m_bytes.indexOf("\xFF\xD8\xFF", place + 1))
            if (const QStringList jpeg = jpegFacts(place); !jpeg.isEmpty()) found << jpeg.first();
        parts << "JPEG files " + found.join(", ");
        return "RAW " + kind + ": " + parts.join("; ");
    }

    QByteArray m_bytes;
};

// What is wrong with a picture; empty if nothing is.
QString difference(const QImage& shown, const QImage& expected, const Fixture& fixture) {
    if (shown.isNull()) return QStringLiteral("no picture");
    if (shown.size() != expected.size())
        return QStringLiteral("%1 by %2 pixels, not %3 by %4").arg(shown.width()).arg(shown.height()).arg(expected.width()).arg(expected.height());
    const QImage image = shown.convertToFormat(QImage::Format_RGBA8888);
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) {
            const int column = fixture.tile ? x % fixture.tile : 1, row = fixture.tile ? y % fixture.tile : 1;
            if (column == 0 || row == 0 || (fixture.tile && (column == fixture.tile - 1 || row == fixture.tile - 1))) continue;
            const uchar* is = image.constScanLine(y) + x * 4;
            const uchar* wanted = expected.constScanLine(y) + x * 4;
            for (int channel = wanted[3] ? 0 : 3; channel < 4; ++channel) // a clear pixel has no colour
                if (qAbs(is[channel] - wanted[channel]) > fixture.tolerance)
                    return QStringLiteral("pixel %1, %2 is %3 %4 %5 %6, not %7 %8 %9 %10").arg(x).arg(y)
                        .arg(is[0]).arg(is[1]).arg(is[2]).arg(is[3]).arg(wanted[0]).arg(wanted[1]).arg(wanted[2]).arg(wanted[3]);
        }
    return {};
}
} // namespace

class FormatFixtureTests final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void theComparisonSeesDifferences();
    void everyFixtureIsListed();
    void everyFixtureIsWhatTheListSays_data();
    void everyFixtureIsWhatTheListSays();
    void everyListedExtensionHasAFixture();
    void decodes_data();
    void decodes();
    void playsAndPages_data();
    void playsAndPages();

private:
    QTemporaryDir m_folder;
    QJsonArray m_list;
    QStringList m_listed;
    QList<Fixture> m_fixtures;
};

void FormatFixtureTests::initTestCase() {
    QVERIFY(m_folder.isValid());
    qputenv("GLANCELOT_CONFIG_DIR", m_folder.filePath("config").toUtf8());
    QJsonParseError parse;
    m_list = QJsonDocument::fromJson(contents(QStringLiteral(GLANCELOT_SOURCE_DIR "/tests/format-fixtures.json")), &parse).array();
    QVERIFY2(parse.error == QJsonParseError::NoError && !m_list.isEmpty(), qPrintable(parse.errorString()));
    QHash<QString, QString> gaps;
    QStringList everyGap;
    for (const QJsonValue& entry : std::as_const(m_list)) {
        bool here = true; // some gaps are there on Windows only
#ifndef Q_OS_WIN
        here = entry["system"].toString() != "windows";
#endif
        for (const QString& name : entry["fixtures"].toObject().keys()) {
            m_listed << name;
            gaps[name] = here ? entry["gap"].toString() : QString();
            if (!entry["gap"].isUndefined()) everyGap << name;
        }
    }

    QProcess generator;
    generator.setProcessChannelMode(QProcess::MergedChannels);
    generator.start(QStringLiteral(GLANCELOT_PYTHON), {"-B", QStringLiteral(GLANCELOT_SOURCE_DIR "/scripts/generate-fixture.py"), "--formats", m_folder.path()});
    QVERIFY2(generator.waitForStarted(kDeadline), qPrintable(generator.errorString()));
    QVERIFY(generator.waitForFinished(60000));
    QVERIFY2(generator.exitStatus() == QProcess::NormalExit && generator.exitCode() == 0, generator.readAll().constData());

    const QJsonArray manifest = QJsonDocument::fromJson(contents(m_folder.filePath("manifest.json"))).array();
    QVERIFY(!manifest.isEmpty());
    for (const QJsonValue& entry : manifest) {
        Fixture fixture;
        fixture.name = entry["file"].toString();
        fixture.tolerance = entry["tolerance"].toInt();
        fixture.tile = entry["tile"].toInt();
        fixture.gap = gaps.value(fixture.name);
        const QJsonObject now = entry["now"].toObject();
        QCOMPARE(everyGap.contains(fixture.name), !now.isEmpty());
        fixture.photoError = now["photo"].toString();
        fixture.thumbnailError = now["thumbnail"].toString();
        QJsonArray pictures = entry["frames"].toArray();
        if (now.contains("pixels")) pictures << now; // the last one
        for (const QJsonValue& frame : std::as_const(pictures)) {
            const QByteArray pixels = contents(m_folder.filePath(frame["pixels"].toString()));
            const QSize size(frame["width"].toInt(), frame["height"].toInt());
            QCOMPARE(pixels.size(), qsizetype(size.width()) * size.height() * 4);
            QVERIFY(!size.isEmpty());
            fixture.frames << Frame{QImage(reinterpret_cast<const uchar*>(pixels.constData()), size.width(), size.height(), size.width() * 4,
                                           QImage::Format_RGBA8888).copy(), frame["delay"].toInt()};
        }
        if (now.contains("pixels")) fixture.now = fixture.frames.takeLast().picture;
        else if (!now.isEmpty()) QVERIFY(!fixture.photoError.isEmpty() && !fixture.thumbnailError.isEmpty());
        QVERIFY2(!fixture.frames.isEmpty(), qPrintable(fixture.name));
        m_fixtures << fixture;
    }
}

// Each picture is told from its mirrored, turned and recoloured forms, or a wrong one could pass.
void FormatFixtureTests::theComparisonSeesDifferences() {
    for (const Fixture& fixture : std::as_const(m_fixtures)) {
        const QImage picture = fixture.frames.first().picture;
        QCOMPARE(difference(picture, picture, fixture), QString());
        for (const QImage& wrong : {picture.mirrored(true, false), picture.mirrored(false, true), picture.mirrored(true, true), picture.transformed(QTransform().rotate(90))})
            QVERIFY2(!difference(wrong, picture, fixture).isEmpty(), qPrintable(fixture.name));
        if (!picture.allGray()) QVERIFY2(!difference(picture.rgbSwapped(), picture, fixture).isEmpty(), qPrintable(fixture.name));
        for (const QPoint step : {QPoint(1, 0), QPoint(0, 1), QPoint(-1, 0), QPoint(0, -1)}) {
            QImage moved = picture;
            for (int y = 0; y < moved.height(); ++y)
                for (int x = 0; x < moved.width(); ++x)
                    std::memcpy(moved.scanLine(y) + x * 4, picture.constScanLine(qBound(0, y - step.y(), moved.height() - 1)) + qBound(0, x - step.x(), moved.width() - 1) * 4, 4);
            QVERIFY2(!difference(moved, picture, fixture).isEmpty(), qPrintable(fixture.name));
        }
        QImage lighter = picture;
        for (int y = 0; y < lighter.height(); ++y)
            for (int x = 0; x < lighter.width() * 4; ++x) lighter.scanLine(y)[x] ^= 8;
        QVERIFY2(!difference(lighter, picture, fixture).isEmpty(), qPrintable(fixture.name));
    }
}

void FormatFixtureTests::everyFixtureIsListed() {
    QStringList made;
    for (const Fixture& fixture : std::as_const(m_fixtures)) made << fixture.name;
    QStringList listed = m_listed;
    made.sort();
    listed.sort();
    QCOMPARE(made, listed);
}

void FormatFixtureTests::everyFixtureIsWhatTheListSays_data() {
    QTest::addColumn<QString>("format");
    QTest::addColumn<QString>("facts");
    for (const QJsonValue& entry : std::as_const(m_list)) {
        const QJsonObject fixtures = entry["fixtures"].toObject();
        for (auto fixture = fixtures.begin(); fixture != fixtures.end(); ++fixture)
            QTest::newRow(qPrintable(fixture.key())) << entry["format"].toString() << fixture.value().toString();
    }
}

// The format and variant that a file stands for are in its bytes, not only in its name.
void FormatFixtureTests::everyFixtureIsWhatTheListSays() {
    QFETCH(QString, format);
    QFETCH(QString, facts);
    QVERIFY2(facts.startsWith(format), qPrintable(facts));
    QCOMPARE(Contents(contents(m_folder.filePath(QTest::currentDataTag()))).facts(format == "RAW"), facts);
}

// The extensions that folders show are those that the list has a working fixture or a named test for, and no others.
void FormatFixtureTests::everyListedExtensionHasAFixture() {
    QSet<QString> tested, raw;
    for (const QJsonValue& entry : std::as_const(m_list)) {
        if (!entry["gap"].isUndefined()) continue;
        QStringList extensions;
        for (const QString& name : entry["fixtures"].toObject().keys()) extensions << name.mid(name.lastIndexOf('.'));
        for (const QJsonValue& name : entry["extensions"].toArray()) extensions << name.toString();
        for (const QString& extension : std::as_const(extensions)) {
            tested << extension;
            if (entry["format"].toString() == "RAW") raw << extension;
        }
    }

    // There is no list to ask for, so try every text that the source of the allowlist quotes, and every extension of up
    // to three characters in case the names are made elsewhere.
    const QString source = QString::fromUtf8(contents(QStringLiteral(GLANCELOT_SOURCE_DIR "/src/core/navigation.cpp")));
    QVERIFY(source.contains("ImageFormatCategory imageCategory("));
    QSet<QString> candidates;
    const QRegularExpression quotedText(QStringLiteral("\"\\.?([A-Za-z0-9]{1,12})\""));
    for (const auto& match : quotedText.globalMatch(source)) candidates << "." + match.captured(1).toLower();
    const QString characters = QStringLiteral("abcdefghijklmnopqrstuvwxyz0123456789");
    QStringList shorter{"."};
    for (int length = 1; length <= 3; ++length) {
        QStringList longer;
        for (const QString& start : std::as_const(shorter))
            for (const QChar c : characters) longer << start + c;
        candidates.unite(QSet<QString>(longer.begin(), longer.end()));
        shorter = longer;
    }
    candidates.unite(tested);
    QSet<QString> shown, shownRaw;
    for (const QString& extension : std::as_const(candidates)) {
        const auto category = glancelot::imageCategory(std::filesystem::path(("photo" + extension).toStdString()));
        if (category != glancelot::ImageFormatCategory::Unsupported) shown << extension;
        if (category == glancelot::ImageFormatCategory::Raw) shownRaw << extension;
        QCOMPARE(glancelot::RawPreviewExtractor::isRawExtension(extension), category == glancelot::ImageFormatCategory::Raw);
    }
    const auto sorted = [](const QSet<QString>& set) { QStringList list(set.begin(), set.end()); list.sort(); return list; };
    QCOMPARE(sorted(shown), sorted(tested));
    QCOMPARE(sorted(shownRaw), sorted(raw));
}

void FormatFixtureTests::decodes_data() {
    QTest::addColumn<int>("number");
    for (int n = 0; n < m_fixtures.size(); ++n) QTest::newRow(qPrintable(m_fixtures[n].name)) << n;
}

// The first picture, as a photo and as a thumbnail.
void FormatFixtureTests::decodes() {
    QFETCH(int, number);
    const Fixture& fixture = m_fixtures[number];
    const QString path = m_folder.filePath(fixture.name);
    const Decoded photo = decodePhoto(path), thumbnail = decodeThumbnail(path);
    // Whatever the picture looks like, the process never crashes or hangs.
    QVERIFY(photo.ended);
    QVERIFY(thumbnail.ended);
    const QImage& expected = fixture.frames.first().picture;
    const auto problem = [&](const Decoded& shown, const QImage& wanted) {
        const QString found = difference(shown.image, wanted, fixture);
        return found.isEmpty() ? QString() : found + ". " + shown.error;
    };
    // A known gap does exactly what is known of it. With several pictures, it is a gap of playsAndPages only.
    const bool gap = !fixture.gap.isEmpty() && fixture.frames.size() == 1;
    if (gap && fixture.now.isNull()) {
        QVERIFY(photo.image.isNull() && thumbnail.image.isNull());
        QCOMPARE(photo.error, fixture.photoError);
        QCOMPARE(thumbnail.error, fixture.thumbnailError);
    } else if (gap) {
        QCOMPARE(problem(photo, fixture.now), QString());
        QCOMPARE(problem(thumbnail, fixture.now), QString());
    }
    // Only inks without a profile get a word of warning. The first page of the file with pages is in colour.
    const bool plainInk = (fixture.name.contains("cmyk") || fixture.name.contains("ycck")) && !fixture.name.contains("icc") && !fixture.name.contains("pages");
    if (!photo.image.isNull()) QCOMPARE(photo.colours == QLatin1String(glancelot::detail::kPlainInk), plainInk);
    if (gap) QEXPECT_FAIL("", qPrintable("Known gap: " + fixture.gap), Continue);
    QCOMPARE(problem(photo, expected), QString());
    if (gap) QEXPECT_FAIL("", qPrintable("Known gap: " + fixture.gap), Continue);
    QCOMPARE(problem(thumbnail, expected), QString());
}

void FormatFixtureTests::playsAndPages_data() {
    QTest::addColumn<int>("number");
    for (int n = 0; n < m_fixtures.size(); ++n)
        if (m_fixtures[n].frames.size() > 1) QTest::newRow(qPrintable(m_fixtures[n].name)) << n;
}

// Every frame and page, through the class that shows them in the viewer.
void FormatFixtureTests::playsAndPages() {
    QFETCH(int, number);
    const Fixture& fixture = m_fixtures[number];
    glancelot::AnimationController controller;
    QSignalSpy loaded(&controller, &glancelot::AnimationController::loaded);
    controller.load(m_folder.filePath(fixture.name), quint64(number) + 1);
    QTRY_COMPARE_WITH_TIMEOUT(loaded.count(), 1, kDeadline);
    controller.pause();
    if (!fixture.gap.isEmpty()) {
        QVERIFY(!controller.isActive()); // so the photo stays, which decodes() compares with the first picture
        QCOMPARE(difference(fixture.now, fixture.frames.first().picture, fixture), QString());
        QEXPECT_FAIL("", qPrintable("Known gap: " + fixture.gap), Abort);
    }
    QCOMPARE(controller.frameCount(), int(fixture.frames.size()));
    const bool timed = fixture.frames.first().delay > 0;
    QCOMPARE(controller.isAnimated(), timed);
    for (int n = 0; n < fixture.frames.size(); ++n) {
        controller.jumpToFrame(n);
        QVERIFY(controller.frameImage().format() != QImage::Format_CMYK8888); // the viewer can't draw it
        const QString found = difference(controller.frameImage(), fixture.frames[n].picture, fixture);
        QVERIFY2(found.isEmpty(), qPrintable(QStringLiteral("Picture %1: %2").arg(n + 1).arg(found)));
        if (timed) QCOMPARE(controller.currentDelayMs(), fixture.frames[n].delay);
    }
}

QTEST_GUILESS_MAIN(FormatFixtureTests)
#include "format_fixture_tests.moc"
