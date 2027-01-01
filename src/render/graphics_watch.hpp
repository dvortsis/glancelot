#pragma once
#include <QCoreApplication>
#include <QCloseEvent>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QPointer>
#include <QQuickWindow>
#include <QRasterWindow>
#include <QScreen>
#include <QTimer>
#include <rhi/qrhi.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <utility>
#include <vector>

// D3: a window whose graphics card was lost (a new driver, a driver that stopped, a card that was taken away).
// Qt 6.8 notices the loss at the end of a frame, destroys the window's scene graph with every renderer in it, and asks for one
// more frame, which makes a new device and new renderers. The canvases then draw the photo from the pixels they still hold.
// Qt leaves three things open, and they are here: nobody tries again when that one attempt fails, nobody tells the user, and a
// photo that makes the driver fail each time would be drawn for ever.
namespace glancelot::render {

// Painted by the processor, because nothing else can be shown in this state.
class GraphicsMessage final : public QRasterWindow {
public:
    GraphicsMessage(QWindow* over,QString title,QString text,QString action,std::function<void()> act)
        : m_title(std::move(title)),m_text(std::move(text)),m_action(std::move(action)),m_act(std::move(act)) {
        setObjectName(QStringLiteral("graphicsMessage"));
        setTitle(m_title);                                  // what a screen reader says when the window opens
        setFlags(Qt::Dialog);
        setModality(Qt::ApplicationModal);                  // no key reaches a window that can't show what the key does
        setTransientParent(over);
        m_titleFont.setBold(true);
        if (m_font.pixelSize()>0) m_titleFont.setPixelSize(m_font.pixelSize()*6/5); else m_titleFont.setPointSizeF(m_font.pointSizeF()*1.2);
        const QRect room=over&&over->screen()?over->screen()->availableGeometry():QRect(0,0,kWidth,kWidth);
        const qreal width=std::min(kWidth,room.width()), inside=width-2*kMargin;
        const auto height=[&](const QFont& font,const QString& words){return std::ceil(QFontMetricsF(font).boundingRect(QRectF(0,0,inside,10000),kWords,words).height());};
        m_titleArea={kMargin,kMargin,inside,height(m_titleFont,m_title)};
        m_textArea={kMargin,m_titleArea.bottom()+kGap,inside,height(m_font,m_text)};
        const QFontMetricsF metrics(m_font);
        const QSizeF button(std::min(inside,std::ceil(metrics.horizontalAdvance(m_action))+4*kGap),std::max(32.0,std::ceil(metrics.height())+2*kGap)); // 32 and the corner of 8: Theme.qml
        const bool mirrored=QGuiApplication::layoutDirection()==Qt::RightToLeft;
        m_button={QPointF(mirrored?kMargin:width-kMargin-button.width(),m_textArea.bottom()+kMargin),button};
        const QSize size(int(width),int(std::ceil(m_button.bottom()+kMargin)));
        setMinimumSize(size); setMaximumSize(size); resize(size);
        if (over) setPosition(over->geometry().center()-QRect(QPoint(),size).center());
    }
    QRectF button() const { return m_button; }
    QString text() const { return m_text; }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        const auto colours=QGuiApplication::palette();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setLayoutDirection(QGuiApplication::layoutDirection());
        painter.fillRect(QRect(QPoint(),size()),colours.window());
        painter.setPen(colours.color(QPalette::WindowText));
        painter.setFont(m_titleFont); painter.drawText(m_titleArea,kWords,m_title);
        painter.setFont(m_font); painter.drawText(m_textArea,kWords,m_text);
        painter.setPen(QPen(colours.color(QPalette::Highlight),2)); // the only control, so it always has the keyboard
        painter.setBrush(colours.button());
        painter.drawRoundedRect(m_button.adjusted(1,1,-1,-1),8,8);
        painter.setPen(colours.color(QPalette::ButtonText)); painter.drawText(m_button,Qt::AlignCenter,m_action);
    }
    void keyPressEvent(QKeyEvent* event) override {
        if (event->isAutoRepeat()) return;
        if (event->key()==Qt::Key_Escape) close();
        else if (event->key()==Qt::Key_Return || event->key()==Qt::Key_Enter || event->key()==Qt::Key_Space) act();
    }
    void mousePressEvent(QMouseEvent* event) override { m_pressed=event->button()==Qt::LeftButton && m_button.contains(event->position()); }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (std::exchange(m_pressed,false) && event->button()==Qt::LeftButton && m_button.contains(event->position())) act();
    }
    void closeEvent(QCloseEvent* event) override { event->accept(); deleteLater(); }
