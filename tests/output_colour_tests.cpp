// D4: a photo in the colours of the monitor it is on. The displays are generated: a test says which profile a display has and which
// display a window is on. The pixels are read back and compared with the same conversion worked out here, without Qt's. What a real
// monitor shows is in docs/runbooks/monitor-colours.md.
// Three parts, because Qt takes one display system for a program: the canvas, the app's own windows (both with the graphics card, on
// Linux on an X server of their own), and the displays, where nothing is drawn and a window moves between two generated screens.
#include <QtTest>
#include <QColorSpace>
#include <QRandomGenerator>
#include <QScopeGuard>
#include <array>
#include <cmath>
#include "ui_test_support.hpp"
#include "canvas_stage.hpp"
#include "generated_displays.hpp"
#include "monitor_customization_screens.hpp"
#include "presentation_window.hpp"
#ifdef Q_OS_LINUX
#include <csignal>
#include <sys/prctl.h>
#endif

using glancelot::render::MonitorColours;
using glancelot::render::MonitorState;
using glancelot::render::WindowColours;
namespace output_color = glancelot::output_color;

namespace {
// A display: what it makes of linear sRGB, and its curve. The white is that of sRGB, so no adaptation is needed.
struct MadeUpDisplay {
    std::array<std::array<double, 3>, 3> from;
    double gamma; // 0: the curve of sRGB
    QColorSpace space;
    QByteArray profile() const { return space.iccProfile(); }
    std::array<int, 3> of(const uchar* rgb) const { // the CPU reference
        std::array<double, 3> linear{}; std::array<int, 3> shown{};
        for (size_t i = 0; i < 3; ++i) { const double v = rgb[i] / 255.0; linear[i] = v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }
        for (size_t i = 0; i < 3; ++i) {
            const double v = std::clamp(from[i][0] * linear[0] + from[i][1] * linear[1] + from[i][2] * linear[2], 0.0, 1.0);
            const double curved = gamma > 0 ? std::pow(v, 1 / gamma) : v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055;
            shown[i] = int(std::lround(curved * 255));
        }
        return shown;
    }
    QImage of(const QImage& srgb) const {
        QImage shown = srgb.convertToFormat(QImage::Format_RGBA8888);
        for (int y = 0; y < shown.height(); ++y) for (int x = 0; x < shown.width(); ++x) { auto* at = shown.scanLine(y) + x * 4; const auto to = of(at); for (size_t i = 0; i < 3; ++i) at[i] = uchar(to[i]); }
        return shown;
    }
};
const std::array<std::array<double, 3>, 3> kToP3{{{0.8224621, 0.1775380, 0}, {0.0331941, 0.9668058, 0}, {0.0170827, 0.0723974, 0.9105199}}};
const std::array<std::array<double, 3>, 3> kToAdobe{{{0.7151256, 0.2848744, 0}, {0, 1, 0}, {0, 0.0411619, 0.9588381}}};
MadeUpDisplay wide() { return {kToP3, 0, QColorSpace(QColorSpace::DisplayP3)}; }
MadeUpDisplay plainGamma() { return {kToP3, 2.2, QColorSpace(QColorSpace::Primaries::DciP3D65, 2.2f)}; }
MadeUpDisplay adobe() { return {kToAdobe, 2.19921875, QColorSpace(QColorSpace::AdobeRgb)}; }

// sRGB in other words: its curve as a table of 256 places, which Qt doesn't take for the curve of sRGB.
QByteArray almostSrgb() {
    QList<uint16_t> curve;
    for (int i = 0; i < 256; ++i) { const double v = i / 255.0; curve << uint16_t(std::lround(65535 * (v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4)))); }
    return QColorSpace(QColorSpace::Primaries::SRgb, curve).iccProfile();
}

