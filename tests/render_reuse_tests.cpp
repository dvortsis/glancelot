// D3: what the canvas makes on the graphics card, when it draws, and how a photo comes back after the card was lost. The pixels are
// read back. Everything is counted, nothing is timed. A loss is played: the scene graph ends, the QRhi with its device is destroyed
// and a new one is made, which is what Qt 6.8 does after a real loss. What a driver does in a real one is in the runbook.
#include <QtTest>
#include <QProcess>
#include <QQuickGraphicsConfiguration>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSemaphore>
#include <private/qquickrendercontrol_p.h>
#include <rhi/qrhi.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <vector>
#include "copy_safety.hpp"
#include "fs_monitor.hpp"
#include "ui_test_support.hpp"
#include "graphics_watch.hpp"
#include "presentation_window.hpp"
#include "glancelot/copy_move_service.hpp"
#include "glancelot/resource_ledger.hpp"
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#ifdef Q_OS_LINUX
#include <csignal>
#include <sys/prctl.h>
#endif

using glancelot::DecodeTier;
using glancelot::PhotoImage;
using glancelot::render::GraphicsCard;
using glancelot::render::GraphicsMessage;
using glancelot::render::GraphicsWatch;
namespace resource = glancelot::resource;

namespace {
constexpr int kWait = 20000;
constexpr QSize kView(300, 200);

qint64 charged(resource::Ledger ledger) { return resource::ResourceLedger::instance().snapshot().ledgers[size_t(ledger)].charged; }

// What the canvases have made since this object was.
struct Since {
    int pipelines0{ImageCanvas::testCounts.pipelines}, textures0{ImageCanvas::testCounts.textures};
    int uploads0{ImageCanvas::testCounts.uploads}, draws0{ImageCanvas::testCounts.draws};
    int pipelines() const { return ImageCanvas::testCounts.pipelines - pipelines0; }
    int textures() const { return ImageCanvas::testCounts.textures - textures0; }
    int uploads() const { return ImageCanvas::testCounts.uploads - uploads0; }
    int draws() const { return ImageCanvas::testCounts.draws - draws0; }
};

// A window that draws into a texture of the test.
class Stage {
public:
    QQuickRenderControl control;
    std::unique_ptr<QQuickWindow> window;
    ImageCanvas* canvas{};
    QRhi* rhi{};
    bool ready{};
    explicit Stage(QSize pixels = kView) : size(pixels) {
        window = std::make_unique<QQuickWindow>(&control);
        window->setGeometry(0, 0, pixels.width(), pixels.height());
        window->contentItem()->setSize(window->size());
        ready = start();
        canvas = new ImageCanvas(window->contentItem());
        canvas->setSize(QSizeF(pixels));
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
        QCoreApplication::processEvents(); // what the renderer has to say reaches the canvas
        return rhi->isYUpInFramebuffer() ? frame.mirrored() : frame;
    }
    QImage settle() { draw(); draw(); return draw(); } // with the smaller levels, which come with the second frame
    // True when the old device is really gone and a new one is there.
    bool loseDevice() {
        auto gone = std::make_shared<bool>(false);
        rhi->addCleanupCallback([gone](QRhi*) { *gone = true; });
        window->setRenderTarget(QQuickRenderTarget());
        control.invalidate();
        target.reset(); pass.reset(); depth.reset(); texture.reset();
        rhi = nullptr;
        QQuickRenderControlPrivate::get(&control)->resetRhi(QQuickGraphicsConfiguration());
        ready = *gone && start();
        return ready;
    }
private:
    bool start() {
        if (!control.initialize()) return false;
        rhi = window->rhi();
        texture.reset(rhi->newTexture(QRhiTexture::RGBA8, size, 1, QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
        if (!texture->create()) return false;
        depth.reset(rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, size, 1));
        if (!depth->create()) return false;
        QRhiTextureRenderTargetDescription description{QRhiColorAttachment(texture.get())};
        description.setDepthStencilBuffer(depth.get());
        target.reset(rhi->newTextureRenderTarget(description));
        pass.reset(target->newCompatibleRenderPassDescriptor()); target->setRenderPassDescriptor(pass.get());
        if (!target->create()) return false;
        window->setRenderTarget(QQuickRenderTarget::fromRhiRenderTarget(target.get()));
        return true;
    }
    QSize size;
    std::unique_ptr<QRhiTexture> texture;
    std::unique_ptr<QRhiRenderBuffer> depth;
    std::unique_ptr<QRhiTextureRenderTarget> target;
    std::unique_ptr<QRhiRenderPassDescriptor> pass;
};

// Every `seed` is another picture, and no two places of one look alike.
QImage picture(QSize size, int seed) {
    QImage image(size, QImage::Format_RGBA8888);
    for (int y = 0; y < size.height(); ++y) {
        auto* line = image.scanLine(y);
        for (int x = 0; x < size.width(); ++x) {
            line[x * 4] = uchar(x * 255 / size.width());
            line[x * 4 + 1] = uchar(y * 255 / size.height());
            line[x * 4 + 2] = uchar(seed * 60);
            line[x * 4 + 3] = 255;
        }
    }
    return image;
}
int farthest(const QImage& one, const QImage& two) { // the largest difference of one channel anywhere
    if (one.size() != two.size() || one.isNull()) return 256;
    int most = 0;
    for (int y = 0; y < one.height(); ++y) for (int i = 0; i < one.width() * 4; ++i) most = std::max(most, std::abs(one.constScanLine(y)[i] - two.constScanLine(y)[i]));
    return most;
}
// The picture as a canvas draws it that has never shown another one.
QImage fresh(const QImage& photo) {
    Stage stage; stage.canvas->setImage(photo);
    return stage.ready ? stage.draw() : QImage();
}
const QSize kTable(1089, 33); // the colours of a monitor
QImage table(QColor everywhere) { QImage atlas(kTable, QImage::Format_RGBA8888); atlas.fill(everywhere); return atlas; }
const QString kTooLarge = QStringLiteral("Image exceeds");

// Settings, and the times of the losses, in a folder of the test.
struct OwnConfig {
    QTemporaryDir dir;
    QByteArray before{qgetenv("GLANCELOT_CONFIG_DIR")};
    OwnConfig() { qputenv("GLANCELOT_CONFIG_DIR", dir.path().toUtf8()); }
    ~OwnConfig() { GraphicsCard::testForget(); qputenv("GLANCELOT_CONFIG_DIR", before); } // it waits until they are written
};
// Counts the decoder processes that were started for each file.
struct Decodes {
    fs_watch::ControllerTestHooks hooks;
    const fs_watch::ControllerTestHooks* before{fs_watch::controllerTestHooks};
    std::map<QString, int> started;
    Decodes() {
        hooks.workerStarted = [this](QProcess*, const QString& purpose, const QString& file) { if (purpose != "revision") ++started[QFileInfo(file).fileName()]; };
        fs_watch::controllerTestHooks = &hooks;
    }
    ~Decodes() { fs_watch::controllerTestHooks = before; }
    int of(const QString& file) const { const auto found = started.find(QFileInfo(file).fileName()); return found == started.end() ? 0 : found->second; }
};
// The middle of a canvas in a real window, away from everything that lies over it.
QImage middle(QQuickWindow& window, ImageCanvas& canvas) {
    const auto frame = window.grabWindow().convertToFormat(QImage::Format_RGBA8888);
    const auto at = canvas.mapToScene(QPointF(canvas.width() / 2, canvas.height() / 2)).toPoint();
    return frame.copy(at.x() - 60, at.y() - 40, 120, 80);
}
constexpr int kNever = 3600 * 1000;
PhotoImage named(int seed) {
    PhotoImage photo{picture(kView, seed), kView, quint64(seed), 1, DecodeTier::Full};
    photo.sourceToken = QStringLiteral("photo-%1").arg(seed);
    return photo;
}
// A window that shows a photo on a real screen, with a fast watch. The losses are played: the news is sent as the scene graph sends
// it, while the card itself goes on. So the test decides when a try succeeds, and nothing is believed before it says so.
struct Shown {
    QQuickWindow window;
    ImageCanvas* canvas{new ImageCanvas(window.contentItem())};
    explicit Shown(int seed = 1) {
        GraphicsCard::testLost = true; GraphicsCard::testFirstWait = 20; GraphicsCard::testHolds = kNever;
        GraphicsCard::testNow = std::max(GraphicsCard::testNow.load(), qint64(0)); // the clock of the minute stands still
        window.setGeometry((seed - 1) * (kView.width() + 20), 0, kView.width(), kView.height()); canvas->setSize(QSizeF(kView));
        canvas->setPhoto(named(seed));
        window.show();
    }
    ~Shown() { GraphicsCard::testLost = false; } // its scene graph ends now, and the card is fine
    GraphicsWatch* watch() const { return GraphicsWatch::of(&window); }
    bool drawn() const { return QTest::qWaitFor([&] { return canvas->admittedTextureBytes() > 0; }, kWait); }
    void loseWithoutReturn() { emit window.sceneGraphInvalidated(); }
    bool lose() { loseWithoutReturn(); return QTest::qWaitFor([&] { return watch()->lost(); }, kWait); }
    // The device is there again. A new renderer asks for its photo with its first frame.
    bool comeBack(bool draws = true) {
        emit window.sceneGraphInitialized();
        if (!QTest::qWaitFor([&] { return !watch()->lost(); }, kWait)) return false;
        if (!draws) return true;
        const Since since; canvas->update(); window.update(); // the canvas may wait already for a frame that was kept back
        return QTest::qWaitFor([&] { return since.draws() > 0; }, kWait);
    }
    // From now on the card is believed as soon as it has shown a frame.
    void hold() { GraphicsCard::testHolds = 20; emit window.sceneGraphInitialized(); }
};
// Stops the clock as soon as the photos that are drawn change, so that a test can look at each step of a trial.
struct Steps {
    std::function<void()> before{GraphicsCard::changed};
    Steps() { GraphicsCard::changed = [this] { GraphicsCard::testHolds = kNever; before(); }; }
    ~Steps() { GraphicsCard::changed = before; }
};
void minutePasses() { GraphicsCard::testNow += GraphicsCard::kMinute + 1; }
// Its items get keys. isActive() isn't enough: a window and the one that it belongs to are active together.
bool activated(QWindow& window) { window.requestActivate(); return QTest::qWaitFor([&] { return QGuiApplication::focusWindow() == &window; }, kWait); }
// Four losses within a minute. The card comes back after the first three.
bool stopCard(Shown& shown) {
    for (int loss = 0; loss < 4; ++loss) if ((loss > 0 && !shown.comeBack()) || !shown.lose()) return false;
    return GraphicsCard::card().stopped() && QTest::qWaitFor([] { return GraphicsCard::message() && GraphicsCard::message()->isExposed(); }, kWait);
}
void clickButton(GraphicsMessage* message, int which) { QTest::mouseClick(message, Qt::LeftButton, Qt::NoModifier, message->button(which).center().toPoint()); }
int messages() {
    const auto all = QGuiApplication::topLevelWindows();
    return int(std::count_if(all.begin(), all.end(), [](const QWindow* window) { return window->objectName() == "graphicsMessage" && window->isVisible(); }));
}
}

// Windows shows a window only in the session of somebody who is signed in at its desktop. A program that is started over SSH or by a
// service can make windows, but they never show, and nothing is ever drawn in them. It asks for the session and not whether something
// was drawn, so that on a desktop, where the gate runs, a window that stays empty is a failure.
static bool hasDesktop() {
#ifdef Q_OS_WIN
    DWORD session = 0; USEROBJECTFLAGS station{};
    return ProcessIdToSessionId(GetCurrentProcessId(), &session) && session != 0
        && GetUserObjectInformationW(GetProcessWindowStation(), UOI_FLAGS, &station, sizeof(station), nullptr) && (station.dwFlags & WSF_VISIBLE);
#else
    return true; // it has an X server of its own
#endif
}
#define NEED_A_DESKTOP if (!hasDesktop()) QSKIP("No window can be shown in this session. Run it on the desktop of the machine, as the gate does.")

static void setUp() {
    Stage stage; QVERIFY2(stage.ready, "No graphics device for drawing off screen.");
    qInfo("backend %s, device \"%s\"", stage.rhi->backendName(), stage.rhi->driverInfo().deviceName.constData());
    QQuickStyle::setStyle("Basic");
    for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
        QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
    qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
    qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
}

// The canvas, and small windows that lose the card.
class RenderReuseTests : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { setUp(); }
    void cleanup() { GraphicsCard::testForget(); }

