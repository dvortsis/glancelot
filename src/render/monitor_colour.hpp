#pragma once
#include "output_color.hpp"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QGuiApplication>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QMutexLocker>
#include <QPointer>
#include <QScreen>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>
#include <QWindow>
#include <algorithm>
#include <functional>
#include <memory>
#include <utility>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <QFile>
#include <QtGui/qscreen_platform.h>
#include <string>
#include <vector>
#endif

// D4: which colours a photo gets on the monitor it is on. One way for every window that draws photos.
//
// MonitorColours, one for the program, knows what the system says about each display and keeps the tables. WindowColours, one for each
// window with a canvas, decides which display counts and hands its table to the canvases of that window. Both live on the GUI thread.
// Profiles are read, and tables made, on one thread of their own. Until an answer is there, a window keeps the table it has.
//
// Qt 6.8 doesn't give a screen's colour profile. On Windows the system is asked directly. Elsewhere there is no answer without another
// library, so photos stay in sRGB, and the capability page says so.
namespace glancelot::render {
enum class MonitorState {
    Reading,  // nobody knows yet
    Matched,  // the table turns sRGB into the monitor's colours
    Srgb,     // the monitor's profile is sRGB, within a step of 255
    BySystem, // the system turns sRGB into the monitor's colours itself (HDR, automatic colour management)
    NoProfile,
    Unusable, // there is a profile, but it can't be read, or isn't for an RGB display
    Remote,   // a remote desktop session: the system doesn't know the monitor that the person sits at
    Unsaid    // the system doesn't say, and hasn't since the display is there
};
struct MonitorLook {
    MonitorState state{MonitorState::Unsaid};
    QString profile;    // its name, for Matched and Srgb
    QByteArray content; // a hash of the profile
    QImage table;       // for setOutputColorLut; null: leave sRGB as it is
    bool sameAs(const MonitorLook& other) const { return state==other.state && content==other.content; }
    bool matches() const { return state==MonitorState::Matched || state==MonitorState::Srgb || state==MonitorState::BySystem; }
    // The one sentence for the settings and the capability page.
    QString sentence() const {
        switch (state) {
        case MonitorState::Reading: return QCoreApplication::translate("MonitorColour","The monitor's colour profile is being read.");
        case MonitorState::Matched: return QCoreApplication::translate("MonitorColour","Photos use the monitor's colour profile: %1.").arg(profile);
        case MonitorState::Srgb: return QCoreApplication::translate("MonitorColour","The monitor's colour profile is sRGB, so photos already fit it.");
        case MonitorState::BySystem: return QCoreApplication::translate("MonitorColour","Windows matches the colours to this monitor.");
        case MonitorState::NoProfile: return QCoreApplication::translate("MonitorColour","This monitor has no colour profile, so photos are shown in sRGB.");
        case MonitorState::Unusable: return QCoreApplication::translate("MonitorColour","This monitor's colour profile can't be used, so photos are shown in sRGB.");
        case MonitorState::Remote: case MonitorState::Unsaid: break;
        }
        return QCoreApplication::translate("MonitorColour","The system doesn't tell Glancelot this monitor's colour profile, so photos are shown in sRGB.");
    }
};
// What the system says: Matched with the bytes of a profile, or a state without one.
struct MonitorAnswer { MonitorState state{MonitorState::Unsaid}; QByteArray profile; };
// In a remote desktop session the system knows nothing about the monitor that the person sits at, and may say nothing at all, or still
// name the profile of the one here. So "remote" is an answer of its own. Unlike silence, it ends what was known before the session began.
inline MonitorAnswer answerIn(bool remoteSession,const std::function<MonitorAnswer()>& system) {
    return remoteSession ? MonitorAnswer{MonitorState::Remote,{}} : system();
}

#ifdef Q_OS_WIN
namespace windows_colour {
// Whether Windows itself turns sRGB into the colours of this display. Nothing: it doesn't say.
inline std::optional<bool> managed(const std::wstring& display) {
    std::vector<DISPLAYCONFIG_PATH_INFO> paths; std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    LONG result=ERROR_INSUFFICIENT_BUFFER;
    for (int attempt=0;attempt<3 && result==ERROR_INSUFFICIENT_BUFFER;++attempt) { // a monitor can come between the two calls
        UINT32 pathCount=0, modeCount=0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS,&pathCount,&modeCount)!=ERROR_SUCCESS) return std::nullopt;
        paths.resize(pathCount); modes.resize(modeCount);
        result=QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS,&pathCount,paths.data(),&modeCount,modes.data(),nullptr);
        if (result==ERROR_SUCCESS) paths.resize(pathCount);
    }
    if (result!=ERROR_SUCCESS) return std::nullopt;
    bool found=false;
    for (const auto& path : paths) { // several for one display whose picture is shown twice
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
        source.header.type=DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME; source.header.size=sizeof(source);
        source.header.adapterId=path.sourceInfo.adapterId; source.header.id=path.sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&source.header)!=ERROR_SUCCESS || display!=source.viewGdiDeviceName) continue;
        DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO colour{};
        colour.header.type=DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO; colour.header.size=sizeof(colour);
        colour.header.adapterId=path.targetInfo.adapterId; colour.header.id=path.targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&colour.header)!=ERROR_SUCCESS) return std::nullopt;
        if (colour.advancedColorEnabled || colour.wideColorEnforced) return true;
        found=true;
    }
    if (!found) return std::nullopt;
    return false;
}
inline MonitorAnswer askSystem(const QString& name) {
    const std::wstring display=name.toStdWString();
    const auto system=managed(display);
    if (!system) return {MonitorState::Unsaid,{}}; // better no conversion than two
    if (*system) return {MonitorState::BySystem,{}};
    const HDC dc=CreateDCW(L"DISPLAY",display.c_str(),nullptr,nullptr);
    if (!dc) return {MonitorState::Unsaid,{}};
    DWORD length=0; GetICMProfileW(dc,&length,nullptr);
    std::wstring path(length<=32768 ? length : 0,L'\0');
    const bool found=!path.empty() && GetICMProfileW(dc,&length,path.data());
    DeleteDC(dc);
    if (!found) return {MonitorState::NoProfile,{}};
    path.resize(wcslen(path.c_str()));
    // A profile on a network drive that doesn't answer would hold the only thread.
    if (path.size()<3 || path[1]!=L':' || GetDriveTypeW(path.substr(0,3).c_str())!=DRIVE_FIXED) return {MonitorState::Unusable,{}};
    QFile file(QString::fromStdWString(path));
    if (!file.open(QIODevice::ReadOnly) || file.size()>output_color::maximumProfileBytes) return {MonitorState::Unusable,{}};
    return {MonitorState::Matched,file.read(output_color::maximumProfileBytes+1)};
}
inline MonitorAnswer ask(const QString& name) { return answerIn(GetSystemMetrics(SM_REMOTESESSION)!=0,[&name] { return askSystem(name); }); }
// The system's name of the display, such as \\.\DISPLAY1. QScreen::name() is the name of the monitor's model. On the GUI thread.
inline QString nameOf(const QScreen* screen) {
    const auto* native=screen ? screen->nativeInterface<QNativeInterface::QWindowsScreen>() : nullptr;
    MONITORINFOEXW info{}; info.cbSize=sizeof(info);
    return native && GetMonitorInfoW(native->handle(),&info) ? QString::fromWCharArray(info.szDevice) : QString();
}
}
#endif