QImage filled(QSize size, const QColor& colour) { QImage image(size, QImage::Format_RGBA8888); image.fill(colour); return image; }
// 300 x 200 colours: first every grey, then the corners of the cube and some of skin, sky and leaves, then dark and then any colours.
QImage manyColours() {
    QImage image(kView, QImage::Format_RGBA8888); QRandomGenerator random(4);
    const QList<QRgb> chosen{qRgb(255, 0, 0), qRgb(0, 255, 0), qRgb(0, 0, 255), qRgb(255, 255, 0), qRgb(0, 255, 255), qRgb(255, 0, 255), qRgb(224, 172, 140), qRgb(120, 78, 58),
        qRgb(90, 150, 215), qRgb(60, 110, 40), qRgb(3, 2, 1), qRgb(12, 4, 20), qRgb(128, 0, 0), qRgb(0, 64, 0), qRgb(0, 0, 32), qRgb(200, 120, 70)};
    for (int y = 0; y < image.height(); ++y) for (int x = 0; x < image.width(); ++x) {
        const int n = y * image.width() + x, limit = n < 20000 ? 40 : 256;
        const QRgb colour = n < 256 ? qRgb(n, n, n) : n < 256 + chosen.size() ? chosen[n - 256] : qRgb(random.bounded(limit), random.bounded(limit), random.bounded(limit));
        auto* at = image.scanLine(y) + x * 4; at[0] = uchar(qRed(colour)); at[1] = uchar(qGreen(colour)); at[2] = uchar(qBlue(colour)); at[3] = 255;
    }
    return image;
}
constexpr int kWithin = 2; // of 255, for each channel: COLOR-01
// For any colour at all. Qt turns linear light into a display's values with a table of 4080 even steps, and less than half a step becomes
// 0. With a plain gamma that is up to 4 of 255, in one channel of a few nearly black or very saturated colours, where nobody can see it.
// One more for how coarsely a card reads between the places of a table.
constexpr int kWithinAnywhere = 5;
bool tableIs(ImageCanvas* canvas, bool there) { return QTest::qWaitFor([&] { return canvas->outputColorLut().isNull() != there; }, kWait); }
QList<ImageCanvas*> canvasesOf(QQuickWindow* window) {
    QList<ImageCanvas*> found; QList<QQuickItem*> waiting{window->contentItem()};
    while (!waiting.isEmpty()) { auto* item = waiting.takeFirst(); if (auto* canvas = qobject_cast<ImageCanvas*>(item)) found << canvas; waiting << item->childItems(); }
    return found;
}
}

// The canvas, drawn into a texture of the test. Only the first test makes the window; the others go on with it.
class OutputColourTests : public QObject {
    Q_OBJECT
    std::unique_ptr<Stage> stage;
    int name{};
    QString next() { return QStringLiteral("display %1").arg(++name); } // never seen before
    // Waits for the answer: until then the window keeps the table of the display before, which may be that of the test before.
    bool show(GeneratedDisplays& displays, const QString& display) {
        displays.here = display; MonitorColours::all().refresh();
        return QTest::qWaitFor([this] { return WindowColours::of(stage->window.get())->look().state != MonitorState::Reading; }, kWait);
    }
private slots:
    void initTestCase() {
        stage = std::make_unique<Stage>(); QVERIFY2(stage->ready, "No graphics device for drawing off screen.");
        qInfo("backend %s, device \"%s\"", stage->rhi->backendName(), stage->rhi->driverInfo().deviceName.constData());
        stage->canvas->setBackground(QColor(200, 30, 90));
    }
    void cleanup() { stage->canvas->setSize(QSizeF(kView)); stage->canvas->setNearest(false); stage->canvas->fit(); }
    void cleanupTestCase() { stage.reset(); }