    void sameSizeStepsMakeNothing_data() {
        QTest::addColumn<QSize>("size"); QTest::addColumn<int>("frames");
        QTest::newRow("as large as the view") << kView << 1;
        QTest::newRow("four times the view") << kView * 4 << 1;
        QTest::newRow("with smaller levels") << kView * 9 << 2; // the second frame reads a smaller level
    }
    void sameSizeStepsMakeNothing() {
        QFETCH(QSize, size); QFETCH(int, frames);
        const std::vector<QImage> photos{picture(size, 1), picture(size, 2), picture(size, 3)};
        std::vector<QImage> first; for (const auto& photo : photos) first.push_back(fresh(photo));
        QVERIFY(farthest(first[0], first[1]) > 40);
        Stage stage; QVERIFY(stage.ready);
        stage.canvas->setImage(photos[0]); stage.settle();
        const Since since; const auto held = stage.canvas->admittedTextureBytes();
        for (int step = 1; step <= 6; ++step) {
            stage.canvas->setImage(photos[size_t(step % 3)]);
            QCOMPARE(farthest(stage.draw(), first[size_t(step % 3)]), 0); // the first frame already has the new photo
            stage.draw(); stage.draw();
        }
        QCOMPARE(since.pipelines(), 0); QCOMPARE(since.textures(), 0); QCOMPARE(since.uploads(), 6);
        QCOMPARE(since.draws(), 6 * frames); // nothing but the photo, and its smaller levels, asked for a frame
        QCOMPARE(stage.canvas->admittedTextureBytes(), held);
        QCOMPARE(stage.canvas->rendererError(), QString());
    }
    void uprightAndWideTakeTurns() {
        const QSize wide(1200, 800), upright(800, 1200), square(900, 900);
        const std::vector<QImage> photos{picture(wide, 1), picture(upright, 2), picture(wide, 3), picture(upright, 4)};
        std::vector<QImage> first; for (const auto& photo : photos) first.push_back(fresh(photo));
        Stage stage; QVERIFY(stage.ready);
        stage.canvas->setImage(photos[0]); stage.draw(); stage.canvas->setImage(photos[1]); stage.draw();
        {
            const Since since;
            for (int step = 2; step < 10; ++step) {
                stage.canvas->setImage(photos[size_t(step % 4)]);
                QCOMPARE(farthest(stage.draw(), first[size_t(step % 4)]), 0); // never what the other texture still held
            }
            QCOMPARE(since.pipelines(), 0); QCOMPARE(since.textures(), 0); QCOMPARE(since.uploads(), 8);
        }
        const Since since; // a third size makes one texture, and no more than two are kept
        stage.canvas->setImage(picture(square, 5)); stage.draw();
        QCOMPARE(since.pipelines(), 0); QCOMPARE(since.textures(), 1);
        QCOMPARE(stage.canvas->admittedTextureBytes(), qint64(4) * (900 * 900 + 1200 * 800));
        stage.canvas->setImage({}); stage.draw();
        QCOMPARE(stage.canvas->admittedTextureBytes(), qint64(0));
    }
    // What is kept never takes room from a photo: not its own, and not that of the canvas beside it.
    void theKeptTextureGivesWay() {
        const QSize wide(600, 400), upright(400, 600); const qint64 bytes = 600 * 400 * 4;
        Stage stage; QVERIFY(stage.ready);
        ImageCanvas beside(stage.window->contentItem()); beside.setSize(QSizeF(100, 100)); beside.shareTextureAdmissionWith(stage.canvas);
        for (auto* canvas : {stage.canvas, &beside}) { canvas->setAggregateTextureBudget(3 * bytes); canvas->setTextureBudget(bytes * 3 / 2); }
        for (int step = 0; step < 4; ++step) {
            stage.canvas->setImage(picture(step % 2 ? upright : wide, step)); beside.setImage(picture(step % 2 ? wide : upright, step));
            stage.draw();
            QCOMPARE(stage.canvas->admittedTextureBytes(), 2 * bytes);
            QCOMPARE(stage.canvas->rendererError(), QString()); QCOMPARE(beside.rendererError(), QString());
        }
        stage.canvas->setTextureBudget(3 * bytes); // room for one more, until the limit is lowered
        stage.canvas->setImage(picture(wide, 1)); stage.draw(); QCOMPARE(stage.canvas->admittedTextureBytes(), 3 * bytes);
        stage.canvas->setTextureBudget(bytes); stage.draw(); QCOMPARE(stage.canvas->admittedTextureBytes(), 2 * bytes);
    }
    // There is room for two and a half textures: the kept one would be the third, and goes before the new photo is refused.
    void theKeptTextureGoesForTheNextPhoto() {
        const QSize wide(600, 400), upright(400, 600); const qint64 bytes = 600 * 400 * 4;
        const auto next = picture(upright, 2); const auto expected = fresh(next);
        Stage stage; QVERIFY(stage.ready);
        ImageCanvas beside(stage.window->contentItem()); beside.setSize(QSizeF(100, 100)); beside.setX(kView.width()); beside.shareTextureAdmissionWith(stage.canvas);
        for (auto* canvas : {stage.canvas, &beside}) { canvas->setAggregateTextureBudget(bytes * 5 / 2); canvas->setTextureBudget(3 * bytes); }
        stage.canvas->setImage(picture(wide, 1)); beside.setImage(picture(wide, 3)); stage.draw();
        QCOMPARE(stage.canvas->admittedTextureBytes(), 2 * bytes);
        stage.canvas->setImage(next);
        QCOMPARE(farthest(stage.draw(), expected), 0); // with its first frame
        QCOMPARE(stage.canvas->admittedTextureBytes(), 2 * bytes); QCOMPARE(stage.canvas->rendererError(), QString());
    }
    void movingTheViewMakesNothing() {
        Stage stage; QVERIFY(stage.ready);
        stage.canvas->setImage(picture(kView * 2, 1)); stage.settle();
        const std::vector<std::function<void()>> changes{
            [&] { stage.canvas->zoomTo(1); }, [&] { stage.canvas->panBy(12, 7); }, [&] { stage.canvas->rotateClockwise(); },
            [&] { stage.canvas->setNearest(true); }, [&] { stage.canvas->setCheckerboard(true); }, [&] { stage.canvas->setBackground(Qt::white); },
            [&] { stage.canvas->setSize(QSizeF(200, 150)); }, [&] { stage.canvas->fit(); }};
        const Since since; int most = 0;
        for (const auto& change : changes) { change(); stage.draw(); ++most; QVERIFY(since.draws() <= most); }
        QVERIFY(since.draws() > 4);
        QCOMPARE(since.pipelines(), 0); QCOMPARE(since.textures(), 0); QCOMPARE(since.uploads(), 0);
        stage.settle(); const int before = since.draws(); stage.settle(); QCOMPARE(since.draws(), before); // nothing changed: nothing is drawn
    }
    // D4's place: another table costs its own upload only.
    void anotherColourTableIsOnlyUploaded() {
        Stage stage; QVERIFY(stage.ready);
        stage.canvas->setImage(picture(kView, 1)); const auto plain = stage.settle();
        const Since since;
        stage.canvas->setOutputColorLut(table(Qt::green)); const auto green = stage.draw();
        QCOMPARE(since.textures(), 1); // one texel becomes the table
        stage.canvas->setOutputColorLut(table(Qt::blue)); const auto blue = stage.draw();
        QCOMPARE(since.textures(), 1); QCOMPARE(since.pipelines(), 0); QCOMPARE(since.uploads(), 0);
        QCOMPARE(green.pixelColor(150, 100), QColor(Qt::green)); QCOMPARE(blue.pixelColor(150, 100), QColor(Qt::blue)); QVERIFY(farthest(green, plain) > 100);
        stage.canvas->setOutputColorLut({}); QCOMPARE(farthest(stage.draw(), plain), 0);
    }
    // The pixels on their way to the card are the photo's own, and they are let go when the next photo is there.
    void uploadedPixelsAreGivenBack() {
        const QSize size(400, 300);
        static std::atomic<int> alive; alive = 0;
        const auto make = [&] {
            ++alive; auto* data = new uchar[size_t(size.width() * size.height() * 4)]();
            return QImage(data, size.width(), size.height(), size.width() * 4, QImage::Format_RGBA8888,
                          [](void* pixels) { delete[] static_cast<uchar*>(pixels); --alive; }, data);
        };
        Stage stage; QVERIFY(stage.ready);
        const Since since;
        for (int step = 0; step < 5; ++step) {
            stage.canvas->setImage(make());
            for (int frame = 0; frame < 4; ++frame) { stage.canvas->update(); stage.draw(); }
            QCOMPARE(alive.load(), 1); // the one on screen
        }
        QCOMPARE(since.uploads(), 5); // one for each photo, however often it is drawn
        stage.canvas->setImage({}); for (int frame = 0; frame < 4; ++frame) { stage.canvas->update(); stage.draw(); }
        QCOMPARE(alive.load(), 0);
    }

