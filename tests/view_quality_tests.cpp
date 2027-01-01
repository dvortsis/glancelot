// VIEW-05-07: how a photo looks when the canvas shows it smaller or larger than it is. This first version is the experiment:
// it prints numbers and decides nothing.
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
#include <functional>
#include <memory>
#include <vector>
#include "image_canvas.hpp"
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
    double redraw() { QElapsedTimer clock; clock.start(); canvas->update(); draw(); return double(clock.nsecsElapsed()) / 1e6; }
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

// What a slow and exact program would draw at the places of `like`. `reach` is the filter's half width in physical pixels.
struct Kernel { const char* name; double reach; std::function<double(double)> weight; };
double bicubic(double x, double b, double c) {
    x = std::abs(x);
    if (x < 1) return ((12 - 9 * b - 6 * c) * x * x * x + (-18 + 12 * b + 6 * c) * x * x + 6 - 2 * b) / 6;
    return x < 2 ? ((-b - 6 * c) * x * x * x + (6 * b + 30 * c) * x * x + (-12 * b - 48 * c) * x + 8 * b + 24 * c) / 6 : 0;
}
double sinc(double x) { return std::abs(x) < 1e-9 ? 1 : std::sin(kPi * x) / (kPi * x); }
Plane exact(const QImage& photo, const Plane& like, const Kernel& kernel) {
    struct Taps { int first{}; std::vector<float> weights; };
    const double ratio = like.step;
    const auto taps = [&](double centre, int edge) {
        Taps result; result.first = std::max(0, int(std::floor(centre - kernel.reach * ratio)));
        const int last = std::min(edge - 1, int(std::floor(centre + kernel.reach * ratio)));
        double sum = 0;
        for (int i = result.first; i <= last; ++i) {
            double weight = 0;
            if (kernel.weight) weight = kernel.weight((i + 0.5 - centre) / ratio);
            else weight = std::max(0.0, std::min(i + 1.0, centre + ratio / 2) - std::max(double(i), centre - ratio / 2)); // area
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
struct Way { const char* name; int filter; double rest; double bias; bool chain; };
constexpr Way kWays[]{{"as before (linear)", 1, 2, 0, true}, {"trilinear", 2, 2, 0, true}, {"trilinear, bias -0.5", 2, 2, -0.5, true},
                      {"area, 1 to 2 left", 0, 2, 0, true}, {"area, 2 to 4 left", 0, 4, 0, true}, {"area, no chain", 0, 2, 0, false}};
void choose(const Way& way) { ImageCanvas::testFilter = way.filter; ImageCanvas::testRest = way.rest; ImageCanvas::testBias = way.bias; }
double middle(std::vector<double> values) { std::sort(values.begin(), values.end()); return values[values.size() / 2]; }
void printLine(const QString& text) { qInfo("%s", qPrintable(text)); }
QString number(double value, int digits = 1) { return QString::number(value, 'f', digits); }
}

class ViewQualityTests : public QObject {
    Q_OBJECT
private slots:
    void init() { choose(kWays[3]); }
    void device() {
        Stage stage({64, 64});
        QVERIFY2(stage.ready, "No graphics device for drawing off screen.");
        printLine(QString("backend %1, device \"%2\", type %3, largest texture %4, rows from below %5").arg(QString::fromLatin1(stage.rhi->backendName()), QString::fromUtf8(stage.rhi->driverInfo().deviceName))
            .arg(int(stage.rhi->driverInfo().deviceType)).arg(stage.rhi->resourceLimit(QRhi::TextureSizeMax)).arg(stage.rhi->isYUpInFramebuffer()));
    }
    // The chain must not be turned or moved, whichever way the graphics card counts its rows.
    void corners() {
        for (const auto& way : kWays) for (const double ratio : {1.0, 2.5, 9.0}) {
            choose(way);
            Stage stage({400, 300}); QVERIFY(stage.ready);
            QImage photo(int(400 * ratio), int(300 * ratio), QImage::Format_RGBA8888); photo.fill(Qt::black);
            for (int y = 0; y < photo.height() / 2; ++y) for (int x = 0; x < photo.width() / 2; ++x) photo.setPixelColor(x, y, Qt::red);
            for (int y = photo.height() / 2; y < photo.height(); ++y) for (int x = 0; x < photo.width() / 2; ++x) photo.setPixelColor(x, y, Qt::green);
            if (!way.chain) stage.canvas->setTextureBudget(photo.sizeInBytes());
            stage.canvas->setImage(photo);
            const auto frame = stage.draw();
            printLine(QString("corners %1, %2: %3 %4 %5, held %6 bytes of %7").arg(QLatin1String(way.name)).arg(ratio).arg(frame.pixelColor(100, 75).name(), frame.pixelColor(100, 225).name(), frame.pixelColor(300, 75).name())
                .arg(stage.canvas->admittedTextureBytes()).arg(photo.sizeInBytes()));
            QCOMPARE(stage.canvas->rendererError(), QString());
        }
    }
    void minification() {
        const Kernel kernels[]{{"CPU area (reference)", 0.5, {}}, {"CPU triangle", 1, [](double x) { return std::max(0.0, 1 - std::abs(x)); }},
            {"CPU Mitchell", 2, [](double x) { return bicubic(x, 1 / 3., 1 / 3.); }}, {"CPU Catmull-Rom", 2, [](double x) { return bicubic(x, 0, .5); }},
            {"CPU Lanczos3", 3, [](double x) { return std::abs(x) < 3 ? sinc(x) * sinc(x / 3) : 0.0; }}};
        for (const double ratio : {1.05, 1.3, 1.6, 1.95, 2.05, 2.5, 3.9, 4.1, 7.0}) {
            const Zone zone{{int(800 * ratio) | 1, int(600 * ratio) | 1}};
            const auto pixels = zone.pixels();
            Plane reference;
            printLine(QString("--- %1 x %2 shown at 1/%3").arg(zone.size.width()).arg(zone.size.height()).arg(ratio));
            const auto show = [&](const QString& name, const Plane& drawn, const QString& rest) {
                const auto r = measure(drawn, zone, &reference);
                printLine(QString("%1 | alias %2 | kept %3 | fine %4 | apart from area %5 | places %6%7").arg(name, -22).arg(number(r.alias, 2)).arg(number(r.kept)).arg(number(r.fine)).arg(number(r.apart, 2)).arg(r.places).arg(rest));
            };
            for (const auto& way : kWays) {
                choose(way);
                Stage stage({800, 600}); QVERIFY(stage.ready);
                if (!way.chain) stage.canvas->setTextureBudget(pixels.sizeInBytes());
                stage.canvas->setImage(pixels); stage.canvas->zoomTo(1 / ratio);
                const auto first = plane(stage.draw(), *stage.canvas);
                QCOMPARE(stage.canvas->rendererError(), QString());
                if (reference.values.empty()) for (const auto& kernel : kernels) {
                    auto drawn = exact(pixels, first, kernel);
                    if (!kernel.weight) reference = drawn;
                    show(QLatin1String(kernel.name), drawn, {});
                }
                const auto held = stage.canvas->admittedTextureBytes();
                stage.canvas->panBy(.25, 0);
                const auto moved = plane(stage.draw(), *stage.canvas);
                show(QLatin1String(way.name), first, QString(" | shimmer %1 | texture bytes x %2").arg(number(shimmer(first, moved, zone), 2)).arg(number(double(held) / double(pixels.sizeInBytes()), 3)));
            }
        }
    }
    // A scaled decode, as the worker makes it, compared with the area filter on the whole photo.
    void fitSizedTexture() {
        const Zone zone{{6000, 4000}};
        const auto pixels = zone.pixels();
        for (const int edge : {2048, 4096}) for (const int width : {600, 1000, 1500, 1900}) {
            const auto fit = pixels.scaled(edge, edge, Qt::KeepAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGBA8888);
            for (const auto& way : kWays) {
                if (way.filter == 2 && way.bias == 0) continue;
                choose(way);
                Stage stage({width, width * 2 / 3}); QVERIFY(stage.ready);
                if (!way.chain) stage.canvas->setTextureBudget(fit.sizeInBytes());
                stage.canvas->setPhoto(PhotoImage{fit, zone.size, 7, 1, DecodeTier::Fit});
                const auto drawn = plane(stage.draw(), *stage.canvas);
                const auto reference = exact(pixels, drawn, {"", 0.5, {}});
                const auto r = measure(drawn, zone, &reference);
                printLine(QString("fit %1 at %2 | %3 | alias %4 | kept %5 | fine %6 | apart %7").arg(edge).arg(width).arg(QLatin1String(way.name), -22).arg(number(r.alias, 2)).arg(number(r.kept)).arg(number(r.fine)).arg(number(r.apart, 2)));
            }
        }
    }
    // White on white: whatever is darker is a fringe. Clear pixels are black, as most programs write them.
    void fringes() {
        for (const double ratio : {0.3, 1.5, 3.0, 7.0}) for (const auto& way : kWays) {
            choose(way);
            QImage photo(qMax(200, int(400 * ratio)), qMax(150, int(300 * ratio)), QImage::Format_RGBA8888); photo.fill(Qt::transparent);
            for (int y = 0; y < photo.height(); ++y) for (int x = 0; x < photo.width(); ++x)
                if (std::hypot(x - photo.width() / 2., y - photo.height() / 2.) < photo.height() * .4) photo.setPixelColor(x, y, Qt::white);
            Stage stage({400, 300}); QVERIFY(stage.ready);
            if (!way.chain) stage.canvas->setTextureBudget(photo.sizeInBytes());
            stage.canvas->setBackground(Qt::white); stage.canvas->setImage(photo); stage.canvas->zoomTo(1 / ratio);
            const auto frame = stage.draw(); int darkest = 255;
            for (int y = 0; y < frame.height(); ++y) for (int x = 0; x < frame.width(); ++x) darkest = std::min(darkest, int(frame.constScanLine(y)[x * 4]));
            printLine(QString("fringe at 1/%1, %2: darkest %3").arg(ratio).arg(QLatin1String(way.name)).arg(darkest));
        }
    }
    void times() {
        const auto picture = [](QSize size, int seed) {
            QImage image(size, QImage::Format_RGBA8888);
            for (int y = 0; y < size.height(); ++y) {
                auto* line = reinterpret_cast<quint32*>(image.scanLine(y));
                for (int x = 0; x < size.width(); ++x) line[x] = 0xff000000u | (quint32(x * 7 + seed) * 2654435761u ^ quint32(y) * 40503u) >> 8;
            }
            return image;
        };
        const auto large = picture({8192, 5464}, 1), other = picture({8192, 5464}, 2);
        for (const auto& way : kWays) {
            choose(way);
            Stage stage({1600, 1000}); QVERIFY(stage.ready);
            if (!way.chain) stage.canvas->setTextureBudget(large.sizeInBytes());
            stage.canvas->setImage(picture({64, 64}, 1)); stage.draw();
            std::vector<double> first, again, upload;
            for (int i = 0; i < 4; ++i) {
                QElapsedTimer clock; clock.start();
                stage.canvas->setImage(i % 2 ? large : other); stage.draw(); first.push_back(double(clock.nsecsElapsed()) / 1e6);
                again.push_back(stage.redraw()); again.push_back(stage.redraw());
            }
            const auto held = stage.canvas->admittedTextureBytes();
            for (int i = 0; i < 4; ++i) {
                QElapsedTimer clock; clock.start();
                stage.canvas->setImage(i % 2 ? large : other); stage.canvas->zoomTo(1); stage.draw(); upload.push_back(double(clock.nsecsElapsed()) / 1e6);
            }
            printLine(QString("45 MP in 1600 x 1000 (1/%1), %2: first frame %3 ms, again %4 ms, first frame at 1:1 %5 ms, textures %6 MiB").arg(number(8192 / 1499.0, 2), QLatin1String(way.name))
                .arg(number(middle(first)), number(middle(again)), number(middle(upload)), number(double(held) / 1048576)));
        }
        const auto one = picture({2048, 1366}, 1), two = picture({2048, 1366}, 2);
        for (const auto& way : kWays) {
            choose(way);
            Stage stage({1600, 1000}); QVERIFY(stage.ready);
            std::vector<double> steps;
            stage.canvas->setImage(one); stage.draw();
            for (int i = 0; i < 9; ++i) { QElapsedTimer clock; clock.start(); stage.canvas->setImage(i % 2 ? one : two); stage.draw(); steps.push_back(double(clock.nsecsElapsed()) / 1e6); }
            stage.canvas->zoomTo(2.5); stage.draw(); std::vector<double> enlarged, whole;
            for (int i = 0; i < 5; ++i) enlarged.push_back(stage.redraw());
            stage.canvas->setNearest(true); for (int i = 0; i < 5; ++i) whole.push_back(stage.redraw());
            printLine(QString("step between 2048 x 1366 photos, %1: %2 ms; redraw at 250 %: %3 ms, whole pixels %4 ms").arg(QLatin1String(way.name)).arg(number(middle(steps)), number(middle(enlarged)), number(middle(whole))));
        }
    }
};

int main(int argc, char** argv) {
    qputenv("QSG_RHI_DISABLE_DISK_CACHE", "1");
    QQuickWindow::setSceneGraphBackend("rhi"); // off screen, Qt would choose its software renderer, which has no canvas
#ifdef Q_OS_WIN
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
#endif
#ifdef VIEW_QUALITY_XVFB
    // Only this program uses the server, and it ends with it, also after a crash.
    QProcess server;
    server.setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGKILL); });
    server.start(QStringLiteral(VIEW_QUALITY_XVFB), {"-displayfd", "1", "-screen", "0", "640x480x24", "-nolisten", "tcp", "-noreset"});
    QByteArray display;
    while (!display.contains('\n') && server.waitForReadyRead(30000)) display += server.readAllStandardOutput();
    if (display.trimmed().isEmpty()) { qCritical("Xvfb did not start: %s", server.readAllStandardError().constData()); return 1; }
    qputenv("DISPLAY", ":" + display.trimmed()); qputenv("QT_QPA_PLATFORM", "xcb"); qputenv("LIBGL_ALWAYS_SOFTWARE", "1");
    const auto stop = qScopeGuard([&] { server.kill(); server.waitForFinished(10000); });
#endif
    QGuiApplication app(argc, argv);
    ViewQualityTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "view_quality_tests.moc"