    void aPhotoMatchesTheReference_data() {
        QTest::addColumn<int>("which");
        QTest::newRow("Display P3") << 0; QTest::newRow("a plain gamma of 2.2") << 1; QTest::newRow("Adobe RGB") << 2;
    }
    void aPhotoMatchesTheReference() {
        QFETCH(int, which); const MadeUpDisplay display = which == 0 ? wide() : which == 1 ? plainGamma() : adobe();
        GeneratedDisplays displays(next(), display.profile()); QVERIFY(show(displays, displays.here));
        QVERIFY(tableIs(stage->canvas, true));
        // The patch: Display P3, as a photo is tagged with it, and sRGB once it is decoded.
        QImage patch = filled(kView, QColor(180, 120, 70)); patch.setColorSpace(QColorSpace::DisplayP3);
        const QImage decoded = patch.convertedToColorSpace(QColorSpace::SRgb);
        stage->canvas->setImage(decoded); QVERIFY(farthest(display.of(decoded), decoded) > 4); // so that a missing table is seen
        const int off = farthest(stage->settle(), display.of(decoded)); QVERIFY2(off <= kWithin, qPrintable(QString::number(off)));
        // Every grey, chosen, dark and random colours.
        const QImage many = manyColours(), expected = display.of(many); stage->canvas->setImage(many); const QImage shown = stage->settle();
        const int known = 256 + 16; QCOMPARE(shown.size(), expected.size());
        int worstKnown = 0, worst = 0;
        for (int n = 0; n < kView.width() * kView.height(); ++n) {
            const auto* is = shown.constScanLine(n / kView.width()) + n % kView.width() * 4; const auto* should = expected.constScanLine(n / kView.width()) + n % kView.width() * 4;
            for (int i = 0; i < 3; ++i) { const int by = std::abs(is[i] - should[i]); worst = std::max(worst, by); if (n < known) worstKnown = std::max(worstKnown, by); }
        }
        qInfo("farthest from the reference: patch %d, known colours %d, %d colours %d", off, worstKnown, kView.width() * kView.height(), worst);
        QVERIFY2(worstKnown <= kWithin, qPrintable(QString::number(worstKnown)));
        QVERIFY2(worst <= kWithinAnywhere, qPrintable(QString::number(worst)));
    }
    // Scaled first, then the colours: each pixel on screen is the reference of what the same view shows on an sRGB monitor.
    void scalingStaysAsItIs_data() {
        QTest::addColumn<qreal>("zoom"); QTest::addColumn<bool>("nearest");
        QTest::newRow("smaller") << 0.4 << false; QTest::newRow("much smaller") << 0.06 << false; QTest::newRow("larger") << 3.0 << false; QTest::newRow("larger, pixel by pixel") << 3.0 << true;
    }
    void scalingStaysAsItIs() {
        QFETCH(qreal, zoom); QFETCH(bool, nearest);
        QImage photo(2400, 1600, QImage::Format_RGBA8888); // stripes, and half of it lets the backdrop through
        for (int y = 0; y < photo.height(); ++y) for (int x = 0; x < photo.width(); ++x) { auto* at = photo.scanLine(y) + x * 4; at[0] = x / 7 % 2 ? 230 : 20; at[1] = uchar(y * 255 / 1599); at[2] = 60; at[3] = x < 1200 ? 255 : 0; }
        stage->canvas->setImage(photo); stage->canvas->zoomTo(zoom); stage->canvas->setNearest(nearest);
        GeneratedDisplays displays(next(), QByteArray()); displays.set(displays.here, GeneratedDisplays::Answer{MonitorState::NoProfile, {}});
        QVERIFY(show(displays, displays.here)); QVERIFY(tableIs(stage->canvas, false));
        const QImage plain = stage->settle();
        const MadeUpDisplay display = wide(); displays.set(displays.here, display.profile()); QVERIFY(tableIs(stage->canvas, true));
        const Since since; const QImage shown = stage->settle();
        QCOMPARE(since.uploads(), 0); QCOMPARE(since.pipelines(), 0); // the photo and its smaller levels stay as they are
        const QColor backdrop = stage->canvas->background(); const uchar behind[]{uchar(backdrop.red()), uchar(backdrop.green()), uchar(backdrop.blue())};
        const auto isBehind = [&](int x, int y) { return x >= 0 && y >= 0 && x < plain.width() && y < plain.height() && std::equal(behind, behind + 3, plain.constScanLine(y) + x * 4); };
        int compared = 0, kept = 0;
        for (int y = 0; y < plain.height(); ++y) for (int x = 0; x < plain.width(); ++x) {
            const auto* was = plain.constScanLine(y) + x * 4; const auto* is = shown.constScanLine(y) + x * 4;
            if (isBehind(x, y)) { QVERIFY(std::equal(behind, behind + 3, is)); ++kept; continue; } // never the backdrop
            if (std::abs(x - plain.width() / 2) <= 12 || isBehind(x - 1, y) || isBehind(x + 1, y) || isBehind(x, y - 1) || isBehind(x, y + 1)) continue; // an edge: photo over backdrop
            const auto should = display.of(was); ++compared;
            for (size_t i = 0; i < 3; ++i) QVERIFY2(std::abs(is[i] - should[i]) <= kWithin + 1, qPrintable(QString("%1,%2: %3 for %4").arg(x).arg(y).arg(is[i]).arg(should[i])));
        }
        QVERIFY(compared > 300); QVERIFY(kept > 300);
    }
    void withoutAProfileNothingChanges_data() {
        QTest::addColumn<int>("state"); QTest::addColumn<QByteArray>("profile"); QTest::addColumn<int>("found");
        const auto row = [](const char* name, MonitorState state, const QByteArray& profile, MonitorState found) { QTest::newRow(name) << int(state) << profile << int(found); };
        row("none", MonitorState::NoProfile, {}, MonitorState::NoProfile);
        row("the system doesn't say", MonitorState::Unsaid, wide().profile(), MonitorState::Unsaid);
        row("the system converts already", MonitorState::BySystem, wide().profile(), MonitorState::BySystem);
        row("sRGB", MonitorState::Matched, QColorSpace(QColorSpace::SRgb).iccProfile(), MonitorState::Srgb);
        row("almost sRGB", MonitorState::Matched, almostSrgb(), MonitorState::Srgb);
        row("broken", MonitorState::Matched, QByteArray(3000, '\7'), MonitorState::Unusable);
        row("cut off", MonitorState::Matched, wide().profile().first(200), MonitorState::Unusable);
        row("for a grey display", MonitorState::Matched, QColorSpace(QPointF(0.3127, 0.3290), QColorSpace::TransferFunction::SRgb).iccProfile(), MonitorState::Unusable);
    }
    void withoutAProfileNothingChanges() {
        QFETCH(int, state); QFETCH(QByteArray, profile); QFETCH(int, found);
        if (QTest::currentDataTag() == QByteArray("almost sRGB")) { // so that the table is really made and compared
            const auto read = output_color::monitorProfile(profile); QVERIFY(read); QVERIFY(*read != QColorSpace(QColorSpace::SRgb));
        }
        const QImage photo = manyColours(); stage->canvas->setImage(photo);
        GeneratedDisplays displays(next(), wide().profile()); QVERIFY(show(displays, displays.here)); QVERIFY(tableIs(stage->canvas, true));
        QVERIFY(farthest(stage->settle(), photo) > 4);
        const QString plain = next(); displays.set(plain, GeneratedDisplays::Answer{MonitorState(state), profile}); QVERIFY(show(displays, plain));
        QTRY_COMPARE_WITH_TIMEOUT(int(WindowColours::of(stage->window.get())->look().state), found, kWait);
        QVERIFY(stage->canvas->outputColorLut().isNull());
        QCOMPARE(farthest(stage->settle(), photo), 0); // what was decoded, to the bit
    }
    // Behind a lock screen, or while the display sleeps, the system may not answer. The colours stay until it says something else.
    void noAnswerChangesNothing() {
        const MadeUpDisplay display = wide(); GeneratedDisplays displays(next(), display.profile()); QVERIFY(show(displays, displays.here)); QVERIFY(tableIs(stage->canvas, true));
        const QImage photo = filled(kView, QColor(200, 120, 70)); stage->canvas->setImage(photo); QVERIFY(farthest(stage->settle(), display.of(photo)) <= kWithin);
        const auto look = [this] { return WindowColours::of(stage->window.get())->look(); };
        const auto key = stage->canvas->outputColorLut().cacheKey(); const QString silent = displays.here;
        // Only one question is out at a time, so once the next one is asked, the answer to this one has been taken in.
        const auto answered = [&] {
            const int asked = displays.asked(); MonitorColours::all().refresh();
            if (!QTest::qWaitFor([&] { return displays.asked() > asked; }, kWait)) return false;
            MonitorColours::all().refresh();
            return QTest::qWaitFor([&] { return displays.asked() > asked + 1; }, kWait);
        };
        displays.change(silent, {MonitorState::Unsaid, {}}); QVERIFY(answered());
        QCOMPARE(int(look().state), int(MonitorState::Matched)); QCOMPARE(stage->canvas->outputColorLut().cacheKey(), key);
        QVERIFY(farthest(stage->settle(), display.of(photo)) <= kWithin);
        // Something else, and nothing again: that stays as well.
        displays.set(silent, GeneratedDisplays::Answer{MonitorState::BySystem, {}}); QTRY_COMPARE_WITH_TIMEOUT(int(look().state), int(MonitorState::BySystem), kWait);
        QVERIFY(stage->canvas->outputColorLut().isNull());
        displays.change(silent, {MonitorState::Unsaid, {}}); QVERIFY(answered()); QCOMPARE(int(look().state), int(MonitorState::BySystem));
        // The display goes. What it said goes with it.
        const QString another = next(); displays.set(another, display.profile()); QVERIFY(show(displays, another)); QCOMPARE(int(look().state), int(MonitorState::Matched));
        QVERIFY(show(displays, silent)); QCOMPARE(int(look().state), int(MonitorState::Unsaid)); QVERIFY(stage->canvas->outputColorLut().isNull());
    }
    // A remote desktop session begins and ends while the photo is open. The display keeps its name, and the system says nothing meanwhile.
    void aRemoteSessionShowsSrgb() {
        const MadeUpDisplay display = wide(); GeneratedDisplays displays(next(), display.profile());
        const auto remote = std::make_shared<std::atomic<bool>>(false);
        MonitorColours::ask = [remote, system = MonitorColours::ask](const QString& name) { return glancelot::render::answerIn(*remote, [&] { return system(name); }); };
        QVERIFY(show(displays, displays.here)); QVERIFY(tableIs(stage->canvas, true));
        const QImage photo = filled(kView, QColor(200, 120, 70)); stage->canvas->setImage(photo);
        QVERIFY(farthest(display.of(photo), photo) > 4); QVERIFY(farthest(stage->settle(), display.of(photo)) <= kWithin);
        const auto look = [this] { return WindowColours::of(stage->window.get())->look(); };
        const auto key = stage->canvas->outputColorLut().cacheKey();
        displays.change(displays.here, {MonitorState::Unsaid, {}}); *remote = true; MonitorColours::all().refresh();
        QTRY_COMPARE_WITH_TIMEOUT(int(look().state), int(MonitorState::Remote), kWait);
        QCOMPARE(look().sentence(), QString("The system doesn't tell Glancelot this monitor's colour profile, so photos are shown in sRGB."));
        QVERIFY(stage->canvas->outputColorLut().isNull()); QCOMPARE(farthest(stage->settle(), photo), 0);
        *remote = false; displays.set(displays.here, display.profile()); // back at the monitor: the same colours as before
        QTRY_COMPARE_WITH_TIMEOUT(int(look().state), int(MonitorState::Matched), kWait);
        QCOMPARE(stage->canvas->outputColorLut().cacheKey(), key); QVERIFY(farthest(stage->settle(), display.of(photo)) <= kWithin);
    }
    void aLostCardKeepsTheColours() {
        const MadeUpDisplay display = plainGamma(); GeneratedDisplays displays(next(), display.profile()); QVERIFY(show(displays, displays.here)); QVERIFY(tableIs(stage->canvas, true));
        const QImage photo = filled(kView, QColor(200, 120, 70)); stage->canvas->setImage(photo);
        QVERIFY(farthest(stage->settle(), display.of(photo)) <= kWithin);
        const int asked = displays.asked(); QVERIFY(stage->loseDevice());
        QVERIFY(farthest(stage->settle(), display.of(photo)) <= kWithin); QCOMPARE(displays.asked(), asked); // from the table that is kept
        // Another profile while there is no frame: the next one has it.
        const MadeUpDisplay other = wide(); const auto before = stage->canvas->outputColorLut().cacheKey(); displays.set(displays.here, other.profile());
        QTRY_VERIFY_WITH_TIMEOUT(stage->canvas->outputColorLut().cacheKey() != before, kWait);
        QVERIFY(stage->loseDevice()); QVERIFY(farthest(stage->settle(), other.of(photo)) <= kWithin);
    }
    void aTableOfItsOwnStays() {
        ImageCanvas own(stage->window->contentItem()); own.setSize(QSizeF(10, 10));
        QImage table = filled(output_color::atlasSize, Qt::green); own.setOutputColorLut(table);
        GeneratedDisplays displays(next(), wide().profile()); QVERIFY(show(displays, displays.here)); QVERIFY(tableIs(stage->canvas, true));
        QCOMPARE(own.outputColorLut().cacheKey(), table.cacheKey());
    }
    // A profile that comes back gets the table it had, so nothing is uploaded anew. Only so many are kept.
    void onlySoManyTablesAreKept() {
        GeneratedDisplays displays(next(), wide().profile()); QVERIFY(show(displays, displays.here)); QVERIFY(tableIs(stage->canvas, true));
        const auto key = [this] { return stage->canvas->outputColorLut().cacheKey(); };
        const auto change = [&](const QByteArray& profile) { const auto before = key(); displays.set(displays.here, profile); return QTest::qWaitFor([&] { return key() != before; }, kWait); };
        const auto first = key();
        QVERIFY(change(adobe().profile())); QVERIFY(change(wide().profile())); QCOMPARE(key(), first);
        for (int i = 0; i < MonitorColours::kTables; ++i) QVERIFY(change(QColorSpace(QColorSpace::Primaries::DciP3D65, 1.5f + 0.1f * float(i)).iccProfile()));
        QVERIFY(change(wide().profile())); QVERIFY(key() != first);
    }
    // The table's size stays within its limits, whatever the profile says.
    void onlyRgbDisplaysGetATable() {
        for (const auto& space : {wide().space, plainGamma().space, adobe().space, QColorSpace(QColorSpace::ProPhotoRgb), QColorSpace(QColorSpace::Primaries::SRgb, 0.25f), QColorSpace(QColorSpace::Primaries::SRgb, 8.f)}) {
            const auto table = output_color::makeAtlas(space);
            QVERIFY2(table && table->size() == output_color::atlasSize && table->format() == QImage::Format_RGBA8888 && table->sizeInBytes() == output_color::atlasBytes, qPrintable(space.description()));
        }
        for (const auto& space : {QColorSpace(), QColorSpace(QColorSpace::Bt2100Pq), QColorSpace(QColorSpace::Bt2100Hlg), QColorSpace(QColorSpace::Primaries::SRgb, 0.1f), QColorSpace(QColorSpace::Primaries::SRgb, 100.f),
                 QColorSpace(QPointF(0.3127, 0.3290), QColorSpace::TransferFunction::SRgb)}) QVERIFY2(!output_color::makeAtlas(space), qPrintable(space.description()));
        const QByteArray good = wide().profile(); QVERIFY(output_color::monitorProfile(good));
        QByteArray scanner = good; scanner.replace(12, 4, "scnr"); QVERIFY(!output_color::monitorProfile(scanner));
        QByteArray ink = good; ink.replace(16, 4, "CMYK"); QVERIFY(!output_color::monitorProfile(ink));
        QVERIFY(!output_color::monitorProfile({})); QVERIFY(!output_color::monitorProfile(good.first(127)));
        QVERIFY(!output_color::monitorProfile(good + QByteArray(output_color::maximumProfileBytes, '\0')));
        QCOMPARE(int(output_color::nodeValue(0)), 0); QCOMPARE(int(output_color::nodeValue(output_color::cubeSize - 1)), 65535);
    }
};

