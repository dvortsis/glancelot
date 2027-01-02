#pragma once
#include "graphics_losses.hpp"
#include "graphics_message.hpp"
#include <QCoreApplication>
#include <QDateTime>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QPlatformSurfaceEvent>
#include <QPointer>
#include <QQuickWindow>
#include <QRegion>
#include <QSet>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>
#include <rhi/qrhi.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <utility>
#include <vector>

// D3: the graphics card was lost (a new driver, a driver that stopped, a card that was taken away).
// Qt 6.8 notices the loss at the end of a frame, destroys the window's scene graph with every renderer in it, and asks for one
// more frame, which makes a new device and new renderers. The canvases then draw the photo from the pixels they still hold.
// What Qt leaves open is here: nobody tries again when that attempt fails, nobody stops a card that comes and goes, nobody tells
// the user, and a photo that makes the driver fail each time would be drawn for ever.
//
// Every window has a device of its own, but they share the card. So GraphicsWatch, one for each window, passes the news on, and
// GraphicsCard, one for the program, decides. Everything runs on the GUI thread, apart from the signals of the scene graph, which
// only post, and GraphicsCard::state(), which also runs while the GUI thread waits for the render thread.
//
// An incident lasts from a loss until the card has held for some seconds. A loss within a minute after it still belongs to it.
// Nothing is said against a photo after the first loss. After a further one the photos that were drawn are held back. If the card
// goes again without them, they are innocent. If it holds, they come back one at a time, the active window's first, and the one at
// which the card goes again is left out until the user tries it again.
// Above all that stands one limit: a card that keeps failing gets a pause first. Each window's failure counts, at most three of one
// round, which is what the windows report after one loss of the card. After three within a minute the app goes on by itself. At the
// fourth nothing is drawn until the user asks for it and the minute has room for another one. Their times are kept in a file
// (graphics_losses.hpp), so the next program doesn't begin anew.
namespace glancelot::render {
class GraphicsWatch;
enum class PhotoState { Drawn, HeldBack, Waits, LeftOut };  // HeldBack: nothing is drawn; Waits: another photo is tried first

class GraphicsCard final : public QObject {
public:
    static constexpr int kTries=5;                          // to get a device: at once, then after 0.25, 0.5, 1 and 2 seconds
    static constexpr int kMost=3, kMinute=60000;            // the failures within a minute, and of one round, after which the app goes on by itself
#ifdef GLANCELOT_CANVAS_TESTING
    static inline std::atomic<bool> testLost{};             // the next scene graph that ends counts as lost with its device
    static inline int testFirstWait{}, testHolds{};         // milliseconds, instead of those below
    static inline std::atomic<qint64> testNow{-1};          // the clock of the minute, unless it is negative
    static inline bool testNeverWorked{};
    int testRounds() const { return m_serial; }
    void testWritten() { m_writer->waitForDone(); }
    static void testLeaveOut(const QString& photo) { card().m_leftOut.insert(photo); tellChanged(); }
    // As if the program ended. The next one may find the file.
    static void testForget(bool keepFile=false) {
        delete s_card; s_lossSeen=false; if (careful) careful();
        if (!keepFile && qEnvironmentVariableIsSet("GLANCELOT_CONFIG_DIR")) QFile::remove(lossesFile());
        testLost=false; testFirstWait=testHolds=0; testNow=-1; testNeverWorked=false;
    }
#endif
    static inline std::function<void()> changed;            // state() may answer otherwise now
    // The photos of the visible canvases, the active window's first: those drawn last, or those that should be there.
    static inline std::function<QStringList(bool drawn)> photos;
    // This program has lost the card before, or the last one has just now. From then on nothing may ask for frames by itself on the
    // render thread, because only a frame ends that. `careful` is called when it changes.
    static bool lossSeen() { return s_lossSeen; }
    static inline std::function<void()> careful;
    static GraphicsCard& card() { if (!s_card) s_card=new GraphicsCard; return *s_card; }
    static GraphicsMessage* message() { return s_card ? s_card->m_message.data() : nullptr; }
    ~GraphicsCard() override {
        delete m_message;
        if (m_writer->waitForDone(2000)) delete m_writer;   // otherwise the folder doesn't answer, and it is left behind
    }
    PhotoState state(const QString& photo) const {
        if (m_leftOut.contains(photo)) return PhotoState::LeftOut;
        if (m_given==0) return PhotoState::HeldBack;
        return m_given>0 && m_held.indexOf(photo)>=m_given ? PhotoState::Waits : PhotoState::Drawn;
    }
    void tryPhoto(const QString& photo) {                   // the user asks for it: one loss is enough to leave it out again
        if (!m_leftOut.remove(photo)) return;
        if (m_given>=0) m_held.append(photo);               // after those that wait already
        else { m_trial=photo; m_held=shown(true); m_given=m_held.isEmpty() ? -1 : m_held.size(); }
        m_incident=true; tellChanged(); m_hold.stop(); goOn();
    }
    bool unheard() const;                                   // there is a loss that the GUI thread doesn't know of yet
    bool incident() const { return m_incident; }
    bool stopped() const { return m_stopped; }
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
        m_writer->setMaxThreadCount(1);                     // one after the other
        for (const auto& loss : readLosses(lossesFile(),size_t(kMost)+1))
            if (const auto age=now()-loss.steady; age>=0 && age<kMinute && wall()-loss.wall<kMinute) m_losses.push_back(loss);
        if (m_losses.empty()) return;
        mark(); m_ended=m_losses.back().steady;
        m_stopped=m_incident=pause()>0;
        if (m_stopped) m_given=0;
    }
    static void mark() { if (!std::exchange(s_lossSeen,true) && careful) careful(); }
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
    static qint64 now() {
#ifdef GLANCELOT_CANVAS_TESTING
        if (testNow>=0) return testNow;
#endif
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    static qint64 wall() {
#ifdef GLANCELOT_CANVAS_TESTING
        if (testNow>=0) return testNow;
#endif
        return QDateTime::currentMSecsSinceEpoch();
    }
    static bool open(const GraphicsMessage* message) { return message && message->isVisible(); } // a closed one goes with the next event
    static void tellChanged() { if (changed) changed(); }
    QStringList shown(bool drawn) const {
        auto names=photos ? photos(drawn) : QStringList();
        names.removeIf([this](const QString& name) { return m_leftOut.contains(name); });
        return names;
    }
    qint64 pause() const {                                  // until the last minute has room for another loss
        return m_losses.size()>size_t(kMost) ? std::max(qint64(0),m_losses[m_losses.size()-size_t(kMost)-1].steady+kMinute-now()) : 0;
    }
    void lost(GraphicsWatch& window,qint64 when);
    void report(const GraphicsWatch& window,qint64 when);
    void back(GraphicsWatch& window);
    void failed(GraphicsWatch& window,const QString& reason);
    void cannotShow(GraphicsWatch& window);
    void frameShown(GraphicsWatch& window);
    void forget(GraphicsWatch* window);
    void insist(GraphicsWatch& window);
    void count();
    void enter();
    void blame();
    void goOn();
    void attempt();
    void waited();
    void retry();
    void askForFrames();
    void held();
    void say();
    void closeAll();
    void tell(QPointer<GraphicsMessage>& message,GraphicsWatch* over,GraphicsMessage::Words words,std::function<void()> act,std::function<void()> leave={},bool always=false);
    std::vector<GraphicsWatch*> lostInView() const;
    GraphicsMessage::Look look() const;

    static inline QPointer<GraphicsCard> s_card;
    static inline bool s_lossSeen{};
    static inline bool s_worked{};                          // some window of this program has had a device
    std::vector<GraphicsWatch*> m_windows;
    QTimer m_wait, m_hold;                                  // until the next try; until the card is believed
    QPointer<GraphicsMessage> m_message;                    // the card is away: one for the program, however many windows are open
    GraphicsWatch* m_teller{};                              // whose window it stands over
    QString m_said;                                         // what it says, also after the user closed it
    QSet<QString> m_leftOut;                                // photos at which the card stopped
    QStringList m_held;                                     // photos that are held back,
    qsizetype m_given{-1};                                  // apart from the first ones, which are back. 0: nothing is drawn. -1: no list
    QString m_trial;                                        // the photo that came back last
    std::vector<Loss> m_losses;                             // when windows failed: the last ones, as many as the limit needs
    QThreadPool* const m_writer=new QThreadPool;            // writes them down
    qint64 m_ended{-1};                                     // the end of the last incident
    int m_round{};                                          // how many of the last ones are of the last loss of the card
    int m_serial{}, m_tries{}, m_retried{};                 // losses of the card; tries to get a device; "Try again" without success
    bool m_incident{}, m_stopped{};
    bool m_asking{};                                        // the card is believed after the frames that were asked for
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
    bool blind() const { return (GraphicsCard::s_card && GraphicsCard::s_card->m_stopped) || ((m_lost || m_hopeless) && !m_alive); } // it can show nothing new
    GraphicsMessage* failure() const { return m_failure; }
    // What closing this window would stop, as a sentence. The message says it while the window itself can't ask. With `show` it
    // opens again if the user has closed it.
    void closingStops(const QString& sentence,bool show) {
        const bool news=std::exchange(m_closingStops,sentence)!=sentence, open=GraphicsCard::open(GraphicsCard::message());
        auto& card=GraphicsCard::card();
        if (open && news) card.say();
        if (!show || sentence.isEmpty() || !blind()) return;
        if (open) card.message()->requestActivate();
        else { card.m_said.clear(); card.say(); }           // also while the app still tries by itself
    }
#ifdef GLANCELOT_CANVAS_TESTING
    bool testOutlived() const { return !m_lost && m_seen==GraphicsCard::card().m_serial; } // it had a frame since the last loss
#endif
    ~GraphicsWatch() override {
        delete m_failure;
        if (GraphicsCard::s_card) GraphicsCard::s_card->forget(this);
    }
protected:
    bool eventFilter(QObject*,QEvent* event) override {
        switch (event->type()) {
        case QEvent::Expose: {                              // Qt draws at once when a window is shown or gets another size
            auto& card=GraphicsCard::card();
            const bool exposed=m_window->isExposed(), keep=exposed && card.m_stopped;
            if (keep) m_unseen=true;
            if (exposed && !keep && !m_exposed) expectFrame();
            if (exposed!=std::exchange(m_exposed,exposed)) card.goOn();
            return keep;
        }
        case QEvent::UpdateRequest:                         // Qt asks by itself, as often as a card comes and goes
            return blind() && !std::exchange(m_mayTry,false);
        case QEvent::ShortcutOverride:                      // accepted: no shortcut runs, and the key comes as a press
            if (!blind()) return false;
            event->accept(); return true;
        case QEvent::KeyPress: case QEvent::MouseButtonPress: case QEvent::MouseButtonDblClick: case QEvent::Wheel: case QEvent::TouchBegin:
            if (!blind()) return false;                     // the user can't see what it would do
            if (event->type()!=QEvent::KeyPress || !modifier(static_cast<QKeyEvent*>(event)->key())) GraphicsCard::card().insist(*this);
            event->ignore(); return true;                   // ignored: the system still closes the window with its own key
        default: return false;
        }
    }
private:
    friend class GraphicsCard;
    static QString name() { return QStringLiteral("glancelotGraphicsWatch"); }
    static bool modifier(int key) { return key==Qt::Key_Shift || key==Qt::Key_Control || key==Qt::Key_Alt || key==Qt::Key_AltGr || key==Qt::Key_Meta; }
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
            if ((device && device->isDeviceLost()) || GraphicsCard::lostForTest()) {
                ++m_unheard;                                // Qt may draw the next frame before the GUI thread gets the news
                post([this,when=GraphicsCard::now()] { --m_unheard; GraphicsCard::card().lost(*this,when); });
            }
        },Qt::DirectConnection);
        connect(window,&QQuickWindow::sceneGraphInitialized,this,[this] {
            m_alive=true; post([this] { GraphicsCard::card().back(*this); });
        },Qt::DirectConnection);
        // Qt sends this also after the frame that lost the card; the scene graph has ended by then.
        connect(window,&QQuickWindow::frameSwapped,this,[this] {
            if (!m_alive) return;
            if (const int serial=m_outlives.exchange(-1); serial>=0) post([this,serial] { outlived(serial); });
            if (m_asked.exchange(false)) post([this] { GraphicsCard::card().frameShown(*this); });
        },Qt::DirectConnection);
        // The first device of this window could not be made. Its render thread never tries again.
        connect(window,&QQuickWindow::sceneGraphError,this,[this](QQuickWindow::SceneGraphError,const QString& reason) {
            post([this,reason] { GraphicsCard::card().failed(*this,reason); });
        });
        window->installEventFilter(this);
    }
    template<typename Call> void post(Call call) { QMetaObject::invokeMethod(this,std::move(call),Qt::QueuedConnection); }
    // A frame that comes now shows that this device has outlived the last loss of the card.
    void expectFrame() {
        if (m_lost) return;
        m_outlives=GraphicsCard::card().m_serial; m_expects=GraphicsCard::now();
    }
    void outlived(int serial) {
        if (m_lost) return;
        m_seen=std::max(m_seen,serial);
        if (m_seen==GraphicsCard::card().m_serial) m_expects=-1;
    }
    // Or this window only says late what another one has said already. A device that was lost before fails at once. Below 0: the news
    // of its first device is on its way too.
    bool failedItself(qint64 when) const { return m_seen<0 || m_seen==GraphicsCard::card().m_serial || (m_expects>=0 && when-m_expects>=1000); }
    bool works() const { return m_alive && !m_lost && m_window->isExposed(); }
    void attempt() {
        if (std::exchange(m_hopeless,false)) {              // a new window takes its place, with a watch of its own
            m_lost=false;
            QMetaObject::invokeMethod(m_window,"graphicsAnew",Qt::QueuedConnection);
        } else { m_mayTry=true; m_window->update(); }       // Qt makes a new device before it draws
    }
    void drawAgain() {                                      // what was kept back while nothing was drawn
        expectFrame();
        if (std::exchange(m_unseen,false) && m_window->isExposed())
            QCoreApplication::postEvent(m_window,new QExposeEvent(QRegion(QRect(QPoint(),m_window->size()))));
        else m_window->update();
    }
    QQuickWindow* const m_window;
    QPointer<GraphicsMessage> m_failure;                    // this window alone could not be made
    QString m_closingStops;
    std::atomic<bool> m_alive, m_asked{};                   // there is a scene graph; the card waits for a frame of it
    std::atomic<int> m_generation{1}, m_unheard{};          // losses whose news is on its way
    std::atomic<int> m_outlives{-1};                        // the loss that this device has outlived, if there is another frame
    qint64 m_expects{-1};                                   // since when a frame should come, if none has
    int m_seen{};                                           // the losses of the card that this window's device came after
    bool m_lost{}, m_hopeless{};                            // it waits for a device; Qt never makes one for this window
    bool m_mayTry{}, m_unseen{}, m_exposed{};
};

