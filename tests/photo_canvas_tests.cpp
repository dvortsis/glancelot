// D1A: the canvas swaps a scaled photo for its full detail without a jump in position, orientation, size or colour, and
// without touching the view. Frames are drawn off screen and read back.
#include <QtTest>
#include <QQuickRenderControl>
#include <QScopeGuard>
#include <QQuickRenderTarget>
#include <QQuickWindow>
#include <QQuickItem>
#include <rhi/qrhi.h>
#include <cmath>
#include <memory>
#include "image_canvas.hpp"
#include "picture_compare.hpp"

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

using picture::photo;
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
// Takes a point of the photo, 0 to 1 both ways, to a pixel of the frame.
QTransform placeIn(const ImageCanvas& canvas,qreal scale) {
    const QPointF o=canvas.imagePointAt(0,0),x=canvas.imagePointAt(1,0)-o,y=canvas.imagePointAt(0,1)-o;
    return QTransform::fromScale(kWhole.width(),kWhole.height())*QTransform(x.x(),x.y(),y.x(),y.y(),o.x(),o.y()).inverted()*QTransform::fromScale(scale,scale);
}
// Position to a quarter of a physical pixel, flat areas to 1 of 255, and only edges with a limit of their own.
#define SAME_PICTURE(before,after,canvas,scale,edges) do { \
    const auto apart=picture::offsets(before,after,placeIn(canvas,scale));const auto rest=difference(before,after); \
    const auto text=QString("position %1 px (%2 borders), flat colour %3 (%4 areas), edges: mean %5, largest patch %6").arg(apart.position).arg(apart.borders).arg(apart.colour).arg(apart.areas).arg(rest.mean).arg(rest.patch); \
    qInfo("%s",qPrintable(text)); \
    QVERIFY2(apart.borders>=1&&apart.areas>=1,qPrintable(text)); \
    QVERIFY2(apart.position<0.25,qPrintable(text));QVERIFY2(apart.colour<=1.0,qPrintable(text));QVERIFY2(rest.patch<=edges,qPrintable(text)); } while(false)

