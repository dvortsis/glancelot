// D2 (docs/contracts/CAPABILITY.md): the capability model, the decoder's own answer, and what fills each section. This program is also
// the decoder that hangs, lies or talks nonsense: started with --capabilities it does what GLANCELOT_TEST_CAPABILITIES names.
#include "capability_service.hpp"
#include "monitor_colour.hpp"
#include "../src/worker/decode_protocol.hpp"
#include "glancelot/io_scheduler.hpp"
#include "glancelot/metadata_parser.hpp"
#include "glancelot/viewer_controller.hpp"
#include <QBuffer>
#include <QColorSpace>
#include <QDataStream>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include <QtTest>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <thread>

using namespace glancelot;
using detail::SourceFacts;

namespace {
constexpr int kWait = 15000;
constexpr int kLong = 600000; // a deadline that the test doesn't reach

int say(const QByteArray& bytes) { return std::fwrite(bytes.constData(), 1, std::size_t(bytes.size()), stdout) == std::size_t(bytes.size()) && std::fflush(stdout) == 0 ? 0 : 1; }
QByteArray answer(QJsonObject more = {}) {
    QJsonObject object{{"phase", "capabilities"}, {"protocol", detail::kDecodeProtocolVersion}, {"formats", QJsonArray{"jpeg", "png", "tga"}}, {"missing", QJsonArray{"webp"}}, {"qt", "6.8.3"}};
    for (auto it = more.begin(); it != more.end(); ++it) object[it.key()] = it.value();
    return QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n';
}
int fakeDecoder() {
    const QByteArray scenario = qgetenv("GLANCELOT_TEST_CAPABILITIES");
    if (scenario == "good") return say(answer());
    if (scenario == "malformed") return say("this is not json\n");
    if (scenario == "oversized") return say(QByteArray(200000, 'x') + '\n');
    if (scenario == "newer") return say(answer({{"protocol", detail::kDecodeProtocolVersion + 1}}));
    if (scenario == "old") { say(answer({{"phase", "error"}, {"error", "Expected one image path."}})); return 1; }
    if (scenario == "failed") { say(answer()); return 3; }
    if (scenario == "hang") for (int i = 0; i < 120; ++i) std::this_thread::sleep_for(std::chrono::seconds(1)); // sleep-ok: hangs until it is killed
    return 4;
}

CapabilityItem item(const QString& id, Support support = Support::Supported, const QString& value = {}, const QString& detail = {}) {
    return CapabilityItem{id, CapabilitySection::Decoder, support, Evidence::RuntimeProbe, "Label of " + id, detail, value};
}
CapabilitySnapshot snapshot(CapabilitySection section, const QString& scope, quint64 revision, QList<CapabilityItem> items) {
    return CapabilitySnapshot{section, scope, revision, std::move(items)};
}
QString value(const CapabilityModel& model, const char* id, const char* key) { return model.item(QString::fromLatin1(id)).value(QString::fromLatin1(key)).toString(); }
QString repositoryFile(const QString& name) {
    QFile file(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/") + name);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).replace("\r\n", "\n") : QString();
}
bool photo(const QString& path, const QColorSpace& space = {}) {
    QImage image(64, 48, QImage::Format_RGB32);
    image.fill(QColor(200, 90, 40));
    if (space.isValid()) image.setColorSpace(space);
    return image.save(path, "PNG");
}
bool write(const QString& path, const QByteArray& bytes) { QFile file(path); return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(); }
// A JPEG photo whose EXIF data says the colour space `space` and, if `index` is given, has an interoperability directory with it.
QByteArray exifPhoto(quint16 space, const QByteArray& index, bool indexFirst = false, const QColorSpace& profile = {}) {
    QByteArray tiff; QDataStream out(&tiff, QIODevice::WriteOnly); out.setByteOrder(QDataStream::LittleEndian);
    const auto entry = [&](int tag, int type, quint32 count, quint32 what) { out << quint16(tag) << quint16(type) << count << what; };
    const quint16 entries = index.isEmpty() ? 1 : 2;
    out.writeRawData("II", 2); out << quint16(42) << quint32(8);
    out << quint16(1); entry(0x8769, 4, 1, 26); out << quint32(0);                      // 8: points to 26
    out << entries;                                                                     // 26: the EXIF directory
    if (indexFirst) entry(0xA005, 4, 1, 56);
    entry(0xA001, 3, 1, space);
    if (!index.isEmpty() && !indexFirst) entry(0xA005, 4, 1, 56);
    out << quint32(0);
    if (!index.isEmpty()) { out << quint16(1) << quint16(1) << quint16(2) << quint32(4); out.writeRawData(index.leftJustified(4, '\0').constData(), 4); out << quint32(0); } // 56
    QImage image(64, 48, QImage::Format_RGB32); image.fill(QColor(200, 90, 40)); if (profile.isValid()) image.setColorSpace(profile);
    QByteArray jpeg; QBuffer buffer(&jpeg); buffer.open(QIODevice::WriteOnly); image.save(&buffer, "JPEG");
    const QByteArray payload = QByteArray("Exif\0\0", 6) + tiff;
    QByteArray header("\xFF\xE1"); header += char((payload.size() + 2) >> 8); header += char((payload.size() + 2) & 255);
    return jpeg.insert(2, header + payload);
}
DisplayInfo monitor(const QString& id, const QString& model) {
    DisplayInfo info;
    info.id = id; info.name = "\\\\.\\" + id; info.model = model; info.serialNumber = "SN12345";
    info.devicePixelRatio = 1.5; info.refreshRate = 59.94; info.colorDepth = 30; info.colorSpace = "Display P3";
    return info;
}

struct FakeOutput : IPresentationWindow {
    QQuickWindow window;
    FakeOutput() { render::WindowColours::follow(&window); }
    void setScreen(QScreen*) override {}
    void setGeometry(const QRect&) override {}
    void show() override {}
    void hide() override {}
    void deleteLater() override {}
    void setComparisonMode(bool) override {}
    void setPrimaryImage(const QImage&) override {}
    void setSecondaryImage(const QImage&) override {}
    void setFitMode(const QString&) override {}
    QVariantMap viewportState() const override { return {}; }
    void restoreViewport(const QVariantMap&) override {}
    void viewportCommand(const QString&) override {}
    QString outputColorStatus() const override { return render::WindowColours::of(&window)->look().sentence(); }
    qint64 colorResourceBytes() const override { return 0; }
    QQuickWindow* quickWindow() override { return &window; }
};

// A look at a drive that the test answers itself, one look for each release of its gate.
struct Drive {
    QSemaphore gate{0};
    std::atomic_int looks{0}, answered{0};
    std::function<SourceFacts(const QString&)> facts;
    std::function<SourceFacts(const QString&)> look() {
        return [this](const QString& folder) { ++looks; gate.acquire(); const SourceFacts found = facts(folder); ++answered; return found; };
    }
};
SourceFacts here(bool readOnly) { SourceFacts facts; facts.reach = SourceFacts::Reach::Here; facts.readOnly = readOnly; facts.storage = StorageDeviceType::Ssd; return facts; }
}

class CapabilityTests final : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config, media;
    QString folder(const QString& name) {
        const QString path = media->filePath(name);
        return QDir().mkpath(path) && photo(path + "/a.png") ? path : QString();
    }
    // Asks nothing by itself: no decoder, no drive.
    static CapabilityService::Options quiet() {
        CapabilityService::Options options;
        options.askAfterStartMs = kLong; options.askAfterPhotoMs = kLong;
        options.lookAtSource = [](const QString&) { return SourceFacts(); };
        return options;
    }
private slots:
    void init() {
        config = std::make_unique<QTemporaryDir>(); media = std::make_unique<QTemporaryDir>();
        QVERIFY(config->isValid() && media->isValid());
        qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8());
        qunsetenv("GLANCELOT_DEPLOYMENT"); qunsetenv("GLANCELOT_TEST_CAPABILITIES");
    }

    // ---- the model

    void whatNobodySaidIsUnknown() {
        CapabilityModel model;
        QCOMPARE(model.support("decoder.webp.still"), QString("unknown"));
        QVERIFY(model.item("decoder.webp.still").isEmpty());
        QCOMPARE(model.rowCount(), 0); QCOMPARE(model.sourceReadOnly(), QString("unknown")); QCOMPARE(model.referenceWindow(), QString("unknown"));
        QCOMPARE(model.decoderSummary(), QString("Not checked yet.")); QCOMPARE(model.colourSummary(), QString("Not checked yet."));
        QCOMPARE(model.displaySummary(), QString("Not checked yet.")); QCOMPARE(model.sourceSummary(), QString("No folder is open."));
    }
    void onlyANewerAnswerCounts() {
        CapabilityModel model; QSignalSpy changed(&model, &CapabilityModel::sectionChanged);
        QVERIFY(model.apply(snapshot(CapabilitySection::Decoder, {}, 5, {item("decoder.png.still")})));
        QCOMPARE(changed.count(), 1);
        for (const quint64 old : {quint64(5), quint64(4)}) QVERIFY(!model.apply(snapshot(CapabilitySection::Decoder, {}, old, {item("decoder.png.still", Support::Unsupported)})));
        QCOMPARE(model.support("decoder.png.still"), QString("supported"));
        QVERIFY(model.apply(snapshot(CapabilitySection::Decoder, {}, 6, {item("decoder.png.still")}))); // the same facts: nothing to draw again
        QCOMPARE(changed.count(), 1);
        QVERIFY(model.apply(snapshot(CapabilitySection::Decoder, {}, 7, {item("decoder.png.still", Support::Unsupported)})));
        QCOMPARE(changed.count(), 2); QCOMPARE(model.support("decoder.png.still"), QString("unsupported"));
    }
    void anotherScopeDoesNotCount() {
        CapabilityModel model;
        QVERIFY(!model.apply(snapshot(CapabilitySection::Source, "/a", 1, {item("source.readOnly")})));
        QVERIFY(!model.apply(snapshot(CapabilitySection::Decoder, "x", 1, {item("decoder.png.still")})));
        QVERIFY(!model.apply(snapshot(CapabilitySection::Colour, "screen", 1, {item("colour.output.main")})));
        QCOMPARE(model.rowCount(), 0);
        model.setSourceScope("/a");
        QVERIFY(model.apply(snapshot(CapabilitySection::Source, "/a", 1, {item("source.readOnly")})));
        QCOMPARE(model.sourceReadOnly(), QString("yes"));
        model.setSourceScope("/b");
        QCOMPARE(model.sourceReadOnly(), QString("unknown")); QCOMPARE(model.section("source").size(), 0);
        QVERIFY(!model.apply(snapshot(CapabilitySection::Source, "/a", 9, {item("source.readOnly")}))); // too late
        QCOMPARE(model.sourceReadOnly(), QString("unknown"));
    }
    // What D4 will do: the window's screen says more than the process, and only while the window is there.
    void theScreenOfTheWindowAddsItsOwn() {
        CapabilityModel model;
        model.apply(snapshot(CapabilitySection::Colour, {}, 1, {item("colour.working"), item("colour.output.main", Support::Unsupported)}));
        QCOMPARE(model.colourSummary(), QString("Colours are shown in sRGB."));
        model.setScreenScope("one");
        QVERIFY(model.apply(snapshot(CapabilitySection::Colour, "one", 1, {item("colour.output.main")})));
        QCOMPARE(model.colourSummary(), QString("Colours are matched to this monitor.")); QCOMPARE(model.section("colour").size(), 2);
        QVERIFY(model.apply(snapshot(CapabilitySection::Colour, {}, 2, {item("colour.working"), item("colour.output.main", Support::Unsupported), item("colour.hdr")}))); // for the next photo
        QCOMPARE(model.support("colour.output.main"), QString("supported"));
        model.setScreenScope("two");
        QCOMPARE(model.support("colour.output.main"), QString("unsupported"));
        model.setScreenScope("one");
        QCOMPARE(model.support("colour.output.main"), QString("supported"));
        for (int i = 0; i < CapabilityModel::kMaxDisplays; ++i) model.setScreenScope(QString("other %1").arg(i));
        model.setScreenScope("one");
        QCOMPARE(model.support("colour.output.main"), QString("unsupported")); // only so many screens are kept
    }
    void aListThatIsTooLongSaysSo() {
        CapabilityModel model; QList<CapabilityItem> items;
        for (int i = 0; i < CapabilityModel::kMaxItemsPerSection; ++i) items.append(item(QString("decoder.f%1.still").arg(i)));
        QVERIFY(model.apply(snapshot(CapabilitySection::Decoder, {}, 1, items)));
        QCOMPARE(model.section("decoder").size(), CapabilityModel::kMaxItemsPerSection); QVERIFY(model.item("decoder.truncated").isEmpty());
        items.append(item("decoder.onemore.still"));
        QVERIFY(model.apply(snapshot(CapabilitySection::Decoder, {}, 2, items)));
        QCOMPARE(model.section("decoder").size(), CapabilityModel::kMaxItemsPerSection);
        QCOMPARE(model.section("decoder").last().toMap().value("id").toString(), QString("decoder.truncated"));
        QCOMPARE(model.support("decoder.truncated"), QString("unknown"));
    }
    void rolesAndSections() {
        CapabilityModel model;
        model.apply(snapshot(CapabilitySection::Display, {}, 1, {item("display.renderer", Support::Partial, "Software", "Slow")}));
        model.apply(snapshot(CapabilitySection::Decoder, {}, 1, {item("decoder.qt", Support::Supported, "6.8.3", "6.8.3")}));
        QCOMPARE(model.rowCount(), 2);
        const auto role = [&](int row, const char* name) { return model.data(model.index(row), model.roleNames().key(name, -1)).toString(); };
        QCOMPARE(role(0, "capabilityId"), QString("decoder.qt")); QCOMPARE(role(0, "value"), QString("6.8.3")); // in the order of the sections
        QCOMPARE(role(1, "capabilitySection"), QString("display")); QCOMPARE(role(1, "support"), QString("partial"));
        QCOMPARE(role(1, "evidence"), QString("checked")); QCOMPARE(role(1, "detail"), QString("Slow")); QCOMPARE(role(1, "capabilityLabel"), QString("Label of display.renderer"));
        QCOMPARE(model.section("display").size(), 1); QCOMPARE(model.section("decoder").size(), 1); QCOMPARE(model.section("nonsense").size(), 0);
        QVERIFY(!model.data(model.index(7), Qt::DisplayRole).isValid());
    }
    void theExportNamesNoPathAndNobody() {
        CapabilityModel model; model.setSourceScope("/home/anna/photos");
        model.apply(snapshot(CapabilitySection::Source, "/home/anna/photos", 1, {item("source.storage", Support::Supported, "ssd", "SSD"),
            item("source.reachable", Support::Unsupported, "/home/anna/photos", "anna's folder"), item("source.other", Support::Supported, "C:\\Users\\anna")}));
        model.apply(snapshot(CapabilitySection::Display, {}, 1, {item("display.renderer", Support::Supported, "Direct3D 11", "Direct3D 11"),
            item("display.DEL-SN12345.dpr", Support::Supported, "1.5", "150 percent"), item("display.DEL-SN12345.icc", Support::Supported, "anna@home", "Anna's profile"),
            item("display.ACME.v2-SN9.dpr", Support::Supported, "1")}));
        QCOMPARE(model.exportText(), QString("display.renderer: supported (checked) Direct3D 11\ndisplay.1.dpr: supported (checked) 1.5\ndisplay.1.icc: supported (checked) <removed>\n"
            "display.2.dpr: supported (checked) 1\nsource.storage: supported (checked) ssd\nsource.reachable: unsupported (checked) <source>\n"
            "source.other: supported (checked) <source>\nsource.serverPaths: no\n"));
    }

    // ---- the decoder

    void theDecoderSaysWhatItReallyReads() {
        QProcess decoder; decoder.start(QStringLiteral(GLANCELOT_DECODER_PATH), {"--capabilities"});
        QVERIFY(decoder.waitForFinished(kWait)); QCOMPARE(decoder.exitCode(), 0);
        const auto facts = detail::decoderFacts(decoder.readAllStandardOutput()); QVERIFY(facts);
        QCOMPARE(facts->qt, QString::fromLatin1(qVersion()));
        // Every format that the fixtures have. WBMP has none: folders don't list it.
        QSet<QString> expected{"wbmp"};
        const auto fixtures = QJsonDocument::fromJson(repositoryFile("tests/format-fixtures.json").toUtf8()).array(); QVERIFY(!fixtures.isEmpty());
        for (const auto& fixture : fixtures) expected.insert(fixture.toObject().value("format").toString().toLower());
        for (const char* other : {"apng", "raw"}) QVERIFY(expected.remove(QString::fromLatin1(other))); // a PNG, and the preview in it
        const auto sorted = [](const QStringList& names) { QStringList copy = names; copy.sort(); return copy; };
        QStringList present, missing;
        for (const QString& format : std::as_const(expected)) (QImageReader::supportedImageFormats().contains(format.toLatin1()) ? present : missing).append(format);
        QCOMPARE(sorted(facts->formats), sorted(present)); QCOMPARE(sorted(facts->missing), sorted(missing));
        QVERIFY(present.contains("jpeg") && present.contains("png"));
    }
    void onlyAProperAnswerCounts_data() {
        QTest::addColumn<QByteArray>("output"); QTest::addColumn<bool>("good");
        QTest::newRow("good") << answer() << true;
        QTest::newRow("empty") << QByteArray() << false;
        QTest::newRow("cut off") << answer().chopped(1) << false;
        QTest::newRow("two lines") << answer() + answer() << false;
        QTest::newRow("array") << QByteArray("[1]\n") << false;
        QTest::newRow("no formats at all") << answer({{"formats", QJsonArray()}, {"missing", QJsonArray()}}) << false;
        QTest::newRow("formats as text") << answer({{"formats", "jpeg"}}) << false;
        QTest::newRow("strange name") << answer({{"formats", QJsonArray{"../jpeg"}}}) << false;
        QTest::newRow("in both lists") << answer({{"missing", QJsonArray{"png"}}}) << false;
        QTest::newRow("twice") << answer({{"formats", QJsonArray{"png", "png"}}}) << false;
        QTest::newRow("strange version") << answer({{"qt", "<b>6</b>"}}) << false;
    }
    void onlyAProperAnswerCounts() { QFETCH(QByteArray, output); QFETCH(bool, good); QCOMPARE(detail::decoderFacts(output).has_value(), good); }

    void theDecodersAnswerFillsTheSection() {
        ViewerController viewer; auto options = quiet(); options.askAfterStartMs = 0; options.decoder = QCoreApplication::applicationFilePath();
        qputenv("GLANCELOT_TEST_CAPABILITIES", "good");
        CapabilityService service(viewer, options);
        QCOMPARE(service.support("decoder.jpeg.still"), QString("unknown")); QCOMPARE(service.decoderSummary(), QString("Checked shortly after the start."));
        QTRY_COMPARE_WITH_TIMEOUT(service.support("decoder.jpeg.still"), QString("supported"), kWait);
        QCOMPARE(service.support("decoder.webp.still"), QString("unsupported")); QVERIFY(!value(service, "decoder.webp.still", "detail").isEmpty());
        QCOMPARE(service.support("decoder.webp.animated"), QString("unknown")); // nothing is said about a format that can't be read
        QCOMPARE(service.support("decoder.png.animated"), QString("unsupported")); QCOMPARE(service.support("decoder.png.highPrecision"), QString("partial"));
        QCOMPARE(value(service, "decoder.png.highPrecision", "evidence"), QString("build")); QCOMPARE(value(service, "decoder.png.still", "evidence"), QString("checked"));
        QCOMPARE(service.support("decoder.raw"), QString("partial")); QCOMPARE(value(service, "decoder.qt", "value"), QString("6.8.3"));
        QCOMPARE(service.support("decoder.tiff.still"), QString("unknown"));
        QCOMPARE(service.support("decoder.tga.still"), QString("partial")); QCOMPARE(value(service, "decoder.tga.still", "detail"), QString("Only uncompressed colour files of version 2."));
        QCOMPARE(service.decoderSummary(), QString("Opens JPEG and PNG. Can't open WebP here. RAW files show their embedded preview."));
    }
    void aDecoderThatDoesNotAnswerLeavesUnknown_data() {
        QTest::addColumn<QByteArray>("scenario"); QTest::addColumn<int>("deadline"); QTest::addColumn<QString>("reason");
        const QString late = "The part of Glancelot that reads photos didn't answer in time.", unusable = "The part of Glancelot that reads photos gave no usable answer.";
        QTest::newRow("hangs") << QByteArray("hang") << 1500 << late;
        QTest::newRow("isn't there") << QByteArray("missing") << kLong << QString("The part of Glancelot that reads photos didn't start.");
        for (const char* scenario : {"malformed", "oversized", "newer", "old", "failed"}) QTest::newRow(scenario) << QByteArray(scenario) << kLong << unusable;
    }
    void aDecoderThatDoesNotAnswerLeavesUnknown() {
        QFETCH(QByteArray, scenario); QFETCH(int, deadline); QFETCH(QString, reason);
        ViewerController viewer; auto options = quiet(); options.askAfterStartMs = 0; options.decoderDeadlineMs = deadline;
        options.decoder = scenario == "missing" ? media->filePath("no-such-program") : QCoreApplication::applicationFilePath();
        qputenv("GLANCELOT_TEST_CAPABILITIES", scenario);
        CapabilityService service(viewer, options);
        QPointer<QProcess> process; bool ran = false;
        if (scenario == "hang") {
            QTRY_VERIFY_WITH_TIMEOUT((process = service.findChild<QProcess*>()) != nullptr, kWait);
            connect(process, &QProcess::started, this, [&ran] { ran = true; });
            ran = process->state() == QProcess::Running;
            QTRY_VERIFY_WITH_TIMEOUT(ran, kWait);
        }
        QTRY_COMPARE_WITH_TIMEOUT(value(service, "decoder.formats", "detail"), reason, kWait);
        QCOMPARE(service.support("decoder.formats"), QString("unknown")); QCOMPARE(service.support("decoder.jpeg.still"), QString("unknown"));
        QCOMPARE(service.decoderSummary(), reason); QCOMPARE(service.section("decoder").size(), 1);
        if (scenario == "hang") QTRY_VERIFY_WITH_TIMEOUT(!process || process->state() == QProcess::NotRunning, kWait);
    }
    void theFirstPhotoComesBeforeTheQuestion() {
        const QString path = folder("first"); QVERIFY(!path.isEmpty());
        qputenv("GLANCELOT_TEST_CAPABILITIES", "good");
        ViewerController viewer; auto options = quiet(); options.askAfterStartMs = 0; options.askAfterPhotoMs = 50; options.decoder = QCoreApplication::applicationFilePath();
        CapabilityService service(viewer, options);
        QString atThePhoto;
        connect(&viewer, &ViewerController::imageChanged, this, [&] {
            if (atThePhoto.isEmpty() && !viewer.image().isNull()) atThePhoto = service.findChild<QProcess*>() || service.support("decoder.jpeg.still") != "unknown" ? "asked" : "not asked";
        });
        viewer.open(path + "/a.png"); QVERIFY(viewer.loading());
        QTRY_VERIFY_WITH_TIMEOUT(!atThePhoto.isEmpty(), kWait);
        QCOMPARE(atThePhoto, QString("not asked"));
        QTRY_COMPARE_WITH_TIMEOUT(service.support("decoder.jpeg.still"), QString("supported"), kWait);
    }

    // ---- the folder

    void aLookAtARealFolder() {
        const QString path = folder("real"); QVERIFY(!path.isEmpty());
        const SourceFacts facts = detail::lookAtSource(path);
        QCOMPARE(int(facts.reach), int(SourceFacts::Reach::Here)); QVERIFY(facts.readOnly); QCOMPARE(*facts.readOnly, false);
        const SourceFacts gone = detail::lookAtSource(path + "/not-there");
        QCOMPARE(int(gone.reach), int(SourceFacts::Reach::Gone)); QVERIFY(!gone.readOnly);
        if (const QString file = qEnvironmentVariable("GLANCELOT_READONLY_FILE"); !file.isEmpty()) {
            const SourceFacts locked = detail::lookAtSource(QFileInfo(file).absolutePath());
            QVERIFY(locked.readOnly); QCOMPARE(*locked.readOnly, true);
        } else qInfo("UNVERIFIED: a read-only drive (set GLANCELOT_READONLY_FILE to a file on a read-only mount)");

        ViewerController viewer; auto options = quiet(); options.lookAtSource = detail::lookAtSource;
        CapabilityService service(viewer, options);
        viewer.open(path + "/a.png");
        QTRY_COMPARE_WITH_TIMEOUT(service.sourceReadOnly(), QString("no"), kWait);
        QCOMPARE(service.support("source.reachable"), QString("supported")); QCOMPARE(service.support("source.readOnly"), QString("unsupported"));
        QCOMPARE(service.sourceSummary(), QString("The drive of this folder isn't read-only."));
        QVERIFY(!service.exportText().contains(media->path()));
    }
    void aLateAnswerIsNotAboutTheNewFolder() {
        const QString a = folder("a"), b = folder("b"); QVERIFY(!a.isEmpty() && !b.isEmpty());
        Drive drive; drive.facts = [](const QString& where) { return here(where.endsWith("/a")); };
        const auto release = qScopeGuard([&] { drive.gate.release(100); });
        ViewerController viewer; auto options = quiet(); options.sourceDeadlineMs = kLong; options.lookAtSource = drive.look();
        CapabilityService service(viewer, options);
        QStringList seen; connect(&service, &CapabilityModel::sectionChanged, this, [&] { seen << service.sourceReadOnly(); });
        viewer.navigateDirectory(a); QTRY_COMPARE_WITH_TIMEOUT(drive.looks.load(), 1, kWait);
        viewer.navigateDirectory(b); QTRY_COMPARE_WITH_TIMEOUT(QFileInfo(viewer.directory()).fileName(), QString("b"), kWait);
        QCOMPARE(service.sourceReadOnly(), QString("unknown")); QCOMPARE(service.sourceSummary(), QString("Not checked yet."));
        QCOMPARE(drive.looks.load(), 1); // one question at a time
        drive.gate.release();
        QTRY_COMPARE_WITH_TIMEOUT(drive.looks.load(), 2, kWait);
        drive.gate.release();
        QTRY_COMPARE_WITH_TIMEOUT(service.sourceReadOnly(), QString("no"), kWait);
        QVERIFY2(!seen.contains("yes"), qPrintable(seen.join(' ')));
        viewer.navigateDirectory(a); QTRY_COMPARE_WITH_TIMEOUT(QFileInfo(viewer.directory()).fileName(), QString("a"), kWait);
        drive.gate.release();
        QTRY_COMPARE_WITH_TIMEOUT(service.sourceReadOnly(), QString("yes"), kWait); // in its own folder that answer does count
        QCOMPARE(service.sourceSummary(), value(service, "source.readOnly", "detail"));
    }
    void aDriveThatDoesNotAnswerIsUnknown() {
        const QString a = folder("slow"), inside = folder("slow/inside"), b = folder("other"); QVERIFY(!a.isEmpty() && !inside.isEmpty() && !b.isEmpty());
        qputenv("GLANCELOT_DEPLOYMENT", "container");
        Drive drive; drive.facts = [](const QString&) { return here(true); };
        const auto release = qScopeGuard([&] { drive.gate.release(100); });
        ViewerController viewer; auto options = quiet(); options.sourceDeadlineMs = 300; options.lookAtSource = drive.look();
        CapabilityService service(viewer, options);
        const QString late = "The drive didn't answer in time.", server = " Photos and folders are on the server, not on this computer.";
        viewer.navigateDirectory(a);
        QTRY_COMPARE_WITH_TIMEOUT(value(service, "source.reachable", "detail"), late, kWait);
        QCOMPARE(drive.looks.load(), 1); QCOMPARE(drive.answered.load(), 0);
        QCOMPARE(service.sourceReadOnly(), QString("unknown")); QCOMPARE(service.sourceSummary(), late + server); QVERIFY(service.serverPaths());
        viewer.navigateDirectory(inside);
        QTRY_COMPARE_WITH_TIMEOUT(QFileInfo(viewer.directory()).fileName(), QString("inside"), kWait);
        QCOMPARE(value(service, "source.reachable", "detail"), late); QCOMPARE(drive.looks.load(), 1); // not asked again while it is silent
        drive.gate.release(100);
        viewer.navigateDirectory(b); QTRY_COMPARE_WITH_TIMEOUT(QFileInfo(viewer.directory()).fileName(), QString("other"), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(drive.answered.load() >= 1, true, kWait);
        auto& scheduler = IoScheduler::instance(); // the drive is back, and the person looks at the folder's settings
        QVERIFY(QTest::qWaitFor([&] { emit scheduler.profileChanged(scheduler.profile()); return service.sourceReadOnly() == "yes"; }, kWait));
    }
    void thumbnailsDoNotKeepTheDriveWaiting() {
        const QString a = folder("crowded"); QVERIFY(!a.isEmpty());
        auto& scheduler = IoScheduler::instance();
        const quint64 thumbnail = allocateIoJobId(); QVERIFY(scheduler.tryAdmit(thumbnail, JobPriority::Thumbnail, 0, {})); // takes the only place
        const auto release = qScopeGuard([&] { scheduler.release(thumbnail); });
        Drive drive; drive.facts = [](const QString&) { return here(true); }; drive.gate.release(100);
        {   // as long as it has patience, it waits
            ViewerController viewer; auto options = quiet(); options.sourcePatienceMs = kLong; options.lookAtSource = drive.look();
            CapabilityService service(viewer, options);
            viewer.navigateDirectory(a); QTRY_COMPARE_WITH_TIMEOUT(QFileInfo(viewer.directory()).fileName(), QString("crowded"), kWait);
            QCOMPARE(drive.looks.load(), 0); QCOMPARE(service.sourceSummary(), QString("Not checked yet."));
        }
        ViewerController viewer; auto options = quiet(); options.sourcePatienceMs = 50; options.lookAtSource = drive.look();
        CapabilityService service(viewer, options);
        viewer.navigateDirectory(a);
        QTRY_COMPARE_WITH_TIMEOUT(service.sourceReadOnly(), QString("yes"), kWait); // though the place is still taken
        QCOMPARE(drive.looks.load(), 1);
    }
    void theSchedulerOutlivesEveryThread() { // a drive can answer while the program ends
        QProcess ending; ending.start(QCoreApplication::applicationFilePath(), {"--end-with-the-scheduler"});
        QVERIFY(ending.waitForFinished(kWait)); QCOMPARE(ending.exitStatus(), QProcess::NormalExit); QCOMPARE(ending.exitCode(), 0);
    }
    void aDriveThatWakesUpIsAskedOnceMore() { // as a disk does that was asleep
        const QString a = folder("asleep"); QVERIFY(!a.isEmpty());
        Drive drive; drive.facts = [](const QString&) { return here(true); };
        const auto release = qScopeGuard([&] { drive.gate.release(100); });
        ViewerController viewer; auto options = quiet(); options.sourceDeadlineMs = 2000; options.lookAtSource = drive.look();
        CapabilityService service(viewer, options);
        viewer.navigateDirectory(a);
        QTRY_COMPARE_WITH_TIMEOUT(value(service, "source.reachable", "detail"), QString("The drive didn't answer in time."), kWait);
        drive.gate.release(100);
        QTRY_COMPARE_WITH_TIMEOUT(service.sourceReadOnly(), QString("yes"), kWait); // nobody did anything
        QCOMPARE(drive.looks.load(), 2);
    }
    void theNewQuestionWaitsForAllLateAnswers() { // a path on Linux doesn't tell which drive it is on, so each folder counts as one
        const QString inner = folder("outer/inner"), outer = folder("outer"), deepest = folder("outer/inner/deep"); QVERIFY(!inner.isEmpty() && !outer.isEmpty() && !deepest.isEmpty());
        Drive drive; drive.facts = [](const QString&) { return here(true); };
        const auto release = qScopeGuard([&] { drive.gate.release(100); });
        ViewerController viewer; auto options = quiet(); options.sourceDeadlineMs = 2000; options.lookAtSource = drive.look();
        CapabilityService service(viewer, options);
        for (const QString& next : {inner, outer, deepest}) {
            viewer.navigateDirectory(next);
            QTRY_COMPARE_WITH_TIMEOUT(QFileInfo(viewer.directory()).fileName(), QFileInfo(next).fileName(), kWait);
            QTRY_COMPARE_WITH_TIMEOUT(value(service, "source.reachable", "detail"), QString("The drive didn't answer in time."), kWait);
        }
        QVERIFY(drive.looks.load() <= 2); // the last folder wasn't asked about
        drive.gate.release(100);
        QTRY_COMPARE_WITH_TIMEOUT(service.sourceReadOnly(), QString("yes"), kWait);
    }
    void aDriveThatIsAlwaysLateIsNotAskedForEver() {
        const QString a = folder("sluggish"); QVERIFY(!a.isEmpty());
        Drive drive; drive.facts = [](const QString&) { return here(true); };
        const auto release = qScopeGuard([&] { drive.gate.release(100); });
        ViewerController viewer; auto options = quiet(); options.sourceDeadlineMs = 200; options.lookAtSource = drive.look();
        CapabilityService service(viewer, options);
        const QString late = "The drive didn't answer in time.";
        viewer.navigateDirectory(a);
        QTRY_COMPARE_WITH_TIMEOUT(value(service, "source.reachable", "detail"), late, kWait);
        drive.gate.release(1); QTRY_COMPARE_WITH_TIMEOUT(drive.looks.load(), 2, kWait);
        QTest::qWait(1000); // sleep-ok: past the limit of the second question, which changes nothing that can be seen
        drive.gate.release(1); QTRY_COMPARE_WITH_TIMEOUT(drive.answered.load(), 2, kWait);
        QTest::qWait(500); // sleep-ok: no third question comes
        QCOMPARE(drive.looks.load(), 2); QCOMPARE(value(service, "source.reachable", "detail"), late);
    }
    void aFolderThatIsGoneSaysSo() {
        const QString a = folder("gone"); QVERIFY(!a.isEmpty());
        ViewerController viewer; auto options = quiet(); options.lookAtSource = [](const QString&) { SourceFacts facts; facts.reach = SourceFacts::Reach::Gone; return facts; };
        CapabilityService service(viewer, options);
        viewer.navigateDirectory(a);
        QTRY_COMPARE_WITH_TIMEOUT(service.support("source.reachable"), QString("unsupported"), kWait);
        QCOMPARE(service.sourceReadOnly(), QString("unknown")); QCOMPARE(service.sourceSummary(), QString("This folder can't be found any more."));
    }
    void serverPathsIsAFactOfTheProcess() {
        for (const bool container : {false, true}) {
            if (container) qputenv("GLANCELOT_DEPLOYMENT", "container");
            CapabilityModel model; QCOMPARE(model.serverPaths(), container);
            model.setSourceScope("/a"); model.setSourceScope("/photos/b"); QCOMPARE(model.serverPaths(), container);
            QVERIFY(model.exportText().endsWith(container ? "source.serverPaths: yes\n" : "source.serverPaths: no\n"));
        }
    }

    // ---- display and colour

    void monitorsSayWhatTheSystemSays() {
        ViewerController viewer; auto options = quiet();
        DisplayInfo plain = monitor("ACME-2", {}); plain.colorSpace = "Unknown"; plain.refreshRate = 0; plain.colorDepth = 0;
        QList<DisplayInfo> monitors{monitor("DEL-1", "U2720Q")};
        options.displays = [&] { return monitors; };
        CapabilityService service(viewer, options);
        QCOMPARE(value(service, "display.DEL-1.refresh", "label"), QString("Refresh rate")); QCOMPARE(service.displaySummary(), QString("1 monitor is connected."));
        monitors.append(plain);
        emit viewer.displayManager()->displaysChanged();
        QCOMPARE(service.displaySummary(), QString("2 monitors are connected."));
        QCOMPARE(value(service, "display.DEL-1.refresh", "label"), QString("Refresh rate (U2720Q)")); QCOMPARE(value(service, "display.DEL-1.refresh", "detail"), QString("60 Hz"));
        QCOMPARE(value(service, "display.DEL-1.dpr", "detail"), QString("150 percent")); QCOMPARE(service.support("display.DEL-1.colorSpace"), QString("supported"));
        QCOMPARE(value(service, "display.ACME-2.dpr", "label"), QString("Scale (Monitor 2)"));
        for (const char* id : {"display.ACME-2.colorSpace", "display.ACME-2.refresh", "display.ACME-2.colorDepth"}) {
            QCOMPARE(service.support(QString::fromLatin1(id)), QString("unknown")); QCOMPARE(value(service, id, "detail"), QString("The system doesn't say."));
        }
        QCOMPARE(service.support("display.DEL-1.icc"), QString("unknown"));
        for (const char* never : {"DEL-1", "ACME", "U2720Q", "SN12345"}) QVERIFY2(!service.exportText().contains(QLatin1String(never)), never);
    }
    // D4: the same sentence on the page, in the display settings and for a presentation, and nothing else for a main window that isn't there yet.
    void whatAMonitorDoesWithColours_data() {
        QTest::addColumn<QByteArray>("profile"); QTest::addColumn<int>("state"); QTest::addColumn<QString>("support"); QTest::addColumn<QString>("icc"); QTest::addColumn<QString>("sentence"); QTest::addColumn<bool>("matched");
        using State = render::MonitorState;
        const auto row = [](const char* name, const QByteArray& profile, State state, const char* support, const char* icc, const char* sentence, bool matched) { QTest::newRow(name) << profile << int(state) << QString(support) << QString(icc) << QString(sentence) << matched; };
        row("a profile", QColorSpace(QColorSpace::DisplayP3).iccProfile(), State::Matched, "supported", "supported", "Photos use the monitor's colour profile: Display P3.", true);
        row("sRGB", QColorSpace(QColorSpace::SRgb).iccProfile(), State::Matched, "supported", "supported", "The monitor's colour profile is sRGB, so photos already fit it.", true);
        row("by the system", {}, State::BySystem, "supported", "supported", "Windows matches the colours to this monitor.", true);
        row("no profile", {}, State::NoProfile, "unsupported", "unsupported", "This monitor has no colour profile, so photos are shown in sRGB.", false);
        row("broken", QByteArray(500, 'x'), State::Matched, "unsupported", "unsupported", "This monitor's colour profile can't be used, so photos are shown in sRGB.", false);
        row("unsaid", {}, State::Unsaid, "unsupported", "unknown", "The system doesn't tell Glancelot this monitor's colour profile, so photos are shown in sRGB.", false);
        row("a remote desktop session", {}, State::Remote, "unsupported", "unknown", "The system doesn't tell Glancelot this monitor's colour profile, so photos are shown in sRGB.", false);
    }
    void whatAMonitorDoesWithColours() {
        QFETCH(QByteArray, profile); QFETCH(int, state); QFETCH(QString, support); QFETCH(QString, icc); QFETCH(QString, sentence); QFETCH(bool, matched);
        using Colours = render::MonitorColours;
        const auto restore = qScopeGuard([ask = Colours::ask, nameOf = Colours::nameOf] { Colours::ask = ask; Colours::nameOf = nameOf; DisplayManager::setPresentationWindowFactory(nullptr); });
        const QString display = QString("generated ") + QTest::currentDataTag();
        const auto goOn = std::make_shared<QSemaphore>(0); const auto letGo = qScopeGuard([goOn] { goOn->release(); });
        Colours::nameOf = [display](const QScreen*) { return display; };
        Colours::ask = [goOn, answer = render::MonitorAnswer{render::MonitorState(state), profile}](const QString&) { goOn->acquire(); goOn->release(); return answer; };
        DisplayManager::setPresentationWindowFactory([](DisplayManager*) { return std::make_unique<FakeOutput>(); });
        ViewerController viewer; CapabilityService service(viewer, quiet());
        auto* displays = viewer.displayManager(); const QString monitor = "display." + displays->displays().first().id + ".icc";
        const char* const places[] = {"colour.output.main", "colour.output.presentation"};
        QVERIFY(displays->openPresentation());
        const auto inSettings = [displays] { return displays->property("displays").toList().first().toMap().value("colorStatus").toString(); };
        const QString reading = "The monitor's colour profile is being read.";
        for (const char* place : places) { QCOMPARE(service.support(QString::fromLatin1(place)), QString("unknown")); QCOMPARE(value(service, place, "detail"), reading); }
        QCOMPARE(inSettings(), reading); QCOMPARE(service.colourSummary(), QString("Colours are shown in sRGB."));
        QSignalSpy told(displays, &DisplayManager::outputColorStatusChanged);
        goOn->release();
        QTRY_COMPARE_WITH_TIMEOUT(value(service, "colour.output.main", "detail"), sentence, kWait);
        for (const char* place : places) { QCOMPARE(service.support(QString::fromLatin1(place)), support); QCOMPARE(value(service, place, "detail"), sentence); }
        QCOMPARE(service.support(monitor), icc); QCOMPARE(inSettings(), sentence); QCOMPARE(displays->outputColorStatus(), sentence); QVERIFY(!told.isEmpty());
        QCOMPARE(service.colourSummary(), QString(matched ? "Colours are matched to this monitor." : "Colours are shown in sRGB."));
        QVERIFY(!service.exportText().contains("Display P3")); // the name of a profile can name a monitor
        displays->closePresentation();
    }
    void theRealDisplaySystemAllowsAReferenceWindow() {
        const SecondaryWindowFacts facts = CapabilityService::currentWindowFacts();
        QVERIFY2(facts.multipleWindows, qPrintable(QGuiApplication::platformName())); QVERIFY(!facts.containerDeployment);
        QCOMPARE(facts.canPosition, !QGuiApplication::platformName().startsWith("wayland"));
        qputenv("GLANCELOT_DEPLOYMENT", "container"); QVERIFY(CapabilityService::currentWindowFacts().containerDeployment);
    }
    void theReferenceWindow_data() {
        QTest::addColumn<SecondaryWindowFacts>("facts"); QTest::addColumn<QString>("support"); QTest::addColumn<QString>("detail");
        QTest::newRow("one window") << SecondaryWindowFacts{false, true, false} << QString("unsupported") << QString("This display system shows one window at a time.");
        QTest::newRow("container") << SecondaryWindowFacts{true, true, true} << QString("partial") << QString("Opens on the same remote desktop. It can't be moved to another monitor.");
        QTest::newRow("Wayland") << SecondaryWindowFacts{true, false, false} << QString("partial") << QString("Your compositor decides where it opens.");
        QTest::newRow("usual") << SecondaryWindowFacts{true, true, false} << QString("supported") << QString();
    }
    void theReferenceWindow() {
        QFETCH(SecondaryWindowFacts, facts); QFETCH(QString, support); QFETCH(QString, detail);
        ViewerController viewer; auto options = quiet(); options.windowFacts = [facts] { return facts; };
        CapabilityService service(viewer, options);
        QCOMPARE(service.referenceWindow(), support); QCOMPARE(value(service, kReferenceWindowCapabilityId, "detail"), detail); QCOMPARE(value(service, kReferenceWindowCapabilityId, "evidence"), QString("checked"));
        service.referenceWindowFailed(); QCOMPARE(service.referenceWindow(), QString("unsupported"));
        emit viewer.displayManager()->displaysChanged(); QCOMPARE(service.referenceWindow(), QString("unsupported")); // until the app ends
    }
    void thePresentationSaysItsColours() {
        DisplayManager::setPresentationWindowFactory([](DisplayManager*) { return std::make_unique<FakeOutput>(); });
        const auto restore = qScopeGuard([] { DisplayManager::setPresentationWindowFactory(nullptr); });
        ViewerController viewer; CapabilityService service(viewer, quiet());
        const char* id = "colour.output.presentation";
        QCOMPARE(service.support(QString::fromLatin1(id)), QString("unknown")); QCOMPARE(value(service, id, "detail"), QString("Known once a presentation is open."));
        QCOMPARE(service.support("colour.output.main"), QString("unsupported")); QCOMPARE(service.support("colour.physical"), QString("unknown")); QCOMPARE(service.support("colour.hdr"), QString("unsupported"));
        QVERIFY(viewer.displayManager()->openPresentation());
        QCOMPARE(service.support(QString::fromLatin1(id)), QString("unsupported")); QVERIFY(value(service, id, "detail").endsWith("so photos are shown in sRGB."));
        viewer.displayManager()->closePresentation(); QCOMPARE(value(service, id, "detail"), QString("Known once a presentation is open."));
    }
    void theColoursAreThoseOfTheOpenPhoto() {
        const QString path = media->filePath("colours"); QVERIFY(QDir().mkpath(path));
        QVERIFY(photo(path + "/a.png", QColorSpace(QColorSpace::DisplayP3)) && photo(path + "/b.png"));
        ViewerController viewer; CapabilityService service(viewer, quiet());
        QCOMPARE(service.support("colour.source"), QString("unknown"));
        viewer.open(path + "/a.png");
        QTRY_COMPARE_WITH_TIMEOUT(value(service, "colour.source", "detail"), QString("Converted from its colour profile"), kWait);
        QCOMPARE(value(service, "colour.source", "evidence"), QString("checked")); QCOMPARE(service.support("colour.sourceBitDepth"), QString("unknown"));
        QTRY_COMPARE_WITH_TIMEOUT(viewer.fileCount(), 2, kWait);
        viewer.next();
        QTRY_COMPARE_WITH_TIMEOUT(value(service, "colour.source", "value"), QString("sRGB"), kWait);
        QCOMPARE(viewer.fileName(), QString("b.png")); QCOMPARE(value(service, "colour.source", "evidence"), QString("assumed"));
        for (const char* id : {"colour.working", "colour.embeddedProfiles", "colour.output.main", "colour.output.presentation", "colour.hdr", "colour.physical"}) QVERIFY2(!service.item(QString::fromLatin1(id)).isEmpty(), id);
        QCOMPARE(service.colourSummary(), QString("Colours are shown in sRGB."));
    }
    void adobeRgbFromTheDetailsIsNamed() { // ADOBE-RGB-EXIF
        const QString path = media->filePath("adobe"); QVERIFY(QDir().mkpath(path)); QVERIFY(write(path + "/a.jpg", exifPhoto(0xFFFF, "R03")));
        ViewerController viewer; CapabilityService service(viewer, quiet()); viewer.open(path + "/a.jpg");
        QTRY_COMPARE_WITH_TIMEOUT(value(service, "colour.source", "value"), QString("Adobe RGB"), kWait);
        QCOMPARE(value(service, "colour.source", "detail"), QString("Converted from Adobe RGB, which the photo's details name")); QCOMPARE(value(service, "colour.source", "evidence"), QString("checked"));
        QCOMPARE(viewer.status(), QString()); // as with a profile
    }
    void onlyAColourProblemIsInTheStatus() {
        const QString path = media->filePath("inks"); QVERIFY(QDir().mkpath(path));
        QImage inks(64, 48, QImage::Format_CMYK8888); inks.fill(0x20408010u);
        QVERIFY(inks.save(path + "/a.jpg", "JPEG") && photo(path + "/b.png") && photo(path + "/c.png", QColorSpace(QColorSpace::DisplayP3)));
        ViewerController viewer; CapabilityService service(viewer, quiet());
        const QString notice = "CMYK without a colour profile; colours may differ";
        const auto shows = [&](const QString& name) { return viewer.imageReady() && viewer.fileName() == name; };
        viewer.open(path + "/a.jpg"); QTRY_VERIFY_WITH_TIMEOUT(shows("a.jpg"), kWait);
        QCOMPARE(viewer.status(), notice + '.'); QCOMPARE(value(service, "colour.source", "detail"), notice); QCOMPARE(value(service, "colour.source", "evidence"), QString("assumed"));
        QTRY_COMPARE_WITH_TIMEOUT(viewer.fileCount(), 3, kWait);
        viewer.next(); QTRY_VERIFY_WITH_TIMEOUT(shows("b.png"), kWait); QCOMPARE(viewer.status(), QString()); // taken for sRGB, as most photos are
        viewer.next(); QTRY_VERIFY_WITH_TIMEOUT(shows("c.png"), kWait); QCOMPARE(viewer.status(), QString()); // converted
        for (const char* name : {"b.png", "a.jpg"}) { viewer.previous(); QTRY_VERIFY_WITH_TIMEOUT(shows(name), kWait); } // only steps use the cache
        QVERIFY(viewer.isLastDecodeCacheHit()); QCOMPARE(viewer.status(), notice + '.'); // from memory too
        viewer.setSafeMode(true); QCOMPARE(viewer.status(), "Safe mode · " + notice + '.');
        viewer.open(path + "/b.png"); QTRY_VERIFY_WITH_TIMEOUT(shows("b.png"), kWait); QCOMPARE(viewer.status(), QString("Safe mode"));
    }
    void theMetadataInventsNothing() {
        const QString path = media->filePath("plain.png"); QVERIFY(photo(path));
        const auto record = MetadataParser::parse(path);
        QCOMPARE(record.bitDepth, 0); QCOMPARE(record.colorSpace, QString());
    }
    void notCalibratedIsNotAdobeRgb_data() {
        QTest::addColumn<QByteArray>("bytes"); QTest::addColumn<QString>("space"); QTest::addColumn<QString>("line");
        const QString adobe = "Adobe RGB", none = "Not calibrated";
        QTest::newRow("sRGB") << exifPhoto(1, "R98") << "sRGB" << "sRGB";
        QTest::newRow("not calibrated") << exifPhoto(0xFFFF, {}) << QString() << none;
        QTest::newRow("another index") << exifPhoto(0xFFFF, "R98") << QString() << none;
        QTest::newRow("Adobe RGB") << exifPhoto(0xFFFF, "R03") << adobe << adobe;
        QTest::newRow("the index first") << exifPhoto(0xFFFF, "R03", true) << adobe << adobe;
        QTest::newRow("with a profile") << exifPhoto(0xFFFF, {}, false, QColorSpace(QColorSpace::DisplayP3)) << "ICC Profile" << none;
    }
    void notCalibratedIsNotAdobeRgb() {
        QFETCH(QByteArray, bytes); QFETCH(QString, space); QFETCH(QString, line);
        const QString path = media->filePath("space.jpg"); QVERIFY(write(path, bytes));
        const auto record = MetadataParser::parse(path);
        QCOMPARE(record.colorSpace, space);
        QStringList lines; for (const auto& item : record.items) if (item.key == "Exif.Photo.ColorSpace") lines << item.value;
        QCOMPARE(lines, QStringList(line));
    }
    void anotherExifBlockKeepsItsOwnLine() {
        const QByteArray first = exifPhoto(1, {}), second = exifPhoto(0xFFFF, "R03");
        const qsizetype length = 2 + (uchar(first[4]) << 8 | uchar(first[5])); // of the block, with its marker
        const QString path = media->filePath("blocks.jpg"); QVERIFY(write(path, QByteArray(second).insert(2, first.mid(2, length))));
        QStringList lines; for (const auto& item : MetadataParser::parse(path).items) if (item.key == "Exif.Photo.ColorSpace") lines << item.value;
        QCOMPARE(lines, (QStringList{"sRGB", "Adobe RGB"}));
    }

    // ---- the texts

    void everyTextIsInThePseudoLocale() {
        QFile catalog(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/translations/glancelot_en_XA.ts")); QVERIFY(catalog.open(QIODevice::ReadOnly));
        QXmlStreamReader xml(&catalog); QString context, source; QSet<QString> finished;
        while (!xml.atEnd()) {
            if (!xml.readNextStartElement()) continue;
            if (xml.name() == u"name") context = xml.readElementText();
            else if (xml.name() == u"source") source = xml.readElementText();
            else if (xml.name() == u"translation" && !xml.attributes().hasAttribute("type") && xml.readElementText(QXmlStreamReader::SkipChildElements).startsWith('[')) finished << context + '/' + source;
        }
        QVERIFY(!xml.hasError());
        static const QRegularExpression inCode("(?:translate|QT_TRANSLATE_NOOP)\\(\"Capabilities\", \"([^\"]+)\""), inQml("qsTr\\(\"([^\"]+)\"\\)");
        const std::tuple<const char*, const char*, const QRegularExpression*> files[] = {{"src/app/capability_model.cpp", "Capabilities", &inCode},
            {"src/app/capability_service.cpp", "Capabilities", &inCode}, {"ui/CapabilityPage.qml", "CapabilityPage", &inQml}, {"ui/MetadataHud.qml", "MetadataHud", &inQml}};
        for (const auto& [file, name, call] : files) {
            int count = 0;
            for (const auto& match : call->globalMatch(repositoryFile(file))) { ++count; const QString key = QString("%1/%2").arg(name, match.captured(1)); QVERIFY2(finished.contains(key), qPrintable(key)); }
            QVERIFY2(count > 0, file);
        }
    }
};

int main(int argc, char** argv) {
    if (argc == 2 && qstrcmp(argv[1], "--capabilities") == 0) return fakeDecoder();
    if (argc == 2 && qstrcmp(argv[1], "--end-with-the-scheduler") == 0) {
        QObject::connect(&IoScheduler::instance(), &QObject::destroyed, [] { std::_Exit(7); });
        return 0;
    }
    QGuiApplication app(argc, argv);
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    CapabilityTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "capability_tests.moc"
