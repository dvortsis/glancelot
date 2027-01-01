#pragma once
#include <QAccessible>
#include <QCloseEvent>
#include <QElapsedTimer>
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
    struct Words { QString title, text, action; };
    // `act` runs for the button. With `always` it also runs when the message is closed in another way.
    GraphicsMessage(QWindow* over,const QPalette& colours,Words words,std::function<void()> act,bool always=false)
        : m_words(std::move(words)),m_colours(colours),m_act(std::move(act)),m_always(always) {
        setObjectName(QStringLiteral("graphicsMessage"));
        setTitle(m_words.title);
        setFlags(Qt::Dialog);
        setTransientParent(over);
        m_titleFont.setBold(true);
        if (m_font.pixelSize()>0) m_titleFont.setPixelSize(m_font.pixelSize()*6/5); else m_titleFont.setPointSizeF(m_font.pointSizeF()*1.2);
        const QRect room=over&&over->screen()?over->screen()->availableGeometry():QRect(0,0,kWidth,kWidth);
        const qreal width=std::min(kWidth,room.width()), inside=width-2*kMargin;
        const auto height=[&](const QFont& font,const QString& text){return std::ceil(QFontMetricsF(font).boundingRect(QRectF(0,0,inside,10000),kWords,text).height());};
        m_titleArea={kMargin,kMargin,inside,height(m_titleFont,m_words.title)};
        m_textArea={kMargin,m_titleArea.bottom()+kGap,inside,height(m_font,m_words.text)};
        const QFontMetricsF metrics(m_font);
        const QSizeF button(std::min(inside,std::ceil(metrics.horizontalAdvance(m_words.action))+4*kGap),std::max(32.0,std::ceil(metrics.height())+2*kGap)); // 32 and the corner of 8: Theme.qml
        const bool mirrored=QGuiApplication::layoutDirection()==Qt::RightToLeft;
        m_button={QPointF(mirrored?kMargin:width-kMargin-button.width(),m_textArea.bottom()+kMargin),button};
        const QSize size(int(width),int(std::ceil(m_button.bottom()+kMargin)));
        setMinimumSize(size); setMaximumSize(size); resize(size);
        if (over) setPosition(over->geometry().center()-QRect(QPoint(),size).center());
    }
    ~GraphicsMessage() override;
    const Words& words() const { return m_words; }
    const QPalette& colours() const { return m_colours; }
    QRectF textArea() const { return m_textArea; }
    QRectF button() const { return m_button; }
    void act() { const auto run=std::exchange(m_act,{}); close(); if (run) run(); }
    void dismiss() { m_act={}; close(); }                   // what it says is over
    void reword(const QString& text) { if (std::exchange(m_words.text,text)!=text) update(); } // quietly: no reader is told
    void ignoreDoubleClick() { m_shown.start(); }           // the press that opened it may be half of one
    QAccessibleInterface* accessibleRoot() const override { return reader(0); }
    QAccessibleInterface* reader(int part) const;           // 0: the window, 1: the text, 2: the button
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setLayoutDirection(QGuiApplication::layoutDirection());
        painter.fillRect(QRect(QPoint(),size()),m_colours.window());
        painter.setPen(m_colours.color(QPalette::WindowText));
        painter.setFont(m_titleFont); painter.drawText(m_titleArea,kWords,m_words.title);
        painter.setFont(m_font); painter.drawText(m_textArea,kWords,m_words.text);
        painter.setPen(QPen(m_colours.color(QPalette::Highlight),2)); // the only control, so it always has the keyboard
        painter.setBrush(m_colours.button());
        painter.drawRoundedRect(m_button.adjusted(1,1,-1,-1),8,8);
        painter.setPen(m_colours.color(QPalette::ButtonText)); painter.drawText(m_button,Qt::AlignCenter,m_words.action);
    }
    void keyPressEvent(QKeyEvent* event) override {
        if (event->isAutoRepeat() || tooSoon()) return;
        if (event->key()==Qt::Key_Escape) close();
        else if (event->key()==Qt::Key_Return || event->key()==Qt::Key_Enter || event->key()==Qt::Key_Space) act();
    }
    void mousePressEvent(QMouseEvent* event) override { m_pressed=!tooSoon() && event->button()==Qt::LeftButton && m_button.contains(event->position()); }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (std::exchange(m_pressed,false) && event->button()==Qt::LeftButton && m_button.contains(event->position())) act();
    }
    void showEvent(QShowEvent*) override { announce(0,QAccessible::Alert); }
    void focusInEvent(QFocusEvent*) override { announce(2,QAccessible::Focus); }
    void closeEvent(QCloseEvent* event) override {
        event->accept(); deleteLater();
        if (const auto run=std::exchange(m_act,{}); run && m_always) run();
    }
private:
    static constexpr int kWidth=440, kMargin=24, kGap=8;
    static constexpr int kWords=int(Qt::AlignLeading)|int(Qt::AlignTop)|int(Qt::TextWordWrap);
    bool tooSoon() const { return m_shown.isValid() && m_shown.elapsed()<QGuiApplication::styleHints()->mouseDoubleClickInterval(); }
    void announce(int part,QAccessible::Event what) const {
        if (!QAccessible::isActive()) return;
        QAccessibleEvent event(reader(part),what); QAccessible::updateAccessibility(&event);
    }
    Words m_words;
    QPalette m_colours;
    std::function<void()> m_act;
    bool m_always{}, m_pressed{};
    QElapsedTimer m_shown;
    QFont m_font{QGuiApplication::font()}, m_titleFont{m_font};
    QRectF m_titleArea, m_textArea, m_button;
    mutable std::array<QAccessible::Id,3> m_readers{};
};

// UX-11: what a screen reader finds in the message: a dialog with its title, in it the text and the button, which it can press.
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
    QAccessibleInterface* focusChild() const override { return child(1); }
    int childCount() const override { return m_part==0 ? 2 : 0; }
    int indexOfChild(const QAccessibleInterface* one) const override {
        for (int index=0;index<childCount();++index) if (child(index)==one) return index;
        return -1;
    }
    QString text(QAccessible::Text which) const override {
        if (!m_message) return {};
        const auto& words=m_message->words();
        if (which==QAccessible::Name) return m_part==0 ? words.title : m_part==1 ? words.text : words.action;
        return which==QAccessible::Description && m_part==0 ? words.text : QString(); // some readers say no more of a new dialog
    }
    void setText(QAccessible::Text,const QString&) override {}
    QRect rect() const override {
        if (!m_message) return {};
        const QRect inside=m_part==0 ? QRect(QPoint(),m_message->size()) : (m_part==1 ? m_message->textArea() : m_message->button()).toAlignedRect();
        return {m_message->mapToGlobal(inside.topLeft()),inside.size()};
    }
    QAccessible::Role role() const override { return m_part==0 ? QAccessible::Dialog : m_part==1 ? QAccessible::StaticText : QAccessible::Button; }
    QAccessible::State state() const override {
        QAccessible::State now;
        const bool active=m_message && m_message->isActive();
        if (m_part==0) now.active=active;
        if (m_part==1) now.readOnly=true;
        if (m_part==2) { now.focusable=true; now.focused=active; }
        return now;
    }
    void* interface_cast(QAccessible::InterfaceType type) override {
        return type==QAccessible::ActionInterface && m_part==2 ? static_cast<QAccessibleActionInterface*>(this) : nullptr;
    }
    QStringList actionNames() const override { return {pressAction()}; }
    void doAction(const QString& name) override { if (name==pressAction() && m_message) m_message->act(); }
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
