// COMMAND-LIST-ENTER: the command list in Settings > Controls ranks its matches, marks one of them, and Enter runs exactly
// that one. Everything runs through the shipped Main.qml. No photo is opened, and each case has its own settings folder.
// Screenshots go to GLANCELOT_COMMAND_LIST_EVIDENCE when it names a directory.
#include "ui_test_support.hpp"
#include "theme_contrast.hpp"
#include <QAccessible>
#include <QSignalSpy>
#include <algorithm>

namespace {
constexpr int kWait = 10000;

struct Row {
    QString id;
    QQuickItem* item{};
    QQuickItem* button{};
    QString label() const { return button->property("text").toString(); }
    bool marked() const { return button->property("selected").toBool(); }
};
// The rows on screen, top to bottom. They are found by what every row has: a shortcut recorder named after the command,
// and next to it the button that runs the command.
QList<Row> rows(Harness& h) {
    QList<Row> found;
    QList<QQuickItem*> pending{h.window->contentItem()};
    const QString prefix = "shortcutRecorder-";
    while (!pending.isEmpty()) {
        QQuickItem* item = pending.takeFirst();
        pending << item->childItems();
        if (!item->isVisible() || !item->objectName().startsWith(prefix)) continue;
        for (QQuickItem* sibling : item->parentItem()->childItems())
            if (sibling != item && sibling->property("variant").isValid()) { found << Row{item->objectName().mid(prefix.size()), item->parentItem(), sibling}; break; }
    }
    std::sort(found.begin(), found.end(), [](const Row& a, const Row& b) { return a.item->mapToScene({}).y() < b.item->mapToScene({}).y(); });
    return found;
}
QStringList ids(Harness& h, qsizetype count = -1) { QStringList list; for (const Row& row : rows(h).mid(0, count)) list << row.id; return list; }
QStringList marked(Harness& h) { QStringList list; for (const Row& row : rows(h)) if (row.marked()) list << row.id; return list; }
QQuickItem* field(Harness& h) { return named(h.window, "commandSearch"); }
void type(Harness& h, const char* text) { for (const char* c = text; *c; ++c) QTest::keyClick(h.window, *c); }
void press(Harness& h, Qt::Key key) { QTest::keyClick(h.window, key); }
bool modal(Harness& h) { return h.window->property("modalOpen").toBool(); }
bool openList(Harness& h) {
    h.viewer.trigger("palette");
    auto* dialog = h.object("settingsDialog");
    return dialog && QTest::qWaitFor([&] { return dialog->property("opened").toBool() && field(h) && field(h)->hasActiveFocus() && !rows(h).isEmpty(); }, kWait);
}
bool closed(Harness& h) { return QTest::qWaitFor([&] { return !modal(h); }, kWait); }
void setQuery(Harness& h, const char* text) { field(h)->setProperty("text", QString()); type(h, text); }
QQuickItem* scroller(Harness& h) { // the nearest scrolling ancestor of the list
    for (QQuickItem* item = rows(h).first().item; item; item = item->parentItem())
        if (item->property("contentY").isValid()) return item;
    return nullptr;
}
bool inside(QQuickItem* item, QQuickItem* view) {
    const QRectF rect = item->mapRectToItem(view, QRectF(0, 0, item->width(), item->height()));
    return rect.top() >= -0.5 && rect.bottom() <= view->height() + 0.5;
}
bool markedRowInView(Harness& h) {
    for (const Row& row : rows(h)) if (row.marked()) return inside(row.button, scroller(h));
    return false;
}
QStringList announcements;
void recordAnnouncements(QAccessibleEvent* event) {
    if (event->type() == QAccessible::Announcement) announcements << static_cast<QAccessibleAnnouncementEvent*>(event)->message();
}
void shot(Harness& h, const QString& name) {
    const QString folder = qEnvironmentVariable("GLANCELOT_COMMAND_LIST_EVIDENCE");
    if (folder.isEmpty()) return;
    QDir().mkpath(folder);
    QVERIFY(h.window->grabWindow().save(QDir(folder).filePath(name + ".png")));
}
} // namespace

