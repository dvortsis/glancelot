// ABOUT-PAGE: Settings > About through the shipped Main.qml. No browser ever opens: a fake opener is installed before the first
// window and records every address. Screenshots go to GLANCELOT_ABOUT_EVIDENCE when it names a directory.
#include "ui_test_support.hpp"
#include "about_links.hpp"
#include "build_info.hpp"
#include <QAccessible>
#include <QSysInfo>
#include <QXmlStreamReader>
#include <algorithm>

namespace {
constexpr int kWait = 10000;
QStringList opened;       // what the program handed to the browser
bool browserWorks = true;

QObject* settings(Harness& h) { return h.object("settingsDialog"); }
QQuickItem* item(Harness& h, const QString& name) { return named(h.window, name); }
bool shown(Harness& h, const QString& name) { auto* found = item(h, name); return found && found->isVisible(); }
QString textOf(Harness& h, const QString& name) { auto* found = item(h, name); return found ? found->property("text").toString() : QString(); }
bool openAbout(Harness& h) {
    QMetaObject::invokeMethod(settings(h), "openSection", Q_ARG(QVariant, QString("about")), Q_ARG(QVariant, false));
    return QTest::qWaitFor([&] { // open, and laid out for the size that the window has now
        const auto* page = item(h, "aboutPage");
        return settings(h)->property("opened").toBool() && page && page->isVisible() && page->width() > 0
            && settings(h)->property("width").toInt() == std::min(800, h.window->width() - 32) && page->width() < settings(h)->property("width").toReal()
            && page->mapToScene(QPointF(page->width(), 0)).x() < (h.window->width() + settings(h)->property("width").toReal()) / 2;
    }, kWait);
}
QQuickItem* scroller(QQuickItem* from) {
    for (QQuickItem* at = from->parentItem(); at; at = at->parentItem()) if (at->property("contentY").isValid()) return at;
    return nullptr;
}
QRectF inView(QQuickItem* what) { return what->mapRectToItem(scroller(what), QRectF(0, 0, what->width(), what->height())); }
bool inside(QQuickItem* what) { return inView(what).top() >= -0.5 && inView(what).bottom() <= scroller(what)->height() + 0.5; }
void reveal(Harness& h, QQuickItem* what) { QMetaObject::invokeMethod(settings(h), "revealItem", Q_ARG(QVariant, QVariant::fromValue(what))); }
bool click(Harness& h, const QString& name) {
    auto* target = item(h, name);
    if (!target || !target->isVisible()) return false;
    reveal(h, target);
    if (!QTest::qWaitFor([&] { return inside(target); }, kWait)) return false;
    QTest::mouseClick(h.window, Qt::LeftButton, {}, sceneCenter(target));
    return true;
}
QAccessibleInterface* spoken(QQuickItem* what) { return QAccessible::queryAccessibleInterface(what); }
QObject* textView(Harness& h) { return h.object("aboutTextView"); }
AboutLinks* textLinks(Harness& h) { return qobject_cast<AboutLinks*>(textView(h)->property("links").value<QObject*>()); }
bool viewOpen(Harness& h) { return textView(h)->property("opened").toBool(); }
QString repositoryFile(const char* name) {
    QFile file(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/") + QLatin1String(name));
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).replace("\r\n", "\n") : QString();
}
QList<QQuickItem*> visibleItems(QQuickItem* root) {
    QList<QQuickItem*> found, pending{root};
    while (!pending.isEmpty()) {
        auto* at = pending.takeFirst();
        if (!at->isVisible()) continue;
        found << at; pending << at->childItems();
    }
    return found;
}
// Text of the page that can't be read to its end: elided, wider than its item, or past the edge of the page.
QStringList cutOff(Harness& h) {
    QStringList problems;
    auto* page = item(h, "aboutPage");
    if (page->width() > scroller(page)->width() + 0.5) problems << QString("the page is %1 px wide in %2 px").arg(page->width()).arg(scroller(page)->width());
    for (auto* at : visibleItems(page)) {
        const bool label = at->inherits("QQuickText"), edit = at->inherits("QQuickTextEdit");
        const QString text = at->property("text").toString();
        if ((!label && !edit) || text.isEmpty()) continue;
        const QRectF box = at->mapRectToItem(page, QRectF(0, 0, at->width(), at->height()));
        if (label && at->property("truncated").toBool()) problems << "elided: " + text;
        if (at->property("contentWidth").toReal() > at->width() + 1) problems << "wider than its place: " + text;
        if (at->property("contentHeight").toReal() > at->height() + 1) problems << "higher than its place: " + text;
        for (auto* row = at->parentItem(); row && row != page; row = row->parentItem()) { // a row of the list: higher for its texts, no text broken
            if (!row->objectName().startsWith("about") || !row->property("detail").isValid()) continue;
            const QRectF own = at->mapRectToItem(row, QRectF(0, 0, at->width(), at->height()));
            if (own.top() < 0 || own.bottom() > row->height()) problems << "out of its row: " + text;
            if (at->property("lineCount").toInt() != 1) problems << "broken: " + text;
        }
        if (box.left() < -0.5 || box.right() > page->width() + 0.5) problems << "past the edge: " + text;
    }
    return problems;
}
// Icons that show although they are scrolled out of the page (the software renderer does not cut them off), or don't although
// they are in it.
QStringList wrongIcons(Harness& h) {
    QStringList problems;
    int seen = 0;
    for (auto* at : visibleItems(item(h, "aboutPage"))) {
        if (at->metaObject()->indexOfProperty("lineWidth") < 0 || !at->property("size").isValid()) continue;
        ++seen;
        const QRectF box = inView(at);
        const bool there = box.bottom() > 0 && box.top() < scroller(at)->height();
        if (there != (at->opacity() > 0)) problems << QString("%1 at %2").arg(at->property("name").toString()).arg(box.top());
    }
    if (seen < 5) problems << QString("only %1 icons found").arg(seen);
    return problems;
}
bool shot(Harness& h, const QString& name) {
    const QString folder = qEnvironmentVariable("GLANCELOT_ABOUT_EVIDENCE");
    if (folder.isEmpty()) return true;
    QTest::qWait(300); // sleep-ok: only for screenshots, past the colour transitions
    return QDir().mkpath(folder) && h.window->grabWindow().save(QDir(folder).filePath(name + ".png"));
}
} // namespace