// Who wants to hear of a change: a function for each object, until the object goes or brings another one.
class ColourListeners {
    struct Listener { QPointer<QObject> owner; std::function<void()> changed; };
    QList<Listener> m_all;
public:
    void add(QObject* owner,std::function<void()> changed) {
        m_all.removeIf([owner](const Listener& one) { return !one.owner || one.owner==owner; });
        m_all.append({owner,std::move(changed)});
    }
    void tell() const { const auto all=m_all; for (const auto& one : all) if (one.owner) one.changed(); }
};

class WindowColours;
class MonitorColours final : public QObject {
public:
    static constexpr int kTables=8;
    // What the app asks. The tests put generated displays in their place, before they make the first window.
    static inline std::function<MonitorAnswer(const QString& display)> ask= // on a thread
#ifdef Q_OS_WIN
        windows_colour::ask;
#else
        nullptr;
#endif
    static inline std::function<QString(const QScreen*)> nameOf= // empty: unknown
#ifdef Q_OS_WIN
        windows_colour::nameOf;
#else
        nullptr;
#endif
    static inline int refreshEvery=5000; // milliseconds: no system tells when a profile is changed

    static MonitorColours& all() { if (!s_all) s_all=new MonitorColours; return *s_all; }
    ~MonitorColours() override {
        s_all=nullptr;
        { const QMutexLocker lock(&m_box->mutex); m_box->owner=nullptr; }
        if (m_pool->waitForDone(200)) delete m_pool; // otherwise the system doesn't answer, and it is left behind
    }
    // What is known about a display. An unknown one is asked about, and the listeners hear of the answer.
    MonitorLook look(const QString& display) {
        if (display.isEmpty() || !ask) return {};
        if (const auto known=m_known.constFind(display); known!=m_known.cend()) return *known;
        m_known.insert(display,{MonitorState::Reading,{},{},{}});
        m_waiting.prepend(display); next();
        if (!m_timer.isActive()) m_timer.start(refreshEvery);
        return m_known.value(display);
    }
    MonitorLook look(const QScreen* screen) { return look(screen && nameOf ? nameOf(screen) : QString()); }
    void refresh(); // looks at every display again. The same answer changes nothing
    void listen(QObject* owner,std::function<void()> changed) { m_listeners.add(owner,std::move(changed)); }
private:
    struct Box { QMutex mutex; MonitorColours* owner{}; QList<MonitorLook> kept; }; // `kept` belongs to the thread
    MonitorColours() : QObject(QCoreApplication::instance()) {
        m_box->owner=this; m_pool->setMaxThreadCount(1);
        connect(&m_timer,&QTimer::timeout,this,[this] { glance(); });
        auto* const app=qobject_cast<QGuiApplication*>(QCoreApplication::instance());
        if (!app) return;
        connect(app,&QGuiApplication::applicationStateChanged,this,[this](Qt::ApplicationState state) { if (state==Qt::ApplicationActive) refresh(); });
        connect(app,&QGuiApplication::screenAdded,this,[this] { refresh(); });
        connect(app,&QGuiApplication::screenRemoved,this,[this] { refresh(); });
    }
    void glance(); // refresh(), if somebody can see it
    static MonitorLook understand(const MonitorAnswer& answer,QList<MonitorLook>& kept) { // on the thread
        if (answer.state!=MonitorState::Matched) return {answer.state,{},{},{}};
        const QByteArray content=QCryptographicHash::hash(answer.profile,QCryptographicHash::Sha256);
        for (qsizetype i=0;i<kept.size();++i) if (kept[i].content==content) { kept.move(i,0); return kept.first(); }
        MonitorLook found{MonitorState::Unusable,{},content,{}};
        if (const auto profile=output_color::monitorProfile(answer.profile)) if (const auto table=output_color::makeAtlas(*profile)) {
            found.state=table->isNull() ? MonitorState::Srgb : MonitorState::Matched;
            found.table=*table;
            found.profile=profile->description().simplified().left(80);
            if (found.profile.isEmpty()) found.profile=QStringLiteral("ICC");
        }
        kept.prepend(found);
        if (kept.size()>kTables) kept.removeLast();
        return found;
    }
    void next() {
        if (m_busy || m_waiting.isEmpty() || !ask) return;
        m_busy=true;
        m_pool->start([box=m_box,display=m_waiting.takeFirst(),question=ask] {
            const MonitorLook found=understand(question(display),box->kept);
            const QMutexLocker lock(&box->mutex);
            if (auto* const owner=box->owner) QMetaObject::invokeMethod(owner,[owner,display,found] { owner->answered(display,found); },Qt::QueuedConnection);
        });
    }
    void answered(const QString& display,const MonitorLook& found);
    static inline MonitorColours* s_all{};
    std::shared_ptr<Box> m_box=std::make_shared<Box>();
    QThreadPool* m_pool=new QThreadPool;
    QHash<QString,MonitorLook> m_known; // by the system's name of the display; only displays that are there
    QStringList m_waiting;
    bool m_busy{};
    ColourListeners m_listeners;
    QTimer m_timer;
};

