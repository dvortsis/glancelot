#pragma once
#include "graphics_message.hpp"
#include <QCoreApplication>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QPlatformSurfaceEvent>
#include <QPointer>
#include <QQuickWindow>
#include <QSet>
#include <QTimer>
#include <rhi/qrhi.h>
#include <algorithm>
#include <atomic>
#include <functional>
#include <utility>
#include <vector>

// D3: the graphics card was lost (a new driver, a driver that stopped, a card that was taken away).
// Qt 6.8 notices the loss at the end of a frame, destroys the window's scene graph with every renderer in it, and asks for one
// more frame, which makes a new device and new renderers. The canvases then draw the photo from the pixels they still hold.
// What Qt leaves open is here: nobody tries again when that attempt fails, nobody slows down a card that comes and goes, nobody
// tells the user, and a photo that makes the driver fail each time would be drawn for ever.
//
// Every window has a device of its own, but they share the card. So GraphicsWatch, one for each window, passes the news on, and
// GraphicsCard, one for the program, decides. Everything runs on the GUI thread, apart from the signals of the scene graph, which
// only post, and GraphicsCard::draws(), which runs while the GUI thread waits for the render thread.
//
// One incident lasts from the first loss until a frame was shown, the card held for some seconds, and it then showed one more.
// Until then every further loss belongs to it and uses up its tries. Nothing is said against a photo after the first loss. After
// the second one the photos that were drawn stay away: if the card goes again without them, they are innocent. If it holds, they
// come back one at a time, and one at which the card goes again is left out until the user tries it again.
namespace glancelot::render {
class GraphicsWatch;

class GraphicsCard final : public QObject {
public:
    static constexpr int kTries=5;                          // at once, then after 0.25, 0.5, 1 and 2 seconds; 4 later the message
#ifdef GLANCELOT_CANVAS_TESTING
    static inline std::atomic<bool> testLost{};             // the next scene graph that ends counts as lost with its device
    static inline int testFirstWait{}, testHolds{};         // milliseconds, instead of those below
    static inline bool testNeverWorked{};
    static void testLeaveOut(const QString& photo) { card().m_leftOut.insert(photo); tellChanged(); }
    static void testForget() { delete s_card; testLost=false; testFirstWait=testHolds=0; testNeverWorked=false; }
#endif
    static inline std::function<void()> changed;            // draws() or leftOut() may answer otherwise now
    static GraphicsCard& card() { if (!s_card) s_card=new GraphicsCard; return *s_card; }
    static GraphicsMessage* message() { return s_card ? s_card->m_message.data() : nullptr; }
    ~GraphicsCard() override { delete m_message; }
    // Whether a canvas may draw this photo now. Asked with every change, and it is what makes a photo a suspect.
    bool draws(const QString& photo) {
        if (m_leftOut.contains(photo) || (m_suspects.contains(photo) && photo!=m_trial)) return false;
        if (m_incident) m_drawn.insert(photo);
        return true;
    }
    bool leftOut(const QString& photo) const { return m_leftOut.contains(photo); }
    void tryPhoto(const QString& photo) {                   // the user asks for it: one loss is enough to leave it out again
        if (!m_leftOut.remove(photo)) return;
        if (!m_incident) start();
        m_innocent=false; m_suspects.insert(photo); m_trial=photo; m_drawn.clear();
        tellChanged(); settle();
    }
    bool incident() const { return m_incident; }
    bool trying() const { return m_wait.isActive(); }
    int tries() const { return m_tries; }
protected:
    // Every window is watched before its first frame, also one without a canvas: Qt ends the whole program when a window gets no
    // device and nobody listens.
    bool eventFilter(QObject* watched,QEvent* event) override;
private:
    friend class GraphicsWatch;
    GraphicsCard() : QObject(QCoreApplication::instance()) {
        m_wait.setSingleShot(true); connect(&m_wait,&QTimer::timeout,this,[this] { waited(); });
        m_hold.setSingleShot(true); connect(&m_hold,&QTimer::timeout,this,[this] { askForFrames(); });
        QCoreApplication::instance()->installEventFilter(this);
    }
    static bool lostForTest() {
#ifdef GLANCELOT_CANVAS_TESTING
        return testLost;
#else
        return false;
#endif
    }
    static bool neverWorked() {
#ifdef GLANCELOT_CANVAS_TESTING
        if (testNeverWorked) return true;
#endif
        return !s_worked;
    }
    static int firstWait() {
#ifdef GLANCELOT_CANVAS_TESTING
        if (testFirstWait>0) return testFirstWait;
#endif
        return 250;
    }
    static int holds() {
#ifdef GLANCELOT_CANVAS_TESTING
        if (testHolds>0) return testHolds;
#endif
        return 3000;
    }
    static bool open(const GraphicsMessage* message) { return message && message->isVisible(); } // a closed one goes with the next event
    static void tellChanged() { if (changed) changed(); }
    void start() { m_incident=true; m_innocent=false; m_tries=0; m_drawn.clear(); m_cleared.clear(); }
    void lost(GraphicsWatch& window);
    void back(GraphicsWatch& window);
    void failed(GraphicsWatch& window,const QString& reason);
    void shown(GraphicsWatch& window);
    void forget(GraphicsWatch* window);
    void count();
    void again();
    void attempt();
    void waited();
    void settle() { m_wait.stop(); m_hold.start(holds()); }
    void askForFrames();
    void held();
    void resume();
    void insist();
    void tell(QPointer<GraphicsMessage>& message,GraphicsWatch* over,GraphicsMessage::Words words,std::function<void()> act,bool always=false);
    void sayItStaysAway();
    std::vector<GraphicsWatch*> lostInView() const;
    QPalette colours() const;

