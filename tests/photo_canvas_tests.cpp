// D1A: the canvas swaps a scaled photo for its full detail without a jump in position, orientation, size or colour, and
// without touching the view. Frames are drawn off screen and read back.
#include <QtTest>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <QQuickWindow>
#include <QQuickItem>
#include <rhi/qrhi.h>
#include <cmath>
#include <memory>
#include "image_canvas.hpp"

using glancelot::DecodeTier;
using glancelot::PhotoImage;

// Windows always has a graphics device, at least the one that Windows itself emulates. A Linux container may have none.
#ifdef Q_OS_WIN
#define NO_DEVICE() QFAIL("No graphics device for drawing off screen.")
#else
#define NO_DEVICE() QSKIP("No graphics device for drawing off screen.")
#endif

namespace {
constexpr QSize kWhole(4000,3000), kScaled(2000,1500);

// Different patches in every corner, a gradient, and dark lines on known positions: a mirror, a turn or a shift shows.
QImage photo(QSize size) {
    QImage image(size,QImage::Format_RGBA8888);
    static const QColor patches[2][3]={{Qt::red,Qt::green,QColor(40,90,200)},{Qt::yellow,QColor(128,128,128),Qt::magenta}};
    for(int y=0;y<size.height();++y) {
        auto* line=image.scanLine(y);
        for(int x=0;x<size.width();++x) {
            const double u=(x+.5)/size.width(),v=(y+.5)/size.height();
            const QColor& c=patches[int(v*2)][int(u*3)];
            const double shade=(u*30+v*30)+(std::abs(u-.23)<.004||std::abs(v-.71)<.004?90:0);
            const int parts[3]={c.red(),c.green(),c.blue()};
            for(int i=0;i<3;++i)line[x*4+i]=uchar(qBound(0.0,parts[i]-shade,255.0));
            line[x*4+3]=255;
        }
    }
    return image;
}
struct Difference { double mean{}; int patch{}; };
// `patch` is the largest difference of a channel after averaging 16 by 16 pixels: what an eye could notice.
Difference difference(const QImage& a,const QImage& b) {
    Difference result;double sum=0;
    for(int y=0;y+16<=a.height();y+=16)for(int x=0;x+16<=a.width();x+=16)for(int channel=0;channel<3;++channel) {
        int one=0,two=0;
        for(int j=0;j<16;++j)for(int i=0;i<16;++i) {
            const int p=a.constScanLine(y+j)[(x+i)*4+channel],q=b.constScanLine(y+j)[(x+i)*4+channel];
            one+=p;two+=q;sum+=std::abs(p-q);
        }
        result.patch=qMax(result.patch,std::abs(one-two)/256);
    }
    result.mean=sum/(double(a.width()/16*16)*(a.height()/16*16)*3);
    return result;
}

class Stage {
public:
    QQuickRenderControl control;
    std::unique_ptr<QQuickWindow> window;
    ImageCanvas* canvas{};
    bool ready{};
    Stage(QSize pixels,qreal scale) : size(pixels) {
        window=std::make_unique<QQuickWindow>(&control);
        window->setGeometry(0,0,int(std::lround(pixels.width()/scale)),int(std::lround(pixels.height()/scale)));
        window->contentItem()->setSize(window->size());
        if(!control.initialize())return;
        rhi=window->rhi();
        texture.reset(rhi->newTexture(QRhiTexture::RGBA8,size,1,QRhiTexture::RenderTarget|QRhiTexture::UsedAsTransferSource));
        if(!texture->create())return;
        depth.reset(rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil,size,1));
        if(!depth->create())return;
        QRhiTextureRenderTargetDescription description{QRhiColorAttachment(texture.get())};
        description.setDepthStencilBuffer(depth.get());
        target.reset(rhi->newTextureRenderTarget(description));
        pass.reset(target->newCompatibleRenderPassDescriptor());target->setRenderPassDescriptor(pass.get());
        if(!target->create())return;
        auto quick=QQuickRenderTarget::fromRhiRenderTarget(target.get());quick.setDevicePixelRatio(scale);
        window->setRenderTarget(quick);
        canvas=new ImageCanvas(window->contentItem());
        canvas->setSize(QSizeF(pixels.width()/scale,pixels.height()/scale));
        ready=true;
    }
    ~Stage(){delete canvas;window.reset();}
    QImage draw() {
        QCoreApplication::processEvents();
        QRhiReadbackResult result;
        control.polishItems();control.beginFrame();control.sync();control.render();
        auto* batch=rhi->nextResourceUpdateBatch();
        batch->readBackTexture(QRhiReadbackDescription(texture.get()),&result);
        control.commandBuffer()->resourceUpdate(batch);
        control.endFrame();
        if(rhi->isRecordingFrame()||result.data.isEmpty())rhi->finish();
        QImage frame=QImage(reinterpret_cast<const uchar*>(result.data.constData()),result.pixelSize.width(),result.pixelSize.height(),QImage::Format_RGBA8888).copy();
        return rhi->isYUpInFramebuffer()?frame.mirrored():frame;
    }
private:
    QSize size;
    QRhi* rhi{};
    std::unique_ptr<QRhiTexture> texture;
    std::unique_ptr<QRhiRenderBuffer> depth;
    std::unique_ptr<QRhiTextureRenderTarget> target;
    std::unique_ptr<QRhiRenderPassDescriptor> pass;
};
// Scaled from the whole one, as the decoder does it.
PhotoImage scaled(quint64 revision=1){static const QImage pixels=photo(kWhole).scaled(kScaled,Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_RGBA8888);return {pixels.copy(),kWhole,7,revision,DecodeTier::Fit};}
PhotoImage whole(quint64 revision=1){static const QImage pixels=photo(kWhole);return {pixels.copy(),kWhole,7,revision,DecodeTier::Full};}
}

