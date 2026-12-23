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

namespace {
constexpr int kDeadline = 20000;

struct Frame {
    QImage picture;
    int delay = 0;
};

struct Fixture {
    QString name;
    QString gap; // why the file is known not to be shown right; empty if it is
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
    QString error;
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
    for (const QJsonValue& entry : std::as_const(m_list)) {
        bool here = true; // some gaps are there on Windows only
#ifndef Q_OS_WIN
        here = entry["system"].toString() != "windows";
#endif
        for (const QJsonValue& name : entry["fixtures"].toArray()) {
            m_listed << name.toString();
            gaps[name.toString()] = here ? entry["gap"].toString() : QString();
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
        Fixture fixture{entry["file"].toString(), {}, entry["tolerance"].toInt(), entry["tile"].toInt(), {}};
        fixture.gap = gaps.value(fixture.name);
        for (const QJsonValue& frame : entry["frames"].toArray()) {
            const QByteArray pixels = contents(m_folder.filePath(frame["pixels"].toString()));
            const QSize size(frame["width"].toInt(), frame["height"].toInt());
            QCOMPARE(pixels.size(), qsizetype(size.width()) * size.height() * 4);
            QVERIFY(!size.isEmpty());
            fixture.frames << Frame{QImage(reinterpret_cast<const uchar*>(pixels.constData()), size.width(), size.height(), size.width() * 4,
                                           QImage::Format_RGBA8888).copy(), frame["delay"].toInt()};
        }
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

// The extensions that folders show are those that the list has a working fixture or a named test for, and no others.
void FormatFixtureTests::everyListedExtensionHasAFixture() {
    QSet<QString> tested, raw;
    for (const QJsonValue& entry : std::as_const(m_list)) {
        if (!entry["gap"].isUndefined()) continue;
        QStringList extensions;
        for (const QJsonValue& name : entry["fixtures"].toArray()) extensions << name.toString().mid(name.toString().lastIndexOf('.'));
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
    QString problem;
    if (const QString found = difference(photo.image, expected, fixture); !found.isEmpty()) problem += "Photo: " + found + ". " + photo.error;
    if (const QString found = difference(thumbnail.image, expected, fixture); !found.isEmpty()) problem += " Thumbnail: " + found + ". " + thumbnail.error;
    // Several pictures are a gap of playsAndPages only.
    if (!fixture.gap.isEmpty() && fixture.frames.size() == 1) QEXPECT_FAIL("", qPrintable("Known gap: " + fixture.gap), Continue);
    QCOMPARE(problem, QString());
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
    if (!fixture.gap.isEmpty()) QEXPECT_FAIL("", qPrintable("Known gap: " + fixture.gap), Abort);
    QCOMPARE(controller.frameCount(), int(fixture.frames.size()));
    const bool timed = fixture.frames.first().delay > 0;
    QCOMPARE(controller.isAnimated(), timed);
    for (int n = 0; n < fixture.frames.size(); ++n) {
        controller.jumpToFrame(n);
        const QString found = difference(controller.frameImage(), fixture.frames[n].picture, fixture);
        QVERIFY2(found.isEmpty(), qPrintable(QStringLiteral("Picture %1: %2").arg(n + 1).arg(found)));
        if (timed) QCOMPARE(controller.currentDelayMs(), fixture.frames[n].delay);
    }
}

QTEST_GUILESS_MAIN(FormatFixtureTests)
#include "format_fixture_tests.moc"