// The app's own windows, with the real decoder.
class OutputColourAppTests : public QObject {
    Q_OBJECT
    bool shows(QQuickWindow& window, ImageCanvas& canvas, const QImage& expected) { return QTest::qWaitFor([&] { return farthest(middle(window, canvas), expected) <= kWithin; }, kWait); }
private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"}) QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        glancelot::registerPresentationWindowFactory(); // as app/main.cpp does. Without it a presentation opens without a window
    }
    // One window for all of it: the main canvas, a profile that changes, the reference window, the panes of a comparison and the presentation.
    void everyWindowWithAPhoto() {
        NEED_A_DESKTOP;
        const MadeUpDisplay first = adobe(), second = wide();
        GeneratedDisplays displays("the app's", first.profile());
        QTemporaryDir config; QVERIFY(config.isValid()); qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        Decodes decodes; const Media media(3, QSize(1200, 800));
        const QColor tagged(180, 120, 70); QImage patch(1200, 800, QImage::Format_RGB32); patch.fill(tagged); patch.setColorSpace(QColorSpace::DisplayP3); QVERIFY(patch.save(media.path(0)));
        Harness h; QVERIFY(h.window); h.layout.setSlot(1); h.window->resize(1000, 700); QVERIFY(openFolder(h, media)); focusCanvas(h);
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageFinal() && h.canvas()->admittedTextureBytes() > 0, kWait);
        const QImage decoded = filled(QSize(120, 80), h.viewer.image().pixelColor(5, 5)); // in sRGB, as every decoded photo
        QVERIFY(decoded.pixelColor(5, 5).red() > tagged.red());
        // Each looks different from the others, or a wait for one ends at once with another still shown.
        QVERIFY(farthest(first.of(decoded), second.of(decoded)) > 2 * kWithin); QVERIFY(farthest(first.of(decoded), decoded) > 2 * kWithin); QVERIFY(farthest(second.of(decoded), decoded) > 2 * kWithin);
        QVERIFY(shows(*h.window, *h.canvas(), first.of(decoded)));

        // Another profile while the photo is shown: one switch, no decode, no upload of the photo.
        const int decoded0 = decodes.of(media.path(0)); QVERIFY(decoded0 > 0);
        QList<qint64> tables; WindowColours::of(h.window)->listen(h.window, [&] { const auto now = WindowColours::of(h.window)->table().cacheKey(); if (tables.isEmpty() || tables.last() != now) tables << now; });
        { const Since since; displays.set(displays.here, second.profile());
          QVERIFY(shows(*h.window, *h.canvas(), second.of(decoded))); QCOMPARE(tables.size(), 1);
          QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && h.viewer.imageFinal(), kWait); // a photo that is read again has been counted by then
          QCOMPARE(since.uploads(), 0); QCOMPARE(since.textures(), 0); QCOMPARE(decodes.of(media.path(0)), decoded0); }
        // One that can't be used: sRGB again, and nothing is written over the photo.
        { const Since since; displays.set(displays.here, QByteArray("broken"));
          QVERIFY(shows(*h.window, *h.canvas(), decoded)); QCOMPARE(tables.size(), 2); QCOMPARE(since.uploads(), 0); QCOMPARE(decodes.of(media.path(0)), decoded0); QCOMPARE(h.canvas()->rendererError(), QString()); }
        displays.set(displays.here, second.profile()); QVERIFY(shows(*h.window, *h.canvas(), second.of(decoded)));
        QCOMPARE(h.viewer.image().pixelColor(5, 5).rgb(), decoded.pixelColor(5, 5).rgb()); // what is copied and exported stays as it was decoded

        // The reference window.
        h.viewer.trigger("reference-pin");
        auto* pinned = h.window->findChild<ImageCanvas*>("referenceCanvas"); QVERIFY(pinned);
        QTRY_VERIFY_WITH_TIMEOUT(pinned->admittedTextureBytes() > 0 && pinned->window() && pinned->window()->isExposed(), kWait);
        QVERIFY(pinned->window() != h.window); QVERIFY(shows(*pinned->window(), *pinned, second.of(decoded)));

        // A presentation.
        QVERIFY(h.viewer.displayManager()->openPresentation());
        auto* output = qobject_cast<glancelot::PresentationWindow*>(h.viewer.displayManager()->presentationWindow()); QVERIFY(output);
        QTRY_VERIFY_WITH_TIMEOUT(output->isExposed() && output->primaryCanvas()->admittedTextureBytes() > 0, kWait);
        QVERIFY(shows(*output, *output->primaryCanvas(), second.of(decoded)));
        QCOMPARE(h.viewer.displayManager()->outputColorStatus(), QString("Photos use the monitor's colour profile: Display P3."));
        h.viewer.displayManager()->closePresentation();

        // The panes of a comparison.
        h.viewer.trigger("view-grid"); QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridMode") && h.fileGrid.count() == media.count, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!::named(h.window, "photoGrid")->property("placeCursor").toBool(), kWait);
        h.fileGrid.clearSelection();
        for (const int photo : {0, 1}) QMetaObject::invokeMethod(::named(h.window, "photoGrid"), "select", Q_ARG(QVariant, h.fileGrid.rowOf(media.path(photo))), Q_ARG(QVariant, photo ? QVariant(int(DirectoryEntryModel::Toggle)) : QVariant()));
        QTRY_COMPARE_WITH_TIMEOUT(h.fileGrid.selectedPaths().size(), 2, kWait);
        QMetaObject::invokeMethod(h.window, "invoke", Q_ARG(QVariant, QVariant("compare"))); QTRY_VERIFY_WITH_TIMEOUT(flag(h, "comparing"), kWait);
        const auto panes = [&] { QList<ImageCanvas*> found; for (auto* canvas : canvasesOf(h.window)) if (canvas->objectName() == "compareCanvas" && canvas->isVisible() && !canvas->photo().isNull() && canvas->admittedTextureBytes() > 0) found << canvas; return found; };
        QTRY_COMPARE_WITH_TIMEOUT(panes().size(), 2, kWait);
        int matched = 0;
        for (auto* pane : panes()) {
            QVERIFY(QTest::qWaitFor([&] { // each shows its own photo, in the monitor's colours
                const QColor is = pane->image().pixelColor(5, 5); const QImage should = second.of(filled(QSize(120, 80), is));
                return farthest(middle(*h.window, *pane), should) <= kWithin;
            }, kWait));
            matched += farthest(filled(QSize(1, 1), pane->image().pixelColor(5, 5)), filled(QSize(1, 1), decoded.pixelColor(5, 5))) <= 1;
        }
        QCOMPARE(matched, 1);
        QMetaObject::invokeMethod(h.viewer.compare(), "end");
    }
};

