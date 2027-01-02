// VIEW-05-07: how a photo looks when the canvas shows it smaller or larger than it is, and the switch between smooth and exact
// pixels. Run with QT_QUICK_BACKEND=software the program tests the window (ViewQualityUi), otherwise the drawn pixels.
// Limits and the numbers they come from: docs/handoff/VIEW-05-07-HANDOFF.md.
#include <QtTest>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <QQuickWindow>
#include <QQuickItem>
#include <QElapsedTimer>
#include <QProcess>
#include <QScopeGuard>
#include <rhi/qrhi.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>
#include "fs_monitor.hpp"
#include "ui_test_support.hpp"
#include "../src/app/settings_policy.hpp"
#include "glancelot/command_registry.hpp"
#ifdef Q_OS_LINUX
#include <csignal>
#include <sys/prctl.h>
#endif

using glancelot::DecodeTier;
using glancelot::PhotoImage;

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kFull = 127.5 * 0.70710678;      // the RMS of a full-range cosine around its mean

class Stage {
public:
    QQuickRenderControl control;
    std::unique_ptr<QQuickWindow> window;
    ImageCanvas* canvas{};
    QRhi* rhi{};
    bool ready{};
    explicit Stage(QSize pixels, qreal scale = 1) : size(pixels) {
        window = std::make_unique<QQuickWindow>(&control);
        window->setGeometry(0, 0, int(std::lround(pixels.width() / scale)), int(std::lround(pixels.height() / scale)));
        window->contentItem()->setSize(window->size());
        if (!control.initialize()) return;
        rhi = window->rhi();
        texture.reset(rhi->newTexture(QRhiTexture::RGBA8, size, 1, QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
        if (!texture->create()) return;
        depth.reset(rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, size, 1));
        if (!depth->create()) return;
        QRhiTextureRenderTargetDescription description{QRhiColorAttachment(texture.get())};
        description.setDepthStencilBuffer(depth.get());
        target.reset(rhi->newTextureRenderTarget(description));
        pass.reset(target->newCompatibleRenderPassDescriptor()); target->setRenderPassDescriptor(pass.get());
        if (!target->create()) return;
        auto quick = QQuickRenderTarget::fromRhiRenderTarget(target.get()); quick.setDevicePixelRatio(scale);
        window->setRenderTarget(quick);
        canvas = new ImageCanvas(window->contentItem());
        canvas->setSize(QSizeF(pixels.width() / scale, pixels.height() / scale));
        ready = true;
    }
    ~Stage() { delete canvas; window.reset(); }
    QImage draw() {
        QCoreApplication::processEvents();
        QRhiReadbackResult result;
        control.polishItems(); control.beginFrame(); control.sync(); control.render();
        auto* batch = rhi->nextResourceUpdateBatch();
        batch->readBackTexture(QRhiReadbackDescription(texture.get()), &result);
        control.commandBuffer()->resourceUpdate(batch);
        control.endFrame();
        if (rhi->isRecordingFrame() || result.data.isEmpty()) rhi->finish();
        QImage frame = QImage(reinterpret_cast<const uchar*>(result.data.constData()), result.pixelSize.width(), result.pixelSize.height(), QImage::Format_RGBA8888).copy();
        return rhi->isYUpInFramebuffer() ? frame.mirrored() : frame;
    }
private:
    QSize size;
    std::unique_ptr<QRhiTexture> texture;
    std::unique_ptr<QRhiRenderBuffer> depth;
    std::unique_ptr<QRhiTextureRenderTarget> target;
    std::unique_ptr<QRhiRenderPassDescriptor> pass;
};

// A ring pattern that gets finer outwards: half a cycle per pixel, the finest there is, at the left and right edge.
struct Zone {
    QSize size;
    double frequency(double x, double y) const { return std::hypot(x - size.width() / 2.0, y - size.height() / 2.0) / size.width(); }
    QImage pixels() const {
        QImage image(size, QImage::Format_RGBA8888);
        for (int y = 0; y < size.height(); ++y) {
            auto* line = image.scanLine(y);
            const double dy = y + 0.5 - size.height() / 2.0;
            for (int x = 0; x < size.width(); ++x) {
                const double dx = x + 0.5 - size.width() / 2.0;
                const auto value = uchar(std::lround(127.5 + 127.5 * std::cos(kPi * (dx * dx + dy * dy) / size.width())));
                line[x * 4] = line[x * 4 + 1] = line[x * 4 + 2] = value; line[x * 4 + 3] = 255;
            }
        }
        return image;
    }
};

// One plane of values, and where the centre of each of its pixels lies in the photo.
struct Plane {
    int width{}, height{};
    std::vector<float> values;
    double firstX{}, firstY{}, step{};
    float at(int x, int y) const { return values[size_t(y) * size_t(width) + size_t(x)]; }
};
Plane plane(const QImage& frame, const ImageCanvas& canvas) {
    Plane result{frame.width(), frame.height(), {}, 0, 0, 0};
    const qreal scale = canvas.window()->effectiveDevicePixelRatio();
    const auto first = canvas.imagePointAt(0.5 / scale, 0.5 / scale), next = canvas.imagePointAt(1.5 / scale, 0.5 / scale);
    result.firstX = first.x(); result.firstY = first.y(); result.step = next.x() - first.x();
    result.values.resize(size_t(frame.width()) * size_t(frame.height()));
    for (int y = 0; y < frame.height(); ++y) for (int x = 0; x < frame.width(); ++x)
        result.values[size_t(y) * size_t(frame.width()) + size_t(x)] = frame.constScanLine(y)[x * 4];
    return result;
}

// What a slow and exact program would draw at the places of `like`: the mean of the area under each physical pixel.
Plane exact(const QImage& photo, const Plane& like) {
    struct Taps { int first{}; std::vector<float> weights; };
    const double ratio = like.step;
    const auto taps = [&](double centre, int edge) {
        Taps result; result.first = std::max(0, int(std::floor(centre - ratio / 2)));
        const int last = std::min(edge - 1, int(std::floor(centre + ratio / 2)));
        double sum = 0;
        for (int i = result.first; i <= last; ++i) {
            const double weight = std::max(0.0, std::min(i + 1.0, centre + ratio / 2) - std::max(double(i), centre - ratio / 2));
            result.weights.push_back(float(weight)); sum += weight;
        }
        for (float& weight : result.weights) weight = float(weight / (sum == 0 ? 1 : sum));
        return result;
    };
    Plane across{like.width, photo.height(), {}, 0, 0, 0};
    across.values.assign(size_t(like.width) * size_t(photo.height()), 0);
    std::vector<Taps> columns;
    for (int x = 0; x < like.width; ++x) columns.push_back(taps(like.firstX + x * ratio, photo.width()));
    for (int y = 0; y < photo.height(); ++y) {
        const auto* line = photo.constScanLine(y);
        for (int x = 0; x < like.width; ++x) {
            const auto& column = columns[size_t(x)]; float sum = 0;
            for (size_t i = 0; i < column.weights.size(); ++i) sum += column.weights[i] * line[(size_t(column.first) + i) * 4];
            across.values[size_t(y) * size_t(like.width) + size_t(x)] = sum;
        }
    }
    Plane result = like;
    for (int y = 0; y < like.height; ++y) {
        const auto row = taps(like.firstY + y * ratio, photo.height());
        for (int x = 0; x < like.width; ++x) {
            float sum = 0;
            for (size_t i = 0; i < row.weights.size(); ++i) sum += row.weights[i] * across.at(x, row.first + int(i));
            result.values[size_t(y) * size_t(like.width) + size_t(x)] = std::clamp(sum, 0.f, 255.f);
        }
    }
    return result;
}

// All in per cent of the pattern's own strength. alias: what is left where the pattern is too fine for the view and should be
// even grey. kept, fine: how strong the pattern is where the view can show it, coarse and close to the finest. apart: from `reference`.
struct Report { double alias{}, kept{}, fine{}, apart{}; int places{}; };
Report measure(const Plane& drawn, const Zone& zone, const Plane* reference) {
    double sums[3]{}, difference = 0; qint64 counts[3]{}, all = 0;
    for (int y = 0; y < drawn.height; ++y) for (int x = 0; x < drawn.width; ++x) {
        const double px = drawn.firstX + x * drawn.step, py = drawn.firstY + y * drawn.step;
        if (px < 2 * drawn.step || py < 2 * drawn.step || px > zone.size.width() - 2 * drawn.step || py > zone.size.height() - 2 * drawn.step) continue;
        const double seen = zone.frequency(px, py) * drawn.step;  // cycles per physical pixel
        const double off = drawn.at(x, y) - 127.5;
        const int group = seen >= 0.75 ? 0 : seen >= 0.1 && seen < 0.3 ? 1 : seen >= 0.35 && seen < 0.45 ? 2 : -1;
        if (group >= 0) { sums[group] += off * off; ++counts[group]; }
        if (reference) { const double d = drawn.at(x, y) - reference->at(x, y); difference += d * d; ++all; }
    }
    const auto share = [](double sum, qint64 count) { return count ? 100 * std::sqrt(sum / double(count)) / kFull : -1.0; };
    return {share(sums[0], counts[0]), share(sums[1], counts[1]), share(sums[2], counts[2]), share(difference, all), int(counts[0])};
}
// How much the too fine part changes when the view moves by a quarter of a pixel.
double shimmer(const Plane& one, const Plane& two, const Zone& zone) {
    double sum = 0; qint64 count = 0;
    for (int y = 2; y + 2 < one.height; ++y) for (int x = 2; x + 2 < one.width; ++x) {
        const double px = one.firstX + x * one.step, py = one.firstY + y * one.step;
        if (px < 2 * one.step || py < 2 * one.step || px > zone.size.width() - 2 * one.step || py > zone.size.height() - 2 * one.step) continue;
        if (zone.frequency(px, py) * one.step < 0.75) continue;
        const double d = one.at(x, y) - two.at(x, y); sum += d * d; ++count;
    }
    return count ? 100 * std::sqrt(sum / double(count)) / kFull : -1;
}
constexpr int kWait = 20000;
// In per cent of the pattern's strength, from the experiment in the handoff.
constexpr double kAlias = 2, kShimmer = 22, kLost = 2, kApart = 1.5;
constexpr double kLostBetween = 5, kApartBetween = 10; // read from something smaller than the photo: a decode or a smaller level
QImage solid(QSize size, QColor color) { QImage image(size, QImage::Format_RGBA8888); image.fill(color); return image; }
// Every pixel has a colour of its own, so a pixel that is shown in the wrong place can't go unseen.
QImage pixelArt() {
    QImage image(16, 12, QImage::Format_RGBA8888);
    for (int y = 0; y < image.height(); ++y) for (int x = 0; x < image.width(); ++x)
        image.setPixelColor(x, y, QColor(x * 16, y * 20, (x * 7 + y * 5) % 16 * 16));
    return image;
}
int farthest(const QImage& one, const QImage& two) { // the largest difference of one channel anywhere
    if (one.size() != two.size()) return 256;
    int most = 0;
    for (int y = 0; y < one.height(); ++y) for (int i = 0; i < one.width() * 4; ++i) most = std::max(most, std::abs(one.constScanLine(y)[i] - two.constScanLine(y)[i]));
    return most;
}
int colours(const QImage& image) {
    QSet<QRgb> found;
    for (int y = 0; y < image.height(); ++y) for (int x = 0; x < image.width(); ++x) found.insert(image.pixel(x, y));
    return int(found.size());
}
// Counts the decoder processes that were started for the photo on screen.
struct Decodes {
    fs_watch::ControllerTestHooks hooks;
    const fs_watch::ControllerTestHooks* before{fs_watch::controllerTestHooks};
    int count{};
    Decodes() {
        hooks.workerStarted = [this](QProcess*, const QString& purpose, const QString&) { if (purpose == "decode") ++count; };
        fs_watch::controllerTestHooks = &hooks;
    }
    ~Decodes() { fs_watch::controllerTestHooks = before; }
};
void setUpUi() {
    QQuickStyle::setStyle("Basic");
    for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
        QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
    qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
    qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
}
}

