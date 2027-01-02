// E5-REQ: shortcuts on any keyboard layout, input methods, combinations that the system keeps, a shortcut that is taken (IN-01), and a
// settings file from the other system (IN-06). The keyboards are generated: each key has the characters of the real layout, and what the
// lookup tries for a press follows Qt's own key tables for Windows and for xkb. On Windows the characters are compared with the system's.
// The real ui/Main.qml, and Qt's real shortcut lookup: only the platform's answer about the pressed key comes from here.
#include "ui_test_support.hpp"
#include "glancelot/command_registry.hpp"
#include "glancelot/settings_file.hpp"
#include "key_input.hpp"
#include "key_rules.hpp"
#include "culling_controller.hpp"
#include "sidecar_service.hpp"
#include <QAccessible>
#include <QInputMethodEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QtTest/qtestspontaneevent.h>
#include <private/qguiapplication_p.h>
#include <qpa/qplatformintegration.h>
#include <qpa/qplatformkeymapper.h>
#include <qpa/qwindowsysteminterface.h>
#include <algorithm>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
using namespace glancelot;
constexpr int kWait = 10000;
const Qt::KeyboardModifiers kNone = Qt::NoModifier, kShift = Qt::ShiftModifier, kCtrl = Qt::ControlModifier, kAlt = Qt::AltModifier, kMeta = Qt::MetaModifier;

// ---- Generated keyboards
struct LayoutKey {
    int vk{};                                 // the Windows key code, which is the Latin letter or the digit for most keys
    char16_t base{}, shifted{}, altGr{};      // what the key types; 0: nothing
    int latin{};                              // the letter that a second, Latin layout has there (Linux)
};
struct Stroke {
    int key{};
    Qt::KeyboardModifiers modifiers;
    quint32 native{};
    QString text;
    QList<QKeyCombination> possible;
};
int code(char16_t character) { return character ? int(QChar(character).toUpper().unicode()) : 0; }
QKeyCombination combine(int key, Qt::KeyboardModifiers modifiers) { return QKeyCombination(modifiers, Qt::Key(key)); }
int count(Qt::KeyboardModifiers modifiers) {
    int set = 0;
    for (const auto one : {kShift, kCtrl, kAlt, kMeta}) set += (modifiers & one) == one ? 1 : 0;
    return set;
}
// Qt's Windows plugin has a table with the key's character for each set of modifiers. It tries the key itself, then every other character
// whose modifiers are held, without those, and at last the Windows key code if the key types neither letter nor digit of that name.
Stroke windowsStroke(const LayoutKey& key, Qt::KeyboardModifiers modifiers, bool altGr = false) {
    if (altGr) modifiers |= kCtrl | kAlt;
    const Qt::KeyboardModifiers needs[8]{kNone, kShift, kCtrl, kCtrl | kShift, kAlt, kAlt | kShift, kCtrl | kAlt, kCtrl | kAlt | kShift};
    const int third = key.altGr ? code(key.altGr) : code(key.base), fourth = key.altGr ? code(key.altGr) : code(key.shifted);
    const int table[8]{code(key.base), code(key.shifted), code(key.base), code(key.shifted), code(key.base), code(key.shifted), third, fourth};
    int at = 0;
    for (int i = 0; i < 8; ++i) if (needs[i] == (modifiers & ~kMeta)) at = i;
    Stroke stroke{table[at], modifiers, 0, {}, {combine(table[0], modifiers)}};
    // The values of WindowsNativeModifiers in Qt's qwindowskeymapper.h, not the app's own constant.
    if (altGr) stroke.native = 0x40 | 0x02; // AltRight, and the ControlLeft that Windows adds
    else if ((modifiers & kAlt) == kAlt) stroke.native = 0x04; // AltLeft
    const bool both = (modifiers & (kCtrl | kAlt)) == (kCtrl | kAlt);
    if (both) stroke.text = QString(QChar(key.altGr ? int(key.altGr) : code(key.base))); // Windows sends nothing without a third character, and Qt fills in the key's own
    else if ((modifiers & kCtrl) == kNone) stroke.text = QString(QChar((modifiers & kShift) == kShift ? key.shifted : key.base));
    for (int i = 1; i < 8; ++i) {
        if (!table[i] || table[i] == table[0] || (modifiers & needs[i]) != needs[i]) continue;
        const auto combination = combine(table[i], modifiers & ~needs[i]);
        const auto same = std::find_if(stroke.possible.begin() + 1, stroke.possible.end(), [&](QKeyCombination other) { return other.key() == combination.key(); });
        if (same == stroke.possible.end()) stroke.possible << combination;
        else if (count(combination.keyboardModifiers()) > count(same->keyboardModifiers())) *same = combination;
    }
    if (key.vk >= 0x30 && key.vk <= 0x5a && key.vk != table[0] && key.vk != table[1]) stroke.possible << combine(key.vk, modifiers);
    return stroke;
}
// On Linux AltGr is no modifier: it gives the key other characters.
Stroke linuxStroke(const LayoutKey& key, Qt::KeyboardModifiers modifiers, bool altGr = false) {
    const char16_t plain = altGr && key.altGr ? key.altGr : key.base, shifted = altGr && key.altGr ? key.altGr : key.shifted;
    const bool shift = (modifiers & kShift) == kShift, ctrl = (modifiers & kCtrl) == kCtrl;
    Stroke stroke{code(shift ? shifted : plain), modifiers, 0, {}, {combine(code(plain), modifiers)}};
    if (!ctrl) stroke.text = QString(QChar(shift ? shifted : plain));
    if (shift && code(shifted) != code(plain)) stroke.possible << combine(code(shifted), modifiers & ~kShift);
    if (key.latin && plain > 0xff) {
        stroke.possible << combine(key.latin, modifiers);
        if (ctrl) stroke.key = key.latin;
    }
    return stroke;
}
Stroke here(const LayoutKey& key, Qt::KeyboardModifiers modifiers = Qt::NoModifier, bool altGr = false) {
    return keys::kThisSystem == keys::System::Windows ? windowsStroke(key, modifiers, altGr) : linuxStroke(key, modifiers, altGr);
}
Stroke named(int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) { return {key, modifiers, 0, {}, {combine(key, modifiers)}}; } // F7, Tab, …
keys::Press press(const Stroke& stroke) { return {stroke.key, stroke.modifiers, stroke.native, stroke.text, stroke.possible}; }

const LayoutKey kUs1{0x31, u'1', u'!'}, kUsPlus{0xbb, u'=', u'+'}, kUsS{0x53, u's', u'S'}, kUsR{0x52, u'r', u'R'}, kUsSlash{0xbf, u'/', u'?'};
const LayoutKey kFrench1{0x31, u'&', u'1'}, kFrench2{0x32, u'\u00e9', u'2', u'~'}, kFrench0{0x30, u'\u00e0', u'0', u'@'}, kFrenchA{0x41, u'a', u'A'};
const LayoutKey kGermanQ{0x51, u'q', u'Q', u'@'}, kGerman7{0x37, u'7', u'/', u'{'}, kGermanO{0xc0, u'\u00f6', u'\u00d6'}, kGermanC{0x43, u'c', u'C'}, kGerman8{0x38, u'8', u'(', u'['};
const LayoutKey kPolishC{0x43, u'c', u'C', u'\u0107'};
const LayoutKey kRussianR{0x52, u'\u043a', u'\u041a', 0, Qt::Key_R}, kRussianB{0xbc, u'\u0431', u'\u0411'}, kRussianAlone{0x52, u'\u043a', u'\u041a'};
const LayoutKey kRussianZ{0x5a, u'\u044f', u'\u042f', 0, Qt::Key_Z};
const LayoutKey kGreekR{0x52, u'\u03c1', u'\u03a1', 0, Qt::Key_R}, kGreekQ{0x51, u';', u':', 0, Qt::Key_Q};