// Nothing is drawn here. Two generated screens, each with a display of its own.
class OutputColourDisplayTests : public QObject {
    Q_OBJECT
    MonitorSyntheticScreens screens;
private slots:
    void aWindowTakesTheColoursOfTheMonitorItStopsOn() {
        GeneratedDisplays displays("left", wide().profile()); displays.set("right", adobe().profile());
        MonitorColours::nameOf = [](const QScreen* screen) { return screen->serialNumber(); };
        const auto settles = qScopeGuard([before = WindowColours::settles] { WindowColours::settles = before; }); WindowColours::settles = 1000;
        auto* left = screens.add(QRect(5000, 0, 1000, 800), "left")->screen(); auto* right = screens.add(QRect(6000, 0, 1000, 800), "right")->screen();
        QQuickWindow window; window.setScreen(left); window.setGeometry(5100, 100, 400, 300);
        auto* canvas = new ImageCanvas(window.contentItem()); canvas->setSize(QSizeF(400, 300)); canvas->setImage(filled(kView, Qt::red));
        auto* colours = WindowColours::of(&window); QVERIFY(colours);
        QList<qint64> tables; colours->listen(&window, [&] { const auto now = colours->table().cacheKey(); if (tables.isEmpty() || tables.last() != now) tables << now; });
        window.show(); QVERIFY(tableIs(canvas, true)); QCOMPARE(window.screen(), left);
        const auto first = canvas->outputColorLut().cacheKey(); tables.clear();

        // Over the border and back again, before it stops: nothing changes, and nobody is asked.
        window.setScreen(right); QCOMPARE(window.screen(), right); window.setX(6001); window.setScreen(left); window.setX(5101);
        QCOMPARE(canvas->outputColorLut().cacheKey(), first); QVERIFY(tables.isEmpty());
        // It goes there and keeps moving: the colours wait until it stops.
        QElapsedTimer moving; moving.start(); int steps = 0; window.setScreen(right);
        const bool kept = QTest::qWaitFor([&] { window.setX(6100 + ++steps); moving.restart(); return steps >= 20 || !tables.isEmpty(); }, kWait);
        QVERIFY(kept); QVERIFY2(tables.isEmpty(), "the colours changed while the window moved");
        {
            const QMutexLocker held(&displays.answers()); // the right display's profile takes its time
            QTRY_COMPARE_WITH_TIMEOUT(int(colours->look().state), int(MonitorState::Reading), kWait);
            QVERIFY(moving.elapsed() >= 900);                             // it did wait
            QCOMPARE(canvas->outputColorLut().cacheKey(), first);         // until then the photo stays as it is
            QVERIFY(std::all_of(tables.cbegin(), tables.cend(), [&](qint64 table) { return table == first; }));
        }
        tables.clear();
        QTRY_COMPARE_WITH_TIMEOUT(int(colours->look().state), int(MonitorState::Matched), kWait);
        QVERIFY(canvas->outputColorLut().cacheKey() != first); QCOMPARE(tables.size(), 1); QCOMPARE(tables.first(), canvas->outputColorLut().cacheKey()); // once
        QCOMPARE(colours->look().profile, QColorSpace(QColorSpace::AdobeRgb).description());

        // Back: the table is known, and it is the same one.
        tables.clear(); window.setScreen(left); QTRY_COMPARE_WITH_TIMEOUT(canvas->outputColorLut().cacheKey(), first, kWait);
        QCOMPARE(tables.size(), 1);

        // A canvas that goes to a window on the other screen takes the colours there, as a panel in a window of its own does.
        QQuickWindow other; other.setScreen(right); auto* there = WindowColours::follow(&other); QTRY_COMPARE_WITH_TIMEOUT(int(there->look().state), int(MonitorState::Matched), kWait);
        canvas->setParentItem(other.contentItem()); QCOMPARE(canvas->outputColorLut().cacheKey(), there->table().cacheKey()); QVERIFY(there->table().cacheKey() != first);
        canvas->setParentItem(window.contentItem()); QCOMPARE(canvas->outputColorLut().cacheKey(), first);
        canvas->setParentItem(nullptr); QCOMPARE(canvas->outputColorLut().cacheKey(), first); // between two windows
        delete canvas;
    }
    // The system doesn't tell when somebody chooses another profile, so a window that can be seen asks now and then.
    void aNewProfileIsNoticed() {
        const auto every = qScopeGuard([before = MonitorColours::refreshEvery] { MonitorColours::refreshEvery = before; }); MonitorColours::refreshEvery = 50;
        GeneratedDisplays displays("noticed", wide().profile());
        QQuickWindow window; window.resize(300, 200); auto* colours = WindowColours::follow(&window);
        QTRY_COMPARE_WITH_TIMEOUT(int(colours->look().state), int(MonitorState::Matched), kWait);
        window.show(); QTRY_VERIFY_WITH_TIMEOUT(window.isExposed(), kWait);
        int told = 0; colours->listen(this, [&] { ++told; });
        const int asked = displays.asked();
        QTRY_VERIFY_WITH_TIMEOUT(displays.asked() > asked + 3, kWait);
        QCOMPARE(told, 0); // the same answer changes nothing
        const auto before = colours->table().cacheKey();
        displays.change("noticed", {MonitorState::Matched, adobe().profile()});                       // and nobody says so
        QTRY_VERIFY_WITH_TIMEOUT(colours->table().cacheKey() != before, kWait);
        QCOMPARE(told, 1);
        window.hide();
    }
};