// What is drawn, read back from the graphics card (or from the processor that stands in for it).
class ViewQualityTests : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        Stage stage({64, 64});
        QVERIFY2(stage.ready, "No graphics device for drawing off screen.");
        qInfo("backend %s, device \"%s\"", stage.rhi->backendName(), stage.rhi->driverInfo().deviceName.constData());
        setUpUi();
    }
    void photoShownSmallerIsClean_data() {
        QTest::addColumn<double>("ratio"); QTest::addColumn<int>("decoded"); // decoded: the long edge of a smaller decode, 0 for the whole photo
        for (const double ratio : {1.3, 1.95, 2.05, 2.5, 3.9, 4.1, 7.0}) QTest::addRow("whole photo at 1/%g", ratio) << ratio << 0;
        for (const double ratio : {7.5, 10.0, 16.0}) QTest::addRow("whole photo at 1/%g, from a smaller level", ratio) << ratio << 0;
        for (const auto& [ratio, edge] : {std::pair{4.0, 2048}, std::pair{6.0, 4096}}) QTest::addRow("at 1/%g, decoded to %d", ratio, edge) << ratio << edge;
    }
    void photoShownSmallerIsClean() {
        QFETCH(double, ratio); QFETCH(int, decoded);
        const bool levels = !decoded && ratio > 7;                  // more than the filter reads at once
        const QSize view = levels ? QSize(400, 300) : QSize(800, 600);
        const Zone zone{{int(view.width() * ratio) | 1, int(view.height() * ratio) | 1}};
        const auto pixels = zone.pixels();
        Stage stage(view); QVERIFY(stage.ready);
        if (decoded) {
            const auto fit = pixels.scaled(decoded, decoded, Qt::KeepAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGBA8888);
            stage.canvas->setPhoto(PhotoImage{fit, zone.size, 7, 1, DecodeTier::Fit});
        } else stage.canvas->setImage(pixels);
        stage.canvas->zoomTo(1 / ratio);
        auto frame = stage.draw();
        QCOMPARE(stage.canvas->admittedTextureBytes(), stage.canvas->photo().sizeInBytes()); // the first picture waits for nothing else
        if (levels) frame = stage.draw();                           // the canvas asked for this one itself
        QCOMPARE(stage.canvas->admittedTextureBytes() > stage.canvas->photo().sizeInBytes(), levels);
        const auto drawn = plane(frame, *stage.canvas);
        QCOMPARE(stage.canvas->rendererError(), QString());
        const auto reference = exact(pixels, drawn);
        stage.canvas->panBy(.25, 0);
        const auto moved = plane(stage.draw(), *stage.canvas);
        const auto r = measure(drawn, zone, &reference), best = measure(reference, zone, nullptr);
        const double restless = shimmer(drawn, moved, zone);
        const auto numbers = QString("alias %1 (exact filter %2), kept %3 (%4), apart %5, shimmer %6").arg(r.alias).arg(best.alias).arg(r.kept).arg(best.kept).arg(r.apart).arg(restless);
        qInfo("%s", qPrintable(numbers));
        if (ratio > 1.5) { QVERIFY(r.places > 1000); QVERIFY2(r.alias < best.alias + kAlias, qPrintable(numbers)); QVERIFY2(restless < kShimmer, qPrintable(numbers)); }
        QVERIFY2(r.kept > best.kept - (decoded || levels ? kLostBetween : kLost), qPrintable(numbers));
        QVERIFY2(r.apart < (decoded || levels ? kApartBetween : kApart), qPrintable(numbers));
    }
    // White on white: whatever is darker is a fringe. Clear pixels are black, as most programs write them.
    void clearEdgesHaveNoDarkFringe() {
        for (const double ratio : {0.3, 1.5, 3.0, 9.0}) {
            auto photo = solid({qMax(200, int(400 * ratio)), qMax(150, int(300 * ratio))}, Qt::transparent);
            for (int y = 0; y < photo.height(); ++y) for (int x = 0; x < photo.width(); ++x)
                if (std::hypot(x - photo.width() / 2., y - photo.height() / 2.) < photo.height() * .4) photo.setPixelColor(x, y, Qt::white);
            Stage stage({400, 300}); QVERIFY(stage.ready);
            stage.canvas->setBackground(Qt::white); stage.canvas->setImage(photo); stage.canvas->zoomTo(1 / ratio);
            stage.draw(); stage.canvas->update();
            const int most = farthest(stage.draw(), solid({400, 300}, Qt::white));
            QVERIFY2(most <= 1, qPrintable(QString("at 1/%1 a pixel is %2 darker").arg(ratio).arg(most)));
            stage.canvas->setBackground(Qt::black);
            QVERIFY(farthest(stage.draw(), solid({400, 300}, Qt::black)) > 200); // the disc is there
        }
    }
    // The smaller levels must not be turned or moved, whichever way the graphics card counts its rows.
    void cornersStayWhereTheyAre() {
        for (const double ratio : {1.0, 2.5, 9.0}) for (const int turn : {0, 90}) {
            auto photo = solid({int(300 * ratio), int(300 * ratio)}, Qt::black);
            for (int y = 0; y < photo.height(); ++y) for (int x = 0; x < photo.width() / 2; ++x) photo.setPixelColor(x, y, y < photo.height() / 2 ? Qt::red : Qt::blue);
            Stage stage({300, 300}); QVERIFY(stage.ready);
            stage.canvas->setImage(photo); if (turn) stage.canvas->rotateClockwise();
            stage.draw(); stage.canvas->update();
            const auto frame = stage.draw(); // from the smaller levels, where there are any
            const QColor red = frame.pixelColor(turn ? 225 : 75, 75), blue = frame.pixelColor(75, turn ? 75 : 225);
            QVERIFY2(red == QColor(Qt::red) && blue == QColor(Qt::blue), qPrintable(QString("at 1/%1, turned %2: %3 %4").arg(ratio).arg(turn).arg(red.name(), blue.name())));
        }
    }
    void exactPixelsAreExact() {
        const auto art = pixelArt();
        for (const double zoom : {2.0, 3.0, 8.0}) for (const int turn : {0, 90}) {
            Stage stage({200, 150}); QVERIFY(stage.ready);
            stage.canvas->setBackground(Qt::black); stage.canvas->setNearest(true); stage.canvas->setImage(art);
            if (turn) stage.canvas->rotateClockwise();
            stage.canvas->zoomTo(zoom);
            const auto shown = turn ? art.transformed(QTransform().rotate(90)) : art;
            const auto big = shown.scaled(shown.size() * int(zoom), Qt::IgnoreAspectRatio, Qt::FastTransformation);
            const auto frame = stage.draw();
            const QPoint corner((200 - big.width()) / 2, (150 - big.height()) / 2);
            QCOMPARE(farthest(frame.copy(QRect(corner, big.size())), big.convertToFormat(QImage::Format_RGBA8888)), 0);
        }
    }
    void theSwitchDrawsWhatIsThere() {
        Stage stage({400, 300}); QVERIFY(stage.ready);
        const auto art = pixelArt();
        stage.canvas->setImage(art); stage.canvas->zoomTo(16);
        const auto smooth = stage.draw(); const auto key = stage.canvas->photo().cacheKey(); const auto held = stage.canvas->admittedTextureBytes();
        stage.canvas->setNearest(true); const auto exactly = stage.draw();
        QVERIFY(farthest(smooth, exactly) > 20);
        QCOMPARE(stage.canvas->photo().cacheKey(), key); QCOMPARE(stage.canvas->admittedTextureBytes(), held);
        stage.canvas->setNearest(false); QCOMPARE(farthest(stage.draw(), smooth), 0);
        // At its own size the photo is the same either way, and smaller it stays clean.
        for (const double zoom : {1.0, 0.5}) {
            stage.canvas->setNearest(false); stage.canvas->zoomTo(zoom); const auto one = stage.draw();
            stage.canvas->setNearest(true); QCOMPARE(farthest(stage.draw(), one), 0);
        }
        // The pixels of a smaller decode are not the photo's, so they are not shown as if they were.
        const auto half = Zone{{200, 150}}.pixels();
        stage.canvas->setNearest(false); stage.canvas->setPhoto(PhotoImage{half, {400, 300}, 7, 1, DecodeTier::Fit}); stage.canvas->zoomTo(2);
        const auto one = stage.draw(); stage.canvas->setNearest(true); QCOMPARE(farthest(stage.draw(), one), 0);
    }
    // Too little room for the smaller levels: the photo is there all the same, and no message.
    void photoWithoutRoomForSmallerLevels() {
        const Zone zone{{4001, 3001}}; const auto pixels = zone.pixels();
        for (const bool room : {true, false}) {
            Stage stage({400, 300}); QVERIFY(stage.ready);
            stage.canvas->setTextureBudget(pixels.sizeInBytes() + (room ? pixels.sizeInBytes() * 2 / 5 : 0));
            stage.canvas->setImage(pixels); stage.canvas->zoomTo(.1);
            QImage frame;
            for (int i = 0; i < 3; ++i) { stage.canvas->update(); frame = stage.draw(); }
            QCOMPARE(stage.canvas->rendererError(), QString());
            const auto held = stage.canvas->admittedTextureBytes();
            if (room) { QVERIFY(held > pixels.sizeInBytes() * 5 / 4); QVERIFY(held < pixels.sizeInBytes() * 7 / 5); }
            else QCOMPARE(held, qint64(pixels.sizeInBytes()));
            const auto drawn = plane(frame, *stage.canvas);
            const auto r = measure(drawn, zone, nullptr);
            QVERIFY2(r.kept > 80 && r.alias < 30, qPrintable(QString("room %1: kept %2, alias %3").arg(room).arg(r.kept).arg(r.alias)));
        }
    }
    // The same through the shipped window and the real decoder.
    void theCommandChangesTheWindowWithoutDecoding() {
        QTemporaryDir config; qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        const auto back = qScopeGuard([] { qunsetenv("GLANCELOT_CONFIG_DIR"); });
        Decodes decodes; QTemporaryDir media; QVERIFY(pixelArt().save(media.filePath("art.png")));
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780);
        h.viewer.open(media.filePath("art.png"));
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && h.viewer.imageFinal(), kWait);
        h.canvas()->zoomTo(16);
        const auto picture = [&] { // the middle of the photo, away from everything that lies over it
            const auto frame = h.window->grabWindow().convertToFormat(QImage::Format_RGBA8888);
            const auto at = sceneCenter(h.canvas()); return frame.copy(at.x() - 60, at.y() - 40, 120, 80);
        };
        QImage smooth;
        QTRY_VERIFY_WITH_TIMEOUT((smooth = picture(), colours(smooth) > 100), kWait);
        const int before = decodes.count; QVERIFY(before > 0);
        QVERIFY(QMetaObject::invokeMethod(h.window, "invoke", Q_ARG(QVariant, QVariant("exact-pixels"))));
        QTRY_VERIFY_WITH_TIMEOUT(colours(picture()) <= 9 * 6, kWait); // at 16 times its size that part shows 8 by 5 pixels and a rest
        QVERIFY(QMetaObject::invokeMethod(h.window, "invoke", Q_ARG(QVariant, QVariant("exact-pixels"))));
        QTRY_COMPARE_WITH_TIMEOUT(farthest(picture(), smooth), 0, kWait);
        QCOMPARE(decodes.count, before);
    }
};