// Qt's platform plugin, except that it answers for the generated key what the lookup should try. Only for the time of one key press.
class Keyboard final : public QPlatformIntegration {
public:
    explicit Keyboard(const Stroke& stroke) : real_(QGuiApplicationPrivate::platform_integration) {
        mapper_.possible = stroke.possible;
        QGuiApplicationPrivate::platform_integration = this;
    }
    ~Keyboard() override { QGuiApplicationPrivate::platform_integration = real_; }
    QPlatformKeyMapper* keyMapper() const override { return &mapper_; }
    bool hasCapability(Capability capability) const override { return real_->hasCapability(capability); }
    QPlatformPixmap* createPlatformPixmap(QPlatformPixmap::PixelType type) const override { return real_->createPlatformPixmap(type); }
    QPlatformWindow* createPlatformWindow(QWindow* window) const override { return real_->createPlatformWindow(window); }
    QPlatformBackingStore* createPlatformBackingStore(QWindow* window) const override { return real_->createPlatformBackingStore(window); }
    QAbstractEventDispatcher* createEventDispatcher() const override { return real_->createEventDispatcher(); }
    QPlatformFontDatabase* fontDatabase() const override { return real_->fontDatabase(); }
    QPlatformClipboard* clipboard() const override { return real_->clipboard(); }
    QPlatformInputContext* inputContext() const override { return real_->inputContext(); }
    QPlatformAccessibility* accessibility() const override { return real_->accessibility(); }
    QPlatformNativeInterface* nativeInterface() const override { return real_->nativeInterface(); }
    QPlatformServices* services() const override { return real_->services(); }
    QVariant styleHint(StyleHint hint) const override { return real_->styleHint(hint); }
    QPlatformTheme* createPlatformTheme(const QString& name) const override { return real_->createPlatformTheme(name); }
private:
    struct Mapper final : QPlatformKeyMapper {
        QList<QKeyCombination> possible;
        QList<QKeyCombination> possibleKeyCombinations(const QKeyEvent*) const override { return possible; }
    };
    QPlatformIntegration* real_;
    mutable Mapper mapper_;
};
// A key event as the system's own comes to the window, after the shortcuts. Qt Quick takes one without that mark for a made-up press and
// looks for a shortcut a second time, now without the native modifiers. Then nothing tells AltGr from Ctrl+Alt any more.
void deliver(Harness& h, QKeyEvent&& event) {
    QSpontaneKeyEvent::setSpontaneous(&event);
    qApp->notify(h.window, &event); // sendEvent() would take the mark away
}
// As a platform plugin sends a press: the shortcuts first, then the window. True when a shortcut ran.
bool strike(Harness& h, const Stroke& stroke) {
    const Keyboard keyboard(stroke);
    static ulong time = 1000;
    const bool ran = QWindowSystemInterface::handleShortcutEvent(h.window, ++time, stroke.key, stroke.modifiers, 0, 0, stroke.native, stroke.text);
    if (!ran) deliver(h, QKeyEvent(QEvent::KeyPress, stroke.key, stroke.modifiers, 0, 0, stroke.native, stroke.text));
    deliver(h, QKeyEvent(QEvent::KeyRelease, stroke.key, stroke.modifiers, 0, 0, stroke.native, stroke.text));
    return ran;
}

void press(Harness& h, Qt::Key key) { QTest::keyClick(h.window, key); }

// ---- Settings
QString settingsPath() { return QDir(qEnvironmentVariable("GLANCELOT_CONFIG_DIR")).filePath("settings.json"); }
bool writeSettings(const QByteArray& bytes) {
    QFile file(settingsPath());
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
QByteArray settingsBytes() { QFile file(settingsPath()); return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray(); }
QJsonObject settingsObject() { return QJsonDocument::fromJson(settingsBytes()).object(); }
// Only these shortcuts exist, so that a default of another command never decides a row.
bool onlyBindings(const QJsonObject& wanted) {
    QJsonObject bindings;
    for (const auto& command : commandRegistry()) bindings[QString::fromStdString(command.id)] = QString();
    for (auto it = wanted.begin(); it != wanted.end(); ++it) bindings[it.key()] = it.value();
    return writeSettings(QJsonDocument(QJsonObject{{"schema", 1}, {"bindings", bindings}}).toJson());
}
QString labelOf(Harness& h, const QString& id) {
    for (const auto& row : h.viewer.commands()) if (row.toMap().value("id").toString() == id) return row.toMap().value("label").toString();
    return {};
}

// ---- The recorder in Settings > Controls
QObject* dialog(Harness& h) { return h.object("settingsDialog"); }
QString message(Harness& h) { return dialog(h)->property("bindingMessage").toString(); }
QQuickItem* recorder(Harness& h, const QString& id) { return ::named(h.window, "shortcutRecorder-" + id); }
QQuickItem* shown(Harness& h, const QString& name) { // the one that is on screen: every row has its own
    QQuickItem* found = nullptr;
    for (auto* item : namedAll(h.window, name)) if (item->isVisible()) { if (found) return nullptr; found = item; }
    return found;
}
bool openList(Harness& h) {
    h.viewer.trigger("palette");
    return QTest::qWaitFor([&] { auto* field = ::named(h.window, "commandSearch"); return dialog(h)->property("opened").toBool() && field && field->hasActiveFocus(); }, kWait);
}
// Inside the part of the page that shows. What is higher than that shows its beginning.
bool inSight(QQuickItem* what) {
    QQuickItem* page = what ? what->parentItem() : nullptr;
    while (page && !page->property("contentY").isValid()) page = page->parentItem();
    if (!page || !what->isVisible() || what->height() <= 0) return false;
    const QRectF place = what->mapRectToItem(page, QRectF(0, 0, what->width(), what->height()));
    return place.top() >= -0.5 && (place.bottom() <= page->height() + 0.5 || (what->height() > page->height() && place.top() < page->height() / 2));
}
bool closeList(Harness& h) {
    QMetaObject::invokeMethod(dialog(h), "close");
    if (!QTest::qWaitFor([&] { return !flag(h, "modalOpen"); }, kWait)) return false;
    focusCanvas(h);
    return QTest::qWaitFor([&] { return flag(h, "keysLive"); }, kWait);
}
// The folder panel takes the keyboard one turn of the event loop after it appears. Before that, it would take it from what a test focuses.
bool showTree(Harness& h) {
    h.viewer.setTreeVisible(true);
    return QTest::qWaitFor([&] { auto* list = ::named(h.window, "folderList"); return list && list->isVisible() && list->hasActiveFocus(); }, kWait);
}
bool record(Harness& h, const QString& id) { // starts recording by the keyboard
    auto* item = recorder(h, id);
    if (!item) return false;
    item->forceActiveFocus(Qt::TabFocusReason);
    if (!item->hasActiveFocus()) return false;
    QTest::keyClick(h.window, Qt::Key_Space);
    return item->property("recording").toBool();
}

// ---- Settings files as the two systems write them
struct SettingsFile { const char* system; bool windows; QByteArray bytes; };
QList<SettingsFile> settingsFiles() {
    return {{"Windows", true, R"json({
    "appearance": {"family": "glancelot", "mode": "light"},
    "bindings": {"rotate": "F7"},
    "boundary": "loop",
    "favorites": [
        {"alias": "Trip", "path": "C:\\Photos\\Trip"},
        "D:\\Photos\\2026",
        {"note": "from a newer version", "path": "\\\\server\\photos\\Trip"}
    ],
    "futureKey": {"list": [1, 2, 3]},
    "schema": 1,
    "textScale": 1.25,
    "wheel": "pan",
    "windows": {"2": {"folder": "C:\\Photos\\Trip", "image": "C:\\Photos\\Trip\\a.jpg", "saved": 1}}
}
)json"},
            {"Linux", false, R"json({
    "appearance": {"family": "glancelot", "mode": "light"},
    "bindings": {"rotate": "F7"},
    "boundary": "loop",
    "favorites": [
        {"alias": "Trip", "path": "/home/someone/Photos/Trip"},
        "/media/usb1/Photos",
        {"path": "/home/someone/Photos/trip"},
        {"note": "from a newer version", "path": "/home/someone/back\\slash"}
    ],
    "futureKey": {"list": [1, 2, 3]},
    "schema": 1,
    "textScale": 1.25,
    "wheel": "pan",
    "windows": {"2": {"folder": "/home/someone/Photos/Trip", "image": "/home/someone/Photos/Trip/a.jpg", "saved": 1}}
}
)json"}};
}
bool fromThisSystem(const SettingsFile& file) { return file.windows == (keys::kThisSystem == keys::System::Windows); }
QByteArray bytesOf(const QJsonValue& value) { return QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact); }
} // namespace