    void aLostCardBringsTheSamePhotoBack_data() {
        QTest::addColumn<QSize>("size"); QTest::addColumn<QString>("how");
        QTest::newRow("whole photo") << kView * 2 << "";
        QTest::newRow("zoomed, moved and turned") << kView * 2 << "view";
        QTest::newRow("with smaller levels") << kView * 9 << "";
        QTest::newRow("with the colours of a monitor") << kView << "colour";
        QTest::newRow("smaller decode") << kView * 4 << "fit";
        QTest::newRow("whole photo too large for the card") << kView * 4 << "behind";
    }
    void aLostCardBringsTheSamePhotoBack() {
        QFETCH(QSize, size); QFETCH(QString, how);
        const auto pixels = charged(resource::Ledger::CpuPixels);
        Stage stage; QVERIFY(stage.ready);
        if (how == "fit" || how == "behind") {
            const auto half = picture(size / 2, 1);
            if (how == "behind") stage.canvas->setTextureBudget(half.sizeInBytes() * 2);
            stage.canvas->setPhoto(PhotoImage{half, size, 7, 1, DecodeTier::Fit}); stage.draw();
            if (how == "behind") stage.canvas->setPhoto(PhotoImage{picture(size, 1), size, 7, 1, DecodeTier::Full});
        } else stage.canvas->setImage(picture(size, 1));
        if (how == "view") { stage.canvas->rotateClockwise(); stage.canvas->zoomTo(1.5); stage.canvas->panBy(20, -10); }
        if (how == "colour") stage.canvas->setOutputColorLut(picture(kTable, 2));
        const auto before = stage.settle(); const auto view = stage.canvas->viewState();
        const auto admitted = stage.canvas->admittedTextureBytes(), textures = charged(resource::Ledger::GpuTextures);
        QVERIFY(admitted > 0); QCOMPARE(stage.canvas->rendererError(), QString());
        for (int loss = 0; loss < 3; ++loss) { // one after the other; the last one comes before anything was drawn
            const Since since;
            QVERIFY(stage.loseDevice());
            QCOMPARE(stage.canvas->admittedTextureBytes(), qint64(0));
            if (loss == 2) QVERIFY(stage.loseDevice());
            const auto after = stage.settle();
            QCOMPARE(stage.canvas->rendererError(), QString());
            QCOMPARE(farthest(after, before), 0); QCOMPARE(stage.canvas->viewState(), view);
            QCOMPARE(stage.canvas->admittedTextureBytes(), admitted); QCOMPARE(charged(resource::Ledger::GpuTextures), textures);
            QCOMPARE(since.uploads(), 1);
        }
        // The smaller pixels are held, and counted, only while nothing else could be drawn.
        QCOMPARE(charged(resource::Ledger::CpuPixels) - pixels, how == "behind" ? qint64(size.width()) * size.height() : qint64(0));
        stage.canvas->setImage({}); QCOMPARE(charged(resource::Ledger::CpuPixels), pixels);
    }
    // The whole photo waited behind a smaller decode, whose pixels are gone: the whole photo is drawn in its place. The total is then
    // not the earlier one (the lead's decision, D3-HANDOFF): it is inside the limit, and exactly what is on the card.
    void afterALossTheWholePhotoStandsIn() {
        const QSize size = kView * 4; const auto whole = picture(size, 1); const auto expected = fresh(whole);
        const auto others = charged(resource::Ledger::GpuTextures);
        Stage stage; QVERIFY(stage.ready);
        const auto half = picture(size / 2, 1);
        stage.canvas->setPhoto(PhotoImage{half, size, 7, 1, DecodeTier::Fit}); stage.draw();
        stage.canvas->setPhoto(PhotoImage{whole, size, 7, 1, DecodeTier::Full}); stage.draw();
        QCOMPARE(stage.canvas->admittedTextureBytes(), qint64(half.sizeInBytes()));
        const auto view = stage.canvas->viewState();
        QCOMPARE(charged(resource::Ledger::GpuTextures) - others, qint64(half.sizeInBytes()));
        const Since since;
        QVERIFY(stage.loseDevice());
        QCOMPARE(charged(resource::Ledger::GpuTextures), others); // nothing stays behind
        QCOMPARE(farthest(stage.draw(), expected), 0);
        QCOMPARE(stage.canvas->admittedTextureBytes(), qint64(whole.sizeInBytes()));
        QCOMPARE(charged(resource::Ledger::GpuTextures) - others, qint64(whole.sizeInBytes())); // counted once
        QVERIFY(stage.canvas->admittedTextureBytes() <= stage.canvas->textureBudget()); QCOMPARE(since.uploads(), 1);
        QCOMPARE(stage.canvas->viewState(), view); QCOMPARE(stage.canvas->rendererError(), QString());
    }
    void aLossWhileThePhotoChanges() {
        const auto one = picture(kView * 9, 1), two = picture(QSize(1800, 2700), 2);
        Stage stage; QVERIFY(stage.ready);
        stage.canvas->setImage(one); stage.settle();
        stage.canvas->setImage(two); QVERIFY(stage.loseDevice());          // chosen, not yet drawn
        QCOMPARE(farthest(stage.draw(), fresh(two)), 0);
        QVERIFY(stage.loseDevice());                                      // drawn, its smaller levels not yet
        QCOMPARE(farthest(stage.draw(), fresh(two)), 0);
        QVERIFY(stage.loseDevice()); stage.canvas->setImage(one);          // chosen while there is no card
        QCOMPARE(farthest(stage.draw(), fresh(one)), 0);
        QCOMPARE(stage.canvas->admittedTextureBytes(), qint64(one.sizeInBytes()));
        QVERIFY(stage.loseDevice()); stage.canvas->setImage({}); stage.draw();
        QCOMPARE(stage.canvas->admittedTextureBytes(), qint64(0)); QCOMPARE(stage.canvas->rendererError(), QString());
    }
    // The whole photo is too large for the card, and it arrives after the card was lost and before anything was drawn again.
    void aTooLargePhotoArrivesDuringALoss() {
        const QSize size = kView * 4; const auto half = picture(size / 2, 1);
        Stage stage; QVERIFY(stage.ready); stage.canvas->setTextureBudget(half.sizeInBytes() * 2);
        stage.canvas->setPhoto(PhotoImage{half, size, 7, 1, DecodeTier::Fit}); const auto before = stage.settle();
        QVERIFY(stage.loseDevice());
        stage.canvas->setPhoto(PhotoImage{picture(size, 1), size, 7, 1, DecodeTier::Full});
        QCOMPARE(farthest(stage.settle(), before), 0); QCOMPARE(stage.canvas->rendererError(), QString());
        QCOMPARE(stage.canvas->admittedTextureBytes(), qint64(half.sizeInBytes()));
    }
    void twoPhotosSideBySideComeBack() {
        Stage stage; QVERIFY(stage.ready);
        stage.canvas->setSize(QSizeF(150, 200));
        ImageCanvas second(stage.window->contentItem()); second.setSize(QSizeF(150, 200)); second.setX(150); second.shareTextureAdmissionWith(stage.canvas);
        stage.canvas->setImage(picture(kView, 1)); second.setImage(picture(kView * 2, 3)); second.zoomTo(1);
        const auto before = stage.settle(); const auto held = stage.canvas->admittedTextureBytes();
        QCOMPARE(held, qint64(kView.width()) * kView.height() * 4 * 5);
        QVERIFY(stage.loseDevice()); QCOMPARE(stage.canvas->admittedTextureBytes(), qint64(0));
        QCOMPARE(farthest(stage.settle(), before), 0); QCOMPARE(stage.canvas->admittedTextureBytes(), held);
    }
    void aMessageBelongsToItsPhoto() {
        Stage stage; QVERIFY(stage.ready);
        stage.canvas->setTextureBudget(1000);
        for (int seed = 1; seed < 4; ++seed) { // each photo that can't be shown says so, not only the first
            stage.canvas->setImage(picture(kView, seed)); stage.draw();
            QVERIFY2(stage.canvas->rendererError().startsWith(kTooLarge), qPrintable(stage.canvas->rendererError()));
        }
        {
            QSignalSpy changes(stage.canvas, &ImageCanvas::rendererErrorChanged); // the frames of an animation don't make it flicker
            for (int seed = 4; seed < 9; ++seed) { stage.canvas->setImage(picture(kView, seed)); stage.draw(); }
            QCOMPARE(changes.count(), 0); QVERIFY(stage.canvas->rendererError().startsWith(kTooLarge));
        }
        QVERIFY(stage.loseDevice());
        stage.canvas->setTextureBudget(1 << 20); stage.draw(); // the new renderer never had the message, and takes it back
        QCOMPARE(stage.canvas->rendererError(), QString()); QVERIFY(stage.canvas->admittedTextureBytes() > 0);
    }