class AboutPageUiTests final : public QObject {
    Q_OBJECT
    QTemporaryDir* config{};
private slots:
    void initTestCase() {
        AboutLinks::setUrlOpener([](const QUrl& url) { opened << url.toString(QUrl::FullyEncoded); return browserWorks; });
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        QCoreApplication::setApplicationVersion(glancelot::build::current().version); // as app/main.cpp
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        QAccessible::setActive(true);
    }
    void init() {
        config = new QTemporaryDir; QVERIFY(config->isValid()); qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8());
        opened.clear(); browserWorks = true;
        QGuiApplication::clipboard()->setText("untouched");
    }
    void cleanup() { qunsetenv("GLANCELOT_CONFIG_DIR"); delete config; config = nullptr; }

    void thePageSaysWhatThisIs() {
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        QVERIFY(openAbout(h));
        const auto& build = glancelot::build::current();
        QCOMPARE(textOf(h, "aboutName"), QString("Glancelot"));
        QCOMPARE(spoken(item(h, "aboutName"))->role(), QAccessible::Heading);
        QCOMPARE(textOf(h, "aboutVersion"), "Version " + build.version);
        const QDate day = QDateTime::fromString(build.builtAt, Qt::ISODate).toLocalTime().date();
        QCOMPARE(textOf(h, "aboutBuilt"), QLocale().toString(day, "MMM d, yyyy"));
        QCOMPARE(spoken(item(h, "aboutBuilt"))->text(QAccessible::Description), build.builtAt); // the exact time
        QCOMPARE(textOf(h, "aboutQt"), QString::fromLatin1(qVersion()));
        QVERIFY2(textOf(h, "aboutSystem").startsWith(QSysInfo::prettyProductName()), qPrintable(textOf(h, "aboutSystem")));
        for (const char* name : {"aboutCommit", "aboutKind", "aboutQt", "aboutSystem", "aboutCopyDetails", "aboutLicense", "aboutNotices",
                                 "aboutLink-source", "aboutLink-issues", "aboutLink-support"})
            QVERIFY2(shown(h, name), name);
        QVERIFY(!shown(h, "aboutLinkFailure")); QVERIFY(!shown(h, "aboutDetailsCopied"));
        // The settings management is still there, below.
        QQuickItem* management = nullptr;
        for (auto* at : visibleItems(h.window->contentItem())) if (at->property("text").toString() == "Export settings...") management = at;
        QVERIFY(management);
        QVERIFY(management->mapToScene({}).y() > item(h, "aboutLink-support")->mapToScene({}).y());
    }
    void nothingOpensWithoutAClick() {
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        QVERIFY(openAbout(h));
        QTest::mouseMove(h.window, sceneCenter(item(h, "aboutLink-source")));
        QTRY_VERIFY_WITH_TIMEOUT(item(h, "aboutLink-source")->property("hovered").toBool(), kWait);
        QVERIFY(click(h, "aboutCopyDetails"));
        QVERIFY(click(h, "aboutLicense"));
        QTRY_VERIFY_WITH_TIMEOUT(viewOpen(h) && !textOf(h, "aboutText").isEmpty(), kWait);
        QMetaObject::invokeMethod(textView(h), "close"); QMetaObject::invokeMethod(settings(h), "close");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "modalOpen"), kWait);
        QCOMPARE(opened, QStringList());
    }
    void eachLinkOpensItsAddress() {
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        QVERIFY(openAbout(h));
        const QList<std::pair<QString, QString>> links{{"source", "https://github.com/dvortsis/glancelot"},
            {"issues", "https://github.com/dvortsis/glancelot/issues"}, {"support", "https://ko-fi.com/dvortsis"}};
        for (const auto& [id, address] : links) {
            opened.clear();
            QVERIFY2(click(h, "aboutLink-" + id), qPrintable(id));
            QCOMPARE(opened, QStringList{address});
            QCOMPARE(item(h, "aboutLink-" + id)->property("tip").toString(), "Opens " + address + " in your browser");
            QCOMPARE(spoken(item(h, "aboutLink-" + id))->text(QAccessible::Description), "Opens " + address + " in your browser");
        }
        QVERIFY(!shown(h, "aboutLinkFailure"));
        // There is no way to open anything else.
        opened.clear();
        AboutLinks service;
        for (const char* id : {"", "license", "https://example.com", "Source"}) { QVERIFY(!service.open(id)); QCOMPARE(service.address(id), QString()); }
        QCOMPARE(opened, QStringList());
    }
    void aBrowserThatDoesNotOpenLeavesTheAddress() {
        Harness h; QVERIFY(h.window); QVERIFY(activate(h));
        for (const QSize size : {QSize(1280, 800), QSize(540, 360)}) {
            h.window->resize(size);
            QVERIFY(openAbout(h));
            browserWorks = false;
            QVERIFY(click(h, "aboutLink-source"));
            QTRY_VERIFY_WITH_TIMEOUT(shown(h, "aboutLinkFailure"), kWait);
            QCOMPARE(textOf(h, "aboutFailedAddress"), QString("https://github.com/dvortsis/glancelot"));
            QVERIFY(item(h, "aboutFailedAddress")->property("selectByMouse").toBool());
            QTRY_VERIFY_WITH_TIMEOUT(inside(item(h, "aboutLinkFailure")), kWait);
            QVERIFY(shot(h, QString("failed-%1").arg(size.width())));
            QGuiApplication::clipboard()->setText("untouched");
            QVERIFY(click(h, "aboutCopyAddress"));
            QCOMPARE(QGuiApplication::clipboard()->text(), QString("https://github.com/dvortsis/glancelot"));
            QVERIFY(click(h, "aboutLink-support"));
            QCOMPARE(textOf(h, "aboutFailedAddress"), QString("https://ko-fi.com/dvortsis"));
            browserWorks = true;
            QVERIFY(click(h, "aboutLink-support"));                           // it works again: the message goes
            QVERIFY(!shown(h, "aboutLinkFailure"));
            browserWorks = false;
            QVERIFY(click(h, "aboutLink-issues"));
            QVERIFY(shown(h, "aboutLinkFailure"));
            QMetaObject::invokeMethod(settings(h), "close");                  // and the next visit starts clean
            QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "modalOpen"), kWait);
            QVERIFY(openAbout(h));
            QVERIFY(!shown(h, "aboutLinkFailure"));
        }
    }
    void theCopiedDetailsNameTheBuildAndNobody() {
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        QVERIFY(openAbout(h));
        QCOMPARE(QGuiApplication::clipboard()->text(), QString("untouched"));
        QVERIFY(click(h, "aboutCopyDetails"));
        QVERIFY(shown(h, "aboutDetailsCopied"));
        const auto& build = glancelot::build::current();
        const QString copied = QGuiApplication::clipboard()->text();
        const QStringList expected{"Glancelot " + build.version, "Commit: " + build.sha, "Build: " + build.kind + ", " + build.builtAt,
            "Qt: " + QString::fromLatin1(qVersion()), "System: " + QSysInfo::prettyProductName() + " (" + QSysInfo::currentCpuArchitecture() + ")", ""};
        QStringList secrets{QSysInfo::machineHostName(), QDir::homePath(), QDir::toNativeSeparators(QDir::homePath()), QDir::home().dirName(),
            QCoreApplication::applicationDirPath(), qEnvironmentVariable("USERNAME"), qEnvironmentVariable("USER")};
        // A user can be called like something that belongs there: "ubuntu" on Ubuntu, "windows" on Windows.
        secrets.removeIf([&](const QString& s) { return s.size() < 3 || expected.join('\n').contains(s, Qt::CaseInsensitive); });
        QVERIFY(!secrets.isEmpty());
        for (const QString& secret : secrets) QVERIFY(!copied.contains(secret, Qt::CaseInsensitive));
        QVERIFY(!copied.contains('\\'));
        QCOMPARE(copied.split('\n'), expected);
        QTRY_VERIFY_WITH_TIMEOUT(!shown(h, "aboutDetailsCopied"), kWait);     // the confirmation goes away by itself
        QVERIFY(shown(h, "aboutCopyDetails"));                                // and not with the page
    }
    void theLicensesAreCompleteAndReadable() {
        Harness h; QVERIFY(h.window); h.window->resize(540, 360); QVERIFY(activate(h));
        QVERIFY(openAbout(h));
        QVERIFY(textLinks(h));
        for (const auto& [button, file, title] : {std::tuple{"aboutLicense", "LICENSE", "License"}, {"aboutNotices", "THIRD_PARTY_NOTICES.md", "Third-party notices"}}) {
            const QString expected = repositoryFile(file);
            QVERIFY(expected.size() > 5000);
            QElapsedTimer clock; clock.start();
            QVERIFY(click(h, button));
            QTRY_VERIFY_WITH_TIMEOUT(viewOpen(h) && !textOf(h, "aboutText").isEmpty(), kWait);
            qInfo("%s: shown after %lld ms", file, clock.elapsed());
            QCOMPARE(textOf(h, "aboutText"), expected);
            auto* text = item(h, "aboutText");
            QCOMPARE(textView(h)->property("title").toString(), QString(title));
            QCOMPARE(text->property("textFormat").toInt(), int(Qt::PlainText));
            QVERIFY(text->property("readOnly").toBool()); QVERIFY(text->property("selectByMouse").toBool());
            QVERIFY(text->hasActiveFocus());
            QVERIFY(spoken(text));
            QCOMPARE(spoken(text)->text(QAccessible::Name), QString(title));
            QVERIFY(text->property("contentWidth").toReal() <= text->width() + 1);
            // The keys scroll it, to its very end and back.
            auto* flick = item(h, "aboutTextFlick");
            const auto y = [&] { return flick->property("contentY").toReal(); };
            QTest::keyClick(h.window, Qt::Key_PageDown); QVERIFY(y() > flick->height() / 2);
            QTest::keyClick(h.window, Qt::Key_End); QCOMPARE(y(), flick->property("contentHeight").toReal() - flick->height());
            QTest::keyClick(h.window, Qt::Key_Home); QCOMPARE(y(), 0.0);
            QVERIFY(shot(h, QString("text-%1").arg(file)));
            // Escape closes the text and not the settings, and the focus returns to the row.
            QTest::keyClick(h.window, Qt::Key_Escape);
            QTRY_VERIFY_WITH_TIMEOUT(!textView(h)->property("visible").toBool(), kWait);
            QVERIFY(settings(h)->property("opened").toBool());
            QTRY_VERIFY_WITH_TIMEOUT(item(h, button)->hasActiveFocus(), kWait);
            // A closed view keeps no text, and takes none that arrives late.
            QTRY_COMPARE_WITH_TIMEOUT(text->property("text").toString(), QString(), kWait);
            emit textLinks(h)->textLoaded(textView(h)->property("textId").toString(), "late");
            QCOMPARE(text->property("text").toString(), QString());
        }
        // The GPL's centered lines need a typewriter font, but not at the price of broken lines.
        const auto show = [&](const char* id) {
            QMetaObject::invokeMethod(textView(h), "show", Q_ARG(QVariant, QString(id)), Q_ARG(QVariant, QString("Text")));
            const QString expected = repositoryFile(QByteArray(id) == "license" ? "LICENSE" : "THIRD_PARTY_NOTICES.md");
            return QTest::qWaitFor([&] { return viewOpen(h) && textOf(h, "aboutText") == expected; }, kWait);
        };
        const auto family = [&] { return item(h, "aboutText")->property("font").value<QFont>().family(); };
        const auto lines = [&] { return item(h, "aboutText")->property("lineCount").toInt(); };
        const int written = int(repositoryFile("LICENSE").count('\n')) + 1;
        QVERIFY(show("license"));
        QCOMPARE(family(), QString("Geist"));
        for (const qreal scale : {1.0, 2.0}) {
            h.window->resize(1280, 800); h.viewer.setTextScale(scale);
            QTRY_COMPARE_WITH_TIMEOUT(family(), QString("Geist Mono"), kWait);
            QTRY_COMPARE_WITH_TIMEOUT(lines(), written, kWait);               // no line is broken
        }
        h.viewer.setTextScale(1.0);
        QTRY_COMPARE_WITH_TIMEOUT(lines(), written, kWait);
        QVERIFY(shot(h, "text-1280-LICENSE"));
        QVERIFY(show("notices"));
        QCOMPARE(family(), QString("Geist"));
        emit textLinks(h)->textLoaded("license", "late");                     // the text that was asked for before
        QCOMPARE(textOf(h, "aboutText"), repositoryFile("THIRD_PARTY_NOTICES.md"));
        // A text that can't be read says so instead of staying empty.
        QVERIFY(QMetaObject::invokeMethod(textView(h), "show", Q_ARG(QVariant, QString("nothing")), Q_ARG(QVariant, QString("License"))));
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "aboutTextFailure"), kWait);
    }
    void theKeyboardReachesEverythingInSight() {
        Harness h; QVERIFY(h.window); QVERIFY(activate(h));
        const QStringList order{"aboutCopyDetails", "aboutLink-source", "aboutLink-issues", "aboutLicense", "aboutNotices", "aboutLink-support"};
        for (const qreal scale : {1.0, 2.0}) {
            h.window->resize(540, 360); h.viewer.setTextScale(scale);
            QVERIFY(openAbout(h));
            QTRY_VERIFY_WITH_TIMEOUT(h.window->activeFocusItem() && h.window->activeFocusItem()->property("text").toString() == "About", kWait);
            QStringList reached;
            for (int i = 0; i < 9; ++i) {
                QTest::keyClick(h.window, Qt::Key_Tab);
                auto* focus = h.window->activeFocusItem(); QVERIFY(focus);
                if (focus->objectName().startsWith("about")) reached << focus->objectName();
                QVERIFY2(focus->property("visualFocus").toBool(), qPrintable(focus->objectName()));
                QTRY_VERIFY2_WITH_TIMEOUT(inside(focus), qPrintable(focus->property("text").toString()), kWait); // the settings management too
                QVERIFY(!spoken(focus)->text(QAccessible::Name).isEmpty());
            }
            QCOMPARE(reached, order);
            QMetaObject::invokeMethod(settings(h), "close");
            QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "modalOpen"), kWait);
        }
        QVERIFY(openAbout(h));
        for (const auto& [name, role] : {std::pair{"aboutLink-source", QAccessible::Link}, {"aboutLink-support", QAccessible::Link}, {"aboutLicense", QAccessible::Button}, {"aboutCopyDetails", QAccessible::Button}})
            QCOMPARE(spoken(item(h, name))->role(), role);
        QCOMPARE(opened, QStringList());
        item(h, "aboutLink-support")->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(h.window, Qt::Key_Return);
        QCOMPARE(opened, QStringList{"https://ko-fi.com/dvortsis"});
        // A screen reader can press a link, too.
        opened.clear();
        auto* actions = spoken(item(h, "aboutLink-source"))->actionInterface(); QVERIFY(actions);
        QVERIFY(actions->actionNames().contains(QAccessibleActionInterface::pressAction()));
        actions->doAction(QAccessibleActionInterface::pressAction());
        QCOMPARE(opened, QStringList{"https://github.com/dvortsis/glancelot"});
    }
    void aHeldKeyOpensOnePage() {
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        QVERIFY(openAbout(h));
        for (const auto& [name, address] : {std::pair{"aboutLink-source", "https://github.com/dvortsis/glancelot"}, {"aboutLink-support", "https://ko-fi.com/dvortsis"}})
            for (const int key : {Qt::Key_Return, Qt::Key_Enter, Qt::Key_Space}) {
                item(h, name)->forceActiveFocus(Qt::TabFocusReason);
                QVERIFY(item(h, name)->hasActiveFocus());
                opened.clear();
                sendKey(h.window, key, false);
                for (int i = 0; i < 5; ++i) sendKey(h.window, key, true);
                QCOMPARE(opened, QStringList{address});
                sendKey(h.window, key, false);                                // a press of its own counts again
                QCOMPARE(opened, (QStringList{address, address}));
            }
    }
    void theCommandOpensThePage() {
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        QCOMPARE(h.viewer.bindingFor("about"), QString());                    // no default shortcut
        const auto there = [&] { return settings(h)->property("opened").toBool() && settings(h)->property("section").toString() == "about" && shown(h, "aboutPage"); };
        const auto focused = [&] { return h.window->activeFocusItem() && h.window->activeFocusItem()->property("text").toString() == "About"; };
        const auto state = [&] { // for the message
            auto* focus = h.window->activeFocusItem();
            return QString("page %1, window active %2, focus on %3 \"%4\"").arg(there()).arg(h.window->isActive())
                .arg(focus ? focus->metaObject()->className() : "nothing", focus ? focus->property("text").toString() : QString());
        };
        QVERIFY(QMetaObject::invokeMethod(h.window, "invoke", Q_ARG(QVariant, QString("about")))); // the settings were never open
        QMetaObject::invokeMethod(settings(h), "focusSection");               // even before the first frame, as on a busy computer
        QVERIFY2(focused(), qPrintable(state()));
        QTRY_VERIFY2_WITH_TIMEOUT(there() && focused(), qPrintable(state()), kWait);
        QMetaObject::invokeMethod(settings(h), "close");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "modalOpen"), kWait);
        // From the command list, which is in the same dialog.
        h.viewer.trigger("palette");
        QTRY_VERIFY_WITH_TIMEOUT(item(h, "commandSearch") && item(h, "commandSearch")->hasActiveFocus(), kWait);
        for (const char c : QByteArray("about")) QTest::keyClick(h.window, c);
        QSignalSpy closing(settings(h), SIGNAL(aboutToHide())); QVERIFY(closing.isValid());
        QTest::keyClick(h.window, Qt::Key_Return);
        QTRY_VERIFY2_WITH_TIMEOUT(there() && focused(), qPrintable(state()), kWait);
        QCOMPARE(closing.count(), 0);                                         // it only changes the section
        QCOMPARE(opened, QStringList());
    }
    void theSearchFindsIt() {
        Harness h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        QVERIFY(QMetaObject::invokeMethod(settings(h), "openSection", Q_ARG(QVariant, QString("viewing")), Q_ARG(QVariant, false)));
        QTRY_VERIFY_WITH_TIMEOUT(settings(h)->property("opened").toBool(), kWait);
        auto* search = item(h, "settingsSearch"); QVERIFY(search);
        const auto matches = [&] { QVariant result; QMetaObject::invokeMethod(settings(h), "sectionMatches", Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, QString("about"))); return result.toBool(); };
        for (const auto& [query, found] : {std::pair{"version", "aboutVersion"}, {"license", "aboutLicense"}, {"notices", "aboutNotices"}, {"support", "aboutLink-support"},
                 {"donat", "aboutLink-support"}, {"ko-fi", "aboutLink-support"}, {"source code", "aboutLink-source"}, {"bug", "aboutLink-issues"}, {"commit", "aboutCopyDetails"}}) {
            search->setProperty("text", QString(query));
            QVERIFY2(matches(), query);
            QVERIFY(settings(h)->setProperty("section", "about"));
            QTRY_VERIFY2_WITH_TIMEOUT(shown(h, found), query, kWait);
        }
        search->setProperty("text", "donat");
        QVERIFY(!shown(h, "aboutLicense")); QVERIFY(!shown(h, "aboutCopyDetails"));
        search->setProperty("text", "about");                                 // the section's own name: the whole page
        QVERIFY(shown(h, "aboutLicense") && shown(h, "aboutCopyDetails") && shown(h, "aboutLink-support"));
        for (const char* other : {"wheel zoom", "early alpha"}) { search->setProperty("text", QString(other)); QVERIFY2(!matches(), other); }
        // Where the search lists the section, its page has something to show.
        const auto texts = [&] {
            QStringList found;
            for (auto* at : visibleItems(item(h, "aboutPage")->parentItem())) if (const QString text = at->property("text").toString(); !text.isEmpty()) found << text;
            return found;
        };
        const auto show = [&](const QString& query) { search->setProperty("text", query); settings(h)->setProperty("section", "about"); };
        for (const char* query : {"viewer", "photo", "local", "local-first", "glancelot"}) {
            show(query);
            QVERIFY2(matches(), query);
            QTRY_VERIFY2_WITH_TIMEOUT(shown(h, "aboutName"), query, kWait);
        }
        for (const char* query : {"a", "e", "o", "ab", "lo", "first", "build", "built", "qt", "system", "github", "gpl", "open source", "settings management",
                                  "export", "backup", "reset", "type", "geist", "fonts", "abt", "lcl", "glnc"}) { // the last three: letters in order
            show(query);
            QVERIFY2(matches(), query);
            QTRY_VERIFY2_WITH_TIMEOUT(!texts().isEmpty(), query, kWait);
        }
    }
    void nothingIsCutOff_data() {
        QTest::addColumn<QSize>("size"); QTest::addColumn<qreal>("scale"); QTest::addColumn<QString>("mode"); QTest::addColumn<QString>("family");
        for (const QSize size : {QSize(1280, 800), QSize(540, 360)}) for (const qreal scale : {1.0, 2.0}) for (const char* mode : {"dark", "light"})
            QTest::addRow("%dx%d-%d-%s", size.width(), size.height(), int(scale * 100), mode) << size << scale << QString(mode) << QString("slate-ice");
        for (const char* family : {"terracotta", "high-contrast"}) for (const char* mode : {"dark", "light"})
            QTest::addRow("1280x800-100-%s-%s", mode, family) << QSize(1280, 800) << 1.0 << QString(mode) << QString(family);
    }
    void nothingIsCutOff() {
        QFETCH(QSize, size); QFETCH(qreal, scale); QFETCH(QString, mode); QFETCH(QString, family);
        static std::unique_ptr<Harness> shared;
        const auto done = qScopeGuard([&] { if (QByteArray(QTest::currentDataTag()) == "1280x800-100-light-high-contrast") shared.reset(); });
        if (!shared) { shared = std::make_unique<Harness>(); QVERIFY(shared->window); QVERIFY(activate(*shared)); }
        Harness& h = *shared;
        h.viewer.setHighContrast(family == "high-contrast");
        if (family != "high-contrast") { h.theme.setFamily(family); QCOMPARE(h.theme.family(), family); }
        h.window->resize(size); h.theme.setMode(mode); h.viewer.setTextScale(scale);
        QVERIFY(openAbout(h));
        QTRY_VERIFY2_WITH_TIMEOUT(cutOff(h).isEmpty(), qPrintable(cutOff(h).join('\n')), kWait);
        const QString name = QString::fromLatin1(QTest::currentDataTag());
        auto* flick = scroller(item(h, "aboutPage"));
        flick->setProperty("contentY", 0); QVERIFY(shot(h, name));
        const qreal more = flick->property("contentHeight").toReal() - flick->height();
        if (!qEnvironmentVariableIsEmpty("GLANCELOT_ABOUT_EVIDENCE"))
            for (int part = 1; more > 0 && part <= std::ceil(more / flick->height()); ++part) {
                flick->setProperty("contentY", std::min(more, part * flick->height())); QVERIFY(shot(h, name + QString("-part%1").arg(part + 1)));
            }
        for (const qreal y : {more, more / 2, 0.0}) {
            flick->setProperty("contentY", std::max(0.0, y));
            QTRY_VERIFY2_WITH_TIMEOUT(wrongIcons(h).isEmpty(), qPrintable(wrongIcons(h).join('\n')), kWait);
        }
    }
    void everyTextIsInThePseudoLocale() {
        QFile catalog(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/translations/glancelot_en_XA.ts"));
        QVERIFY(catalog.open(QIODevice::ReadOnly));
        QXmlStreamReader xml(&catalog);
        QString context, source; QSet<QString> finished;
        while (!xml.atEnd()) {
            if (!xml.readNextStartElement()) continue;
            if (xml.name() == u"name") context = xml.readElementText();
            else if (xml.name() == u"source") source = xml.readElementText();
            else if (xml.name() == u"translation" && !xml.attributes().hasAttribute("type") && xml.readElementText(QXmlStreamReader::SkipChildElements).startsWith('[')) finished << context + '/' + source;
        }
        QVERIFY(!xml.hasError());
        static const QRegularExpression call("qsTr\\(\"([^\"]+)\"\\)");
        for (const char* component : {"AboutPage", "AboutTextView", "AboutBuildInfo"}) {
            const QString code = repositoryFile(qPrintable(QString("ui/%1.qml").arg(component)));
            int count = 0;
            for (const auto& match : call.globalMatch(code)) { ++count; const QString key = QString("%1/%2").arg(component, match.captured(1)); QVERIFY2(finished.contains(key), qPrintable(key)); }
            QVERIFY(count > 0);
        }
    }
};
QTEST_MAIN(AboutPageUiTests)
#include "about_page_ui_tests.moc"
