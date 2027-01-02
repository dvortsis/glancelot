#pragma once
#include <QAccessible>
#include <QCloseEvent>
#include <QElapsedTimer>
#include <QFont>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QPointer>
#include <QRasterWindow>
#include <QScreen>
#include <QStyleHints>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <utility>

// D3: says that the graphics card doesn't work. The processor paints it, because nothing else can be shown in this state, so it can
// use neither QML nor Qt Quick's accessibility. graphics_watch.hpp decides when it is shown, and keeps keys and clicks away from a
// window that can't show what they do. So the message isn't modal: windows that work go on, and every window can be closed.
namespace glancelot::render {

class GraphicsMessage final : public QRasterWindow {
public:
    struct Look { QPalette colours; QFont font; };
    // `waits` is the first button while it is unavailable, with the seconds as %1. `leave` is a second button, if there is one.
    struct Words { QString title, text, action; QString waits={}, leave={}; };
    // `act` runs for the first button, and then the message goes, unless that made it wait. With `always` it also runs when the
    // message is closed in another way. `leave` runs for the second button, and the message stays.
    GraphicsMessage(QWindow* over,const Look& look,Words words,std::function<void()> act,std::function<void()> leave={},bool always=false)
        : m_words(std::move(words)),m_colours(look.colours),m_act(std::move(act)),m_leave(std::move(leave)),m_always(always),m_font(look.font) {
        setObjectName(QStringLiteral("graphicsMessage"));
        setTitle(m_words.title);
        setFlags(Qt::Dialog);
        setTransientParent(over);
        m_titleFont.setBold(true);
        if (m_font.pixelSize()>0) m_titleFont.setPixelSize(m_font.pixelSize()*6/5); else m_titleFont.setPointSizeF(m_font.pointSizeF()*1.2);
        m_width=std::max(kWidth,int(QFontMetricsF(m_font).averageCharWidth()*60)); // the lines stay readable with large letters
        if (over && over->screen()) { setScreen(over->screen()); findRoom(); }
        if (!m_room.isNull()) m_width=std::min(m_width,m_room.width());
        arrange();
        if (!m_room.isNull()) setPosition(inRoom(over->geometry().center()-QRect(QPoint(),m_size).center()));
    }
    ~GraphicsMessage() override;
    const Words& words() const { return m_words; }
    const QPalette& colours() const { return m_colours; }
    const QFont& font() const { return m_font; }
    QRectF textArea() const { return m_textArea; }
    int buttons() const { return m_words.leave.isEmpty() ? 1 : 2; }
    int chosen() const { return m_chosen; }                 // the button that has the keyboard: the first one, until the user goes on
    QRectF button(int which=0) const { return m_buttons[size_t(which)]; }
    bool available(int which) const { return which==1 || m_seconds==0; }
    QString label(int which) const { return which==1 ? m_words.leave : available(0) ? m_words.action : m_words.waits.arg(m_seconds); }
    void press(int which) {
        if (!available(which)) return;
        if (which==1) {                                     // the second half of a double click asks for nothing more
            if (m_left.isValid() && m_left.elapsed()<QGuiApplication::styleHints()->mouseDoubleClickInterval()) return;
            m_left.start();
        }
        const auto run=which==1 ? m_leave : m_act; const QPointer<GraphicsMessage> here(this);
        if (run) run();
        if (here && which==0 && available(0)) dismiss();
    }
    void dismiss() { m_act={}; close(); }                   // what it says is over
    // A reader is told when the button changes, but not each second.
    void wait(int seconds) {
        const int before=std::exchange(m_seconds,seconds);
        if (before!=seconds) update();
        if ((before>0)==(seconds>0) || !QAccessible::isActive()) return;
        QAccessible::State changed; changed.disabled=true;
        QAccessibleStateChangeEvent event(reader(2),changed); QAccessible::updateAccessibility(&event);
        announce(2,QAccessible::NameChanged);
    }
    // A reader hears the last line, if there is one: what has just become of the files.
    void reword(const QString& text) {
        if (std::exchange(m_words.text,text)==text) return;
        arrange(); update();
        findRoom();                                         // the user may have moved it to another screen
        if (!m_room.isNull() && inRoom(position())!=position()) setPosition(inRoom(position()));
        if (!text.contains(QLatin1Char('\n')) || !QAccessible::isActive()) return;
        QAccessibleAnnouncementEvent event(reader(0),text.section(QLatin1Char('\n'),-1)); QAccessible::updateAccessibility(&event);
    }
    QAccessibleInterface* accessibleRoot() const override { return reader(0); }
    QAccessibleInterface* reader(int part) const;           // 0: the window, 1: the text, 2 and 3: the buttons
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setLayoutDirection(QGuiApplication::layoutDirection());
        painter.fillRect(QRect(QPoint(),size()),m_colours.window());
        painter.setPen(m_colours.color(QPalette::WindowText));
        painter.setFont(m_titleFont); painter.drawText(m_titleArea,kWords,m_words.title);
        painter.setFont(m_font); painter.drawText(m_textArea,kWords,m_words.text);
        for (int which=0;which<buttons();++which) {
            const bool chosen=which==m_chosen;
            painter.setOpacity(1); painter.setBrush(m_colours.button());
            painter.setPen(QPen(m_colours.color(chosen ? QPalette::Highlight : QPalette::ButtonText),chosen ? 2 : 1));
            painter.drawRoundedRect(button(which).adjusted(1,1,-1,-1),8,8);
            painter.setOpacity(available(which) ? 1 : .6);
            painter.setPen(m_colours.color(QPalette::ButtonText)); painter.drawText(button(which),Qt::AlignCenter,label(which));
        }
    }
    void keyPressEvent(QKeyEvent* event) override {
        if (event->isAutoRepeat()) return;
        switch (event->key()) {
        case Qt::Key_Escape: close(); break;
        case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Space: press(m_chosen); break;
        case Qt::Key_Tab: case Qt::Key_Backtab:             // not Left and Right, which step through the photos
            if (buttons()>1) { m_chosen=1-m_chosen; update(); announce(2+m_chosen,QAccessible::Focus); }
            break;
        default: break;
        }
    }
    void mousePressEvent(QMouseEvent* event) override { m_pressed=event->button()==Qt::LeftButton ? under(event->position()) : -1; }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button()!=Qt::LeftButton) return;
        if (const int which=std::exchange(m_pressed,-1); which>=0 && which==under(event->position())) press(which);
    }
    void showEvent(QShowEvent*) override { announce(0,QAccessible::Alert); }
    void focusInEvent(QFocusEvent*) override { announce(2+m_chosen,QAccessible::Focus); }
    void closeEvent(QCloseEvent* event) override {
        event->accept(); deleteLater();
        if (const auto run=std::exchange(m_act,{}); run && m_always) run();
    }