inline bool GraphicsCard::eventFilter(QObject* watched,QEvent* event) {
    if (event->type()==QEvent::PlatformSurface && static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType()==QPlatformSurfaceEvent::SurfaceCreated)
        GraphicsWatch::follow(qobject_cast<QQuickWindow*>(watched));
    return false;
}
inline bool GraphicsCard::unheard() const { return std::any_of(m_windows.begin(),m_windows.end(),[](const GraphicsWatch* window) { return window->m_unheard>0; }); }
inline std::vector<GraphicsWatch*> GraphicsCard::lostInView() const { // a hidden window has to wait anyway
    std::vector<GraphicsWatch*> found;
    for (auto* window : m_windows) if (window->m_lost && window->m_window->isExposed()) found.push_back(window);
    return found;
}
inline void GraphicsCard::lost(GraphicsWatch& window,qint64 when) {
    window.m_lost=true; window.m_mayTry=false; window.m_asked=false; window.m_outlives=-1;
    report(window,when);
    window.m_expects=-1;
    m_hold.stop(); goOn();
    tellChanged();                                          // a frame without the photo may have come before the news
}
// A window that draws nothing notices a loss late. What another window has reported since is then no second loss of the card, but the
// failure of this window counts as well.
inline void GraphicsCard::report(const GraphicsWatch& window,qint64 when) {
    if (window.failedItself(when)) count();
    else { m_incident=true; enter(); }
}
inline void GraphicsCard::enter() {
    if (m_round>=kMost) return;
    ++m_round;
    m_losses.push_back({now(),wall()}); mark();
    if (m_losses.size()>size_t(kMost)+1) m_losses.erase(m_losses.begin());
    m_writer->start([path=lossesFile(),losses=m_losses] { writeLosses(path,losses); }); // all of them, also those that failed before
    if (pause()<=0) return;
    if (!std::exchange(m_stopped,true)) m_wait.stop();      // stopped already: it counts the seconds of a "Try again", which stays
    for (auto* window : m_windows) window->m_mayTry=false;
}
inline void GraphicsCard::count() {
    const bool further=m_incident || (m_ended>=0 && now()-m_ended<kMinute);
    ++m_serial; m_round=0; m_incident=true;
    enter();
    if (m_tries>=kTries) m_tries=0;                         // for another window; this one worked until now
    if (further) blame(); else m_trial.clear();
    if (m_stopped) return;
    for (auto* window : m_windows) if (window->works()) { window->expectFrame(); window->m_window->update(); } // it notices it now, or it goes on
}
inline void GraphicsCard::blame() {
    const auto drawn=shown(true);
    // Only the photo on trial is new since the card last held. That counts also in the minute after the trial.
    const bool trial=drawn.contains(m_trial) && std::all_of(drawn.begin(),drawn.end(),[this](const QString& name) { return name==m_trial || m_held.contains(name); });
    if (m_given==0) { m_held.clear(); m_given=-1; }         // it wasn't the photos
    else if (trial) {
        m_leftOut.insert(m_trial);
        if (m_held.removeAll(m_trial)>0) --m_given;
        if (m_held.isEmpty()) m_given=-1;
    } else { m_held=drawn; m_given=drawn.isEmpty() ? -1 : 0; }
    m_trial.clear();
    tellChanged();
}
// What comes next. Asked whenever a window was lost, is back, was shown, hidden or closed; asking too often does no harm.
inline void GraphicsCard::goOn() {
    if (m_stopped) { m_hold.stop(); say(); return; }
    if (lostInView().empty()) {
        m_wait.stop(); m_said.clear();
        if (m_message) m_message->dismiss();
    } else if (m_wait.isActive() || m_tries<kTries) {
        m_hold.stop();
        if (m_wait.isActive()) return;
        if (m_tries==0) attempt(); else m_wait.start(firstWait()<<(m_tries-1));
        return;
    } else say();                                           // the other windows go on without the one that has no device
    if (m_incident && !m_hold.isActive()) { m_asking=false; m_hold.start(holds()); }
}
inline void GraphicsCard::attempt() {
    ++m_tries;
    for (auto* window : lostInView()) window->attempt();
    m_wait.start(firstWait()<<(m_tries-1));
}
inline void GraphicsCard::waited() {
    if (m_stopped) retry();
    else if (m_tries<kTries && !lostInView().empty()) attempt();
    else goOn();
}
// The user wants to go on. After too many losses that begins after the pause, and without any photo.
inline void GraphicsCard::retry() {
    if (m_stopped && pause()>0) { m_wait.start(200); say(); return; } // often enough for the seconds on the button
    m_tries=0; ++m_retried; m_said.clear();
    if (m_message) m_message->dismiss();
    if (std::exchange(m_stopped,false)) {
        m_held=shown(false); m_given=0; m_trial.clear(); tellChanged();
        for (auto* window : m_windows) window->drawAgain();
    }
    goOn();
}
inline void GraphicsCard::back(GraphicsWatch& window) {
    if (std::exchange(window.m_lost,false) || window.m_seen<0) window.m_seen=m_serial;
    window.m_mayTry=window.m_hopeless=false;
    s_worked=true;
    if (window.m_failure) window.m_failure->dismiss();
    m_hold.stop(); goOn();
}
// A loss is noticed when something is drawn. So the card is believed after one more frame in every window that is seen.
inline void GraphicsCard::askForFrames() {
    bool asked=false;
    for (auto* window : m_windows) if (window->works()) { asked=true; window->m_asked=true; window->m_window->update(); }
    m_asking=asked;
    if (asked) m_hold.start(holds());                       // asks again when none comes; without a window goOn() does
}
inline void GraphicsCard::frameShown(GraphicsWatch& window) {
    if (!m_asking || !m_hold.isActive() || window.m_lost) return; // the news of several windows may come together: they count once
    for (auto* other : m_windows) if (other->m_asked && other->works()) return;
    m_asking=false; m_hold.stop(); held();
}
inline void GraphicsCard::held() {
    if (lostInView().empty()) m_tries=0;
    const auto wanted=shown(false);
    while (m_given>=0 && m_given<m_held.size() && !wanted.contains(m_held[m_given])) m_held.removeAt(m_given); // nobody waits for it now
    if (m_given>=0 && m_given<m_held.size()) {
        m_trial=m_held[m_given++];
        tellChanged(); m_hold.start(holds());
        return;
    }
    m_held.clear(); m_given=-1; m_incident=false; m_ended=now();
    if (lostInView().empty()) m_retried=0;
    tellChanged();
}
inline void GraphicsCard::failed(GraphicsWatch& window,const QString& reason) {
    qWarning("Glancelot: a window can't be drawn: %s",qPrintable(reason));
    const auto type=window.m_window->type();
    if (!neverWorked() && (type==Qt::ToolTip || type==Qt::Popup)) return; // gone in a moment; the next one is a new window
    window.m_hopeless=true;
    if (neverWorked() || window.m_window->metaObject()->indexOfMethod("graphicsAnew()")<0) { cannotShow(window); return; }
    window.m_lost=m_incident=true; goOn();
}
inline void GraphicsCard::cannotShow(GraphicsWatch& window) {
    const auto title=QCoreApplication::translate("GraphicsWatch","The graphics card isn't responding");
    if (neverWorked()) tell(window.m_failure,&window,{title,QCoreApplication::translate("GraphicsWatch","Glancelot can't show anything without it. Restart the computer, or install the newest driver of the graphics card, and then open Glancelot again."),
        QCoreApplication::translate("GraphicsWatch","Close Glancelot")},[] { QCoreApplication::exit(1); },{},true);
    // Panels and the presentation are new windows each time they open.
    else tell(window.m_failure,&window,{title,QCoreApplication::translate("GraphicsWatch","This window can't be shown. Close it, and open it again when the graphics card works."),
        QCoreApplication::translate("GraphicsWatch","Close the window")},[closing=QPointer<QQuickWindow>(window.m_window)] { if (closing) closing->close(); });
}
inline void GraphicsCard::forget(GraphicsWatch* window) {
    std::erase(m_windows,window);
    if (std::exchange(m_teller,m_teller==window ? nullptr : m_teller)==window) {
        delete m_message; m_said.clear();                   // it stood over this window; another one says it again
    }
    if (window->m_unheard>0) { report(*window,now()); tellChanged(); } // its news would go with it
    goOn();
}
// A key or a click in a window that can't show what it does: whoever closed the message is told again.
inline void GraphicsCard::insist(GraphicsWatch& window) {
    if (!m_stopped && window.m_hopeless && !window.m_lost) { cannotShow(window); return; }
    if (open(m_message)) { m_message->requestActivate(); return; }
    m_said.clear(); goOn();
}
inline void GraphicsCard::say() {
    const auto waiting=lostInView();
    auto* over=waiting.empty() ? nullptr : waiting.front();
    bool others=false;
    for (auto* window : m_windows) {
        if (!over && window->m_window->isExposed()) over=window;
        others=others || (!m_stopped && window->works());
    }
    if (!over) return;                                      // the next window that is shown brings it
    GraphicsMessage::Words words{QCoreApplication::translate("GraphicsWatch","The graphics card isn't responding"),QString(),
        QCoreApplication::translate("GraphicsWatch","Try again"),QCoreApplication::translate("GraphicsWatch","Try again in %1 s"),
        QCoreApplication::translate("GraphicsWatch","Close Glancelot")};
    const auto add=[&words](const QString& sentence) { words.text+=(words.text.isEmpty() ? QString() : QStringLiteral(" "))+sentence; };
    add(others ? QCoreApplication::translate("GraphicsWatch","“%1” can't be shown until it works again. The other windows go on working.").arg(over->m_window->title())
               : QCoreApplication::translate("GraphicsWatch","Glancelot can't show anything until it works again. Your photos are safe."));
    if (m_retried>1) add(QCoreApplication::translate("GraphicsWatch","Trying again hasn't helped. Close Glancelot and open it again. If that doesn't help either, restart the computer."));
    else if (!others) add(QCoreApplication::translate("GraphicsWatch","If trying again doesn't help, restart the computer."));
    if (m_stopped) add(QCoreApplication::translate("GraphicsWatch","A graphics card that keeps failing gets a pause first."));
    if (others) words.leave.clear();
    const auto says=words.text;                             // without what may end while the message is open
    for (const auto* window : m_windows) if (window->blind() && !window->m_closingStops.isEmpty()) words.text=says+QLatin1Char('\n')+window->m_closingStops;
    // A message goes with its window when that one is minimised or hidden. Then another window that waits gets it.
    const bool hidden=open(m_message) && m_teller && m_teller!=over && !m_teller->m_window->isExposed();
    if (says!=m_said || hidden) {
        qWarning("Glancelot: the graphics card isn't responding (loss %d, %d tries)",m_serial,m_tries);
        m_said=says; m_teller=over;
        if (m_message) m_message->dismiss();
        tell(m_message,over,words,[] { card().retry(); },[] { card().closeAll(); });
    }
    if (!open(m_message)) return;                           // the user closed it
    m_message->reword(words.text);
    m_message->wait(m_stopped && m_wait.isActive() ? int((pause()+999)/1000) : 0);
}
// Like QCoreApplication::quit(), but the message stays when a window doesn't close yet: files that are being moved are stopped first.
inline void GraphicsCard::closeAll() {
    std::vector<QPointer<QQuickWindow>> all;
    for (const bool first : {true,false}) for (const auto* window : m_windows) if (window->m_closingStops.isEmpty()!=first) all.emplace_back(window->m_window);
    for (const auto& window : all) if (window && window->handle() && !window->close()) return;
    QCoreApplication::quit();
}
inline void GraphicsCard::tell(QPointer<GraphicsMessage>& message,GraphicsWatch* over,GraphicsMessage::Words words,std::function<void()> act,std::function<void()> leave,bool always) {
    if (open(message)) return;
    message=new GraphicsMessage(over->m_window,look(),std::move(words),std::move(act),std::move(leave),always);
    message->show(); message->requestActivate();
}
// Main.qml gives its window the colours of the theme and the text size of the app. Without that window: those of the system.
inline GraphicsMessage::Look GraphicsCard::look() const {
    GraphicsMessage::Look look{QGuiApplication::palette(),QGuiApplication::font()};
    for (const auto* window : m_windows) {
        if (!window->m_window->inherits("QQuickApplicationWindow")) continue;
        look.font=window->m_window->property("font").value<QFont>();
        const auto* own=window->m_window->property("palette").value<QObject*>();
        if (!own) break;
        const std::pair<const char*,QPalette::ColorRole> roles[]{{"window",QPalette::Window},{"windowText",QPalette::WindowText},
            {"button",QPalette::Button},{"buttonText",QPalette::ButtonText},{"highlight",QPalette::Highlight}};
        for (const auto& [name,role] : roles) if (const auto colour=own->property(name).value<QColor>(); colour.isValid()) look.colours.setColor(role,colour);
        break;
    }
    return look;
}
}