// The system moves a window to another screen when most of it is there. While the window still moves, it keeps its colours, so that
// nothing flickers at the border; they change once, when it has stopped.
class WindowColours final : public QObject {
public:
    static inline int settles=150; // milliseconds without a move
    static WindowColours* of(const QWindow* window) { return window ? s_windows.value(window) : nullptr; }
    static WindowColours* follow(QWindow* window) { if (!window) return nullptr; auto* const known=of(window); return known ? known : new WindowColours(window); }
    static const QHash<const QWindow*,WindowColours*>& all() { return s_windows; }
    ~WindowColours() override { s_windows.remove(m_window); }
    const MonitorLook& look() const { return m_look; } // of the display that counts
    const QImage& table() const { return m_table; }    // what the canvases use: the one before, while the display's own is being read
    bool seen() const { return m_window->isExposed(); }
    void listen(QObject* owner,std::function<void()> changed) { m_listeners.add(owner,std::move(changed)); }
    void update() {
        const MonitorLook now=MonitorColours::all().look(m_display);
        const bool fresh=!now.sameAs(m_look);
        const bool other=now.state!=MonitorState::Reading && now.table.cacheKey()!=m_table.cacheKey();
        if (!fresh && !other) return;
        m_look=now;
        if (other) m_table=now.table;
        m_listeners.tell();
    }
    void moved() {
        const QString display=here();
        if (display==m_display) { m_settle.stop(); return; }
        if (m_window->isVisible()) m_settle.start(settles); else settled();
    }
private:
    explicit WindowColours(QWindow* window) : QObject(window),m_window(window) {
        s_windows.insert(window,this);
        m_settle.setSingleShot(true); connect(&m_settle,&QTimer::timeout,this,[this] { settled(); });
        connect(window,&QWindow::screenChanged,this,[this] { moved(); });
        for (const auto change : {&QWindow::xChanged,&QWindow::yChanged,&QWindow::widthChanged,&QWindow::heightChanged})
            connect(window,change,this,[this] { if (m_settle.isActive()) moved(); });
        settled();
    }
    QString here() const { const auto* screen=m_window->screen(); return screen && MonitorColours::nameOf ? MonitorColours::nameOf(screen) : QString(); }
    void settled() { m_settle.stop(); m_display=here(); update(); }
    static inline QHash<const QWindow*,WindowColours*> s_windows;
    QWindow* m_window;
    QString m_display;
    MonitorLook m_look;
    QImage m_table;
    QTimer m_settle;
    ColourListeners m_listeners;
};