private:
    static constexpr int kWidth=440, kMargin=24, kGap=8;
    static constexpr int kWords=int(Qt::AlignLeading)|int(Qt::AlignTop)|int(Qt::TextWordWrap);
    int under(QPointF at) const {
        for (int which=0;which<buttons();++which) if (button(which).contains(at)) return which;
        return -1;
    }
    void findRoom() { if (screen()) m_room=screen()->availableGeometry().adjusted(kGap,40,-kGap,-kGap); } // 40: for the title bar
    QPoint inRoom(QPoint at) const {
        return {std::clamp(at.x(),m_room.left(),std::max(m_room.left(),m_room.right()+1-m_size.width())),
                std::clamp(at.y(),m_room.top(),std::max(m_room.top(),m_room.bottom()+1-m_size.height()))};
    }
    void arrange() {
        const QFontMetricsF metrics(m_font);
        const qreal inside=m_width-2*kMargin, high=std::max(32.0,std::ceil(metrics.height())+2*kGap); // 32 and the corner of 8: Theme.qml
        const auto height=[&](const QFont& font,const QString& text){return std::ceil(QFontMetricsF(font).boundingRect(QRectF(0,0,inside,10000),kWords,text).height());};
        const auto wide=[&](const QString& label){return label.isEmpty() ? 0.0 : std::min(inside,std::ceil(metrics.horizontalAdvance(label))+4*kGap);};
        m_titleArea={kMargin,kMargin,inside,height(m_titleFont,m_words.title)};
        m_textArea={kMargin,m_titleArea.bottom()+kGap,inside,height(m_font,m_words.text)};
        // Neither button moves or grows when the seconds come: a click must never land on the other one.
        const qreal first=std::max(wide(m_words.action),m_words.waits.isEmpty() ? 0.0 : wide(m_words.waits.arg(88))), second=wide(m_words.leave);
        const qreal top=m_textArea.bottom()+kMargin, end=m_width-kMargin;
        const bool beside=second>0 && first+kGap+second<=inside, mirrored=QGuiApplication::layoutDirection()==Qt::RightToLeft;
        const auto place=[&](qreal right,qreal y,qreal width){return QRectF(mirrored ? m_width-right : right-width,y,width,high);};
        m_buttons={place(beside ? end-second-kGap : end,top,first),place(end,second>0 && !beside ? top+high+kGap : top,second)};
        m_size={m_width,int(std::ceil(std::max(m_buttons[0].bottom(),m_buttons[1].bottom())+kMargin))};
        setMinimumSize(m_size); setMaximumSize(m_size); resize(m_size);
    }
    void announce(int part,QAccessible::Event what) const {
        if (!QAccessible::isActive()) return;
        QAccessibleEvent event(reader(part),what); QAccessible::updateAccessibility(&event);
    }
    Words m_words;
    QPalette m_colours;
    std::function<void()> m_act;
    std::function<void()> m_leave;
    bool m_always{};
    int m_width{kWidth}, m_seconds{}, m_chosen{}, m_pressed{-1}; // until the first button is available; buttons: 0 and 1
    QFont m_font, m_titleFont{m_font};
    QElapsedTimer m_left;                                   // since the second button was pressed
    QRect m_room;                                           // of the screen, or null
    QSize m_size;
    QRectF m_titleArea, m_textArea;
    std::array<QRectF,2> m_buttons;
    mutable std::array<QAccessible::Id,4> m_readers{};
};