// The switch itself: key, Settings, file. Nothing is drawn here.
class ViewQualityUi : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config;
    QJsonObject saved() const { QFile file(config->filePath("settings.json")); return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject(); }
private slots:
    void initTestCase() { setUpUi(); }
    void init() { config = std::make_unique<QTemporaryDir>(); QVERIFY(config->isValid()); qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8()); }
    void cleanup() { qunsetenv("GLANCELOT_CONFIG_DIR"); config.reset(); }
    void keySwitchesAndTheChoiceStays() {
        Media media(2);
        {
            Decodes decodes; Harness h; QVERIFY(h.window); h.window->resize(1180, 780);
            QVERIFY(openFolder(h, media)); QVERIFY(activate(h)); focusCanvas(h);
            QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageFinal(), kWait);
            QVERIFY(!h.canvas()->nearest());
            QCOMPARE(h.viewer.bindingFor("exact-pixels"), QString("E"));
            WAIT_FIRST_KEY(h, "E");
            const auto file = h.viewer.filePath(); const auto image = h.viewer.image().cacheKey(); const int started = decodes.count;
            QTest::keyClick(h.window, Qt::Key_E);
            QTRY_VERIFY_WITH_TIMEOUT(h.canvas()->nearest(), kWait);
            QTRY_COMPARE_WITH_TIMEOUT(saved().value("nearest"), QJsonValue(true), kWait);
            QCOMPARE(h.viewer.filePath(), file); QCOMPARE(h.viewer.image().cacheKey(), image); QCOMPARE(decodes.count, started);
            auto* flow = h.object("deleteFlow"); QVERIFY(flow);
            QCOMPARE(flow->property("noticeText").toString(), QString("Enlarged photos show exact pixels."));
        }
        {
            Harness h; QVERIFY(h.window); h.window->resize(1180, 780); // the next start
            QVERIFY(h.viewer.exactPixels()); QVERIFY(h.canvas()->nearest());
            QVERIFY(openFolder(h, media)); QVERIFY(activate(h)); focusCanvas(h);
            QVERIFY(h.viewer.setBinding("exact-pixels", "Ctrl+Alt+E"));
            WAIT_FIRST_KEY(h, "Ctrl+Alt+E");
            QTest::keyClick(h.window, Qt::Key_E, Qt::ControlModifier | Qt::AltModifier);
            QTRY_VERIFY_WITH_TIMEOUT(!h.canvas()->nearest(), kWait);
            QTRY_COMPARE_WITH_TIMEOUT(saved().value("nearest"), QJsonValue(false), kWait);
        }
    }
    void settingsShowsTheSameChoice() {
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        auto* dialog = h.object("settingsDialog"); QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog, "openSection", Q_ARG(QVariant, QVariant("viewing")), Q_ARG(QVariant, QVariant(false))));
        QTRY_VERIFY_WITH_TIMEOUT(dialog->property("opened").toBool(), kWait);
        QQuickItem* row = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((row = named(h.window, "exactPixels")) && row->isVisible(), kWait);
        auto* sections = named(h.window, "settingsNav"); QVERIFY(sections); // the dialog gives them the focus a moment after it opened
        QTRY_VERIFY_WITH_TIMEOUT(h.window->activeFocusItem() && sections->isAncestorOf(h.window->activeFocusItem()), kWait);
        QVERIFY(!row->property("checked").toBool());
        row->forceActiveFocus(Qt::TabFocusReason); QTest::keyClick(h.window, Qt::Key_Space);
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.exactPixels() && h.canvas()->nearest(), kWait);
        h.viewer.setExactPixels(false); QVERIFY(!row->property("checked").toBool()); // and back from elsewhere
        h.viewer.setExactPixels(true); QVERIFY(row->property("checked").toBool());
        QVERIFY(h.viewer.resetSection("viewing"));
        QVERIFY(!h.viewer.exactPixels()); QVERIFY(!h.canvas()->nearest()); QVERIFY(!saved().contains("nearest"));
    }
    void aRestoredCopyCarriesIt() {
        namespace policy = glancelot::recovery::policy;
        policy::Selection viewing; viewing.global = glancelot::recovery::GlobalSection::Viewing;
        const QJsonObject current{{"schema", 1}, {"nearest", false}, {"textScale", 1.5}};
        const auto good = policy::merge(current, {{"schema", 1}, {"nearest", true}}, viewing);
        QVERIFY(good.replacement); QCOMPARE(good.replacement->value("nearest"), QJsonValue(true)); QCOMPARE(good.replacement->value("textScale"), QJsonValue(1.5));
        QVERIFY(!policy::merge(current, {{"schema", 1}, {"nearest", "yes"}}, viewing).replacement);
        QVERIFY(good.ownedPaths.contains(QStringList{"nearest"}));
    }
};