    void aCardThatStaysAwayIsSaidOnce() {
        NEED_A_DESKTOP;
        Shown shown; QVERIFY(shown.drawn()); auto* watch = shown.watch(); QVERIFY(watch);
        auto& card = GraphicsCard::card();
        QVERIFY(shown.lose());
        QTRY_VERIFY_WITH_TIMEOUT(card.message(), kWait);
        QCOMPARE(card.tries(), GraphicsCard::kTries); QVERIFY(!card.trying()); // no more tries by itself
        QPointer<GraphicsMessage> message = card.message();
        QTRY_VERIFY_WITH_TIMEOUT(message && message->isExposed(), kWait);
        QVERIFY(QRect(QPoint(), message->size()).contains(message->button().toRect())); QVERIFY(message->words().text.contains("photos are safe"));
        QTest::keyClick(message.data(), Qt::Key_Return);                          // Try again
        QTRY_VERIFY_WITH_TIMEOUT(!message, kWait); QVERIFY(watch->lost());
        QTRY_VERIFY_WITH_TIMEOUT(card.message(), kWait);
        message = card.message();
        QTRY_VERIFY_WITH_TIMEOUT(message && message->isExposed(), kWait);
        QVERIFY(!message->words().text.contains("open it again"));
        QTest::mouseClick(message.data(), Qt::LeftButton, Qt::NoModifier, message->button().center().toPoint());
        QTRY_VERIFY_WITH_TIMEOUT(!message, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(card.message(), kWait);
        message = card.message();
        QVERIFY(message->words().text.contains("Close Glancelot and open it again. If that doesn't help either, restart the computer.")); // twice in vain
        QTest::keyClick(message.data(), Qt::Key_Escape);                          // closes, and starts nothing
        QTRY_VERIFY_WITH_TIMEOUT(!message, kWait); QVERIFY(!card.trying()); QVERIFY(watch->lost());
        QTest::keyClick(&shown.window, Qt::Key_Right);                            // whoever goes on is told again how
        QTRY_VERIFY_WITH_TIMEOUT(card.message(), kWait);
        QVERIFY(shown.comeBack()); QTRY_COMPARE_WITH_TIMEOUT(messages(), 0, kWait);
    }
    // While nothing can be seen a key does nothing, and nothing asks for frames but the tries.
    void nothingHappensUnseen() {
        NEED_A_DESKTOP;
        struct Keys : QQuickItem { int pressed{}; void keyPressEvent(QKeyEvent*) override { ++pressed; } };
        Shown shown; QVERIFY(shown.drawn());
        Keys keys; keys.setParentItem(shown.window.contentItem()); QVERIFY(activated(shown.window)); keys.forceActiveFocus();
        QTest::keyClick(&shown.window, Qt::Key_Delete); QCOMPARE(keys.pressed, 1);
        GraphicsCard::testFirstWait = kNever / 1000; // the tries take longer than the test
        int frames = 0; connect(&shown.window, &QQuickWindow::afterAnimating, &keys, [&] { ++frames; }); // the first step of each
        const auto ask = [&] { QEvent request(QEvent::UpdateRequest); QCoreApplication::sendEvent(&shown.window, &request); };
        ask(); QVERIFY(frames > 0);
        QVERIFY(shown.lose());
        ask(); const int tried = frames; ask(); ask(); QCOMPARE(frames, tried); // the first may be the try; Qt would ask on and on
        QTest::keyClick(&shown.window, Qt::Key_Delete); QCOMPARE(keys.pressed, 1);
        QVERIFY(shown.comeBack());
        QTest::keyClick(&shown.window, Qt::Key_Delete); QCOMPARE(keys.pressed, 2);
    }
    void theMessageGoesWhenTheCardIsBack() {
        NEED_A_DESKTOP;
        Shown shown; QVERIFY(shown.drawn());
        QVERIFY(shown.lose()); QTRY_VERIFY_WITH_TIMEOUT(GraphicsCard::message(), kWait);
        QVERIFY(shown.comeBack()); QTRY_VERIFY_WITH_TIMEOUT(!GraphicsCard::message(), kWait);
        QVERIFY(!GraphicsCard::card().trying());
    }
    void aScreenReaderFindsTheMessage() {
        NEED_A_DESKTOP;
        Shown shown; QVERIFY(shown.drawn());
        QVERIFY(shown.lose()); QTRY_VERIFY_WITH_TIMEOUT(GraphicsCard::message(), kWait);
        QPointer<GraphicsMessage> message = GraphicsCard::message(); const auto words = message->words();
        auto* dialog = message->accessibleRoot(); QVERIFY(dialog && dialog->isValid());
        QCOMPARE(dialog->role(), QAccessible::Dialog); QCOMPARE(dialog->text(QAccessible::Name), words.title); QCOMPARE(dialog->childCount(), 3);
        auto* text = dialog->child(0); QCOMPARE(text->role(), QAccessible::StaticText); QCOMPARE(text->text(QAccessible::Name), words.text);
        auto* button = dialog->child(1); QCOMPARE(button->role(), QAccessible::Button); QCOMPARE(button->text(QAccessible::Name), words.action);
        QCOMPARE(button->parent(), dialog); QCOMPARE(dialog->indexOfChild(button), 1);
        auto* leave = dialog->child(2); QCOMPARE(leave->role(), QAccessible::Button); QCOMPARE(leave->text(QAccessible::Name), QString("Close Glancelot"));
        QVERIFY(dialog->rect().contains(leave->rect())); QVERIFY(!leave->rect().intersects(button->rect()));
        QCOMPARE(dialog->focusChild(), button); QTest::keyClick(message.data(), Qt::Key_Tab); QCOMPARE(dialog->focusChild(), leave);
        QTest::keyClick(message.data(), Qt::Key_Backtab); QCOMPARE(dialog->focusChild(), button);
        for (const auto key : {Qt::Key_Right, Qt::Key_Left}) { QTest::keyClick(message.data(), key); QCOMPARE(message->chosen(), 0); } // they step through photos
        QVERIFY(!button->state().disabled);
        QVERIFY(dialog->rect().contains(button->rect())); QCOMPARE(dialog->childAt(button->rect().center().x(), button->rect().center().y()), button);
        GraphicsCard::testFirstWait = 1000; // long enough to see that it tries
        QVERIFY(button->actionInterface()); button->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
        QTRY_VERIFY_WITH_TIMEOUT(!message, kWait); QVERIFY(GraphicsCard::card().trying());
        QVERIFY(shown.comeBack());
    }
    void twoWindowsShareOneMessage() {
        NEED_A_DESKTOP;
        Shown one(1), two(2); QVERIFY(one.drawn()); QVERIFY(two.drawn());
        one.loseWithoutReturn(); two.loseWithoutReturn();
        QTRY_VERIFY_WITH_TIMEOUT(GraphicsCard::message() && one.watch()->lost() && two.watch()->lost(), kWait);
        QCOMPARE(messages(), 1);
        two.window.hide(); QTRY_VERIFY_WITH_TIMEOUT(!two.window.isExposed(), kWait);
        two.window.show(); QTRY_VERIFY_WITH_TIMEOUT(two.window.isExposed(), kWait);
        QCOMPARE(messages(), 1); // it would have a reason to say it again
        QPointer<GraphicsMessage> message = GraphicsCard::message();
        QTest::keyClick(message.data(), Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(!message, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(GraphicsCard::message(), kWait);
        QCOMPARE(messages(), 1);
        QVERIFY(GraphicsCard::message()->words().text.contains("photos are safe"));
        two.window.setTitle("Second"); QVERIFY(one.comeBack());
        QCOMPARE(messages(), 1); // the other window still waits, and only that one
        QVERIFY(GraphicsCard::message()->words().text.contains("Second")); QCOMPARE(GraphicsCard::message()->buttons(), 1); QCOMPARE(GraphicsCard::message()->modality(), Qt::NonModal);
        QVERIFY(two.comeBack()); QTRY_COMPARE_WITH_TIMEOUT(messages(), 0, kWait);
    }
    void aHiddenWindowWaits() {
        NEED_A_DESKTOP;
        Shown shown; QVERIFY(shown.drawn()); auto& card = GraphicsCard::card();
        shown.window.hide(); QTRY_VERIFY_WITH_TIMEOUT(!shown.window.isExposed(), kWait);
        QVERIFY(shown.lose());
        QVERIFY(!card.trying()); QCOMPARE(card.tries(), 0); QVERIFY(!card.message());
        shown.window.show(); QTRY_VERIFY_WITH_TIMEOUT(card.message(), kWait); // only now it matters
        QVERIFY(shown.comeBack()); QTRY_VERIFY_WITH_TIMEOUT(!card.message(), kWait);
    }
    void aClosedWindowIsNoLoss() {
        NEED_A_DESKTOP;
        Shown shown; QVERIFY(shown.drawn()); auto* watch = shown.watch();
        GraphicsCard::testLost = false;
        shown.loseWithoutReturn(); QCoreApplication::processEvents(); // the scene graph ended, the card is fine
        QVERIFY(!watch->lost()); QVERIFY(!GraphicsCard::card().incident());
        emit shown.window.sceneGraphInitialized();
    }
    // A window without a device is given up after its tries. The incident ends without it, and the window that works keeps its photo.
    void oneWindowIsGivenUp() {
        NEED_A_DESKTOP;
        Shown works(1), away(2); QVERIFY(works.drawn()); QVERIFY(away.drawn()); auto& card = GraphicsCard::card();
        GraphicsCard::testHolds = 20;
        QVERIFY(away.lose()); QTRY_VERIFY_WITH_TIMEOUT(GraphicsCard::message(), kWait);
        QPointer<GraphicsMessage> message = GraphicsCard::message();
        QTest::keyClick(message.data(), Qt::Key_Escape); QTRY_VERIFY_WITH_TIMEOUT(!message, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!card.incident(), kWait); QVERIFY(away.watch()->lost()); // although it is still there
        away.window.hide(); QTRY_VERIFY_WITH_TIMEOUT(!away.window.isExposed(), kWait);
        minutePasses(); GraphicsCard::testFirstWait = kNever / 1000; GraphicsCard::testHolds = kNever;
        QVERIFY(works.lose()); QCOMPARE(card.tries(), 1); QCOMPARE(messages(), 0);    // a later loss starts from the beginning
        QVERIFY(works.comeBack()); QVERIFY(works.drawn()); QVERIFY(!works.canvas->photoHeldBack());
    }
    void aHiddenWindowReportsLate() {
        NEED_A_DESKTOP;
        Shown works(1), hidden(2); QVERIFY(works.drawn()); QVERIFY(hidden.drawn()); auto& card = GraphicsCard::card();
        hidden.window.hide(); QTRY_VERIFY_WITH_TIMEOUT(!hidden.window.isExposed(), kWait);
        QVERIFY(works.lose()); QVERIFY(works.comeBack());
        GraphicsCard::testHolds = 20; QVERIFY(hidden.lose());
        QTRY_VERIFY_WITH_TIMEOUT(!card.incident(), kWait); QVERIFY(!works.canvas->photoHeldBack());
    }
    // After three failures within a minute, whichever window reports them, the app goes on by itself. At the fourth nothing is drawn
    // until the user asks for it and the minute has room again. Then the window comes back first, and the photos one at a time.
    void threeLossesAMinute_data() {
        QTest::addColumn<bool>("together"); QTest::addColumn<int>("apart"); QTest::addColumn<int>("rounds"); QTest::addColumn<int>("step");
        QTest::newRow("one window fails") << false << 25000 << 3 << 10000;
        QTest::newRow("two fail together each time") << true << 61000 << 1 << 30000;
    }
    void threeLossesAMinute() {
        NEED_A_DESKTOP;
        QFETCH(bool, together); QFETCH(int, apart); QFETCH(int, rounds); QFETCH(int, step);
        Shown one(1), two(2); QVERIFY(one.drawn()); QVERIFY(two.drawn()); auto& card = GraphicsCard::card(); const Steps steps;
        GraphicsCard::testFirstWait = kNever / 1000; // the returns are played before the next try
        const auto lose = [&](bool other) {
            if (!together) return one.lose();
            auto& first = other ? two : one; auto& second = other ? one : two;
            first.loseWithoutReturn(); second.loseWithoutReturn();
            return QTest::qWaitFor([&] { return one.watch()->lost() && two.watch()->lost(); }, kWait);
        };
        const auto back = [&] { return one.comeBack() && (!together || two.comeBack()); };
        for (int loss = 0; loss < 5; ++loss) { // never four within a minute
            QVERIFY(lose(loss % 2)); QVERIFY2(!card.stopped(), qPrintable(QString::number(loss)));
            QVERIFY(back()); GraphicsCard::testNow += apart;
        }
        QCOMPARE(card.testRounds(), 5); minutePasses();
        for (int loss = 0; loss < rounds; ++loss) { QVERIFY(lose(loss % 2)); QVERIFY(!card.stopped()); QVERIFY(back()); GraphicsCard::testNow += step; }
        QVERIFY(lose(false)); QVERIFY(card.stopped()); QCOMPARE(messages(), 1); QVERIFY(!card.trying()); // 30 seconds after the first
        {
            two.window.hide(); QTRY_VERIFY_WITH_TIMEOUT(!two.window.isExposed(), kWait); // its render thread has finished then
            const Since since;
            two.window.show(); QTRY_VERIFY_WITH_TIMEOUT(two.window.isExposed(), kWait);
            two.canvas->update(); two.canvas->zoomTo(2); two.window.resize(kView.width() + 40, kView.height() + 20);
            QPointer<GraphicsMessage> message = card.message(); QVERIFY(message && message->words().text.contains("photos are safe"));
            QCOMPARE(message->label(0), QString("Try again")); const QRectF button = message->button(1);
            QTest::keyClick(message.data(), Qt::Key_Return);                          // Try again, too early
            QCOMPARE(message->label(0), QString("Try again in 30 s")); QVERIFY(!message->available(0)); QCOMPARE(message->button(1), button);
            GraphicsCard::testNow += 12000;
            QTRY_VERIFY_WITH_TIMEOUT(message && message->label(0) == "Try again in 18 s", kWait); // the same message counts down
            QCOMPARE(messages(), 1); QCOMPARE(since.draws(), 0);
        }
        GraphicsCard::testNow += 18000; QTRY_VERIFY_WITH_TIMEOUT(!card.stopped() && messages() == 0, kWait); // by itself
        QVERIFY(one.comeBack()); QVERIFY(two.comeBack());
        QTRY_VERIFY_WITH_TIMEOUT(one.canvas->admittedTextureBytes() == 0 && two.canvas->admittedTextureBytes() == 0, kWait);
        one.hold(); QTRY_VERIFY_WITH_TIMEOUT(one.canvas->photoWaiting() != two.canvas->photoWaiting(), kWait);
        one.hold(); QVERIFY(one.drawn()); QVERIFY(two.drawn());
        QVERIFY(!one.canvas->photoLeftOut() && !two.canvas->photoLeftOut());
    }
    // Who closes the app during the pause and opens it again waits as long. A minute after the last loss it begins anew.
    void theNextProgramKeepsThePause() {
        NEED_A_DESKTOP;
        const OwnConfig config; const qint64 start = 1000000; GraphicsCard::testNow = start;
        { Shown shown; QVERIFY(shown.drawn()); QVERIFY(!GraphicsCard::lossSeen()); QVERIFY(stopCard(shown)); }
        GraphicsCard::testForget(true); GraphicsCard::testNow = start + 12000;
        {
            const Since since; Shown shown; auto& card = GraphicsCard::card();
            QTRY_VERIFY_WITH_TIMEOUT(card.message() && card.message()->isExposed(), kWait);
            QVERIFY(card.stopped() && card.incident() && GraphicsCard::lossSeen()); QCOMPARE(since.draws(), 0);
            QTest::keyClick(card.message(), Qt::Key_Return); QCOMPARE(card.message()->label(0), QString("Try again in 48 s"));
            GraphicsCard::testNow += 48000; QTRY_VERIFY_WITH_TIMEOUT(!card.stopped() && messages() == 0, kWait);
            QTRY_VERIFY_WITH_TIMEOUT(shown.window.isSceneGraphInitialized(), kWait); QVERIFY(shown.canvas->photoHeldBack());
            shown.hold(); QVERIFY(shown.drawn()); QTRY_VERIFY_WITH_TIMEOUT(!card.incident(), kWait); // and it ends
        }
        GraphicsCard::testForget(true); GraphicsCard::testNow = start + GraphicsCard::kMinute;
        {
            Shown shown; QVERIFY(shown.drawn()); QVERIFY(!GraphicsCard::card().stopped() && !GraphicsCard::lossSeen()); QCOMPARE(messages(), 0);
            for (int loss = 0; loss < 3; ++loss) { QVERIFY(shown.lose()); QVERIFY(shown.comeBack()); }
        }
        GraphicsCard::testForget(true); GraphicsCard::testNow = start + GraphicsCard::kMinute + 1000; // three before, one after: that makes four
        { Shown shown; QVERIFY(shown.drawn()); QVERIFY(!GraphicsCard::card().stopped()); QVERIFY(shown.lose()); QVERIFY(GraphicsCard::card().stopped()); }
    }
    // What the file says counts only if it can be true. Anything else is no loss.
    void oddTimesAreNoLosses_data() {
        QTest::addColumn<QByteArray>("bytes"); QTest::addColumn<bool>("stops");
        const auto four = [](const char* line) { return QByteArray(line).repeated(4); };
        QTest::newRow("four just now") << four("990000 990000\n") << true;
        QTest::newRow("in the future") << four("1010000 1010000\n") << false;
        QTest::newRow("the computer was restarted since") << four("990000 900000\n") << false;
        QTest::newRow("no numbers") << four("990000 x\n") << false;
        QTest::newRow("cut off") << QByteArray("990000 990000\n990000 990000\n990000 990000\n9900") << false;
        QTest::newRow("too many") << QByteArray("990000 990000\n").repeated(5) << false;
        QTest::newRow("much too long") << QByteArray("990000 990000\n").repeated(4) + QByteArray(5000, '\n') << false;
        QTest::newRow("empty") << QByteArray() << false;
    }
    void oddTimesAreNoLosses() {
        QFETCH(QByteArray, bytes); QFETCH(bool, stops);
        const OwnConfig config; const QString path = glancelot::render::lossesFile(); QVERIFY(path.startsWith(config.dir.path()));
        { QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); QCOMPARE(file.write(bytes), qint64(bytes.size())); }
        GraphicsCard::testNow = 1000000; QCOMPARE(GraphicsCard::card().stopped(), stops);
        glancelot::render::writeLosses(path + "/below a file", {{1, 1}}); // can't be written, and nothing happens
        QVERIFY(QFileInfo(path).isFile());
    }
    // The next frame can be on its way before anybody has heard of the loss. It must not show the photo that may have caused it.
    void aFrameBeforeTheNewsHasNoPhoto_data() {
        QTest::addColumn<bool>("further");
        QTest::newRow("first loss") << false; QTest::newRow("second loss") << true;
    }
    void aFrameBeforeTheNewsHasNoPhoto() {
        NEED_A_DESKTOP;
        QFETCH(bool, further);
        Shown shown; QVERIFY(shown.drawn()); auto& card = GraphicsCard::card();
        if (further) { QVERIFY(shown.lose()); QVERIFY(shown.comeBack()); QVERIFY(shown.drawn()); }
        emit shown.window.sceneGraphInvalidated(); emit shown.window.sceneGraphInitialized();
        shown.canvas->update(); (void)shown.window.grabWindow();                      // draws without going back to the event loop
        QCOMPARE(shown.canvas->admittedTextureBytes(), qint64(0));
        QTRY_VERIFY_WITH_TIMEOUT(card.incident() && !shown.watch()->lost(), kWait);
        if (further) { QTRY_VERIFY_WITH_TIMEOUT(shown.canvas->photoHeldBack(), kWait); shown.hold(); } // it stays a suspect
        QVERIFY(shown.drawn()); QVERIFY(!shown.canvas->photoLeftOut());
    }
    // However many windows are open, one loss of the card doesn't stop them. The second one does.
    void fourWindowsFailTogether() {
        NEED_A_DESKTOP;
        Shown windows[]{Shown(1), Shown(2), Shown(3), Shown(4)}; auto& card = GraphicsCard::card();
        GraphicsCard::testFirstWait = kNever / 1000;
        const auto lose = [&] {
            for (auto& window : windows) window.loseWithoutReturn();
            return QTest::qWaitFor([&] { return std::all_of(std::begin(windows), std::end(windows), [](const Shown& window) { return window.watch()->lost(); }); }, kWait);
        };
        for (auto& window : windows) QVERIFY(window.drawn());
        QVERIFY(lose()); QCOMPARE(card.testRounds(), 1); QVERIFY(!card.stopped());
        for (auto& window : windows) QVERIFY(window.comeBack());
        QVERIFY(lose()); QCOMPARE(card.testRounds(), 2); QVERIFY(card.stopped());
    }
    // A window whose device outlived the loss of another one, and then fails as well: that is a loss of its own.
    void aSecondWindowFailsOnItsOwn() {
        NEED_A_DESKTOP;
        Shown one(1), two(2); QVERIFY(one.drawn()); QVERIFY(two.drawn()); auto& card = GraphicsCard::card();
        GraphicsCard::testFirstWait = kNever / 1000;
        const auto outlived = [&] { return two.watch()->testOutlived(); };
        QVERIFY(one.lose()); QTRY_VERIFY_WITH_TIMEOUT(outlived(), kWait);
        QCOMPARE(card.testRounds(), 1);
        QVERIFY(two.lose()); QCOMPARE(card.testRounds(), 2);
        QVERIFY(one.comeBack()); QVERIFY(two.comeBack()); minutePasses();
        two.window.hide(); QTRY_VERIFY_WITH_TIMEOUT(!two.window.isExposed(), kWait);  // hidden during the loss
        QVERIFY(one.lose()); QVERIFY(one.comeBack()); QVERIFY(!outlived());
        two.window.show(); QTRY_VERIFY_WITH_TIMEOUT(outlived(), kWait);
        QVERIFY(two.lose()); QCOMPARE(card.testRounds(), 4); QVERIFY(two.comeBack()); minutePasses();
        QVERIFY(stopCard(one)); QCOMPARE(card.testRounds(), 8); QVERIFY(!outlived());  // right after the pause
        minutePasses(); QTest::keyClick(GraphicsCard::message(), Qt::Key_Return); QTRY_VERIFY_WITH_TIMEOUT(outlived(), kWait);
        QVERIFY(two.lose()); QCOMPARE(card.testRounds(), 9); QVERIFY(one.comeBack()); QVERIFY(two.comeBack()); minutePasses();
        const auto news = [](Shown& shown) { shown.loseWithoutReturn(); QCoreApplication::sendPostedEvents(shown.watch(), QEvent::MetaCall); };
        news(one); QCOMPARE(card.testRounds(), 10);                                    // the frame that it was asked for never ends
        GraphicsCard::testNow += 2000; news(two); QCOMPARE(card.testRounds(), 11);
    }
    void aDestroyedWindowHasFailedToo() {
        NEED_A_DESKTOP;
        auto gone = std::make_unique<Shown>(1); QVERIFY(gone->drawn()); auto& card = GraphicsCard::card();
        gone->loseWithoutReturn(); QCOMPARE(card.testRounds(), 0); gone.reset(); QCOMPARE(card.testRounds(), 1);
        { QQuickWindow young; GraphicsWatch::follow(&young); GraphicsCard::testLost = true; emit young.sceneGraphInvalidated(); } // nobody has heard of its device yet
        QCOMPARE(card.testRounds(), 2);
    }
    // What could not be written down comes with the next loss.
    void theFileIsWrittenLater() {
        NEED_A_DESKTOP;
        const OwnConfig config; const QString path = glancelot::render::lossesFile(); QVERIFY(path.startsWith(config.dir.path()));
        QVERIFY(QDir().mkpath(path)); // a folder is in its place
        Shown shown; QVERIFY(shown.drawn()); auto& card = GraphicsCard::card();
        QVERIFY(shown.lose()); card.testWritten(); QVERIFY(QFileInfo(path).isDir()); QVERIFY(QDir().rmdir(path));
        QVERIFY(shown.comeBack()); QVERIFY(shown.lose()); card.testWritten(); QCOMPARE(glancelot::render::readLosses(path, 4).size(), size_t(2));
    }
    // The message is whole on the screen, and goes to another window when its own one can't be seen any more.
    void theMessageStaysInView() {
        NEED_A_DESKTOP;
        Shown one(1), two(2); QVERIFY(one.drawn()); QVERIFY(two.drawn());
        one.window.setPosition(-250, -150); QTRY_VERIFY_WITH_TIMEOUT(one.window.x() == -250, kWait);
        QVERIFY(stopCard(one)); const QPointer<GraphicsMessage> first = GraphicsCard::message();
        const QRect screen = one.window.screen()->availableGeometry();
        QTRY_VERIFY_WITH_TIMEOUT(first && screen.contains(QRect(first->position(), first->size())), kWait);
        QVERIFY(first->transientParent() == &one.window); QTest::keyClick(first.data(), Qt::Key_Return);
        one.window.hide();
        QTRY_VERIFY_WITH_TIMEOUT(GraphicsCard::message() && GraphicsCard::message()->isVisible() && GraphicsCard::message()->transientParent() == &two.window, kWait);
        QCOMPARE(messages(), 1); QVERIFY(!GraphicsCard::message()->available(0)); // the pause goes on
    }
    // The card holds long enough to be believed each time, and the photo draws without anybody there. It is found all the same.
    void anAnimationThatStopsTheCardLater() {
        NEED_A_DESKTOP;
        Shown shown; QVERIFY(shown.drawn()); auto& card = GraphicsCard::card();
        int losses = 0;
        while (!shown.canvas->photoLeftOut()) {
            QVERIFY(losses < 4); QVERIFY(shown.lose()); ++losses;
            QVERIFY(shown.comeBack()); shown.hold(); QTRY_VERIFY_WITH_TIMEOUT(!card.incident(), kWait); // its photo is back by then
            shown.canvas->setImage(picture(kView, 10 + losses)); QVERIFY(shown.canvas->photoLeftOut() || shown.drawn()); // the next frame
            GraphicsCard::testNow += 5000;
        }
        QCOMPARE(losses, 3); QCOMPARE(messages(), 0);
        shown.canvas->setPhoto(named(2)); QVERIFY(shown.drawn());
    }
    void aPhotoThatStopsTheCardIsLeftAlone() {
        NEED_A_DESKTOP;
        Shown shown; QVERIFY(shown.drawn()); auto& card = GraphicsCard::card(); auto* canvas = shown.canvas; const Steps steps;
        const auto nothing = [&] { return canvas->admittedTextureBytes() == 0; };
        QVERIFY(shown.lose()); QVERIFY(shown.comeBack()); QVERIFY(shown.drawn());     // the first loss blames nobody
        QVERIFY(shown.lose()); QVERIFY(shown.comeBack());
        QTRY_VERIFY_WITH_TIMEOUT(nothing(), kWait); QVERIFY(canvas->photoHeldBack()); // the second: the window comes back without it
        shown.hold(); QVERIFY(shown.drawn());                                         // the card holds: the photo is tried
        QVERIFY(shown.lose()); QVERIFY(canvas->photoLeftOut());
        QVERIFY(shown.comeBack()); shown.hold();
        QTRY_VERIFY_WITH_TIMEOUT(!card.incident(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(nothing(), kWait); QCOMPARE(canvas->rendererError(), QString());
        canvas->setPhoto(named(2)); QVERIFY(!canvas->photoLeftOut()); QVERIFY(shown.drawn()); // another photo goes on
        canvas->setPhoto(named(1)); QVERIFY(canvas->photoLeftOut()); QTRY_VERIFY_WITH_TIMEOUT(nothing(), kWait);
        canvas->setImage(picture(kView, 3)); QVERIFY(canvas->photoLeftOut());         // a frame of its animation
        canvas->setPhoto(named(1)); minutePasses();
        canvas->tryPhotoAgain(); QVERIFY(!canvas->photoLeftOut()); QVERIFY(shown.drawn());
        QVERIFY(shown.lose()); QVERIFY(canvas->photoLeftOut()); QVERIFY(shown.comeBack()); // asked for: one loss is enough
        canvas->tryPhotoAgain(); QVERIFY(shown.drawn()); shown.hold();
        QTRY_VERIFY_WITH_TIMEOUT(!card.incident(), kWait); QVERIFY(!canvas->photoLeftOut()); QVERIFY(shown.drawn());
    }
    void anInnocentPhotoComesBack_data() {
        QTest::addColumn<bool>("again");
        QTest::newRow("the card holds without it") << false;
        QTest::newRow("the card goes again without it") << true;
    }
    void anInnocentPhotoComesBack() {
        NEED_A_DESKTOP;
        QFETCH(bool, again);
        Shown shown; QVERIFY(shown.drawn());
        QVERIFY(shown.lose()); QVERIFY(shown.comeBack()); QVERIFY(shown.lose());
        {
            const Steps steps;
            QVERIFY(shown.comeBack()); QTRY_COMPARE_WITH_TIMEOUT(shown.canvas->admittedTextureBytes(), qint64(0), kWait);
        }
        if (again) { QVERIFY(shown.lose()); QVERIFY(!shown.canvas->photoHeldBack()); QVERIFY(shown.comeBack()); QVERIFY(shown.drawn()); }
        shown.hold();
        QTRY_VERIFY_WITH_TIMEOUT(!GraphicsCard::card().incident(), kWait);
        QVERIFY(shown.drawn()); QVERIFY(!shown.canvas->photoLeftOut()); QCOMPARE(messages(), 0);
    }
    // Two windows that lose the card together have lost it once. A minute lies between the losses, so the limit stays out of it. The active window's photo is tried first, and only the photo that
    // stops the card is left out.
    void onlyOneOfTwoPhotosIsLeftOut() {
        NEED_A_DESKTOP;
        Shown bad(1), good(2); QVERIFY(good.drawn()); QVERIFY(bad.drawn()); QVERIFY(activated(good.window)); auto& card = GraphicsCard::card(); const Steps steps;
        const auto loseBoth = [&] { minutePasses(); good.loseWithoutReturn(); bad.loseWithoutReturn(); return QTest::qWaitFor([&] { return good.watch()->lost() && bad.watch()->lost(); }, kWait); };
        const auto bothBack = [&] { return good.comeBack() && bad.comeBack(); };
        const auto bytes = [](const Shown& one) { return one.canvas->admittedTextureBytes(); };
        QVERIFY(loseBoth()); QVERIFY(bothBack()); QVERIFY(good.drawn()); QVERIFY(bad.drawn());
        QVERIFY(loseBoth()); QVERIFY(bothBack());
        QTRY_VERIFY_WITH_TIMEOUT(bytes(good) == 0 && bytes(bad) == 0, kWait);
        good.hold(); QVERIFY(good.drawn()); QVERIFY(bad.canvas->photoWaiting()); QCOMPARE(bytes(bad), qint64(0));
        good.hold(); QVERIFY(bad.drawn());
        QVERIFY(loseBoth()); QVERIFY(bad.canvas->photoLeftOut()); QVERIFY(!good.canvas->photoLeftOut());
        QVERIFY(bothBack()); good.hold();
        QTRY_VERIFY_WITH_TIMEOUT(!card.incident(), kWait); QVERIFY(good.drawn());
        QTRY_COMPARE_WITH_TIMEOUT(bytes(bad), qint64(0), kWait);
        QCOMPARE(messages(), 0);
    }
    // Qt ends the program when a window gets no device and nobody listens. Every window is watched before it is shown.
    void aWindowWithoutADevice() {
        NEED_A_DESKTOP;
        QVERIFY(Shown().drawn()); // a window of the program has worked
        QQuickWindow plain; plain.setGeometry(0, 0, 200, 100); plain.create(); // like a panel: without a canvas
        auto* watch = GraphicsWatch::of(&plain); QVERIFY(watch);
        plain.show(); QTRY_VERIFY_WITH_TIMEOUT(plain.isExposed() && plain.isSceneGraphInitialized(), kWait);
        GraphicsCard::testLost = false; emit plain.sceneGraphInvalidated(); // it never had a device
        emit plain.sceneGraphError(QQuickWindow::ContextNotAvailable, "played");
        QTRY_VERIFY_WITH_TIMEOUT(watch->failure() && watch->failure()->isExposed(), kWait);
        QCOMPARE(watch->failure()->words().action, QString("Close the window"));
        QTest::keyClick(watch->failure(), Qt::Key_Escape); QTRY_VERIFY_WITH_TIMEOUT(!watch->failure(), kWait);
        QTest::keyClick(&plain, Qt::Key_Delete); QTRY_VERIFY_WITH_TIMEOUT(watch->failure() && watch->failure()->isExposed(), kWait); // told again
        QCOMPARE(messages(), 1);
        QTest::keyClick(watch->failure(), Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(!plain.isVisible(), kWait); QTRY_VERIFY_WITH_TIMEOUT(!watch->failure(), kWait);

        GraphicsCard::testNeverWorked = true; // the very first window of the program
        plain.show(); emit plain.sceneGraphError(QQuickWindow::ContextNotAvailable, "played");
        QTRY_VERIFY_WITH_TIMEOUT(watch->failure(), kWait);
        QCOMPARE(watch->failure()->words().action, QString("Close Glancelot"));
        emit plain.sceneGraphInitialized(); QTRY_VERIFY_WITH_TIMEOUT(!watch->failure(), kWait);
    }
    void glancelotClosesFromTheMessage_data() {
        QTest::addColumn<bool>("first"); QTest::addColumn<QList<int>>("keys");
        QTest::newRow("no device at the start, button") << true << QList<int>{Qt::Key_Return};
        QTest::newRow("no device at the start, Escape") << true << QList<int>{Qt::Key_Escape};
        QTest::newRow("while the card gets its pause") << false << QList<int>{Qt::Key_Tab, Qt::Key_Return};
    }
    void glancelotClosesFromTheMessage() {
        NEED_A_DESKTOP;
        QFETCH(bool, first); QFETCH(QList<int>, keys);
        Shown shown; QVERIFY(shown.drawn());
        if (first) {
            GraphicsCard::testNeverWorked = true; emit shown.window.sceneGraphError(QQuickWindow::ContextNotAvailable, "played");
            QTRY_VERIFY_WITH_TIMEOUT(shown.watch()->failure(), kWait);
        } else { QVERIFY(stopCard(shown)); QTest::keyClick(GraphicsCard::message(), Qt::Key_Return); } // Try again
        auto* message = first ? shown.watch()->failure() : GraphicsCard::message();
        QTimer::singleShot(0, message, [message, keys] { for (const int key : keys) QTest::keyClick(message, Qt::Key(key)); });
        QTimer::singleShot(kWait, &shown.window, [] { QCoreApplication::exit(99); });
        QCOMPARE(QCoreApplication::exec(), first ? 1 : 0);
    }
    // Who presses "Try again" twice, or goes on pressing it, doesn't close the app by that.
    void nothingClosesDuringThePause() {
        NEED_A_DESKTOP;
        Shown shown; QVERIFY(shown.drawn()); QVERIFY(stopCard(shown));
        const QPointer<GraphicsMessage> open = GraphicsCard::message(); auto* message = open.data();
        QTimer::singleShot(0, message, [message] {
            const QPoint at = message->button(0).center().toPoint();
            QTest::mouseClick(message, Qt::LeftButton, Qt::NoModifier, at); QTest::mouseDClick(message, Qt::LeftButton, Qt::NoModifier, at);
            for (const auto key : {Qt::Key_Return, Qt::Key_Enter, Qt::Key_Space}) QTest::keyClick(message, key);
            QTimer::singleShot(0, message, [] { QCoreApplication::exit(7); }); // unless something has ended it before
        });
        QTimer::singleShot(kWait, &shown.window, [] { QCoreApplication::exit(99); });
        QCOMPARE(QCoreApplication::exec(), 7);
        QVERIFY(open && message->isVisible() && shown.window.isVisible()); QCOMPARE(messages(), 1); QVERIFY(GraphicsCard::card().stopped());
        QCOMPARE(message->chosen(), 0); auto* button = message->accessibleRoot()->child(1);
        QVERIFY(button->state().disabled && button->state().focusable); QCOMPARE(button->text(QAccessible::Name), QString("Try again in 60 s"));
        QVERIFY(message->available(1)); QVERIFY(!message->accessibleRoot()->child(2)->state().disabled);
    }
};

// The app's own windows. A program run of its own, so that each one ends well inside its limit.
class RenderReuseAppTests : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        NEED_A_DESKTOP; // for all of them
        setUp();
    }
    void cleanup() { GraphicsCard::testForget(); }

    // The question of the window can't be seen, so the message says what closing does, and closing asks nothing more. The files are
    // generated, and both folders are inside one that the test made. The trash of the test moves nothing.
    void closingWhileFilesAreMoved_data() {
        QTest::addColumn<bool>("trash"); QTest::addColumn<bool>("tries"); QTest::addColumn<bool>("slow");
        QTest::newRow("to another folder") << false << false << false;
        QTest::newRow("to the trash, which refuses") << true << false << false;
        QTest::newRow("while the app still tries") << false << true << false;
        QTest::newRow("the warning comes by itself") << false << false << true;
    }
    void closingWhileFilesAreMoved() {
        QFETCH(bool, trash); QFETCH(bool, tries); QFETCH(bool, slow);
        const OwnConfig config; const QTemporaryDir root; QVERIFY(config.dir.isValid() && root.isValid());
        const QString from = root.filePath("work/from"), to = root.filePath("work/to"), name = from + "/a.jpg"; const QByteArray bytes(300000, 'g');
        QVERIFY(QDir().mkpath(from) && QDir().mkpath(to));
        { QFile file(name); QVERIFY(file.open(QIODevice::WriteOnly)); QCOMPARE(file.write(bytes), qint64(bytes.size())); }
        QSemaphore held{0}, goOn{0}; using glancelot::copy_safety::FaultPoint;
        const auto wait = [&] { held.release(); goOn.acquire(); goOn.release(); };
        const auto noHook = qScopeGuard([] { glancelot::copy_safety::setFaultHookForTesting({}); });
        glancelot::copy_safety::setFaultHookForTesting([&](FaultPoint point, const QString&, qint64) {
            if (point == FaultPoint::AfterChunk) wait();
            return point == FaultPoint::BeforeRename; // so that the move copies, as to another drive
        });
        struct Refusing final : glancelot::TrashBackend {
            std::function<void()> first;
            glancelot::DeleteResult moveToTrash(const glancelot::MutationTarget& target) override { first(); return {target.path, glancelot::DeleteOutcome::Denied, {}}; }
        };
        auto refusing = std::make_unique<Refusing>(); refusing->first = wait;
        Harness h(std::move(refusing)); QVERIFY(h.window); const auto letGo = qScopeGuard([&] { goOn.release(); });
        h.viewer.setTextScale(2);
        Shown other; QVERIFY(other.drawn()); QTRY_VERIFY_WITH_TIMEOUT(h.window->isExposed(), kWait);
        auto* flow = h.object("transferFlow"); auto* bin = h.object("deleteFlow"); QVERIFY(flow && bin);
        const QVariant files{QStringList{name}};
        if (trash) {
            QVERIFY(QMetaObject::invokeMethod(bin, "request", Q_ARG(QVariant, files), Q_ARG(QVariant, QVariant(QString("grid"))), Q_ARG(QVariant, QVariant(from))));
            QTRY_COMPARE_WITH_TIMEOUT(bin->property("phase").toString(), QString("confirm"), kWait);
            QVERIFY(QMetaObject::invokeMethod(bin, "confirmPlan"));
        } else {
            QVERIFY(QMetaObject::invokeMethod(flow, "markCut", Q_ARG(QVariant, files)));
            QVERIFY(QMetaObject::invokeMethod(flow, "paste", Q_ARG(QVariant, QVariant(to))));
        }
        QTRY_VERIFY_WITH_TIMEOUT(held.available() > 0, kWait);
        if (tries) { // no message yet, and the window is frozen
            GraphicsCard::testFirstWait = kNever / 1000; emit h.window->sceneGraphInvalidated();
            QTRY_VERIFY_WITH_TIMEOUT(GraphicsWatch::of(h.window)->lost(), kWait); QVERIFY(GraphicsCard::card().trying() && !GraphicsCard::message());
        } else QVERIFY(stopCard(other));
        const auto says = [] { auto* message = GraphicsCard::message(); return message && message->isVisible() ? message->words().text.section('\n', -1) : QString(); };
        const QString moving = trash ? QString("Files are still being moved to the %1. Closing stops that safely.").arg(bin->property("trashName").toString())
                                     : QString("Files are still being moved. Closing stops that safely.");
        if (!tries) {
            QTRY_COMPARE_WITH_TIMEOUT(says(), moving, kWait);
            auto* message = GraphicsCard::message(); QCOMPARE(message->font().pixelSize(), 26); // as large as the app's own text
            const QRectF all(QPointF(), message->size()); QVERIFY(all.contains(message->button(0)) && all.contains(message->button(1)) && !message->button(0).intersects(message->button(1)));
        }
        QString phase, stopping, warning, problem; bool stays = false;
        QTimer::singleShot(0, &other.window, [&] {
            if (tries) h.window->close(); else clickButton(GraphicsCard::message(), 1);
            phase = flow->property("closePhase").toString(); stopping = says();
            if (stopping.isEmpty()) { QCoreApplication::exit(98); return; }
            if (!tries) QTest::keyClick(GraphicsCard::message(), Qt::Key_Escape);
            if (slow) flow->setProperty("stopIsSlow", true); else h.window->close(); // the drive doesn't answer, or the user closes again
            warning = says(); stays = h.window->isVisible(); // the message is back
            goOn.release();
            if (!trash) return;                                                       // the window closes by itself
            (void)QTest::qWaitFor([&] { return says().startsWith("Some files had a problem."); }, kWait);
            problem = says();
            (void)QTest::qWaitFor([&] { h.window->close(); return !h.window->isVisible(); }, kWait); // not before it can be read
        });
        connect(h.window, &QWindow::visibleChanged, &other.window, [](bool visible) { if (!visible) QCoreApplication::exit(7); });
        QTimer::singleShot(2 * kWait, &other.window, [] { QCoreApplication::exit(99); });
        QCOMPARE(QCoreApplication::exec(), 7);
        QCOMPARE(phase, QString("stopping")); QCOMPARE(stopping, QString("Finishing the current step first. Close again to stop waiting."));
        QVERIFY(stays); QVERIFY2(warning.startsWith("The current step isn't finished."), qPrintable(warning));
        QCOMPARE(!problem.isEmpty(), trash); QVERIFY(!h.viewer.copyMoveService()->active() && !h.fileOperations.busy());
        QCOMPARE(QDir(to).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot), QStringList());
        QFile file(name); QVERIFY(file.open(QIODevice::ReadOnly)); QCOMPARE(file.readAll(), bytes);
    }
    // A window that outlived the losses of another one has a device and could draw. Its spinner doesn't make it, until the card goes
    // on. Before the first loss it turns on the render thread. The place: the metadata panel while it loads.
    void aSpinnerStandsStill() {
        const OwnConfig config;
        Harness h; QVERIFY(h.window); h.window->resize(1000, 700); Shown other; QVERIFY(other.drawn()); QTRY_VERIFY_WITH_TIMEOUT(h.window->isExposed(), kWait);
        h.layout.setVisible("metadata", true); h.viewer.setMetadataVisible(true);
        auto* panel = h.window->findChild<QQuickItem*>("metadataHud"); QVERIFY(panel); QTRY_VERIFY_WITH_TIMEOUT(panel->isVisible(), kWait);
        panel->setProperty("model", QVariantMap{{"loading", true}, {"hasMetadata", false}, {"hasGps", false}, {"count", 0}, {"cameraSummary", ""}, {"exposureSummary", ""},
            {"dimensionsSummary", ""}, {"locationSummary", ""}, {"categoryFilter", "All"}, {"searchFilter", ""}}); // takes the place of the real one, which is done at once
        auto* spinner = ::named(h.window, "metadataLoading"); QVERIFY(spinner); QTRY_VERIFY_WITH_TIMEOUT(spinner->isVisible(), kWait);
        const auto turns = [spinner](const char* kind) {
            const auto all = spinner->findChildren<QObject*>();
            return std::any_of(all.begin(), all.end(), [kind](const QObject* one) { return one->inherits(kind) && one->property("running").toBool(); });
        };
        QVERIFY(turns("QQuickRotationAnimator") && !turns("QQuickRotationAnimation"));
        std::atomic<int> frames{0}; const auto counting = connect(h.window, &QQuickWindow::frameSwapped, this, [&] { ++frames; }, Qt::DirectConnection);
        const auto stop = qScopeGuard([&] { disconnect(counting); });
        QTRY_VERIFY_WITH_TIMEOUT(frames > 10, kWait);
        QVERIFY(other.lose()); QVERIFY(!turns("QQuickRotationAnimator") && turns("QQuickRotationAnimation")); QVERIFY(other.comeBack());
        minutePasses();
        QVERIFY(stopCard(other)); QVERIFY(h.window->isSceneGraphInitialized());
        int last = -1; // a frame may be on its way
        QVERIFY(QTest::qWaitFor([&] { const int now = frames; if (now == last) return true; last = now; QTest::qWait(500); return false; }, kWait)); // sleep-ok: one look at the frames every half second
        minutePasses(); QTest::keyClick(GraphicsCard::message(), Qt::Key_Return); // Try again
        QVERIFY(!GraphicsCard::card().stopped()); QTRY_VERIFY_WITH_TIMEOUT(frames > last + 10, kWait);
    }

    // The shipped window and the real decoder: a still photo draws nothing, steps of one size reuse everything, and a card that
    // went away while the window was hidden brings the photo back without a new decode.
    void theShippedWindow() {
        const OwnConfig config;
        Decodes decodes; const Media media(5, QSize(1500, 1000)); const QString unseen = media.path(4);
        Harness h; QVERIFY(h.window); h.window->resize(900, 600);
        const Since start; QVERIFY(openFolder(h, media)); focusCanvas(h);
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageFinal() && start.uploads() > 0, kWait); // the bytes are admitted before the pipeline is made
        for (int index = 1; index < 4; ++index) {
            const Since since;
            QVERIFY(QMetaObject::invokeMethod(h.window, "invoke", Q_ARG(QVariant, QVariant("next"))));
            QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(h.viewer.filePath()).fileName() == QFileInfo(media.path(index)).fileName() && h.viewer.imageReady() && h.viewer.imageFinal() && since.uploads() > 0, kWait);
            QCOMPARE(since.pipelines(), 0); QVERIFY2(since.textures() <= 1, qPrintable(QString::number(since.textures())));
        }
        QTRY_VERIFY_WITH_TIMEOUT(!h.window->property("hudVisible").toBool(), kWait);
        std::atomic<int> frames{0}; const auto counting = connect(h.window, &QQuickWindow::frameSwapped, this, [&] { ++frames; }, Qt::DirectConnection);
        int last = -1; // the bars have faded when half a second brings no frame
        QVERIFY(QTest::qWaitFor([&] { const int now = frames; if (now == last) return true; last = now; QTest::qWait(500); return false; }, kWait)); // sleep-ok: one look at the frames every half second
        frames = 0; const Since since;
        QTest::qWait(2000); // sleep-ok: a still photo draws no frame for 2 seconds
        QCOMPARE(frames.load(), 0); QCOMPARE(since.draws(), 0);
        disconnect(counting);

        h.canvas()->zoomTo(2); h.canvas()->panBy(30, 20);
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageFinal() && !h.canvas()->photo().isScaled(), kWait); // every pixel is there
        const QString photo = h.viewer.filePath(); const int decoded = decodes.of(photo); QVERIFY(decoded > 0);
        comesBackAfterAHiddenLoss(*h.window, *h.canvas());
        if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageFinal(), kWait); // a new decode would have to end first
        QVERIFY(QMetaObject::invokeMethod(h.window, "invoke", Q_ARG(QVariant, QVariant("next"))));
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(h.viewer.filePath()).fileName() == QFileInfo(unseen).fileName() && h.viewer.imageReady() && h.viewer.imageFinal(), kWait);
        QCOMPARE(decodes.of(photo), decoded); QVERIFY(decodes.of(unseen) > 0); // it still counts
    }
    // A photo is pinned while no device can be made: the reference window gets another window for each try, and the one that
    // works shows the photo.
    void aReferenceWindowWithoutADevice() {
        const OwnConfig config;
        const Media media(1, QSize(600, 400)); Harness h; QVERIFY(h.window);
        h.theme.setMode("light");
        QVERIFY(openFolder(h, media)); QTRY_VERIFY_WITH_TIMEOUT(h.canvas()->admittedTextureBytes() > 0, kWait);
        GraphicsCard::testFirstWait = 20; GraphicsCard::testHolds = kNever;
        const auto reference = [&] { return h.window->findChild<QQuickWindow*>("referenceWindow"); };
        const auto shows = [&] { auto* canvas = h.window->findChild<ImageCanvas*>("referenceCanvas"); return canvas && canvas->admittedTextureBytes() > 0; };
        QVERIFY(reference());
        h.viewer.trigger("reference-pin");
        int failed = 0;
        while (!GraphicsCard::message()) {
            QTRY_VERIFY_WITH_TIMEOUT(shows(), kWait);
            const QPointer<QQuickWindow> window = reference(); QVERIFY(GraphicsWatch::of(window));
            emit window->sceneGraphError(QQuickWindow::ContextNotAvailable, "played"); ++failed;
            QVERIFY(failed <= GraphicsCard::kTries + 1);
            QTRY_VERIFY_WITH_TIMEOUT(!window || GraphicsCard::message(), kWait);
        }
        QCOMPARE(failed, GraphicsCard::kTries + 1); QCOMPARE(messages(), 1);
        QPointer<GraphicsMessage> message = GraphicsCard::message(); const QPointer<QQuickWindow> last = reference();
        QVERIFY(message->words().text.contains(last->title()));                       // only this window is away
        QVERIFY(!GraphicsWatch::of(h.window)->blind()); QVERIFY(h.canvas()->admittedTextureBytes() > 0);
        QCOMPARE(message->colours().color(QPalette::Window), h.theme.colors().value("surface").value<QColor>()); // the app's theme
        GraphicsCard::testHolds = 20;
        QTest::keyClick(message.data(), Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(!last && reference() && reference()->isVisible() && shows(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!GraphicsCard::card().incident(), kWait);
        QCOMPARE(messages(), 0);
        QVERIFY(reference()->transientParent() == h.window);
    }
    // Where a left-out photo would be stand the reason and the way back. An output for others stays quiet, and the main window says it.
    void theWayBackFromALeftOutPhoto() {
        const OwnConfig config;
        const Media media(2, QSize(600, 400)); Harness h; QVERIFY(h.window);
        QVERIFY(openFolder(h, media)); QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageFinal() && h.canvas()->admittedTextureBytes() > 0, kWait);
        h.viewer.trigger("reference-pin");
        auto* canvas = h.window->findChild<ImageCanvas*>("referenceCanvas"); QVERIFY(canvas);
        QTRY_VERIFY_WITH_TIMEOUT(canvas->admittedTextureBytes() > 0, kWait);
        const Since since; h.viewer.trigger("next");
        QTRY_VERIFY_WITH_TIMEOUT(h.canvas()->testGraphicsName() != canvas->testGraphicsName() && h.viewer.imageFinal() && since.uploads() > 0, kWait);
        const auto blocked = [&](const char* id) {
            QVariant reason; return QMetaObject::invokeMethod(h.window, "commandBlockedReason", Q_RETURN_ARG(QVariant, reason), Q_ARG(QVariant, QVariant(QString::fromLatin1(id)))) && !reason.toString().isEmpty();
        };
        auto* watch = GraphicsWatch::of(h.window); QVERIFY(activated(*h.window)); focusCanvas(h);
        {
            const Steps steps; GraphicsCard::testLost = true; GraphicsCard::testHolds = kNever;
            for (int loss = 0; loss < 2; ++loss) {
                emit h.window->sceneGraphInvalidated(); QTRY_VERIFY_WITH_TIMEOUT(watch->lost(), kWait);
                QVERIFY(h.canvas()->windowIsBlind(h.window));
                emit h.window->sceneGraphInitialized(); QTRY_VERIFY_WITH_TIMEOUT(!watch->lost(), kWait);
            }
            GraphicsCard::testLost = false;
            QVERIFY(h.canvas()->photoHeldBack()); QVERIFY(blocked("delete-current-file") && blocked("rename") && blocked("copy-file")); QVERIFY(!blocked("next"));
            const auto hold = [&] { GraphicsCard::testHolds = 20; emit h.window->sceneGraphInitialized(); };
            hold(); QTRY_VERIFY_WITH_TIMEOUT(canvas->photoWaiting(), kWait);           // the active window's photo is first
            QVERIFY(!h.canvas()->photoHeldBack()); QVERIFY(!blocked("delete-current-file"));
            auto* notice = ::named(canvas->window(), "leftOutPhoto"); auto* button = ::named(canvas->window(), "leftOutPhotoButton"); // one quiet line
            QVERIFY(notice && notice->isVisible() && button && !button->isVisible());
            hold(); QTRY_VERIFY_WITH_TIMEOUT(!canvas->photoHeldBack(), kWait); QVERIFY(!notice->isVisible());
            hold(); QTRY_VERIFY_WITH_TIMEOUT(!GraphicsCard::card().incident(), kWait);
        }
        GraphicsCard::testHolds = 20;
        for (auto* shown : {h.canvas(), canvas}) {
            auto* window = shown->window(); auto* notice = ::named(window, "leftOutPhoto"); auto* button = ::named(window, "leftOutPhotoButton");
            QVERIFY(notice && button && !notice->isVisible());
            GraphicsCard::testLeaveOut(shown->testGraphicsName());
            QVERIFY(::named(window, "leftOutPhotoText")->property("text").toString().contains(QFileInfo(media.path(shown == canvas ? 0 : 1)).fileName()));
            QVERIFY(!blocked("delete-current-file"));                                 // its name is there to see
            QVERIFY(notice->isVisible()); QTRY_COMPARE_WITH_TIMEOUT(shown->admittedTextureBytes(), qint64(0), kWait);
            QVERIFY(activated(*window)); shown->forceActiveFocus();
            QTest::keyClick(window, Qt::Key_Tab); QVERIFY2(button->hasActiveFocus(), qPrintable(window->title())); // it is the next stop of the keyboard
            QTest::keyClick(window, Qt::Key_Return);
            QVERIFY(!notice->isVisible()); QTRY_VERIFY_WITH_TIMEOUT(shown->admittedTextureBytes() > 0, kWait);
            QTRY_VERIFY_WITH_TIMEOUT(!GraphicsCard::card().incident(), kWait);
        }
        glancelot::PresentationWindow output; QSignalSpy told(h.canvas(), &ImageCanvas::silentPhotoLeftOut);
        auto* flow = h.object("deleteFlow"); QVERIFY(flow); flow->setProperty("noticeText", "");
        PhotoImage same = h.canvas()->photo(); output.setPrimaryPhoto(same); output.show();
        QTRY_VERIFY_WITH_TIMEOUT(output.primaryCanvas()->admittedTextureBytes() > 0, kWait);
        QCOMPARE(output.primaryCanvas()->testGraphicsName(), h.canvas()->testGraphicsName());
        GraphicsCard::testLeaveOut(h.canvas()->testGraphicsName()); QCoreApplication::processEvents(); QCOMPARE(told.count(), 0); // the canvas says it
        h.canvas()->tryPhotoAgain();
        output.setPrimaryPhoto(::named(7)); GraphicsCard::testLeaveOut("photo-7");
        QTRY_COMPARE_WITH_TIMEOUT(told.count(), 1, kWait); QVERIFY(flow->property("noticeText").toString().contains("on the other screen"));
        QTRY_COMPARE_WITH_TIMEOUT(output.primaryCanvas()->admittedTextureBytes(), qint64(0), kWait);
        GraphicsCard::testLeaveOut("photo-8");                                        // the output gets a photo before the main window does
        output.setPrimaryPhoto(::named(8)); h.canvas()->setPhoto(::named(8));
        QCoreApplication::processEvents(); QCOMPARE(told.count(), 1);
    }
    void thePresentationWindow() {
        glancelot::PresentationWindow window; window.setGeometry(0, 0, 500, 300);
        window.setOutputColorProfile(QColorSpace(QColorSpace::DisplayP3));
        QTRY_VERIFY_WITH_TIMEOUT(!window.outputColorAtlas().isNull(), kWait);
        window.setComparisonMode(true); window.setPrimaryImage(picture(kView * 2, 1)); window.setSecondaryImage(picture(kView * 2, 3));
        window.show();
        QTRY_COMPARE_WITH_TIMEOUT(window.primaryCanvas()->admittedTextureBytes(), qint64(kView.width()) * kView.height() * 4 * 8, kWait);
        comesBackAfterAHiddenLoss(window, *window.secondaryCanvas());
    }
private:
    // Qt destroys the device of a window that hides, when it is told that neither device nor scene graph has to stay.
    void comesBackAfterAHiddenLoss(QQuickWindow& window, ImageCanvas& canvas) {
        QImage before; QTRY_VERIFY_WITH_TIMEOUT((before = middle(window, canvas), farthest(before, middle(window, canvas)) == 0), kWait);
        const auto view = canvas.viewState(); const auto textures = charged(resource::Ledger::GpuTextures); QVERIFY(textures > 0);
        auto gone = std::make_shared<std::atomic<bool>>(false);
        auto once = std::make_shared<std::atomic<bool>>(false);
        const auto proof = connect(&window, &QQuickWindow::beforeRendering, this, [&window, gone, once] {
            if (!once->exchange(true)) window.rhi()->addCleanupCallback([gone](QRhi*) { *gone = true; });
        }, Qt::DirectConnection);
        window.update(); QTRY_VERIFY_WITH_TIMEOUT(once->load(), kWait); disconnect(proof);
        window.setPersistentGraphics(false); window.setPersistentSceneGraph(false);
        GraphicsCard::testLost = true;
        window.hide(); window.releaseResources();
        QTRY_VERIFY_WITH_TIMEOUT(gone->load(), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(canvas.admittedTextureBytes(), qint64(0), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(GraphicsWatch::of(&window)->lost(), kWait);
        GraphicsCard::testLost = false;
        window.show();
        QTRY_COMPARE_WITH_TIMEOUT(charged(resource::Ledger::GpuTextures), textures, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(farthest(middle(window, canvas), before), 0, kWait);
        QCOMPARE(canvas.viewState(), view); QCOMPARE(canvas.rendererError(), QString());
        QTRY_VERIFY_WITH_TIMEOUT(!GraphicsWatch::of(&window)->lost(), kWait);
        QVERIFY(!GraphicsCard::message());
    }
};

int main(int argc, char** argv) {
    qputenv("QSG_RHI_DISABLE_DISK_CACHE", "1");
    qputenv("QSG_RENDER_LOOP", "threaded"); // as on a user's computer; the basic loop keeps the device of a hidden window
    QQuickWindow::setSceneGraphBackend("rhi"); // without a graphics card Qt would choose its software renderer, which has no canvas
#ifdef Q_OS_WIN
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
#endif
#ifdef RENDER_REUSE_XVFB
    // OpenGL needs an X server. Only this program uses this one, which also ends with it after a crash.
    QProcess server;
    const auto stop = qScopeGuard([&] { if (server.state() != QProcess::NotRunning) { server.kill(); server.waitForFinished(10000); } });
    server.setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGKILL); });
    server.start(QStringLiteral(RENDER_REUSE_XVFB), {"-displayfd", "1", "-screen", "0", "1024x768x24", "-nolisten", "tcp", "-noreset"});
    QByteArray display;
    while (!display.contains('\n') && server.waitForReadyRead(30000)) display += server.readAllStandardOutput();
    if (display.trimmed().isEmpty()) { qCritical("Xvfb did not start: %s", server.readAllStandardError().constData()); return 1; }
    qputenv("DISPLAY", ":" + display.trimmed()); qputenv("QT_QPA_PLATFORM", "xcb"); qputenv("LIBGL_ALWAYS_SOFTWARE", "1");
#endif
    const QTemporaryDir config; // a played loss is written down too
    if (!config.isValid()) return 1;
    qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
    QGuiApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    if (qgetenv("RENDER_REUSE_PART") == "app") { RenderReuseAppTests tests; return QTest::qExec(&tests, argc, argv); }
    RenderReuseTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "render_reuse_tests.moc"
