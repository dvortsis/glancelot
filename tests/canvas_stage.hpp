#pragma once
// For the programs that draw a canvas with the graphics card and read its pixels back (render_reuse_tests, output_colour_tests). They
// define GLANCELOT_CANVAS_TESTING and GLANCELOT_FS_WATCH_TESTING.
#include "fs_monitor.hpp"
#include "image_canvas.hpp"
#include <QFileInfo>
#include <QProcess>
#include <QQuickGraphicsConfiguration>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <QQuickWindow>
#include <private/qquickrendercontrol_p.h>
#include <rhi/qrhi.h>
#include <algorithm>
#include <cstdlib>
#include <map>
#include <memory>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace {
constexpr int kWait = 20000;
constexpr QSize kView(300, 200);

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

int farthest(const QImage& one, const QImage& two) { // the largest difference of one channel anywhere
    if (one.size() != two.size() || one.isNull()) return 256;
    int most = 0;
    for (int y = 0; y < one.height(); ++y) for (int i = 0; i < one.width() * 4; ++i) most = std::max(most, std::abs(one.constScanLine(y)[i] - two.constScanLine(y)[i]));
    return most;
}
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
}

// Windows shows a window only in the session of somebody who is signed in at its desktop. A program that is started over SSH or by a
// service can make windows, but they never show, and nothing is ever drawn in them. It asks for the session and not whether something
// was drawn, so that on a desktop, where the gate runs, a window that stays empty is a failure.
[[maybe_unused]] static bool hasDesktop() {
#ifdef Q_OS_WIN
    DWORD session = 0; USEROBJECTFLAGS station{};
    return ProcessIdToSessionId(GetCurrentProcessId(), &session) && session != 0
        && GetUserObjectInformationW(GetProcessWindowStation(), UOI_FLAGS, &station, sizeof(station), nullptr) && (station.dwFlags & WSF_VISIBLE);
#else
    return true; // it has an X server of its own
#endif
}
#define NEED_A_DESKTOP if (!hasDesktop()) QSKIP("No window can be shown in this session. Run it on the desktop of the machine, as the gate does.")