class PhotoCanvasTests : public QObject {
    Q_OBJECT
private slots:
    void theSwapDoesNotShow_data() {
        QTest::addColumn<qreal>("scale");QTest::addColumn<int>("turns");
        for(const qreal scale:{1.0,1.25,2.0})for(const int turns:{0,1})
            QTest::addRow("%d %%, %s",int(scale*100),turns?"turned":"upright")<<scale<<turns;
    }
    void theSwapDoesNotShow() {
        QFETCH(qreal,scale);QFETCH(int,turns);
        Stage stage({1600,1000},scale);
        if(!stage.ready)NO_DEVICE();
        stage.canvas->setPhoto(scaled());
        for(int i=0;i<turns;++i)stage.canvas->rotateClockwise();
        const auto fit=stage.draw();
        QCOMPARE(stage.canvas->rendererError(),QString());
        QVERIFY2(difference(fit,QImage(fit.size(),QImage::Format_RGBA8888)).mean>20,"nothing was drawn");
        const auto view=stage.canvas->viewState();
        QCOMPARE(view.value("sourceWidth").toInt(),kWhole.width());
        // At rest the full photo arrives without a single pixel changing on screen.
        stage.canvas->setPhoto(whole());
        QCOMPARE(stage.draw(),fit);
        QCOMPARE(stage.canvas->viewState(),view);QCOMPARE(stage.canvas->image().size(),kWhole);
        QCOMPARE(stage.canvas->admittedTextureBytes(),qint64(kScaled.width())*kScaled.height()*4);
        // Drawn from the full pixels, the photo has the same place, size and colours.
        Stage other({1600,1000},scale);QVERIFY(other.ready);
        other.canvas->setPhoto(whole());
        for(int i=0;i<turns;++i)other.canvas->rotateClockwise();
        const auto full=other.draw();
        QCOMPARE(other.canvas->viewState(),view);
        const auto change=difference(fit,full);
        QVERIFY2(change.mean<=0.5&&change.patch<=10,qPrintable(QString("mean %1, patch %2").arg(change.mean).arg(change.patch)));
        // The measure is fine enough: a shift by a single pixel is a far larger difference.
        const auto moved=difference(fit.copy(1,0,fit.width()-1,fit.height()),full.copy(0,0,full.width()-1,full.height()));
        QVERIFY2(moved.mean>3*change.mean,qPrintable(QString("mean %1, one pixel off %2").arg(change.mean).arg(moved.mean)));
    }

