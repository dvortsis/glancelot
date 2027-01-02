#pragma once
#include "glancelot/photo_image.hpp"
#include "canvas_texture_admission.hpp"
#include <atomic>
#include <memory>
#include <QQuickRhiItem>
#include <QImage>
#include <QColor>
#include <QVariantMap>
#include <QtQml/qqml.h>
#include <QPointer>
#include <QQuickWindow>
#include <QStringList>

namespace glancelot::render { enum class PhotoState; } // graphics_watch.hpp

// D3: `item.ImageCanvas.careful` in QML is true from the program's first loss of the graphics card on. Then no animation may run on the
// render thread any more, because it would go on in a window that is stopped. Attached, so that whoever has the canvas has it too.
class GraphicsMotion : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool careful READ careful NOTIFY carefulChanged)
public:
    explicit GraphicsMotion(QObject* parent);
    ~GraphicsMotion() override;
    bool careful() const;
signals:
    void carefulChanged();
};

// All viewport distances are logical pixels; zoom is physical pixels per source pixel.
class ImageCanvas : public QQuickRhiItem {
    Q_OBJECT
    // Takes a glancelot::PhotoImage or a QImage. A better tier of the photo already shown changes the pixels only: zoom,
    // position, rotation and loupe stay. Another photo starts a new view.
    Q_PROPERTY(QVariant image READ imageValue WRITE setImageValue NOTIFY imageChanged)
    Q_PROPERTY(qreal zoom READ zoom NOTIFY viewChanged)
    Q_PROPERTY(QString fitMode READ fitMode NOTIFY viewChanged)
    Q_PROPERTY(int rotation READ rotation NOTIFY viewChanged)
    // KEYBOARD-PAN: how far the photo's middle can lie from the view's, each way, before an edge of the photo comes into view. 0: it fits.
    Q_PROPERTY(QPointF panLimit READ panLimit NOTIFY viewChanged)
    Q_PROPERTY(QColor background READ background WRITE setBackground NOTIFY appearanceChanged)
    Q_PROPERTY(bool checkerboard READ checkerboard WRITE setCheckerboard NOTIFY appearanceChanged)
    // What lies behind the photo, as one value: "checker" or a colour as #rrggbb. The command steps through the presets and
    // says what was picked; who keeps the choice sets this property (UX-07).
    Q_PROPERTY(QString backdrop READ backdrop WRITE setBackdrop NOTIFY appearanceChanged)
    Q_PROPERTY(bool nearest READ nearest WRITE setNearest NOTIFY appearanceChanged)
    Q_PROPERTY(QString rendererError READ rendererError NOTIFY rendererErrorChanged)
    // D3: the photo isn't drawn, because the graphics card stopped (graphics_watch.hpp). Left out: until tryPhotoAgain(). Held back:
    // until the card has held for some seconds. Waiting: another photo is tried first, so it takes longer.
    Q_PROPERTY(bool photoLeftOut READ photoLeftOut NOTIFY photoStateChanged)
    Q_PROPERTY(bool photoHeldBack READ photoHeldBack NOTIFY photoStateChanged)
    Q_PROPERTY(bool photoWaiting READ photoWaiting NOTIFY photoStateChanged)
    // Opt-in for canvases in windows that are hidden while unused (the F040 reference window). Qt keeps a hidden
    // window's scene graph by default, so the renderer would keep its pixel copy, texture and texture-admission
    // reservation. When true, the canvas makes its window's scene graph non-persistent and releases the window's
    // resources when it hides, which destroys the renderer and frees all three. Main-window canvases leave it false.
    Q_PROPERTY(bool releaseWhenHidden READ releaseWhenHidden WRITE setReleaseWhenHidden NOTIFY releaseWhenHiddenChanged)
    // C3: the panes of a comparison are driven by name (src/app/compare_surface.cpp), not bound to.
    Q_PROPERTY(qint64 textureBudget READ textureBudget WRITE setTextureBudget)
    Q_PROPERTY(qint64 admittedTextureBytes READ admittedTextureBytes)
public:
#ifdef GLANCELOT_CANVAS_TESTING
    static inline bool testRefuseTextures{}; // the graphics card has no memory for a better tier
    // D3: what every canvas of the program has made and drawn.
    struct TestCounts { std::atomic<int> pipelines, textures, uploads, draws; }; // zero from the start
    static inline TestCounts testCounts;
    QString testGraphicsName() const { return m_graphicsName; }
#endif
    explicit ImageCanvas(QQuickItem* parent = nullptr);
    ~ImageCanvas() override;
    QImage image() const { return m_photo.pixels; }
    void setImage(const QImage& image) { setPhoto(image); }
    const glancelot::PhotoImage& photo() const { return m_photo; }
    void setPhoto(const glancelot::PhotoImage& photo);
    QVariant imageValue() const { return QVariant::fromValue(m_photo); }
    void setImageValue(const QVariant& value);
    // ANIMATION-PLACE: a picture of an animation, or a page, as a PhotoImage of that photo. So the next one keeps the view, as a better
    // tier does, unless it has another size. Its contents have no revision (0), so that it never counts as more detail of the one before.
    Q_INVOKABLE static QVariant frameOf(const QVariant& photo, const QVariant& frame);
    qreal zoom() const { return m_zoom; }
    QString fitMode() const { return m_fitMode; }
    int rotation() const { return m_rotation; }
    QColor background() const { return m_background; }
    void setBackground(QColor color);
    bool checkerboard() const { return m_checkerboard; }
    void setCheckerboard(bool value);
    QString backdrop() const { return m_checkerboard ? QStringLiteral("checker") : m_background.name(QColor::HexRgb); }
    void setBackdrop(const QString& value);
    bool nearest() const { return m_nearest; }
    void setNearest(bool value);
    QString rendererError() const { return m_rendererError; }
    bool photoLeftOut() const;
    bool photoHeldBack() const;
    bool photoWaiting() const;
    Q_INVOKABLE void tryPhotoAgain();
    Q_INVOKABLE static bool windowIsBlind(QQuickWindow* window); // nothing new can be shown, not even a question
    Q_INVOKABLE static void closingStops(QQuickWindow* window, const QString& sentence, bool show); // for the message that is shown then
    static GraphicsMotion* qmlAttachedProperties(QObject* object);
    // An output for others to look at: it shows no message, and the other canvases say what happened to its photo.
    void setSilent(bool silent) { m_silent=silent; }
    bool releaseWhenHidden() const { return m_releaseWhenHidden; }
    void setReleaseWhenHidden(bool value);
    // Per-canvas GPU texture admission limit (default 256 MiB). Owners of several canvases lower it
    // so the aggregate stays bounded.
    qint64 textureBudget() const { return m_textureBudget; }
    qint64 admittedTextureBytes() const { return m_gpuAdmission->bytes(); }
    void setTextureBudget(qint64 bytes);
    // Internal presentation ownership: both canvases and all renderer incarnations share one cap.
    void shareTextureAdmissionWith(ImageCanvas* owner){m_gpuAdmission=owner->m_gpuAdmission;}
    Q_INVOKABLE void joinTextureGroup(QObject* canvas){if(auto* owner=qobject_cast<ImageCanvas*>(canvas))shareTextureAdmissionWith(owner);}
    // While the window can't be seen: frees what its canvases hold in video memory and returns how much of this group that was.
    // Showing the window again uploads the pixels again. Does nothing, and returns 0, while the window is on screen.
    Q_INVOKABLE qint64 releaseHiddenTextures();
    void setAggregateTextureBudget(qint64 bytes){m_aggregateTextureBudget=bytes;update();}
    Q_INVOKABLE void fit(const QString& mode = QStringLiteral("shrink"));
    Q_INVOKABLE void actualSize();
    Q_INVOKABLE void zoomAt(qreal factor, qreal x, qreal y);
    Q_INVOKABLE void panBy(qreal dx, qreal dy);
    QPointF panLimit() const;
    // The part of such a move that stays within panLimit. A photo that was dragged past it only comes back. panBy() itself has no limit.
    Q_INVOKABLE QPointF panWithin(qreal dx, qreal dy) const;
    // While viewChanged comes because the view has another size. Its middle still shows the same place then, except in a mode that fits.
    Q_INVOKABLE bool resizing() const { return m_resizing; }
    Q_INVOKABLE QVariantMap viewState() const;
    Q_INVOKABLE void setViewState(const QVariantMap& state);
    // Fixed 33-cube RGB atlas, shared by presentation canvases; null means identity.
    void setOutputColorLut(const QImage& atlas);
    // Continuous source coordinates, including points outside the image bounds.
    Q_INVOKABLE QPointF imagePointAt(qreal x, qreal y) const;
    Q_INVOKABLE void rotateClockwise();
    Q_INVOKABLE void beginLoupe(qreal x, qreal y);
    Q_INVOKABLE void endLoupe();
    // F037: zoom lock keeps a manual magnification across photos; zoomTo() applies a preset about the view centre
    // (1 = physical 1:1); the navigator reads visibleImageRect() and recentres with centerOn() (source pixels).
    Q_PROPERTY(bool zoomLock READ zoomLock WRITE setZoomLock NOTIFY zoomLockChanged)
    bool zoomLock() const { return m_zoomLock; }
    void setZoomLock(bool value);
    Q_INVOKABLE void zoomTo(qreal scale);
    Q_INVOKABLE QRectF visibleImageRect() const;
    Q_INVOKABLE void centerOn(qreal x, qreal y);
    // INPUT-02: exactly 1:1 around (x,y) while `sequence`'s key is held; releasing it, a deactivated window or an image
    // change restores the previous fit or zoom and pan exactly. A repeated begin keeps the first saved state.
    Q_INVOKABLE void beginHold(qreal x, qreal y, const QString& sequence);
    Q_PROPERTY(bool loupeActive READ loupeActive NOTIFY loupeChanged)
    bool loupeActive() const { return m_loupe; }
    Q_INVOKABLE void cycleBackground();
    void reportRendererError(const QString& message);
signals:
    void imageChanged();
    void viewChanged();
    void appearanceChanged();
    void backdropPicked(const QString& choice);
    void rendererErrorChanged();
    void loupeChanged();
    void zoomLockChanged();
    void releaseWhenHiddenChanged();
    void photoStateChanged();
    void silentPhotoLeftOut(); // a silent canvas left out a photo that no other one shows
protected:
    QQuickRhiItemRenderer* createRenderer() override;
    void geometryChange(const QRectF&, const QRectF&) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
private:
    void unwatchHold();
    void watchVisibility(QQuickWindow* window);
    bool m_releaseWhenHidden{};
    QPointer<QQuickWindow> m_visibilityWindow;
    QMetaObject::Connection m_visibilityConnection;
    int m_holdKey{};
    quint32 m_holdScanCode{};
    bool m_zoomLock{};
    QPointer<QQuickWindow> m_holdWindow;
    friend class ImageRenderer;
    qreal dpr() const;
    void refreshFit();
    void askForDetail();
    // D3: what graphics_watch.hpp knows the photo by. The pictures of an animation have that of their photo (frameOf).
    QString m_graphicsName;
    QString m_leftOutName; // m_graphicsName, if that photo is left out
    QString m_drawnName; // the photo that the card drew last, or none. Written by the renderer while the GUI thread waits
    static inline QList<ImageCanvas*> s_canvases;
    int m_drawnIn{}; // the generation of renderers (GraphicsWatch) that has had the photo; 0: none
    glancelot::render::PhotoState m_photoState{};
    bool m_silent{};
    static QStringList photosInView(bool drawn);
    void followGraphics();
    void tellOthers();
    QSize sourceSize() const { return m_photo.size(); } // all geometry is in these pixels
    glancelot::PhotoImage m_photo;
    // D3: the smaller pixels that are on screen while m_photo is too large for the graphics card. Only then: without them the
    // photo could not be drawn again after its texture was lost. Written by the renderer while the GUI thread waits.
    void keepDrawable(const glancelot::PhotoImage& photo);
    glancelot::PhotoImage m_drawable;
    glancelot::resource::Reservation m_drawableBytes;
    QImage m_outputColorLut;
    qreal m_zoom{1};
    qreal m_lastDpr{1};
    bool m_resizing{false};
    QPointF m_pan;
    QString m_fitMode{"shrink"};
    int m_rotation{};
    QColor m_background{"#191919"};
    bool m_checkerboard{}, m_nearest{}, m_loupe{};
    qreal m_savedZoom{1};
    QPointF m_savedPan;
    QString m_savedFit;
    QString m_rendererError;
    qint64 m_aggregateTextureBudget{256LL * 1024 * 1024};
    qint64 m_textureBudget{256LL * 1024 * 1024};
    std::shared_ptr<CanvasTextureAdmission> m_gpuAdmission=std::make_shared<CanvasTextureAdmission>();
};
QML_DECLARE_TYPEINFO(ImageCanvas, QML_HAS_ATTACHED_PROPERTIES)