class InputLayoutUiTests final : public QObject {
    Q_OBJECT
    QTemporaryDir* config{};
private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        QAccessible::setActive(true);
    }
    void init() { config = new QTemporaryDir; QVERIFY(config->isValid()); qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8()); }
    void cleanup() { qunsetenv("GLANCELOT_CONFIG_DIR"); delete config; config = nullptr; }

    // The rule itself, for both systems on either one.
    void eachLayoutNamesItsKeys() {
        using System = keys::System;
        struct Row { const char* name; LayoutKey key; Qt::KeyboardModifiers modifiers; bool altGr; const char* windows; const char* onLinux; };
        const QList<Row> rows{
            {"US Shift+1", kUs1, kShift, false, "!", "!"},
            {"US Ctrl+Shift+1", kUs1, kCtrl | kShift, false, "Ctrl+!", "Ctrl+!"},
            {"US Ctrl+Alt+Shift+1", kUs1, kCtrl | kAlt | kShift, false, "Ctrl+Alt+!", "Ctrl+Alt+!"},
            {"US Shift+=", kUsPlus, kShift, false, "+", "+"},
            {"US S", kUsS, kNone, false, "S", "S"},
            {"US Shift+S", kUsS, kShift, false, "Shift+S", "Shift+S"},
            {"US Ctrl+Alt+R", kUsR, kCtrl | kAlt, false, "Ctrl+Alt+R", "Ctrl+Alt+R"},
            {"French first key", kFrench1, kNone, false, "&", "&"},
            {"French Shift+first key", kFrench1, kShift, false, "1", "1"},
            {"French second key", kFrench2, kNone, false, "\u00c9", "\u00c9"},
            {"French Shift+second key", kFrench2, kShift, false, "2", "2"},
            {"French AltGr+0", kFrench0, kNone, true, "@", "@"},
            {"French A", kFrenchA, kNone, false, "A", "A"},
            {"German AltGr+Q", kGermanQ, kNone, true, "@", "@"},
            {"German left Ctrl+Alt+Q", kGermanQ, kCtrl | kAlt, false, "Ctrl+Alt+Q", "Ctrl+Alt+Q"},
            {"German Shift+7", kGerman7, kShift, false, "/", "/"},
            {"German Shift+\u00d6", kGermanO, kShift, false, "Shift+\u00d6", "Shift+\u00d6"},
            {"German AltGr+8", kGerman8, kNone, true, "[", "["},
            // AltGr types nothing there. On Linux it is no modifier, so only the key is left.
            {"German AltGr+C", kGermanC, kNone, true, "Ctrl+Alt+C", "C"},
            {"German AltGr+Shift+C", kGermanC, kShift, true, "Ctrl+Alt+Shift+C", "Shift+C"},
            {"US right Alt and Ctrl+Shift+1", kUs1, kShift, true, "Ctrl+Alt+!", "!"},
            {"Polish AltGr+C", kPolishC, kNone, true, "\u0106", "\u0106"},
            {"Polish AltGr+Shift+C", kPolishC, kShift, true, "Shift+\u0106", "Shift+\u0106"},
            {"Polish left Ctrl+Alt+C", kPolishC, kCtrl | kAlt, false, "Ctrl+Alt+C", "Ctrl+Alt+C"},
            {"Russian R key", kRussianR, kNone, false, "R", "R"},
            {"Russian Shift+R key", kRussianR, kShift, false, "Shift+R", "Shift+R"},
            {"Russian Ctrl+R key", kRussianR, kCtrl, false, "Ctrl+R", "Ctrl+R"},
            {"Russian comma key", kRussianB, kNone, false, "\u0411", "\u0411"},
            {"Russian without a Latin layout", kRussianAlone, kNone, false, "R", "\u041a"},
            {"Greek R key", kGreekR, kNone, false, "R", "R"},
            {"Greek Q key", kGreekQ, kNone, false, ";", ";"},
            {"Greek Shift+Q key", kGreekQ, kShift, false, ":", ":"},
        };
        QStringList problems;
        for (const auto& row : rows) for (const auto system : {System::Windows, System::Linux}) {
            const bool windows = system == System::Windows;
            const auto stroke = windows ? windowsStroke(row.key, row.modifiers, row.altGr) : linuxStroke(row.key, row.modifiers, row.altGr);
            const auto meaning = keys::meaning(press(stroke), system);
            const QString expected = QString::fromUtf8(windows ? row.windows : row.onLinux), actual = keys::text(meaning);
            const QString name = QString("%1 (%2)").arg(QString::fromUtf8(row.name), windows ? "Windows" : "Linux");
            if (actual != expected) problems << QString("%1: %2 instead of %3").arg(name, actual, expected);
            if (!stroke.possible.contains(meaning)) problems << name + ": the lookup never tries " + actual; // so it would never run
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }
    // What the system keeps, for both systems, and that no command has such a shortcut by default.
    void theSystemsOwnCombinations() {
        using System = keys::System;
        struct Row { int key; Qt::KeyboardModifiers modifiers; bool windows; bool onLinux; };
        const QList<Row> rows{
            {Qt::Key_D, kMeta, true, true}, {Qt::Key_Left, kMeta | kShift, true, true}, {Qt::Key_Tab, kAlt, true, true},
            {Qt::Key_Backtab, kAlt | kShift, true, true}, {Qt::Key_Tab, kCtrl | kAlt, true, true}, {Qt::Key_F4, kAlt, true, true},
            {Qt::Key_Space, kAlt, true, true}, {Qt::Key_Escape, kAlt, true, true}, {Qt::Key_Delete, kCtrl | kAlt, true, true},
            {Qt::Key_Print, kNone, true, true}, {Qt::Key_Print, kAlt, true, true}, {Qt::Key_Escape, kCtrl, true, false},
            {Qt::Key_Escape, kCtrl | kShift, true, false}, {Qt::Key_F2, kAlt, false, true}, {Qt::Key_F1, kCtrl | kAlt, false, true},
            {Qt::Key_Left, kCtrl | kAlt, false, true}, {Qt::Key_L, kCtrl | kAlt, false, true}, {Qt::Key_Backspace, kCtrl | kAlt, false, true},
            {Qt::Key_Tab, kCtrl, false, false}, {Qt::Key_F4, kCtrl, false, false}, {Qt::Key_Left, kAlt, false, false},
            {Qt::Key_T, kCtrl | kAlt, false, false}, {Qt::Key_F1, kNone, false, false}, {Qt::Key_Delete, kCtrl, false, false},
        };
        QStringList problems;
        for (const auto& row : rows) for (const auto system : {System::Windows, System::Linux})
            if (keys::takenBySystem(combine(row.key, row.modifiers), system) != (system == System::Windows ? row.windows : row.onLinux))
                problems << keys::text(combine(row.key, row.modifiers)) + (system == System::Windows ? " on Windows" : " on Linux");
        for (const auto& command : commandRegistry()) {
            const auto sequence = QKeySequence::fromString(QString::fromStdString(command.defaultBinding), QKeySequence::PortableText);
            for (int i = 0; i < sequence.count(); ++i)
                if (keys::takenBySystem(sequence[uint(i)], System::Windows) || keys::takenBySystem(sequence[uint(i)], System::Linux)) problems << "default of " + QString::fromStdString(command.id);
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    // Recording, keyStep() and firing agree, in the real window. US Shift+1 is the first row of each.
    void whatIsRecordedIsShownAndRuns() {
        QVERIFY(onlyBindings({}));
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        struct Row { const char* name; Stroke stroke; QString step; };
        const QList<Row> rows{
            {"US Shift+1", here(kUs1, kShift), "!"}, {"French Shift+first key", here(kFrench1, kShift), "1"},
            {"German AltGr+Q", here(kGermanQ, kNone, true), "@"}, {"Polish AltGr+C", here(kPolishC, kNone, true), QString::fromUtf8("\u0106")},
            {"Polish left Ctrl+Alt+C", here(kPolishC, kCtrl | kAlt), "Ctrl+Alt+C"}, {"Russian R key", here(kRussianR), "R"},
            {"Russian comma key", here(kRussianB), QString::fromUtf8("\u0411")},
        };
        for (const auto& row : rows) {
            QVERIFY(openList(h)); QVERIFY2(record(h, "sort-reverse"), row.name);
            QVERIFY2(!strike(h, row.stroke), row.name);
            QCOMPARE(h.viewer.keyStep(row.stroke.key, int(row.stroke.modifiers)), row.step);
            QCOMPARE(recorder(h, "sort-reverse")->property("text").toString(), row.step + QString::fromUtf8(", …"));
            press(h, Qt::Key_Return);
            QTRY_COMPARE_WITH_TIMEOUT(h.viewer.bindingFor("sort-reverse"), row.step, kWait);
            QTRY_COMPARE_WITH_TIMEOUT(recorder(h, "sort-reverse")->property("text").toString(), row.step, kWait);
            QVERIFY(closeList(h));
            WAIT_FIRST_KEY(h, row.step);
            const bool descending = h.viewer.sortDescending();
            QVERIFY2(strike(h, row.stroke), row.name);
            QVERIFY2(h.viewer.sortDescending() == !descending, row.name);
        }
    }
    // A character that AltGr types isn't the Ctrl+Alt shortcut of the same key; left Ctrl with left Alt is.
    void altGrTypesAndRunsNothing() {
        QVERIFY(onlyBindings({{"sort-reverse", "Ctrl+Alt+C"}}));
        Harness h; QVERIFY(h.window); QVERIFY(activate(h)); focusCanvas(h);
        WAIT_FIRST_KEY(h, "Ctrl+Alt+C");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "keysLive"), kWait);
        const bool descending = h.viewer.sortDescending();
        QVERIFY(!strike(h, here(kPolishC, kNone, true)));
        QCOMPARE(h.viewer.sortDescending(), descending);
        QVERIFY(strike(h, here(kPolishC, kCtrl | kAlt)));
        QCOMPARE(h.viewer.sortDescending(), !descending);
        // On a German keyboard AltGr+C types nothing. On Windows it is Ctrl+Alt+C, and it runs as before; on Linux it is C alone.
        const bool windows = keys::kThisSystem == keys::System::Windows;
        QCOMPARE(strike(h, here(kGermanC, kNone, true)), windows);
        QCOMPARE(h.viewer.sortDescending(), windows ? descending : !descending);
    }
    // "?" opens the list of shortcuts, and no command can take it: not by recording, and not from a file.
    void aRecordedQuestionMarkIsRefused() {
        QVERIFY(onlyBindings({{"sort-reverse", "F9"}}));
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        QVERIFY(openList(h)); QVERIFY(record(h, "sort-reverse"));
        QVERIFY(!strike(h, here(kUsSlash, kShift)));
        QVERIFY2(message(h).contains("list of shortcuts"), qPrintable(message(h)));
        QVERIFY(recorder(h, "sort-reverse")->property("recording").toBool());
        press(h, Qt::Key_Return); // no key is recorded yet, so nothing changes
        QVERIFY(!recorder(h, "sort-reverse")->property("recording").toBool());
        QCOMPARE(h.viewer.bindingFor("sort-reverse"), QString("F9"));
        QVERIFY(closeList(h));
        QVERIFY(strike(h, here(kUsSlash, kShift)));
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "modalOpen"), kWait);
    }
    void aSavedQuestionMarkLeavesTheWindowItsKey() {
        for (const auto& saved : {QString("Shift+?"), QString("?"), QString("Ctrl+K, ?")}) {
            QVERIFY(onlyBindings({{"sort-reverse", saved}}));
            Harness h; QVERIFY(h.window); QVERIFY(activate(h)); focusCanvas(h);
            QCOMPARE(h.viewer.bindingFor("sort-reverse"), saved == "Shift+?" ? saved : QString());
            QTRY_VERIFY_WITH_TIMEOUT(flag(h, "keysLive"), kWait);
            const bool descending = h.viewer.sortDescending();
            QVERIFY2(strike(h, here(kUsSlash, kShift)), qPrintable(saved));
            QTRY_VERIFY2_WITH_TIMEOUT(flag(h, "modalOpen"), qPrintable(saved), kWait);
            QCOMPARE(h.viewer.sortDescending(), descending);
            QCOMPARE(settingsObject().value("bindings").toObject().value("sort-reverse").toString(), saved);
        }
    }
    // "Actual size while held" ends with the physical key. Its release can have another key code than the shortcut: a Russian letter, or the
    // digit when Shift went up first. Another key's tap and the key's own repeat don't end it.
    void aHoldEndsWithItsPhysicalKey() {
        struct Row { const char* name; QString step; Stroke down, up; quint32 scan; };
        const QList<Row> rows{{"Russian Z key", "Z", here(kRussianZ), here(kRussianZ), 0x2c}, {"US Shift+1, Shift up first", "!", here(kUs1, kShift), here(kUs1), 0x02}};
        QVERIFY(onlyBindings({{"hold-actual", "Z"}}));
        Media media(1);
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780);
        QVERIFY(openFolder(h, media)); QVERIFY(activate(h)); focusCanvas(h);
        auto* canvas = h.canvas();
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && flag(h, "keysLive"), kWait);
        const auto release = [&h](const Stroke& stroke, quint32 scan, bool repeat) {
            deliver(h, QKeyEvent(QEvent::KeyRelease, stroke.key, stroke.modifiers, scan, 0, stroke.native, stroke.text, repeat));
        };
        for (const auto& row : rows) {
            QVERIFY2(h.viewer.setBinding("hold-actual", row.step), row.name);
            WAIT_FIRST_KEY(h, row.step);
            {   const Keyboard keyboard(row.down);
                QVERIFY2(QWindowSystemInterface::handleShortcutEvent(h.window, 1, row.down.key, row.down.modifiers, row.scan, 0, row.down.native, row.down.text), row.name);
            }
            QVERIFY2(canvas->loupeActive(), row.name);
            release(row.up, row.scan, true); QVERIFY2(canvas->loupeActive(), row.name);
            deliver(h, QKeyEvent(QEvent::KeyPress, Qt::Key_F24, Qt::NoModifier, 0x76, 0, 0));
            release(::named(Qt::Key_F24), 0x76, false); QVERIFY2(canvas->loupeActive(), row.name);
            release(row.up, row.scan, false); QVERIFY2(!canvas->loupeActive(), row.name);
        }
    }
    // Shift goes up first while "!" holds the view: on Windows the key's next repeat arrives as a new press of "1", without the mark of a
    // repeat. It must not run the command of "1". The hold can end in another way too. Then the key still runs nothing until it was up.
    void aHeldKeyRunsNothingElse() {
        QVERIFY(onlyBindings({{"hold-actual", "!"}, {"actual", "1"}}));
        Media media(1);
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780);
        QVERIFY(openFolder(h, media)); QVERIFY(activate(h)); focusCanvas(h);
        auto* canvas = h.canvas();
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && flag(h, "keysLive"), kWait);
        WAIT_FIRST_KEY(h, "!"); WAIT_FIRST_KEY(h, "1");
        const qreal zoom = canvas->zoom();
        QCOMPARE(canvas->fitMode(), QString("shrink")); QVERIFY(zoom < 1);
        const quint32 scan = 0x02;
        const auto shortcutRuns = [&h](const Stroke& stroke) { // never marked as a repeat
            const Keyboard keyboard(stroke);
            return QWindowSystemInterface::handleShortcutEvent(h.window, 1, stroke.key, stroke.modifiers, scan, 0, stroke.native, stroke.text);
        };
        const auto sendKeyEvent = [&h](QEvent::Type type, const Stroke& stroke) {
            deliver(h, QKeyEvent(type, stroke.key, stroke.modifiers, scan, 0, stroke.native, stroke.text));
        };
        QVERIFY(shortcutRuns(here(kUs1, kShift))); QVERIFY(canvas->loupeActive());
        for (int i = 0; i < 2; ++i) {
            QVERIFY(!shortcutRuns(here(kUs1))); sendKeyEvent(QEvent::KeyPress, here(kUs1));
            QVERIFY(canvas->loupeActive());
        }
        sendKeyEvent(QEvent::KeyRelease, here(kUs1));
        QVERIFY(!canvas->loupeActive());
        QCOMPARE(canvas->zoom(), zoom); QCOMPARE(canvas->fitMode(), QString("shrink"));
        // No release this time. The window says that it isn't active; a dialog or another photo ends the hold as well.
        QVERIFY(shortcutRuns(here(kUs1, kShift))); QVERIFY(canvas->loupeActive());
        QEvent deactivate(QEvent::WindowDeactivate);
        QCoreApplication::sendEvent(h.window, &deactivate);
        QVERIFY(!canvas->loupeActive());
        QCOMPARE(canvas->zoom(), zoom); QCOMPARE(canvas->fitMode(), QString("shrink"));
        for (int i = 0; i < 2; ++i) {
            QVERIFY(shortcutRuns(here(kUs1))); // it reached the shortcut, which did nothing
            QCOMPARE(canvas->fitMode(), QString("shrink"));
        }
        sendKeyEvent(QEvent::KeyRelease, here(kUs1));
        QVERIFY(shortcutRuns(here(kUs1))); // the key is free again, and runs its own command
        QTRY_COMPARE_WITH_TIMEOUT(canvas->fitMode(), QString("actual"), kWait);
    }
    // The same for a shortcut of two keys: after Ctrl+K, a K that is still down doesn't begin the one that starts with K.
    void aHeldKeyBeginsNoChord() {
        QVERIFY(onlyBindings({{"sort-reverse", "Ctrl+K"}, {"filmstrip", "K, L"}}));
        Harness h; QVERIFY(h.window); QVERIFY(activate(h)); focusCanvas(h);
        WAIT_FIRST_KEY(h, "Ctrl+K"); WAIT_FIRST_KEY(h, "K");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "keysLive"), kWait);
        const quint32 scan = 0x25;
        const auto pressK = [&h](Qt::KeyboardModifiers modifiers) {
            const Keyboard keyboard(::named(Qt::Key_K, modifiers));
            return QWindowSystemInterface::handleShortcutEvent(h.window, 1, Qt::Key_K, modifiers, scan, 0, 0, "k");
        };
        QVERIFY(pressK(kCtrl)); QVERIFY(pressK(kNone));
        QVERIFY(!flag(h, "chordPending"));
        QKeyEvent up(QEvent::KeyRelease, Qt::Key_K, Qt::NoModifier, scan, 0, 0);
        QCoreApplication::sendEvent(h.window, &up);
        QVERIFY(pressK(kNone));
        QVERIFY(flag(h, "chordPending"));
        QCoreApplication::sendEvent(h.window, &up);
    }
    // On a French keyboard the digits need Shift, and the key alone types "&" and so on. A rating is the digit that was typed, so it is
    // Shift with that key there, and the key alone rates nothing. With the default shortcuts.
    void aRatingIsTheDigitThatWasTyped() {
        Media media(1, QSize(480, 320));
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780);
        QVERIFY(openFolder(h, media)); QVERIFY(activate(h)); focusCanvas(h);
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && flag(h, "keysLive"), kWait);
        auto* culling = qobject_cast<CullingController*>(h.viewer.culling()); QVERIFY(culling);
        QSignalSpy marked(culling, &CullingController::marked);
        struct Row { const char* name; Stroke stroke; QString says; };
        const QList<Row> rows{{"French first key", here(kFrench1), {}}, {"French Shift+first key", here(kFrench1, kShift), "1 star"},
                              {"French second key", here(kFrench2), {}}, {"French Shift+second key", here(kFrench2, kShift), "2 stars"}, {"US 1", here(kUs1), "1 star"}};
        for (const QString& digit : {QString("1"), QString("2")}) WAIT_FIRST_KEY(h, digit);
        for (const auto& row : rows) {
            marked.clear();
            QVERIFY2(strike(h, row.stroke) == !row.says.isEmpty(), row.name);
            QCOMPARE(marked.size(), row.says.isEmpty() ? 0 : 1);
            if (!marked.isEmpty()) QCOMPARE(marked.first().at(0).toString(), row.says);
        }
        QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.sidecarService()->writesPending(), kWait); // before the folder goes
    }
    // Settings of an earlier version: "Shift+!" runs, also after another shortcut is changed, and the file keeps its text.
    void anOldShiftedSymbolWorksAgain() {
        QVERIFY(onlyBindings({{"sort-reverse", "Shift+!"}}));
        const auto before = settingsBytes();
        { ViewerController viewer; QCOMPARE(viewer.bindingFor("sort-reverse"), QString("!")); }
        QCOMPARE(settingsBytes(), before); // not rewritten just for that
        Harness h; QVERIFY(h.window); QVERIFY(activate(h)); focusCanvas(h);
        QCOMPARE(h.viewer.bindingFor("sort-reverse"), QString("!"));
        WAIT_FIRST_KEY(h, "!");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "keysLive"), kWait);
        bool descending = h.viewer.sortDescending();
        QVERIFY(strike(h, here(kUs1, kShift)));
        QCOMPARE(h.viewer.sortDescending(), !descending);
        QVERIFY(h.viewer.setBinding("filmstrip", "F7"));
        QTRY_COMPARE_WITH_TIMEOUT(settingsObject().value("bindings").toObject().value("filmstrip").toString(), QString("F7"), kWait);
        QCOMPARE(h.viewer.bindingFor("sort-reverse"), QString("!"));
        WAIT_FIRST_KEY(h, "F7");
        WAIT_FIRST_KEY(h, "!");
        descending = h.viewer.sortDescending();
        QVERIFY(strike(h, here(kUs1, kShift)));
        QCOMPARE(h.viewer.sortDescending(), !descending);
        QCOMPARE(settingsObject().value("bindings").toObject().value("sort-reverse").toString(), QString("Shift+!"));
    }
    // Two commands that would end up with one key: the older text stays, and no other shortcut of the user is lost.
    void anOldShortcutTakesNoOtherOnesKey() {
        QVERIFY(onlyBindings({{"rotate", "Shift+!"}, {"fit", "!"}, {"sort", "F9"}, {"grid", "Shift+*, K"}, {"filmstrip", "Shift+1"}}));
        ViewerController viewer;
        QCOMPARE(viewer.bindingFor("rotate"), QString("Shift+!"));
        QCOMPARE(viewer.bindingFor("fit"), QString("!"));
        QCOMPARE(viewer.bindingFor("sort"), QString("F9"));
        QCOMPARE(viewer.bindingFor("grid"), QString("*, K"));
        QCOMPARE(viewer.bindingFor("filmstrip"), QString("Shift+1")); // works like this on a US keyboard
    }

    // While text is composed, Enter and Escape end the composition and nothing else.
    void aCompositionKeepsItsKeys() {
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        const auto compose = [&](const QString& text) {
            QInputMethodEvent event(text, {});
            QCoreApplication::sendEvent(QGuiApplication::focusObject(), &event);
            return QGuiApplication::focusObject()->property("inputMethodComposing").toBool();
        };
        const QString typed = QString::fromUtf8("\u306b\u307b");
        // The command list: Enter would run the marked command, Escape would close the dialog.
        QVERIFY(openList(h));
        auto* field = ::named(h.window, "commandSearch"); QVERIFY(field);
        for (const char letter : {'s', 'o', 'r', 't'}) QTest::keyClick(h.window, letter);
        QCOMPARE(field->property("text").toString(), QString("sort"));
        QSignalSpy commands(&h.viewer, &ViewerController::viewCommand);
        const QString order = h.viewer.sortKey();
        QVERIFY(compose(typed));
        press(h, Qt::Key_Return);
        QVERIFY(dialog(h)->property("opened").toBool());
        QCOMPARE(field->property("inputMethodComposing").toBool(), false);
        QCOMPARE(field->property("text").toString(), "sort" + typed);
        QVERIFY(compose(typed));
        press(h, Qt::Key_Escape);
        QVERIFY(dialog(h)->property("opened").toBool());
        QCOMPARE(field->property("inputMethodComposing").toBool(), false);
        QCOMPARE(field->property("text").toString(), "sort" + typed); // what was composed is gone, the rest stays
        QCOMPARE(h.viewer.sortKey(), order);
        press(h, Qt::Key_Escape);                                       // the composition is over, so this one is the dialog's
        QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "modalOpen"), kWait);

        // A field outside a dialog: Enter would open the folder, Escape would put the old path back.
        QVERIFY(showTree(h));
        auto* address = shown(h, "folderAddress"); QVERIFY(address);
        address->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(h.window, 'x');
        QVERIFY(address->hasActiveFocus());
        QCOMPARE(address->property("text").toString(), QString("x"));
        commands.clear();
        QVERIFY(compose(typed));
        QVERIFY(!strike(h, ::named(Qt::Key_F5)));                       // no shortcut either
        QVERIFY(address->property("inputMethodComposing").toBool());    // and the composition goes on
        press(h, Qt::Key_Return);
        QCOMPARE(address->property("text").toString(), "x" + typed);
        QVERIFY(compose(typed));
        press(h, Qt::Key_Escape);
        QCOMPARE(address->property("text").toString(), "x" + typed);
        QVERIFY(address->hasActiveFocus());
        QCOMPARE(commands.count(), 0);
        QVERIFY(!h.viewer.directoryPending());
    }

    // The reason is shown while recording, nothing is bound, and another key can be pressed at once.
    void aSystemCombinationSaysSoAndBindsNothing() {
        QVERIFY(onlyBindings({{"sort-reverse", "F9"}}));
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        QVERIFY(openList(h)); QVERIFY(record(h, "sort-reverse"));
        const bool windows = keys::kThisSystem == keys::System::Windows;
        struct Row { Stroke stroke; QString says; };
        const QList<Row> rows{
            {::named(Qt::Key_D, kMeta), windows ? "Win+D" : "Super+D"}, {::named(Qt::Key_Tab, kAlt), "Alt+Tab"}, {::named(Qt::Key_F4, kAlt), "Alt+F4"},
            {::named(Qt::Key_Delete, kCtrl | kAlt), "Ctrl+Alt+Del"}, {::named(Qt::Key_Print), "Print"}, {::named(Qt::Key_Dead_Acute), "accent"},
            {::named(Qt::Key_Asterisk, kShift | Qt::KeypadModifier), "number pad"},
        };
        for (const auto& row : rows) {
            QVERIFY2(!strike(h, row.stroke), qPrintable(row.says));
            QVERIFY2(message(h).contains(row.says), qPrintable(row.says + ": " + message(h)));
            QVERIFY(recorder(h, "sort-reverse")->property("recording").toBool());
            auto* note = shown(h, "shortcutMessage"); QVERIFY(note); // beside the recorder
            QCOMPARE(note->property("text").toString(), message(h));
            QCOMPARE(h.viewer.bindingFor("sort-reverse"), QString("F9"));
        }
        // A refused second step starts again, so the first one isn't bound alone.
        strike(h, ::named(Qt::Key_F6)); strike(h, ::named(Qt::Key_D, kMeta));
        QCOMPARE(recorder(h, "sort-reverse")->property("text").toString(), QString::fromUtf8("Press a shortcut…"));
        strike(h, ::named(Qt::Key_F7)); press(h, Qt::Key_Return);
        QTRY_COMPARE_WITH_TIMEOUT(h.viewer.bindingFor("sort-reverse"), QString("F7"), kWait);
        // Alt+Tab never arrives on a real system: the window just loses the keyboard while Alt is down.
        QVERIFY(record(h, "sort-reverse"));
        deliver(h, QKeyEvent(QEvent::KeyPress, Qt::Key_Alt, kAlt));
        ::named(h.window, "commandSearch")->forceActiveFocus(Qt::ActiveWindowFocusReason);
        QVERIFY(!recorder(h, "sort-reverse")->property("recording").toBool());
        QVERIFY2(message(h).contains("The system used that combination"), qPrintable(message(h)));
        QCOMPARE(h.viewer.bindingFor("sort-reverse"), QString("F7"));
        QVERIFY(closeList(h));
    }

    // One question that names both commands. Nothing changes before the answer, and the keyboard is enough.
    void aTakenShortcutAsksOnce() {
        QVERIFY(onlyBindings({{"rotate", "B"}, {"background", "F9"}}));
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        QVERIFY(openList(h));
        const QString owner = labelOf(h, "rotate"), wants = labelOf(h, "background");
        const auto ask = [&] {
            if (!record(h, "background")) return false;
            press(h, Qt::Key_B); press(h, Qt::Key_Return);
            return QTest::qWaitFor([&] { auto* keep = shown(h, "shortcutKeep"); return keep && keep->hasActiveFocus(); }, kWait);
        };
        const auto unchanged = [&] { return h.viewer.bindingFor("rotate") == "B" && h.viewer.bindingFor("background") == "F9"; };
        QVERIFY(ask()); QVERIFY(unchanged());
        auto* question = shown(h, "shortcutQuestion"); QVERIFY(question);
        const QString text = question->property("text").toString();
        QVERIFY2(text.contains(owner) && text.contains(wants) && text.contains("Already used by"), qPrintable(text));
        auto* spoken = QAccessible::queryAccessibleInterface(question); QVERIFY(spoken);
        QCOMPARE(spoken->role(), QAccessible::AlertMessage);
        auto* button = QAccessible::queryAccessibleInterface(shown(h, "shortcutKeep")); QVERIFY(button);
        QCOMPARE(button->role(), QAccessible::Button);
        QCOMPARE(button->text(QAccessible::Description), text); // read with the button that has the focus
        // The key that accepted the recording is still held: its repeats don't answer.
        sendKey(h.window, Qt::Key_Return, true); sendKey(h.window, Qt::Key_Space, true);
        QVERIFY(shown(h, "shortcutKeep")); QVERIFY(unchanged());
        // Escape keeps it, and belongs to the question, not to the dialog.
        press(h, Qt::Key_Escape);
        QVERIFY(!shown(h, "shortcutKeep")); QVERIFY(unchanged()); QVERIFY(dialog(h)->property("opened").toBool());
        QVERIFY(recorder(h, "background")->hasActiveFocus());
        // So does the button.
        QVERIFY(ask()); press(h, Qt::Key_Return);
        QVERIFY(!shown(h, "shortcutKeep")); QVERIFY(unchanged());
        // So does a change of the shortcut that it names: the answer would clear another one than it said.
        QVERIFY(ask()); QVERIFY(h.viewer.setBinding("rotate", "F8"));
        QTRY_VERIFY_WITH_TIMEOUT(!shown(h, "shortcutKeep"), kWait);
        QCOMPARE(h.viewer.bindingFor("rotate"), QString("F8")); QCOMPARE(h.viewer.bindingFor("background"), QString("F9"));
        QVERIFY(recorder(h, "background")->hasActiveFocus());
        QVERIFY(h.viewer.setBinding("rotate", "B"));
        // Another search ends the question.
        QVERIFY(ask());
        ::named(h.window, "commandSearch")->setProperty("text", QString("zoom"));
        QTRY_VERIFY_WITH_TIMEOUT(!shown(h, "shortcutKeep"), kWait); QVERIFY(unchanged());
        ::named(h.window, "commandSearch")->setProperty("text", QString());
        QTRY_VERIFY_WITH_TIMEOUT(recorder(h, "background") && recorder(h, "background")->isVisible(), kWait);
        // Taking it over moves it, and says so.
        QVERIFY(ask()); press(h, Qt::Key_Tab);
        QVERIFY(shown(h, "shortcutTake")->hasActiveFocus());
        press(h, Qt::Key_Space);
        QTRY_COMPARE_WITH_TIMEOUT(h.viewer.bindingFor("background"), QString("B"), kWait);
        QCOMPARE(h.viewer.bindingFor("rotate"), QString());
        QVERIFY2(message(h).contains(owner) && message(h).contains(wants), qPrintable(message(h)));
        QVERIFY(recorder(h, "background")->hasActiveFocus());
        // The key that answered is still held: it starts no new recording, and the message stays.
        const QString said = message(h);
        for (const int key : {Qt::Key_Return, Qt::Key_Space}) { sendKey(h.window, key, true); QVERIFY(!recorder(h, "background")->property("recording").toBool()); }
        QCOMPARE(message(h), said);
        QTRY_COMPARE_WITH_TIMEOUT(settingsObject().value("bindings").toObject().value("background").toString(), QString("B"), kWait);
        QCOMPARE(settingsObject().value("bindings").toObject().value("rotate").toString(), QString());
        // A step that fails gives the other command its shortcut back.
        const QVariantList owners{QVariantMap{{"id", "background"}, {"label", wants}, {"binding", "B"}}};
        QVERIFY(QMetaObject::invokeMethod(dialog(h), "takeBinding", Q_ARG(QVariant, QString("rotate")), Q_ARG(QVariant, owner), Q_ARG(QVariant, QString("Escape")), Q_ARG(QVariant, owners)));
        QCOMPARE(h.viewer.bindingFor("background"), QString("B")); QCOMPARE(h.viewer.bindingFor("rotate"), QString());
        QVERIFY(dialog(h)->property("bindingFailed").toBool());
        QVERIFY(closeList(h));
    }
    // D2 shows the beginning of what is higher than the page, and with large text in a low window a row with a question is.
    void whatIsSaidAboutAShortcutComesIntoSight() {
        QVERIFY(onlyBindings({{"sort", "Ctrl+K, Ctrl+C"}, {"rotate", "Ctrl+K, Ctrl+R"}, {"fit", "Ctrl+K, Ctrl+F"}, {"background", "F9"}}));
        Harness h; QVERIFY(h.window); h.window->resize(540, 360); h.viewer.setTextScale(2.0); QVERIFY(activate(h));
        QVERIFY(openList(h));
        QVERIFY(record(h, "background")); strike(h, ::named(Qt::Key_K, kCtrl)); press(h, Qt::Key_Return);
        const auto answers = [&](const char* name) { auto* button = shown(h, name); return button && button->hasActiveFocus() && inSight(button); };
        QTRY_VERIFY_WITH_TIMEOUT(answers("shortcutKeep"), kWait);
        auto* row = recorder(h, "background")->parentItem(); QQuickItem* page = row;
        while (page && !page->property("contentY").isValid()) page = page->parentItem();
        QVERIFY(page); QVERIFY2(row->height() > page->height(), qPrintable(QString("row %1, page %2").arg(row->height()).arg(page->height()))); // or this shows nothing
        press(h, Qt::Key_Tab);
        QTRY_VERIFY_WITH_TIMEOUT(answers("shortcutTake"), kWait);
        press(h, Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!shown(h, "shortcutKeep"), kWait);
        // The same for the reason of a refusal.
        QVERIFY(record(h, "background")); strike(h, ::named(Qt::Key_D, kMeta));
        QTRY_VERIFY_WITH_TIMEOUT(inSight(shown(h, "shortcutMessage")), kWait);
        QVERIFY(closeList(h));
    }
    // What counts as taken: the same press under another name and the first key of a chord do, a place that is never active together doesn't.
    void whatCountsAsTaken() {
        QVERIFY(onlyBindings({{"rotate", QString::fromUtf8("\u041a")}, {"fit", "F"}, {"sort", "Ctrl+K, Ctrl+C"}, {"hold-actual", "Z"}}));
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        QVERIFY(openList(h));
        // The Cyrillic letter was recorded before. The lookup tries it together with R, and with both bound neither would run.
        QVERIFY(record(h, "background")); strike(h, here(kRussianR)); press(h, Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "shortcutQuestion"), kWait);
        QVERIFY2(message(h).contains(labelOf(h, "rotate")), qPrintable(message(h)));
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "shortcutKeep")->hasActiveFocus(), kWait); press(h, Qt::Key_Escape);
        QVERIFY(record(h, "background")); strike(h, ::named(Qt::Key_K, kCtrl)); press(h, Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "shortcutQuestion"), kWait);
        QVERIFY2(message(h).contains(labelOf(h, "sort")) && message(h).contains("Ctrl+K, Ctrl+C"), qPrintable(message(h)));
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "shortcutKeep")->hasActiveFocus(), kWait); press(h, Qt::Key_Escape);
        QCOMPARE(h.viewer.bindingFor("background"), QString());
        // F fits the photo on the canvas and switches the details in the grid: no question.
        QVERIFY(record(h, "view-details")); press(h, Qt::Key_F); press(h, Qt::Key_Return);
        QTRY_COMPARE_WITH_TIMEOUT(h.viewer.bindingFor("view-details"), QString("F"), kWait);
        QVERIFY(!shown(h, "shortcutQuestion")); QCOMPARE(h.viewer.bindingFor("fit"), QString("F"));
        // A shortcut that is wrong for another reason says that one. Taking the key over couldn't help.
        QVERIFY(record(h, "hold-actual")); press(h, Qt::Key_F); strike(h, ::named(Qt::Key_F6));
        QTRY_VERIFY_WITH_TIMEOUT(message(h).contains("A hold shortcut is one key"), kWait);
        QVERIFY(!shown(h, "shortcutQuestion")); QCOMPARE(h.viewer.bindingFor("hold-actual"), QString("Z"));
        QVERIFY(closeList(h));
    }

    // IN-06: each system's file on this one, as its own settings file and imported.
    void aSettingsFileOfEachSystem() {
        for (const auto& file : settingsFiles()) for (const bool imported : {false, true}) {
            const QString name = QString("%1 file, %2").arg(QLatin1String(file.system), imported ? "imported" : "loaded");
            const QTemporaryDir own; QVERIFY(own.isValid()); qputenv("GLANCELOT_CONFIG_DIR", own.path().toUtf8());
            const QString source = own.filePath("from-elsewhere.json");
            auto original = QJsonDocument::fromJson(file.bytes).object();
            QVERIFY2(!original.isEmpty(), qPrintable(name));
            if (imported) { QFile copy(source); QVERIFY(copy.open(QIODevice::WriteOnly)); QVERIFY(copy.write(file.bytes) == file.bytes.size()); }
            else QVERIFY(writeSettings(file.bytes));
            ViewerController viewer;
            if (imported) {
                QVERIFY2(viewer.importSettings(source), qPrintable(viewer.status()));
                for (const char* stays : {"windows", "favorites", "futureKey"}) original.remove(QLatin1String(stays)); // an import brings preferences and nothing else
            }
            // What means the same everywhere is used.
            QCOMPARE(viewer.textScale(), 1.25); QCOMPARE(viewer.wheelMode(), QString("pan")); QCOMPARE(viewer.boundaryMode(), QString("loop"));
            QCOMPARE(viewer.bindingFor("rotate"), QString("F7"));
            FavoritesModel favorites;
            const auto saved = original.value("favorites").toArray();
            QCOMPARE(favorites.count(), int(saved.size()));
            for (int i = 0; i < favorites.count(); ++i) QCOMPARE(favorites.get(i).value("available").toBool(), fromThisSystem(file));
            // Then this system changes its settings.
            const QString folder = own.filePath("photos"); QVERIFY(QDir().mkpath(folder));
            viewer.setWheelMode("zoom"); QVERIFY(favorites.addFavorite(folder));
            if (!saved.isEmpty()) QVERIFY(favorites.moveUp(favorites.count() - 1));
            QTRY_COMPARE_WITH_TIMEOUT(settingsObject().value("favorites").toArray().size(), saved.size() + 1, kWait);
            QTRY_COMPARE_WITH_TIMEOUT(settingsObject().value("wheel").toString(), QString("zoom"), kWait);
            const auto after = settingsObject();
            for (const char* key : {"windows", "futureKey", "bindings", "appearance", "textScale", "boundary"})
                QVERIFY2(bytesOf(after.value(QLatin1String(key))) == bytesOf(original.value(QLatin1String(key))), qPrintable(name + ": " + key));
            if (imported || fromThisSystem(file)) continue; // its own entries are normalized when they are saved, as before
            auto rest = after.value("favorites").toArray(); rest.removeAt(rest.size() - 2); // the new folder
            QVERIFY2(bytesOf(rest) == bytesOf(saved), qPrintable(name + ": " + QString::fromUtf8(bytesOf(rest))));
        }
        qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8());
    }
    // In the folder panel such a favorite says that it isn't available, and choosing it does nothing.
    void aFavoriteOfTheOtherSystemIsNotOpened() {
        for (const auto& file : settingsFiles()) if (!fromThisSystem(file)) QVERIFY(writeSettings(file.bytes));
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        QVERIFY(showTree(h));
        QTRY_VERIFY_WITH_TIMEOUT(!namedAll(h.window, "favoriteNote").isEmpty() && namedAll(h.window, "favoriteNote").first()->isVisible(), kWait);
        auto* note = namedAll(h.window, "favoriteNote").first();
        QCOMPARE(note->property("text").toString(), QString("Not available here"));
        QQuickItem* row = note->parentItem(); QVERIFY(row); QCOMPARE(row->objectName(), QString("favoriteRow"));
        QCOMPARE(QAccessible::queryAccessibleInterface(row)->text(QAccessible::Description), QString("Not available here"));
        // The row is there before the panel has put it in its place. So the click waits until another layout pass leaves it where it is.
        auto* list = ::named(h.window, "favoritesList"); QVERIFY(list);
        const auto area = [](QQuickItem* item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); };
        QRectF before;
        const auto placed = [&] {
            (void)h.window->grabWindow(); // runs the pending layout
            const QRectF last = before; before = area(row);
            return !before.isEmpty() && before == last && area(list).contains(before.center());
        };
        const auto state = [&] {
            QString says; auto* focus = h.window->activeFocusItem();
            QDebug(&says) << "row" << area(row) << "list" << area(list) << "focus" << focus << (focus ? focus->objectName() : QString());
            return says.toUtf8();
        };
        QTRY_VERIFY2_WITH_TIMEOUT(placed(), state().constData(), kWait);
        QVERIFY(!list->hasActiveFocus());
        QSignalSpy commands(&h.viewer, &ViewerController::viewCommand);
        QTest::mouseClick(h.window, Qt::LeftButton, Qt::NoModifier, sceneCenter(row));
        QTRY_VERIFY2_WITH_TIMEOUT(list->hasActiveFocus(), state().constData(), kWait); // the click arrived
        press(h, Qt::Key_Return);
        QCOMPARE(commands.count(), 0); QVERIFY(!h.viewer.directoryPending()); QVERIFY(h.viewer.directory().isEmpty());
    }