inline void MonitorColours::answered(const QString& display,const MonitorLook& found) {
    m_busy=false;
    // Behind a lock screen or a question of Windows, and while a display sleeps, the system may not answer. That says nothing new, so
    // what it said last stays, until it says something else or the display goes.
    const auto known=m_known.find(display);
    const bool silent=found.state==MonitorState::Unsaid && known!=m_known.end() && known->state!=MonitorState::Reading;
    if (known!=m_known.end() && !silent && !known->sameAs(found)) {
        *known=found;
        const auto windows=WindowColours::all().values();
        for (auto* window : windows) window->update(); // first, so that whoever listens finds every window as it is now
        m_listeners.tell();
    }
    next();
}
inline void MonitorColours::refresh() {
    if (nameOf) {
        QStringList present;
        const auto screens=QGuiApplication::screens();
        for (const auto* screen : screens) present.append(nameOf(screen));
        m_known.removeIf([&](const std::pair<const QString&,MonitorLook&>& one) { return !present.contains(one.first); });
        m_waiting.removeIf([&](const QString& display) { return !present.contains(display); });
    }
    const auto known=m_known.keys(); // a window that finds another display now asks about that one itself
    const auto windows=WindowColours::all().values();
    for (auto* window : windows) window->moved();
    for (const auto& display : known) if (!m_waiting.contains(display)) m_waiting.append(display);
    next();
}
inline void MonitorColours::glance() {
    const auto& windows=WindowColours::all();
    m_timer.setInterval(refreshEvery);
    if (std::any_of(windows.cbegin(),windows.cend(),[](const WindowColours* window) { return window->seen(); })) refresh();
}
} // namespace glancelot::render