    static inline QPointer<GraphicsCard> s_card;
    static inline bool s_worked{};                          // some window of this program has had a device
    std::vector<GraphicsWatch*> m_windows;
    QTimer m_wait, m_hold;                                  // until the next try; until the card is believed
    QPointer<GraphicsMessage> m_message;                    // the card is away: one for the program, however many windows are open
    GraphicsWatch* m_teller{};                              // whose window it stands over
    QSet<QString> m_drawn, m_suspects, m_cleared, m_leftOut; // photos: since the last loss; to be tried; tried; the cause
    QString m_trial;                                        // the one suspect that is drawn
    int m_serial{}, m_tries{};                              // losses of the card; tries of this incident
    bool m_incident{}, m_innocent{};
};

class GraphicsWatch final : public QObject {
public:
    static GraphicsWatch* of(const QQuickWindow* window) {
        return window ? static_cast<GraphicsWatch*>(window->findChild<QObject*>(name(),Qt::FindDirectChildrenOnly)) : nullptr;
    }
    static void follow(QQuickWindow* window) { if (window && !of(window)) new GraphicsWatch(window); }
    // Another number when the window's renderers, with what they had of a photo, are gone. Never 0.
    static int generation(const QQuickWindow* window) { const auto* watch=of(window); return watch ? watch->m_generation.load() : 1; }
    bool lost() const { return m_lost; }
    GraphicsMessage* failure() const { return m_failure; }
    ~GraphicsWatch() override {
        delete m_failure;
        if (GraphicsCard::s_card) GraphicsCard::s_card->forget(this);
    }
protected:
    bool eventFilter(QObject*,QEvent* event) override {
        switch (event->type()) {
        case QEvent::Expose:
            if (const bool exposed=m_window->isExposed(); exposed!=std::exchange(m_exposed,exposed) && exposed) {
                if (m_lost) GraphicsCard::card().again(); else GraphicsCard::card().resume();
            }
            return false;
        case QEvent::UpdateRequest:                         // Qt asks by itself, as often as a card comes and goes
            return blind() && !std::exchange(m_mayTry,false);
        case QEvent::ShortcutOverride:                      // accepted: no shortcut runs, and the key comes as a press
            if (!blind()) return false;
            event->accept(); return true;
        case QEvent::KeyPress: case QEvent::MouseButtonPress: case QEvent::MouseButtonDblClick: case QEvent::Wheel: case QEvent::TouchBegin:
            if (!blind()) return false;                     // the user can't see what it would do
            if (event->type()!=QEvent::KeyPress || !modifier(static_cast<QKeyEvent*>(event)->key())) GraphicsCard::card().insist();
            event->ignore(); return true;                   // ignored: the system still closes the window with its own key
        default: return false;
        }
    }
private:
    friend class GraphicsCard;
    static QString name() { return QStringLiteral("glancelotGraphicsWatch"); }
    static bool modifier(int key) { return key==Qt::Key_Shift || key==Qt::Key_Control || key==Qt::Key_Alt || key==Qt::Key_AltGr || key==Qt::Key_Meta; }
    bool blind() const { return m_lost && !m_alive; }
    explicit GraphicsWatch(QQuickWindow* window)
        : QObject(window),m_window(window),m_alive(window->isSceneGraphInitialized()),m_exposed(window->isExposed()) {
        setObjectName(name());
        auto& card=GraphicsCard::card();
        card.m_windows.push_back(this);
        m_seen=m_alive ? card.m_serial : -1;
        // On the render thread. The device still exists when the scene graph ends: Qt destroys it afterwards.
        connect(window,&QQuickWindow::sceneGraphInvalidated,this,[this] {
            m_alive=false; ++m_generation;
            const auto* device=m_window->rhi();
            if ((device && device->isDeviceLost()) || GraphicsCard::lostForTest()) post([this] { GraphicsCard::card().lost(*this); });
        },Qt::DirectConnection);
        connect(window,&QQuickWindow::sceneGraphInitialized,this,[this] {
            m_alive=true; post([this] { GraphicsCard::card().back(*this); });
        },Qt::DirectConnection);
        // Qt sends this also after the frame that lost the card; the scene graph has ended by then.
        connect(window,&QQuickWindow::frameSwapped,this,[this] {
            if (m_alive && m_asked.exchange(false)) post([this] { GraphicsCard::card().shown(*this); });
        },Qt::DirectConnection);
        // The first device of this window could not be made. Its render thread never tries again.
        connect(window,&QQuickWindow::sceneGraphError,this,[this](QQuickWindow::SceneGraphError,const QString& reason) {
            post([this,reason] { GraphicsCard::card().failed(*this,reason); });
        });
        window->installEventFilter(this);
    }
    template<typename Call> void post(Call call) { QMetaObject::invokeMethod(this,std::move(call),Qt::QueuedConnection); }
    void attempt() {
        if (std::exchange(m_hopeless,false)) {              // a new window takes its place, with a watch of its own
            m_lost=false;
            QMetaObject::invokeMethod(m_window,"graphicsAnew",Qt::QueuedConnection);
        } else { m_mayTry=true; m_window->update(); }       // Qt makes a new device before it draws
    }
    QQuickWindow* const m_window;
    QPointer<GraphicsMessage> m_failure;                    // this window alone could not be made
    std::atomic<bool> m_alive, m_asked{};                   // there is a scene graph; the card waits for a frame of it
    std::atomic<int> m_generation{1};
    int m_seen{};                                           // the losses of the card that this window's device came after
    bool m_lost{}, m_hopeless{}, m_mayTry{}, m_exposed{};
};

inline bool GraphicsCard::eventFilter(QObject* watched,QEvent* event) {
    if (event->type()==QEvent::PlatformSurface && static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType()==QPlatformSurfaceEvent::SurfaceCreated)
        GraphicsWatch::follow(qobject_cast<QQuickWindow*>(watched));
    return false;
}
inline std::vector<GraphicsWatch*> GraphicsCard::lostInView() const { // a hidden window has to wait anyway
    std::vector<GraphicsWatch*> found;
    for (auto* window : m_windows) if (window->m_lost && window->m_window->isExposed()) found.push_back(window);
    return found;
}
inline void GraphicsCard::lost(GraphicsWatch& window) {
    window.m_lost=true; window.m_mayTry=false; window.m_asked=false;
    m_hold.stop();
    // A window that draws nothing notices a loss late. What another window has reported since is then no second loss.
    if (window.m_seen==m_serial) count(); else if (!m_incident) start();
    again();
}
inline void GraphicsCard::count() {
    ++m_serial;
    for (auto* window : m_windows) if (!window->m_lost && window->m_window->isExposed()) window->m_window->update(); // notice it now
    if (!m_incident) { start(); return; }
    const auto last=std::exchange(m_drawn,{})-m_cleared;
    const auto trial=std::exchange(m_trial,{});
    if (m_innocent) return;
    if (last.isEmpty()) { m_innocent=true; m_suspects.clear(); }
    else if (!trial.isEmpty() && last==QSet<QString>{trial}) { m_suspects.remove(trial); m_leftOut.insert(trial); }
    else m_suspects.unite(last);
    tellChanged();
}
// Goes on with the tries of this incident. Only its end and the user start them again from the first.
inline void GraphicsCard::again() {
    if (!m_incident) start();
    if (open(m_message) || m_wait.isActive() || lostInView().empty()) return;
    if (m_tries==0) attempt();
    else if (m_tries<kTries) m_wait.start(firstWait()<<(m_tries-1));
    else sayItStaysAway();
}
inline void GraphicsCard::attempt() {
    ++m_tries;
    for (auto* window : lostInView()) window->attempt();
    m_wait.start(firstWait()<<(m_tries-1));
}
inline void GraphicsCard::waited() {
    if (lostInView().empty()) settle();                     // hidden or closed meanwhile, or a new window took the place of the lost one
    else if (m_tries<kTries) attempt();
    else sayItStaysAway();
}
inline void GraphicsCard::back(GraphicsWatch& window) {
    if (std::exchange(window.m_lost,false) || window.m_seen<0) window.m_seen=m_serial;
    window.m_mayTry=window.m_hopeless=false;
    s_worked=true;
    if (window.m_failure) window.m_failure->dismiss();
    if (!lostInView().empty()) return;
    if (m_message) m_message->dismiss();
    if (m_incident) settle();
}
inline void GraphicsCard::resume() { if (m_incident && !m_hold.isActive() && lostInView().empty()) settle(); }
// A loss is noticed when something is drawn. So the card is believed after one more frame in every window that is seen.
inline void GraphicsCard::askForFrames() {
    if (!lostInView().empty()) return;
    bool asked=false;
    for (auto* window : m_windows) if (window->m_alive && window->m_window->isExposed()) { asked=true; window->m_asked=true; window->m_window->update(); }
    if (asked) m_hold.start(holds());                       // asks again when none comes; without a window resume() goes on
}
inline void GraphicsCard::shown(GraphicsWatch& window) {
    if (!m_incident || window.m_lost || !lostInView().empty()) return;
    for (auto* other : m_windows) if (other->m_asked && other->m_alive && other->m_window->isExposed()) return;
    m_hold.stop(); held();
}
inline void GraphicsCard::held() {
    m_tries=0;
    m_cleared.unite(m_drawn);
    if (!m_trial.isEmpty()) m_suspects.remove(std::exchange(m_trial,{}));
    m_drawn.clear();
    if (!m_suspects.isEmpty()) m_trial=*m_suspects.cbegin(); else { m_incident=m_innocent=false; m_cleared.clear(); }
    tellChanged();
    if (m_incident) settle();
}
inline void GraphicsCard::failed(GraphicsWatch& window,const QString& reason) {
    qWarning("Glancelot: a window can't be drawn: %s",qPrintable(reason));
    const auto title=QCoreApplication::translate("GraphicsWatch","The graphics card isn't responding");
    if (neverWorked()) {
        tell(window.m_failure,&window,{title,QCoreApplication::translate("GraphicsWatch","Glancelot can't show anything without it. Restart the computer, or install the newest driver of the graphics card, and then open Glancelot again."),
            QCoreApplication::translate("GraphicsWatch","Close Glancelot")},[] { QCoreApplication::exit(1); },true);
        return;
    }
    const auto type=window.m_window->type();
    if (type==Qt::ToolTip || type==Qt::Popup) return;       // gone in a moment; the next one is a new window
    if (window.m_window->metaObject()->indexOfMethod("graphicsAnew()")>=0) {
        window.m_lost=window.m_hopeless=true; m_hold.stop(); again();
        return;
    }
    // Panels and the presentation are new windows each time they open.
    tell(window.m_failure,&window,{title,QCoreApplication::translate("GraphicsWatch","This window can't be shown. Close it, and open it again when the graphics card works."),
        QCoreApplication::translate("GraphicsWatch","Close the window")},[closing=QPointer<QQuickWindow>(window.m_window)] { if (closing) closing->close(); });
}
inline void GraphicsCard::forget(GraphicsWatch* window) {
    std::erase(m_windows,window);
    if (std::exchange(m_teller,m_teller==window ? nullptr : m_teller)!=window || !m_message) return;
    delete m_message;                                       // it stood over this window; another one that is lost says it again
    if (!lostInView().empty()) sayItStaysAway(); else if (m_incident) settle();
}
inline void GraphicsCard::insist() { if (!m_wait.isActive() && !lostInView().empty()) again(); } // the message was closed
inline void GraphicsCard::sayItStaysAway() {
    qWarning("Glancelot: the graphics card did not come back after %d tries",kTries);
    const auto waiting=lostInView();
    if (waiting.empty()) return;
    m_teller=waiting.front();
    tell(m_message,m_teller,{QCoreApplication::translate("GraphicsWatch","The graphics card isn't responding"),
        QCoreApplication::translate("GraphicsWatch","Glancelot can't show anything until it works again. Your photos are safe. If trying again doesn't help, restart the computer."),
        QCoreApplication::translate("GraphicsWatch","Try again")},[] { auto& self=card(); self.m_tries=0; if (!self.lostInView().empty()) self.attempt(); });
}
inline void GraphicsCard::tell(QPointer<GraphicsMessage>& message,GraphicsWatch* over,GraphicsMessage::Words words,std::function<void()> act,bool always) {
    if (open(message)) return;
    message=new GraphicsMessage(over->m_window,colours(),std::move(words),std::move(act),always);
    message->show(); message->requestActivate();
}
// Main.qml gives the palette of its window the colours of the theme. Without that window: the colours of the system.
inline QPalette GraphicsCard::colours() const {
    auto palette=QGuiApplication::palette();
    for (const auto* window : m_windows) {
        if (!window->m_window->inherits("QQuickApplicationWindow")) continue;
        const auto* own=window->m_window->property("palette").value<QObject*>();
        if (!own) break;
        const std::pair<const char*,QPalette::ColorRole> roles[]{{"window",QPalette::Window},{"windowText",QPalette::WindowText},
            {"button",QPalette::Button},{"buttonText",QPalette::ButtonText},{"highlight",QPalette::Highlight}};
        for (const auto& [name,role] : roles) if (const auto colour=own->property(name).value<QColor>(); colour.isValid()) palette.setColor(role,colour);
        break;
    }
    return palette;
}
}