int main(int argc, char** argv) {
    qputenv("QSG_RHI_DISABLE_DISK_CACHE", "1");
    const QByteArray part = qgetenv("OUTPUT_COLOUR_PART");
#ifdef OUTPUT_COLOUR_XVFB
    // OpenGL needs an X server. Only this program uses this one, which also ends with it after a crash.
    QProcess server;
    const auto stop = qScopeGuard([&] { if (server.state() != QProcess::NotRunning) { server.kill(); server.waitForFinished(10000); } });
    if (part != "displays") {
        server.setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGKILL); });
        server.start(QStringLiteral(OUTPUT_COLOUR_XVFB), {"-displayfd", "1", "-screen", "0", "1280x900x24", "-nolisten", "tcp", "-noreset"});
        QByteArray display;
        while (!display.contains('\n') && server.waitForReadyRead(30000)) display += server.readAllStandardOutput();
        if (display.trimmed().isEmpty()) { qCritical("Xvfb did not start: %s", server.readAllStandardError().constData()); return 1; }
        qputenv("DISPLAY", ":" + display.trimmed()); qputenv("QT_QPA_PLATFORM", "xcb"); qputenv("LIBGL_ALWAYS_SOFTWARE", "1");
    }
#endif
    if (part == "displays") { qputenv("QT_QPA_PLATFORM", "offscreen"); QQuickWindow::setGraphicsApi(QSGRendererInterface::Software); }
    else {
        QQuickWindow::setSceneGraphBackend("rhi"); // without a graphics card Qt would choose its software renderer, which has no canvas
#ifdef Q_OS_WIN
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
#endif
    }
    const QTemporaryDir config;
    if (!config.isValid()) return 1;
    qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
    QGuiApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    if (part == "app") { OutputColourAppTests tests; return QTest::qExec(&tests, argc, argv); }
    if (part == "displays") { OutputColourDisplayTests tests; return QTest::qExec(&tests, argc, argv); }
    OutputColourTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "output_colour_tests.moc"