#ifdef Q_OS_WIN
    // The generated characters are the ones of the real layouts. They are loaded for this process only, and nothing is installed.
    void theGeneratedKeysAreTheSystemsOwn() {
        struct Row { const wchar_t* layout; LANGID language; QList<LayoutKey> keys; };
        const QList<Row> rows{
            {L"00000409", 0x0409, {kUs1, kUsPlus, kUsS, kUsR, kUsSlash}}, {L"0000040c", 0x040c, {kFrench1, kFrench2, kFrench0, kFrenchA}},
            {L"00000407", 0x0407, {kGermanQ, kGerman7, kGermanO, kGermanC, kGerman8}}, {L"00000415", 0x0415, {kPolishC}},
            {L"00000419", 0x0419, {kRussianR, kRussianB, kRussianZ}}, {L"00000408", 0x0408, {kGreekR, kGreekQ}},
        };
        HKL before[64]{};
        const int loaded = GetKeyboardLayoutList(64, before);
        QStringList problems; int compared = 0;
        for (const auto& row : rows) {
            const HKL layout = LoadKeyboardLayoutW(row.layout, KLF_NOTELLSHELL);
            if (!layout || LOWORD(layout) != row.language) { qInfo() << "not on this system:" << QString::fromWCharArray(row.layout); continue; }
            for (const auto& key : row.keys) for (int level = 0; level < 3; ++level) {
                const char16_t expected = level == 0 ? key.base : level == 1 ? key.shifted : key.altGr;
                if (!expected) continue;
                BYTE state[256]{};
                if (level == 1) state[VK_SHIFT] = 0x80;
                if (level == 2) state[VK_CONTROL] = state[VK_MENU] = 0x80;
                wchar_t typed[8]{};
                // 4: the state of the keyboard stays as it is. Less than 0 is a dead key, which has its character too.
                const int length = ToUnicodeEx(UINT(key.vk), MapVirtualKeyExW(UINT(key.vk), MAPVK_VK_TO_VSC, layout), state, typed, 8, 4, layout);
                ++compared;
                if (length == 0 || char16_t(typed[0]) != expected)
                    problems << QString("%1, key %2, level %3: %4").arg(QString::fromWCharArray(row.layout)).arg(key.vk, 0, 16).arg(level).arg(int(typed[0]), 0, 16);
            }
            if (std::find(before, before + loaded, layout) == before + loaded) UnloadKeyboardLayout(layout);
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
        if (compared == 0) QSKIP("none of the layouts is on this system");
    }
#endif
};

QTEST_MAIN(InputLayoutUiTests)
#include "input_layout_ui_tests.moc"