private:
    static constexpr int kWidth=440, kMargin=24, kGap=8;
    static constexpr int kWords=int(Qt::AlignLeading)|int(Qt::AlignTop)|int(Qt::TextWordWrap);
    void act() { const auto run=m_act; close(); if (run) run(); }
    QString m_title, m_text, m_action;
    std::function<void()> m_act;
    QFont m_font{QGuiApplication::font()}, m_titleFont{m_font};
    QRectF m_titleArea, m_textArea, m_button;
    bool m_pressed{};
};

// One for each window that has a canvas; it belongs to the window. Everything runs on the GUI thread, apart from the two
// signals of the scene graph, which only pass the news on.
class GraphicsWatch final : public QObject {
public:
    static constexpr int kTries=5;                          // after 0.25, 0.5, 1, 2 and 4 seconds; the message follows after 8
    static constexpr int kLosses=3;                         // so many within kWithin: the canvases of the window stop drawing
    static constexpr std::chrono::seconds kWithin{60};
#ifdef GLANCELOT_CANVAS_TESTING
    static inline std::atomic<bool> testLost{};             // the next scene graph that ends counts as lost with its device
    static inline int testFirstWait{};                      // milliseconds, instead of a quarter of a second
#endif
    static GraphicsWatch* of(const QQuickWindow* window) {
        return window ? static_cast<GraphicsWatch*>(window->findChild<QObject*>(name(),Qt::FindDirectChildrenOnly)) : nullptr;
    }
    static void follow(QQuickWindow* window) { if (window && !of(window)) new GraphicsWatch(window); }
    static bool paused(const QQuickWindow* window) { const auto* watch=of(window); return watch && watch->m_paused; }
    // The user chose a photo: it gets a try of its own. Another loss within the minute stops the drawing again.
    static void goOn(const QQuickWindow* window) { if (auto* watch=of(window)) watch->m_paused=false; }
    static GraphicsMessage* message() { return s_message; }
    bool lost() const { return m_lost; }
    bool trying() const { return m_wait.isActive(); }
    int tries() const { return m_tries; }
    ~GraphicsWatch() override {
        delete m_failure;
        if (!s_message || s_teller!=this) return;
        delete s_message;                                   // it belonged to this window; another one that is lost says it again
        for (auto* other : lostInView()) other->begin();
    }
protected:
    bool eventFilter(QObject* watched,QEvent* event) override {
        if (watched==m_window && event->type()==QEvent::Expose) {
            const bool exposed=m_window->isExposed();
            if (exposed && !std::exchange(m_exposed,exposed) && m_lost) begin();
            m_exposed=exposed;
        }
        return false;
    }
private:
    static QString name() { return QStringLiteral("glancelotGraphicsWatch"); }
    explicit GraphicsWatch(QQuickWindow* window) : QObject(window),m_window(window),m_exposed(window->isExposed()) {
        setObjectName(name());
        m_wait.setSingleShot(true);
        connect(&m_wait,&QTimer::timeout,this,[this] { tryAgain(); });
        // Both on the render thread. The device still exists here: Qt destroys it after the scene graph.
        connect(window,&QQuickWindow::sceneGraphInvalidated,this,[this] {
            const auto* device=m_window->rhi();
            if ((device && device->isDeviceLost()) || lostForTest()) QMetaObject::invokeMethod(this,[this] { lose(); },Qt::QueuedConnection);
        },Qt::DirectConnection);
        connect(window,&QQuickWindow::sceneGraphInitialized,this,[this] {
            QMetaObject::invokeMethod(this,[this] { recover(); },Qt::QueuedConnection);
        },Qt::DirectConnection);
        window->installEventFilter(this);
        if (s_worked) listen();
    }
    static bool lostForTest() {
#ifdef GLANCELOT_CANVAS_TESTING
        return testLost;
#else
        return false;
#endif
    }
    static int firstWait() {
#ifdef GLANCELOT_CANVAS_TESTING
        if (testFirstWait>0) return testFirstWait;
#endif
        return 250;
    }
    // A window that is opened while the card is away never gets a device. Without a listener Qt ends the whole program then.
    // At the very first start that is still right: there is nothing to go on with, and Qt says why.
    void listen() {
        if (std::exchange(m_listens,true)) return;
        connect(m_window,&QQuickWindow::sceneGraphError,this,[this](QQuickWindow::SceneGraphError,const QString& reason) {
            qWarning("Glancelot: a window can't be drawn: %s",qPrintable(reason));
            tell(m_failure,QCoreApplication::translate("GraphicsWatch","The graphics card isn't responding"),
                 QCoreApplication::translate("GraphicsWatch","This window can't be shown. Close it, and open it again when the graphics card works."),
                 QCoreApplication::translate("GraphicsWatch","Close the window"),[window=QPointer<QQuickWindow>(m_window)] { if (window) window->close(); });
        });
    }
    void lose() {
        m_lost=true;
        const auto now=std::chrono::steady_clock::now();
        std::erase_if(m_losses,[now](const auto& at) { return now-at>kWithin; });
        m_losses.push_back(now);
        if (int(m_losses.size())>=kLosses) m_paused=true;
        begin();
    }
    void recover() {
        m_lost=false; m_wait.stop(); s_worked=true; listen();
        if (m_failure) m_failure->close();
        if (s_message && lostInView().empty()) s_message->close();
    }
    // The windows that wait for the card where the user sees them. A hidden one has to wait anyway.
    static std::vector<GraphicsWatch*> lostInView() {
        std::vector<GraphicsWatch*> found;
        for (auto* window : QGuiApplication::topLevelWindows())
            if (auto* watch=of(qobject_cast<QQuickWindow*>(window)); watch && watch->m_lost && window->isExposed()) found.push_back(watch);
        return found;
    }
    void begin() { m_tries=0; m_wait.start(firstWait()); }
    void tryAgain() {
        if (!m_lost || !m_window->isExposed()) return;      // a hidden window goes on when it is shown
        if (m_tries==kTries) {
            qWarning("Glancelot: the graphics card did not come back after %d tries",kTries);
            if (s_message) return;                          // one message for the whole app, however many windows are open
            s_teller=this;
            tell(s_message,QCoreApplication::translate("GraphicsWatch","The graphics card isn't responding"),
                 QCoreApplication::translate("GraphicsWatch","Glancelot can't show anything until it works again. Your photos are safe. If trying again doesn't help, restart the computer."),
                 QCoreApplication::translate("GraphicsWatch","Try again"),[] { for (auto* watch : lostInView()) watch->begin(); });
            return;
        }
        m_window->update();                                 // Qt makes a new device before it draws
        m_wait.start(firstWait()<<m_tries++);
    }
    void tell(QPointer<GraphicsMessage>& message,const QString& title,const QString& text,const QString& action,std::function<void()> act) {
        if (message) return;
        message=new GraphicsMessage(m_window,title,text,action,std::move(act));
        message->show(); message->requestActivate();
    }
    static inline std::atomic<bool> s_worked{};             // some window of this program has had a device
    static inline QPointer<GraphicsMessage> s_message;      // the card is away
    static inline GraphicsWatch* s_teller{};                // whose window the message stands over; only compared
    QQuickWindow* const m_window;
    QTimer m_wait;
    QPointer<GraphicsMessage> m_failure;                    // this window alone could not be made
    std::vector<std::chrono::steady_clock::time_point> m_losses;
    int m_tries{};
    bool m_lost{}, m_paused{}, m_listens{}, m_exposed{};
};
}