// UX-11: what a screen reader finds in the message: a dialog with its title, in it the text and the buttons, which it can press.
class GraphicsMessageReader final : public QAccessibleInterface, public QAccessibleActionInterface {
public:
    GraphicsMessageReader(GraphicsMessage* message,int part) : m_message(message),m_part(part) {}
    bool isValid() const override { return !m_message.isNull(); }
    QObject* object() const override { return m_part==0 ? m_message.data() : nullptr; }
    QWindow* window() const override { return m_message.data(); }
    QAccessibleInterface* parent() const override {
        return m_part==0 ? QAccessible::queryAccessibleInterface(QCoreApplication::instance()) : m_message ? m_message->reader(0) : nullptr;
    }
    QAccessibleInterface* child(int index) const override { return m_message && index>=0 && index<childCount() ? m_message->reader(index+1) : nullptr; }
    QAccessibleInterface* childAt(int x,int y) const override {
        for (int index=0;index<childCount();++index) if (auto* part=child(index); part && part->rect().contains(x,y)) return part;
        return nullptr;
    }
    QAccessibleInterface* focusChild() const override { return m_message ? child(1+m_message->chosen()) : nullptr; }
    int childCount() const override { return m_part==0 && m_message ? 1+m_message->buttons() : 0; }
    int indexOfChild(const QAccessibleInterface* one) const override {
        for (int index=0;index<childCount();++index) if (child(index)==one) return index;
        return -1;
    }
    QString text(QAccessible::Text which) const override {
        if (!m_message) return {};
        const auto& words=m_message->words();
        if (which==QAccessible::Name) return m_part==0 ? words.title : m_part==1 ? words.text : m_message->label(m_part-2);
        return which==QAccessible::Description && m_part==0 ? words.text : QString(); // some readers say no more of a new dialog
    }
    void setText(QAccessible::Text,const QString&) override {}
    QRect rect() const override {
        if (!m_message) return {};
        const QRect inside=m_part==0 ? QRect(QPoint(),m_message->size()) : (m_part==1 ? m_message->textArea() : m_message->button(m_part-2)).toAlignedRect();
        return {m_message->mapToGlobal(inside.topLeft()),inside.size()};
    }
    QAccessible::Role role() const override { return m_part==0 ? QAccessible::Dialog : m_part==1 ? QAccessible::StaticText : QAccessible::Button; }
    QAccessible::State state() const override {
        QAccessible::State now;
        const bool active=m_message && m_message->isActive();
        if (m_part==0) now.active=active;
        if (m_part==1) now.readOnly=true;
        if (m_part>=2 && m_message) { now.focusable=true; now.focused=active && m_message->chosen()==m_part-2; now.disabled=!m_message->available(m_part-2); }
        return now;
    }
    void* interface_cast(QAccessible::InterfaceType type) override {
        return type==QAccessible::ActionInterface && m_part>=2 ? static_cast<QAccessibleActionInterface*>(this) : nullptr;
    }
    QStringList actionNames() const override { return {pressAction()}; }
    void doAction(const QString& name) override { if (name==pressAction() && m_message) m_message->press(m_part-2); }
    QStringList keyBindingsForAction(const QString&) const override { return {}; }
private:
    QPointer<GraphicsMessage> m_message;
    int m_part;
};
inline QAccessibleInterface* GraphicsMessage::reader(int part) const {
    auto& id=m_readers[size_t(part)];
    if (!id) id=QAccessible::registerAccessibleInterface(new GraphicsMessageReader(const_cast<GraphicsMessage*>(this),part)); // Qt owns it now
    return QAccessible::accessibleInterface(id);
}
inline GraphicsMessage::~GraphicsMessage() {
    for (const auto id : m_readers) if (id) QAccessible::deleteAccessibleInterface(id);
}
}