    void zoomTakesTheFullPhoto() {
        Stage stage({1600,1000},1.25);
        if(!stage.ready)NO_DEVICE();
        stage.canvas->setPhoto(scaled());stage.draw();
        stage.canvas->zoomAt(1/stage.canvas->zoom(),300,200);          // 1:1 before the full photo is there
        const auto view=stage.canvas->viewState();
        const auto soft=stage.draw();                                   // the same picture, enlarged
        QSignalSpy viewed(stage.canvas,&ImageCanvas::viewChanged);
        stage.canvas->setPhoto(whole());
        const auto sharp=stage.draw();
        QCOMPARE(viewed.count(),0);QCOMPARE(stage.canvas->viewState(),view);
        QCOMPARE(stage.canvas->admittedTextureBytes(),qint64(kWhole.width())*kWhole.height()*4);
        QVERIFY(sharp!=soft);
        const auto change=difference(soft,sharp);
        QVERIFY2(change.mean<=0.5&&change.patch<=20,qPrintable(QString("mean %1, patch %2").arg(change.mean).arg(change.patch)));
        Stage other({1600,1000},1.25);QVERIFY(other.ready);
        other.canvas->setPhoto(whole());other.canvas->setViewState(view);
        QCOMPARE(sharp,other.draw());                                   // exactly what a full decode alone would show
    }

    void theLoupeStaysOpen() {
        ImageCanvas canvas;canvas.setSize({800,500});
        canvas.setPhoto(scaled());canvas.beginLoupe(100,100);
        QVERIFY(canvas.loupeActive());
        const auto view=canvas.viewState();
        canvas.setPhoto(whole());
        QVERIFY(canvas.loupeActive());QCOMPARE(canvas.viewState(),view);
        canvas.endLoupe();QCOMPARE(canvas.fitMode(),QString("shrink"));
    }

    void anotherPhotoStartsANewView() {
        ImageCanvas canvas;canvas.setSize({800,500});
        canvas.setPhoto(scaled());canvas.rotateClockwise();canvas.zoomTo(1);
        auto next=scaled();next.identity=8;
        canvas.setPhoto(next);
        QCOMPARE(canvas.rotation(),0);QCOMPARE(canvas.fitMode(),QString("shrink"));
        canvas.zoomTo(1);
        canvas.setImage(photo({100,80}));                               // a plain image is never the same photo
        QCOMPARE(canvas.fitMode(),QString("shrink"));
    }

    void changedContentsShowAtOnce() {
        Stage stage({1600,1000},1);
        if(!stage.ready)NO_DEVICE();
        stage.canvas->setPhoto(scaled());const auto before=stage.draw();
        auto rewritten=whole(2);rewritten.pixels.fill(Qt::blue);        // the file was written again between the tiers
        stage.canvas->setPhoto(rewritten);
        const auto after=stage.draw();
        QVERIFY(after!=before);QCOMPARE(after.pixelColor(800,500),QColor(Qt::blue));
        stage.canvas->setImage({});
        QVERIFY(stage.draw()!=after);QCOMPARE(stage.canvas->admittedTextureBytes(),0);
    }

    void aFullPhotoThatDoesNotFitLeavesTheScaledOne() {
        Stage stage({1600,1000},1);
        if(!stage.ready)NO_DEVICE();
        stage.canvas->setTextureBudget(qint64(kScaled.width())*kScaled.height()*4);
        stage.canvas->setPhoto(scaled());stage.canvas->zoomTo(1);
        const auto before=stage.draw();
        stage.canvas->setPhoto(whole());
        QCOMPARE(stage.draw(),before);QCOMPARE(stage.canvas->rendererError(),QString());
    }

    void clearingAKeptTextureClearsTheView() {
        Stage stage({1600,1000},1);
        if(!stage.ready)NO_DEVICE();
        stage.canvas->setPhoto(scaled());stage.draw();stage.canvas->setPhoto(whole());const auto shown=stage.draw();
        stage.canvas->setImage({});
        QVERIFY(stage.draw()!=shown);
    }
};

int main(int argc,char** argv) {
    qputenv("QT_QPA_PLATFORM","offscreen");
    QQuickWindow::setSceneGraphBackend("rhi"); // off screen, Qt would choose its software renderer, which has no canvas
#ifdef Q_OS_WIN
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
#endif
    QGuiApplication app(argc,argv);
    PhotoCanvasTests tests;
    return QTest::qExec(&tests,argc,argv);
}
#include "photo_canvas_tests.moc"