class CommandListUiTests final : public QObject {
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

    // The finding: "tab" and Enter switched the split orientation, and nothing on screen said so.
    void tabAndEnterOpensATab() {
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        QVERIFY(openList(h));
        const QString orientation = h.layout.centerSplit().value("orientation").toString();
        QCOMPARE(h.viewer.tabs().size(), 0);                                  // no tabs yet: the first new tab makes two
        type(h, "tab");
        QTRY_VERIFY_WITH_TIMEOUT(rows(h).size() > 1 && rows(h).size() < 20, kWait);
        shot(h, "tab-dark");
        QCOMPARE(rows(h).first().label(), QString("New tab"));
        QCOMPARE(marked(h), QStringList{"tab-new"});
        auto* first = QAccessible::queryAccessibleInterface(rows(h).first().button); QVERIFY(first);
        QVERIFY(first->state().selectable); QVERIFY(first->state().selected);
        auto* second = QAccessible::queryAccessibleInterface(rows(h).at(1).button); QVERIFY(second);
        QVERIFY(!second->state().selected);
        press(h, Qt::Key_Return);
        QVERIFY(closed(h));
        QCOMPARE(h.viewer.tabs().size(), 2);
        QCOMPARE(h.layout.centerSplit().value("orientation").toString(), orientation);
    }
    void downThenEnterRunsTheSecondRow() {
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        QVERIFY(openList(h));
        const QString key = h.viewer.sortKey(); const bool descending = h.viewer.sortDescending();
        type(h, "sort");
        QTRY_COMPARE_WITH_TIMEOUT(ids(h, 2), (QStringList{"sort", "sort-reverse"}), kWait);
        press(h, Qt::Key_Down);
        QCOMPARE(marked(h), QStringList{"sort-reverse"});
        QVERIFY(field(h)->hasActiveFocus());                                  // typing can go on
        QCOMPARE(field(h)->property("text").toString(), QString("sort"));
        press(h, Qt::Key_Return);
        QVERIFY(closed(h));
        QCOMPARE(h.viewer.sortDescending(), !descending);
        QCOMPARE(h.viewer.sortKey(), key);
    }
    void betterMatchesComeFirst() {
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        QVERIFY(openList(h));
        const QStringList registry = ids(h);
        QCOMPARE(registry.size(), h.viewer.commands().size());                // no query: everything, in the registry's order
        struct Case { const char* query; QStringList first; const char* why; };
        const QList<Case> cases{
            {"copy file", {"copy-file", "copy-path", "copy-selection"}, "exact, prefix, letters in order"},
            {"zoom in", {"zoom-in", "grid-zoom-in", "presentation-view-zoom-in", "zoom-lock"}, "exact, prefix, substring, letters in order"},
            {"tab", {"tab-new", "tab-close", "tab-next", "tab-previous"}, "equal matches keep the registry's order"},
            {"rotate", {"rotate", "presentation-view-rotate", "add-to-favorites"}, "prefix, substring, letters in order"},
            {"clockwise rotate", {"rotate", "presentation-view-rotate"}, "words in another order"},
            {"  COPY   File ", {"copy-file", "copy-path", "copy-selection"}, "case and spaces do not matter"},
        };
        QStringList problems;
        for (const Case& c : cases) {
            setQuery(h, c.query);
            const QStringList got = ids(h, c.first.size());
            if (got != c.first) problems << QString("\"%1\" (%2): %3").arg(c.query, c.why, got.join(", "));
            if (marked(h) != c.first.mid(0, 1)) problems << QString("\"%1\" marks: %2").arg(c.query, marked(h).join(", "));
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
        setQuery(h, "");
        QCOMPARE(marked(h), QStringList{registry.first()});
    }
    // Enter belongs to the text as it is now, not to an earlier query or highlight, even with no frame in between.
    void typingMovesTheHighlightBackToTheBestMatch() {
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        QVERIFY(openList(h));
        const QString key = h.viewer.sortKey(); const bool descending = h.viewer.sortDescending();
        type(h, "so"); press(h, Qt::Key_Down); press(h, Qt::Key_Down); type(h, "rt"); press(h, Qt::Key_Return);
        QVERIFY(closed(h));
        QVERIFY(h.viewer.sortKey() != key);
        QCOMPARE(h.viewer.sortDescending(), descending);
        // The next visit starts clean.
        QVERIFY(openList(h));
        QCOMPARE(field(h)->property("text").toString(), QString());
        QCOMPARE(marked(h), ids(h, 1));
    }
    void aCommandThatCannotRunNowKeepsItsPlaceAndSaysWhy() {
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        h.viewer.trigger("view-grid");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridMode"), kWait);
        QVERIFY(openList(h));
        QSignalSpy commands(&h.viewer, &ViewerController::viewCommand);
        type(h, "rotate");
        QTRY_COMPARE_WITH_TIMEOUT(ids(h, 1), QStringList{"rotate"}, kWait);
        QCOMPARE(marked(h), QStringList{"rotate"});
        auto* row = QAccessible::queryAccessibleInterface(rows(h).first().button); QVERIFY(row);
        QCOMPARE(row->text(QAccessible::Description), QString("Not in grid view"));
        shot(h, "unavailable");
        press(h, Qt::Key_Return);
        QCoreApplication::processEvents();
        QVERIFY(modal(h));                                                    // neither this command nor the next match ran
        QCOMPARE(commands.size(), 0);
        QCOMPARE(marked(h), QStringList{"rotate"});
    }
    void nothingMatches() {
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        QVERIFY(openList(h));
        QSignalSpy commands(&h.viewer, &ViewerController::viewCommand);
        announcements.clear();
        const auto previous = QAccessible::installUpdateHandler(recordAnnouncements);
        const auto restore = qScopeGuard([&] { QAccessible::installUpdateHandler(previous); });
        type(h, "qzx");
        QTRY_COMPARE_WITH_TIMEOUT(rows(h).size(), 0, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(announcements.contains(QStringLiteral("No command matches “qzx”.")), kWait);
        for (const auto key : {Qt::Key_Down, Qt::Key_Up, Qt::Key_Return}) press(h, key);
        QCoreApplication::processEvents();
        QVERIFY(modal(h)); QCOMPARE(commands.size(), 0); QVERIFY(field(h)->hasActiveFocus());
        setQuery(h, "new tab");                                               // and back
        QCOMPARE(marked(h), QStringList{"tab-new"});
    }
    void theMouseDoesNotMoveTheHighlight() {
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        QVERIFY(openList(h));
        const QString key = h.viewer.sortKey(); const bool descending = h.viewer.sortDescending();
        type(h, "sort");
        QTRY_COMPARE_WITH_TIMEOUT(ids(h, 2), (QStringList{"sort", "sort-reverse"}), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(inside(rows(h).at(1).button, scroller(h)), kWait);
        const QPoint second = sceneCenter(rows(h).at(1).button);
        QTest::mouseMove(h.window, second);
        QTRY_VERIFY_WITH_TIMEOUT(rows(h).at(1).button->property("hovered").toBool(), kWait);
        QCOMPARE(marked(h), QStringList{"sort"});                             // Enter still runs the marked row
        QTest::mouseClick(h.window, Qt::LeftButton, {}, second);              // a click runs the row under the pointer
        QVERIFY(closed(h));
        QCOMPARE(h.viewer.sortDescending(), !descending);
        QCOMPARE(h.viewer.sortKey(), key);
    }
    // Tab goes to the marked row, where the arrows go on working; Up from the first row returns to the field.
    void tabContinuesFromTheHighlight() {
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        QVERIFY(openList(h));
        const bool descending = h.viewer.sortDescending();
        type(h, "sort"); press(h, Qt::Key_Down); press(h, Qt::Key_Tab);
        QTRY_VERIFY_WITH_TIMEOUT(rows(h).at(1).button->hasActiveFocus(), kWait);
        QCOMPARE(marked(h), QStringList{"sort-reverse"});
        press(h, Qt::Key_Up);
        QVERIFY(rows(h).at(0).button->hasActiveFocus()); QCOMPARE(marked(h), QStringList{"sort"});
        press(h, Qt::Key_Up);
        QVERIFY(field(h)->hasActiveFocus()); QCOMPARE(marked(h), QStringList{"sort"});
        press(h, Qt::Key_Tab); press(h, Qt::Key_Down);
        QVERIFY(rows(h).at(1).button->hasActiveFocus());
        press(h, Qt::Key_Return);
        QVERIFY(closed(h));
        QCOMPARE(h.viewer.sortDescending(), !descending);
    }
    // A held Enter that ran "Find a command" must not go on to run the first row of the list it reopened.
    void aHeldEnterRunsNothing() {
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        QVERIFY(openList(h));
        QSignalSpy commands(&h.viewer, &ViewerController::viewCommand);
        type(h, "new tab");
        const auto tabs = h.viewer.tabs().size();
        sendKey(h.window, Qt::Key_Return, true);
        QCoreApplication::processEvents();
        QVERIFY(modal(h)); QCOMPARE(h.viewer.tabs().size(), tabs); QCOMPARE(commands.size(), 0);
    }
    void aNewShortcutKeepsTheListAndTheHighlight() {
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        QVERIFY(openList(h));
        type(h, "tab"); press(h, Qt::Key_Down); press(h, Qt::Key_Down);
        const QStringList before = ids(h);
        QCOMPARE(marked(h), QStringList{"tab-next"});
        QVERIFY(h.viewer.setBinding("tab-next", "Ctrl+Alt+N"));
        QTRY_COMPARE_WITH_TIMEOUT(named(h.window, "shortcutRecorder-tab-next")->property("text").toString(), QString("Ctrl+Alt+N"), kWait);
        QCOMPARE(ids(h), before);
        QCOMPARE(marked(h), QStringList{"tab-next"});
    }
    void theScreenReaderHearsTheRowAndTheCount() {
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        h.viewer.trigger("view-grid");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridMode"), kWait);
        QVERIFY(openList(h));
        announcements.clear();
        const auto previous = QAccessible::installUpdateHandler(recordAnnouncements);
        const auto restore = qScopeGuard([&] { QAccessible::installUpdateHandler(previous); });
        type(h, "zoom in");
        const auto count = rows(h).size();
        QTRY_COMPARE_WITH_TIMEOUT(announcements, QStringList{QString("Zoom in, Not in grid view, 1 of %1").arg(count)}, kWait); // once, not per letter
        press(h, Qt::Key_Down);
        QTRY_COMPARE_WITH_TIMEOUT(announcements.size(), 2, kWait);
        QCOMPARE(announcements.last(), QString("Zoom in thumbnails, 2 of %1").arg(count));
        // The rows are the items of a list, the role whose selected state reaches a Windows screen reader.
        auto* row = QAccessible::queryAccessibleInterface(rows(h).at(1).button); QVERIFY(row);
        QCOMPARE(row->role(), QAccessible::ListItem); QVERIFY(row->state().selected);
        QVERIFY(row->parent()); QCOMPARE(row->parent()->role(), QAccessible::List);
        // Its default action runs the command, once.
        setQuery(h, "new tab");
        auto* newTab = QAccessible::queryAccessibleInterface(rows(h).first().button); QVERIFY(newTab && newTab->actionInterface());
        QVERIFY(newTab->actionInterface()->actionNames().contains(QAccessibleActionInterface::pressAction()));
        newTab->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
        QVERIFY(closed(h));
        QCOMPARE(h.viewer.tabs().size(), 2);
    }
    // The field stays in sight and the list scrolls with the highlight, in small and large windows and at every text size.
    void theHighlightStaysInView() {
        Harness h; QVERIFY(h.window); QVERIFY(activate(h));
        QStringList problems;
        for (const QSize size : {QSize(1180, 780), QSize(540, 360)}) for (const qreal scale : {1.0, 2.0}) {
            const QString where = QString("%1x%2 at %3%").arg(size.width()).arg(size.height()).arg(int(scale * 100));
            h.window->resize(size); h.viewer.setTextScale(scale);
            QVERIFY(openList(h));
            auto check = [&](const char* step) {
                if (!QTest::qWaitFor([&] { return markedRowInView(h); }, kWait)) problems << where + ": " + step + ": the marked row is out of view";
                if (!inside(field(h), h.window->contentItem())) problems << where + ": " + step + ": the field is out of view";
            };
            check("opened");
            for (int i = 0; i < 60; ++i) press(h, Qt::Key_Down);
            QCOMPARE(marked(h), ids(h).mid(60, 1));
            check("60 down");
            shot(h, QString("down60-%1-%2").arg(size.width()).arg(int(scale * 100)));
            type(h, "tab"); check("typed");
            QTRY_VERIFY_WITH_TIMEOUT(rows(h).size() < 20, kWait);
            shot(h, QString("tab-%1-%2").arg(size.width()).arg(int(scale * 100)));
            for (int i = 0; i < 20; ++i) press(h, Qt::Key_Down);              // stops at the last row
            QCOMPARE(marked(h), ids(h).mid(ids(h).size() - 1));
            check("last");
            for (int i = 0; i < 20; ++i) press(h, Qt::Key_Up);                // and at the first
            QCOMPARE(marked(h), ids(h, 1));
            check("first");
            press(h, Qt::Key_Escape); QVERIFY(closed(h));
        }
        h.viewer.setTextScale(1.0);
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }
    // The list is opened from the folder tree, with a drive under the cursor. The tree keeps its place, so the reason is there before Enter.
    void aDriveSaysWhyItStays_data() {
        QTest::addColumn<bool>("pinned");
        QTest::newRow("pinned") << true; QTest::newRow("over the photo") << false;
    }
    void aDriveSaysWhyItStays() {
        QFETCH(bool, pinned);
        Media media(2); Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        h.viewer.setTreeVisible(true); h.viewer.setTreePinned(pinned); h.folders.browseComputer();
        QVERIFY(openFolder(h, media));
        QTRY_VERIFY_WITH_TIMEOUT(h.folders.currentRow() > 0 && h.folders.pendingLoads() == 0, kWait);
        auto* tree = h.object("folderTree"); auto* list = named(h.window, "folderList"); QVERIFY(tree && list);
        const auto described = [&](int row) { // what the command list says of "Move … to the Trash" with the cursor on that row
            list->setProperty("currentIndex", row); QMetaObject::invokeMethod(tree, "focusList");
            if (!QTest::qWaitFor([&] { return list->hasActiveFocus() && h.window->property("focusRegion").toString() == "tree"; }, kWait)) return QString("the tree has no focus");
            if (!openList(h)) return QString("the list didn't open");
            type(h, "move selected");
            const auto first = [&] { return rows(h).isEmpty() ? QString() : rows(h).first().id; };
            if (!QTest::qWaitFor([&] { return first() == "delete-selection"; }, kWait)) return "first is " + first();
            auto* button = QAccessible::queryAccessibleInterface(rows(h).first().button);
            return button ? button->text(QAccessible::Description) : QString("no button");
        };
        QCOMPARE(h.folders.rowInfo(0).value("depth").toInt(), 0);
        const QString reason = described(0);
        QVERIFY2(reason.startsWith("Drives can't be moved to the "), qPrintable(reason));
        press(h, Qt::Key_Return); QCoreApplication::processEvents();
        QVERIFY(modal(h)); // nothing ran
        press(h, Qt::Key_Escape); QVERIFY(closed(h));
        QTRY_VERIFY_WITH_TIMEOUT(list->hasActiveFocus(), kWait);
        QCOMPARE(described(h.folders.currentRow()), QString()); // a folder can go
        press(h, Qt::Key_Escape); QVERIFY(closed(h));
    }
    // The marked row can be read to its end: the whole name, and the reason when it cannot run now.
    void aLongNameAndItsReasonAreNotCutOff() {
        Harness h; QVERIFY(h.window); QVERIFY(activate(h));
        h.viewer.trigger("view-grid");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridMode"), kWait);
        QStringList problems;
        for (const QSize size : {QSize(1180, 780), QSize(540, 360)}) for (const qreal scale : {1.0, 2.0}) {
            h.window->resize(size); h.viewer.setTextScale(scale);
            QVERIFY(openList(h));
            type(h, "pin this");
            QCOMPARE(ids(h, 1), QStringList{"reference-pin"});
            const auto problem = [&] {
                const Row row = rows(h).first();
                QStringList texts;
                QList<QQuickItem*> pending{row.item};
                while (!pending.isEmpty()) {
                    auto* item = pending.takeFirst();
                    if (!item->isVisible() || item->objectName().startsWith("shortcutRecorder-")) continue;
                    pending << item->childItems();
                    if (!item->property("truncated").isValid() || item->property("text").toString().isEmpty()) continue;
                    texts << item->property("text").toString();
                    if (item->property("truncated").toBool() || item->property("contentWidth").toReal() > item->width() + 0.5
                        || !row.button->contains(item->mapToItem(row.button, QPointF(0, 0))) || !row.button->contains(item->mapToItem(row.button, QPointF(1, item->height()))))
                        return "cut off: " + texts.last();
                }
                return texts == QStringList{"Pin this photo in a reference window", "Not in grid view"} ? QString() : "shows: " + texts.join(" | ");
            };
            if (!QTest::qWaitFor([&] { return problem().isEmpty(); }, kWait)) problems << QString("%1 px at %2%: ").arg(size.width()).arg(int(scale * 100)) + problem();
            if (!QTest::qWaitFor([&] { return markedRowInView(h); }, kWait)) problems << QString("%1 px at %2%: out of view").arg(size.width()).arg(int(scale * 100));
            shot(h, QString("long-%1-%2").arg(size.width()).arg(int(scale * 100)));
            // Tab goes on to its shortcut. Where that is under the name, it comes into view with the keyboard.
            press(h, Qt::Key_Tab); press(h, Qt::Key_Tab);
            auto* shortcut = named(h.window, "shortcutRecorder-reference-pin");
            if (!QTest::qWaitFor([&] { return shortcut && shortcut->hasActiveFocus() && inside(shortcut, scroller(h)); }, kWait)) problems << QString("%1 px at %2%: the shortcut is out of view").arg(size.width()).arg(int(scale * 100));
            QTest::keyClick(h.window, Qt::Key_Backtab, Qt::ShiftModifier); // and back
            if (!QTest::qWaitFor([&] { return rows(h).first().button->hasActiveFocus() && markedRowInView(h); }, kWait)) problems << QString("%1 px at %2%: out of view after Shift+Tab").arg(size.width()).arg(int(scale * 100));
            press(h, Qt::Key_Escape); QVERIFY(closed(h));
        }
        h.viewer.setTextScale(1.0);
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }
    // Not by the faint fill alone: a bar in the primary colour, at least 3:1 against the dialog, also in high contrast.
    void theMarkIsVisibleInEveryContrast() {
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        QVERIFY(openList(h)); type(h, "tab");
        auto* tokens = h.engine.singletonInstance<QObject*>("Glancelot", "Theme"); QVERIFY(tokens);
        for (const bool high : {false, true}) for (const char* mode : {"dark", "light"}) {
            h.theme.setMode(mode); h.viewer.setHighContrast(high);
            QTRY_COMPARE_WITH_TIMEOUT(tokens->property("highContrast").toBool(), high, kWait);
            const auto list = rows(h);
            for (const Row& row : list) {
                auto* bar = row.button->property("background").value<QQuickItem*>()->findChild<QQuickItem*>("selectionMarker");
                QVERIFY(bar); QCOMPARE(bar->isVisible(), row.id == "tab-new");
                if (!bar->isVisible()) continue;
                const double ratio = glancelot::theme::contrastRatio(bar->property("color").value<QColor>(), tokens->property("surface").value<QColor>());
                QVERIFY2(ratio >= 3.0, qPrintable(QString("%1, high contrast %2: %3:1").arg(mode).arg(high).arg(ratio)));
            }
            shot(h, QString("contrast-%1-%2").arg(mode).arg(high ? "high" : "normal"));
        }
    }
};

QTEST_MAIN(CommandListUiTests)
#include "command_list_ui_tests.moc"