int main(int argc, char** argv) {
    qputenv("QSG_RHI_DISABLE_DISK_CACHE", "1");
    const bool ui = qgetenv("QT_QUICK_BACKEND") == "software";
    if (!ui) QQuickWindow::setSceneGraphBackend("rhi"); // off screen, Qt would choose its software renderer, which has no canvas
#ifdef Q_OS_WIN
    if (!ui) QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
#endif
#ifdef VIEW_QUALITY_XVFB
    // Qt's offscreen platform has no OpenGL without an X server. Only this program uses this one, which also ends with it after a crash.
    QProcess server;
    const auto stop = qScopeGuard([&] { if (server.state() != QProcess::NotRunning) { server.kill(); server.waitForFinished(10000); } });
    if (!ui) {
        server.setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGKILL); });
        server.start(QStringLiteral(VIEW_QUALITY_XVFB), {"-displayfd", "1", "-screen", "0", "640x480x24", "-nolisten", "tcp", "-noreset"});
        QByteArray display;
        while (!display.contains('\n') && server.waitForReadyRead(30000)) display += server.readAllStandardOutput();
        if (display.trimmed().isEmpty()) { qCritical("Xvfb did not start: %s", server.readAllStandardError().constData()); return 1; }
        qputenv("DISPLAY", ":" + display.trimmed()); qputenv("QT_QPA_PLATFORM", "xcb"); qputenv("LIBGL_ALWAYS_SOFTWARE", "1");
    }
#endif
    QGuiApplication app(argc, argv);
    if (ui) { ViewQualityUi tests; return QTest::qExec(&tests, argc, argv); }
    ViewQualityTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "view_quality_tests.moc"