// Scaled from the whole one, as the decoder does it.
PhotoImage scaled(quint64 revision=1){static const QImage pixels=photo(kWhole).scaled(kScaled,Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_RGBA8888);return {pixels.copy(),kWhole,7,revision,DecodeTier::Fit};}
PhotoImage whole(quint64 revision=1){static const QImage pixels=photo(kWhole);return {pixels.copy(),kWhole,7,revision,DecodeTier::Full};}
// A picture of an animation of that photo, in one colour.
QVariant frame(const PhotoImage& of,QColor colour,QSize size=kWhole) {
    QImage pixels(size,QImage::Format_RGBA8888);pixels.fill(colour);
    return ImageCanvas::frameOf(QVariant::fromValue(of),QVariant::fromValue(pixels));
}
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
        SAME_PICTURE(fit,full,*other.canvas,scale,10);
        // The measure sees a shift by one pixel, and in the right size.
        const auto moved=picture::offsets(fit.copy(1,1,fit.width()-1,fit.height()-1),full.copy(0,0,full.width()-1,full.height()-1),placeIn(*other.canvas,scale));
        QVERIFY2(std::abs(moved.position-1)<0.25,qPrintable(QString::number(moved.position)));
    }

    // The moment of the swap: past the size of the scaled photo, by a little and by a lot.
    void zoomTakesTheFullPhoto_data() {
        QTest::addColumn<qreal>("scale");QTest::addColumn<qreal>("zoom");
        for(const qreal scale:{1.0,1.25,2.0})for(const qreal zoom:{0.51,0.75,1.0})
            QTest::addRow("%d %%, zoom %.2f",int(scale*100),zoom)<<scale<<zoom;
    }
    void zoomTakesTheFullPhoto() {
        QFETCH(qreal,scale);QFETCH(qreal,zoom);
        Stage stage({1600,1000},scale);
        if(!stage.ready)NO_DEVICE();
        stage.canvas->setPhoto(scaled());stage.draw();
        stage.canvas->zoomTo(zoom);stage.canvas->centerOn(kWhole.width()*.3,kWhole.height()*.25); // before the full photo is there
        const auto view=stage.canvas->viewState();
        const auto soft=stage.draw();                                   // the same picture, enlarged
        QSignalSpy viewed(stage.canvas,&ImageCanvas::viewChanged);
        stage.canvas->setPhoto(whole());
        const auto sharp=stage.draw();
        QCOMPARE(viewed.count(),0);QCOMPARE(stage.canvas->viewState(),view);
        QCOMPARE(stage.canvas->admittedTextureBytes(),qint64(kWhole.width())*kWhole.height()*4);
        QVERIFY(sharp!=soft);
        SAME_PICTURE(soft,sharp,*stage.canvas,scale,20);
        Stage other({1600,1000},scale);QVERIFY(other.ready);
        other.canvas->setPhoto(whole());other.canvas->setViewState(view);
        QCOMPARE(sharp,other.draw());                                   // exactly what a full decode alone would show
    }

    // At rest the scaled pixels stay only while there is one for every physical pixel that the photo takes up.
    void aLargerOrDenserViewTakesTheFullPhoto() {
        const auto bytes=[](QSize size){return qint64(size.width())*size.height()*4;};
        Stage stage({3000,1600},1.5);
        if(!stage.ready)NO_DEVICE();
        stage.canvas->setSize({1000,750});                               // 1500 by 1125 physical pixels
        stage.canvas->setPhoto(scaled());stage.draw();stage.canvas->setPhoto(whole());stage.draw();
        QCOMPARE(stage.canvas->admittedTextureBytes(),bytes(kScaled));
        stage.canvas->setSize({1330,1000});stage.draw();                 // 1995: still enough
        QCOMPARE(stage.canvas->admittedTextureBytes(),bytes(kScaled));
        stage.canvas->setSize({1400,1050});stage.draw();                 // 2100: no longer
        QCOMPARE(stage.canvas->admittedTextureBytes(),bytes(kWhole));
        Stage loupe({1600,1000},1);QVERIFY(loupe.ready);
        loupe.canvas->setPhoto(scaled());loupe.draw();loupe.canvas->setPhoto(whole());loupe.draw();
        loupe.canvas->beginLoupe(300,300);loupe.draw();
        QCOMPARE(loupe.canvas->admittedTextureBytes(),bytes(kWhole));
        // The same size in logical pixels takes twice as many on a dense monitor.
        for(const qreal scale:{1.0,2.0}) {
            Stage dense({2600,2000},scale);QVERIFY(dense.ready);
            dense.canvas->setSize({1200,900});dense.canvas->setPhoto(scaled());dense.draw();dense.canvas->setPhoto(whole());dense.draw();
            QCOMPARE(dense.canvas->admittedTextureBytes(),bytes(scale==1.0?kScaled:kWhole));
        }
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

    // ANIMATION-PLACE: the pictures of an animation come one after the other on top of the photo that the viewer has of it.
    void theNextPictureKeepsTheViewAndShowsAtOnce() {
        Stage stage({1600,1000},1);
        if(!stage.ready)NO_DEVICE();
        stage.canvas->setPhoto(scaled());stage.draw();
        stage.canvas->rotateClockwise();stage.canvas->zoomTo(.3);stage.canvas->panBy(30,20); // the scaled pixels are enough there
        const auto view=stage.canvas->viewState();
        for(const QColor colour:{QColor(Qt::blue),QColor(Qt::red),QColor(Qt::green)}) {
            stage.canvas->setImageValue(frame(scaled(),colour));
            QCOMPARE(stage.draw().pixelColor(800,500),colour);QCOMPARE(stage.canvas->viewState(),view);
            QCOMPARE(stage.canvas->rendererError(),QString());
        }
        stage.canvas->setPhoto(scaled());QCOMPARE(stage.canvas->viewState(),view); // and back to the photo
    }
    void aPictureOfAnotherPhotoOrSizeStartsANewView() {
        ImageCanvas canvas;canvas.setSize({800,500});
        canvas.setImageValue(frame(scaled(),Qt::blue));
        auto another=scaled();another.identity=8;
        for(const auto& next:{frame(another,Qt::red),frame(another,Qt::green,{3000,4000})}) {
            canvas.rotateClockwise();canvas.zoomTo(1);
            canvas.setImageValue(next);
            QCOMPARE(canvas.rotation(),0);QCOMPARE(canvas.fitMode(),QString("shrink"));
        }
    }
    // One that the graphics card can't take: the message neither blinks with each picture nor outlives the animation.
    void aMessageStaysUntilAPhotoComes() {
        ImageCanvas canvas;canvas.setSize({800,500});
        canvas.setPhoto(scaled());canvas.setImageValue(frame(scaled(),Qt::blue));canvas.reportRendererError("too large");
        QSignalSpy changes(&canvas,&ImageCanvas::rendererErrorChanged);
        canvas.setImageValue(frame(scaled(),Qt::red));canvas.setImageValue(frame(scaled(),Qt::green,{3000,4000}));
        QCOMPARE(canvas.rendererError(),QString("too large"));QCOMPARE(changes.count(),0);
        canvas.setPhoto(scaled());QCOMPARE(canvas.rendererError(),QString());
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

    // The graphics card has no room for the whole photo yet, for example until another window has let go of its own.
    // Another canvas lets the memory go, and nobody touches this one.
    void aFullPhotoThatWaitsTriesAgainByItself() {
        const auto bytes=[](QSize size){return qint64(size.width())*size.height()*4;};
        Stage stage({1600,1000},1);
        if(!stage.ready)NO_DEVICE();
        ImageCanvas other(stage.window->contentItem());other.setSize({800,500});other.shareTextureAdmissionWith(stage.canvas);
        stage.canvas->setPhoto(scaled());stage.canvas->zoomTo(1);
        auto big=whole();big.identity=99;other.setPhoto(big);
        for(auto* canvas:{stage.canvas,&other})canvas->setAggregateTextureBudget(bytes(kScaled)+bytes(kWhole));
        stage.draw();QCOMPARE(stage.canvas->admittedTextureBytes(),bytes(kScaled)+bytes(kWhole));
        stage.canvas->setPhoto(whole());
        stage.draw();QCOMPARE(stage.canvas->admittedTextureBytes(),bytes(kScaled)+bytes(kWhole)); // refused
        other.setImage({});
        const auto drawn=[&]{stage.draw();return stage.canvas->admittedTextureBytes()==bytes(kWhole);};
        QTRY_VERIFY_WITH_TIMEOUT(drawn(),10000);
    }
    // The memory of a texture that the graphics card refused is given back, so the photo gets in later.
    void aTextureTheCardRefusesCostsNothing() {
        const auto bytes=[](QSize size){return qint64(size.width())*size.height()*4;};
        Stage stage({1600,1000},1);
        if(!stage.ready)NO_DEVICE();
        const auto restore=qScopeGuard([]{ImageCanvas::testRefuseTextures=false;});
        stage.canvas->setPhoto(scaled());stage.canvas->zoomTo(1);
        const auto before=stage.draw();
        ImageCanvas::testRefuseTextures=true;stage.canvas->setPhoto(whole());
        for(int i=0;i<12;++i){stage.canvas->update();QCOMPARE(stage.draw(),before);}
        QCOMPARE(stage.canvas->admittedTextureBytes(),bytes(kScaled));
        ImageCanvas::testRefuseTextures=false;stage.canvas->update();
        QVERIFY(stage.draw()!=before);QCOMPARE(stage.canvas->admittedTextureBytes(),bytes(kWhole));
    }
    void aFullPhotoWithoutRoomYetLeavesTheScaledOne() {
        const auto bytes=[](QSize size){return qint64(size.width())*size.height()*4;};
        Stage stage({1600,1000},1);
        if(!stage.ready)NO_DEVICE();
        stage.canvas->setPhoto(scaled());stage.canvas->zoomTo(1);
        const auto before=stage.draw();
        stage.canvas->setAggregateTextureBudget(bytes(kWhole)-1);
        stage.canvas->setPhoto(whole());
        for(int i=0;i<12;++i)QCOMPARE(stage.draw(),before);              // more often than it tries by itself
        QCOMPARE(stage.canvas->rendererError(),QString());QCOMPARE(stage.canvas->admittedTextureBytes(),bytes(kScaled));
        stage.canvas->setAggregateTextureBudget(bytes(kWhole));          // room for it, but not for both at once
        QVERIFY(stage.draw()!=before);
        QCOMPARE(stage.canvas->admittedTextureBytes(),bytes(kWhole));QCOMPARE(stage.canvas->rendererError(),QString());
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
    qputenv("QSG_RHI_DISABLE_DISK_CACHE","1"); // ctest sets it too (GATE-HERMETIC). Without it, a run by hand writes to the account's folders.
    QQuickWindow::setSceneGraphBackend("rhi"); // off screen, Qt would choose its software renderer, which has no canvas
#ifdef Q_OS_WIN
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
#endif
    QGuiApplication app(argc,argv);
    PhotoCanvasTests tests;
    return QTest::qExec(&tests,argc,argv);
}
#include "photo_canvas_tests.moc"
