// GRID-HEADER-STATES through the shipped ui/Main.qml: what the grid says when a filter hides everything, that no control of its
// header moves with a selection or a filter, that the header fits its pane, that the filter's button leads into its field, and that
// every icon in ui/ exists.
#include "ui_test_support.hpp"
#include <QAccessible>
#include <QQmlComponent>
#include <QRegularExpression>

namespace {
constexpr int kWait = 20000;
constexpr int kItems = 40;
// 2 folders, 36 photos and 2 other files, in a folder of the test's own.
struct Folder {
    QTemporaryDir root;
    QString path = root.filePath("A folder with a name that is longer than its place in the header");
    bool make() const {
        QImage image(16, 12, QImage::Format_RGB32);
        image.fill(Qt::darkCyan);
        if (!root.isValid() || !QDir().mkpath(path + "/day one") || !QDir().mkpath(path + "/day two")) return false;
        for (int i = 0; i < kItems - 4; ++i) if (!image.save(QString("%1/photo %2.png").arg(path).arg(i, 2, 10, QChar('0')))) return false;
        for (const char* name : {"/notes.txt", "/list.txt"}) { QFile file(path + name); if (!file.open(QIODevice::WriteOnly) || file.write("x") != 1) return false; }
        return true;
    }
};
// Every control of the header, in the order from left to right.
const QStringList kControls{"gridParent", "gridInvertSelection", "gridClearSelection", "gridMoveToTrash", "gridKind-folder", "gridKind-image", "gridKind-file", "gridMarkFilterButton", "gridOpenFilterButton"};
QString textsIn(QQuickItem* root) {
    QStringList texts;
    QList<QQuickItem*> pending{root};
    while (!pending.isEmpty()) {
        QQuickItem* item = pending.takeFirst();
        if (!item->isVisible()) continue;
        if (const auto text = item->property("text"); text.isValid() && !text.toString().isEmpty()) texts << text.toString();
        pending << item->childItems();
    }
    return texts.join(" | ");
}
QString source(const QString& file) {
    QFile in(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/") + file);
    return in.open(QIODevice::ReadOnly) ? QString::fromUtf8(in.readAll()) : QString();
}
QStringList definedIcons() {
    QStringList names;
    // No raw strings in this file: with quotation marks in one, moc finds no class here.
    static const QRegularExpression entry("^\\s*\"([a-z0-9-]+)\":\\s*\"", QRegularExpression::MultilineOption);
    for (auto it = entry.globalMatch(source("UiIcon.qml")); it.hasNext();) names << it.next().captured(1);
    return names;
}
QRectF inScene(QQuickItem* item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); }
}

class GridHeaderUiTests final : public QObject {
    Q_OBJECT
    QTemporaryDir config;
    Folder folder;
    std::unique_ptr<Harness> h; // one window for all rows
    QQuickItem* part(const char* name) const { return named(h->window, name); }
    void laidOut() const { QCoreApplication::processEvents(); h->window->grabWindow(); }
    bool sized(int width, int height) const {
        h->window->resize(width, height);
        if (!QTest::qWaitFor([&] { return h->window->width() == width && h->window->height() == height; }, kWait)) return false;
        laidOut();
        return true;
    }
    bool showing(bool both) const {
        h->viewer.trigger(both ? "view-combined" : "view-grid");
        if (!QTest::qWaitFor([&] { return flag(*h, both ? "combinedMode" : "gridMode") && part("photoGrid")->isVisible(); }, kWait)) return false;
        QCoreApplication::processEvents(); // the command gives the keys to the pane a moment later, also when it shows already
        return true;
    }
    bool listed(int count) const { return QTest::qWaitFor([&] { return !h->fileGrid.loading() && h->fileGrid.count() == count; }, kWait); }
    void pick(int count) const {
        h->fileGrid.clearSelection();
        for (int row = 0; row < count; ++row) h->fileGrid.select(row, row ? DirectoryEntryModel::Toggle : DirectoryEntryModel::Replace);
    }
    bool focused(const char* name) const { auto* item = part(name); return item && item->hasActiveFocus(); }
    void plain() const { // as after opening the folder
        h->fileGrid.clearFilter();
        h->viewer.culling()->setProperty("filter", QString()); // the filter by marks isn't the model's
        part("photoGrid")->setProperty("filterExpanded", false);
        QMetaObject::invokeMethod(part("photoGrid"), "focusGrid");
        h->fileGrid.clearSelection();
    }
private slots:
    void initTestCase() {
        qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        QVERIFY(folder.make());
        h = std::make_unique<Harness>();
        QVERIFY(h->window);
        h->window->resize(1180, 780);
        QVERIFY(activate(*h));
        h->viewer.navigateDirectory(folder.path);
        QVERIFY(showing(false));
        QVERIFY(listed(kItems));
        QTRY_VERIFY_WITH_TIMEOUT(!h->viewer.navigating() && h->fileGrid.cursorRow() >= 0, kWait); // the grid has placed its cursor
    }
    void init() {
        plain();
        h->viewer.setTreeVisible(false); h->viewer.setTreePinned(false);
        QVERIFY(listed(kItems));
    }
    void cleanupTestCase() { h.reset(); qunsetenv("GLANCELOT_CONFIG_DIR"); }

    void aFilterThatHidesEverythingSaysSo_data() {
        QTest::addColumn<QString>("typed"); QTest::addColumn<QString>("kind"); QTest::addColumn<bool>("both"); QTest::addColumn<QString>("says");
        QTest::newRow("a name") << "zzz" << "" << false << "zzz";
        QTest::newRow("a name with a marker") << "%1zzz" << "" << false << "%1zzz";
        QTest::newRow("a name among the photos") << "notes" << "image" << false << "notes";
        QTest::newRow("a name, in the Both view") << "zzz" << "" << true << "zzz";
    }
    void aFilterThatHidesEverythingSaysSo() {
        QFETCH(QString, typed); QFETCH(QString, kind); QFETCH(bool, both); QFETCH(QString, says);
        QVERIFY(sized(1180, 780)); QVERIFY(showing(both));
        if (both) { // the photo that the folder opened stays in the preview until somebody moves the cursor; here to a folder, which opens none
            QMetaObject::invokeMethod(part("photoGrid"), "focusGrid"); QTRY_VERIFY_WITH_TIMEOUT(focused("photoGridView"), kWait);
            QTest::keyClick(h->window, Qt::Key_Home); QTRY_COMPARE_WITH_TIMEOUT(h->fileGrid.cursorRow(), 0, kWait);
            QCOMPARE(h->window->property("previewSource").toString(), QString("cursor"));
        }
        h->fileGrid.setKindFilter(kind);
        QMetaObject::invokeMethod(part("photoGrid"), "openFilter");
        QTRY_VERIFY_WITH_TIMEOUT(focused("gridFilterInput"), kWait);
        for (const QChar c : typed) QTest::keyClick(h->window, c.toLatin1());
        QTRY_COMPARE_WITH_TIMEOUT(h->fileGrid.filterPattern(), typed, kWait);
        QVERIFY(focused("gridFilterInput")); // the keys stay there when nothing matches any more, which is so from the first "z" on
        QVERIFY(listed(0));
        auto* state = part("gridState"); QVERIFY(state);
        QTRY_VERIFY_WITH_TIMEOUT(state->isVisible(), kWait);
        laidOut();
        const QString text = textsIn(state);
        QVERIFY2(text.contains(says), qPrintable(text));
        QVERIFY2(!textsIn(h->window->contentItem()).contains("This folder is empty"), qPrintable(textsIn(h->window->contentItem())));
        if (both) QVERIFY2(textsIn(part("previewState")).contains("filter"), qPrintable(textsIn(part("previewState"))));
        int buttons = 0;
        for (auto* button : state->findChildren<QQuickItem*>()) if (button->inherits("QQuickAbstractButton") && button->isVisible() && button->property("text").toString() == "Clear filter") ++buttons;
        QCOMPARE(buttons, 1);
        auto* clear = part("gridStateClearFilter"); QVERIFY(clear); QVERIFY(clear->isVisible());
        QTest::mouseClick(h->window, Qt::LeftButton, {}, sceneCenter(clear));
        QVERIFY(listed(kItems));
        QVERIFY(!h->fileGrid.hasFilter() && !state->isVisible());
        QCOMPARE(part("gridFilterInput")->property("text").toString(), QString()); // or opening the filter again would show it
        QVERIFY(!part("gridFilterBar")->isVisible());
    }

    void theFilterButtonLeadsIntoTheField_data() {
        QTest::addColumn<bool>("both"); QTest::addColumn<int>("width"); QTest::addColumn<QString>("marks"); QTest::addColumn<QString>("kind"); QTest::addColumn<bool>("kept");
        QTest::newRow("no filter") << false << 1180 << "" << "" << false;
        QTest::newRow("a filter by marks") << false << 1180 << "picked" << "" << true;
        QTest::newRow("a type, where the chips have no room") << true << 800 << "" << "image" << true;
    }
    // A filter that isn't a name keeps the line open. The button then has nothing to close, and a click must not go to the tiles.
    void theFilterButtonLeadsIntoTheField() {
        QFETCH(bool, both); QFETCH(int, width); QFETCH(QString, marks); QFETCH(QString, kind); QFETCH(bool, kept);
        QVERIFY(showing(both)); QVERIFY(sized(width, 800));
        h->viewer.culling()->setProperty("filter", marks); h->fileGrid.setKindFilter(kind);
        QCOMPARE(h->viewer.culling()->property("filter").toString(), marks);
        if (!kind.isEmpty()) QTRY_VERIFY_WITH_TIMEOUT(!part("gridKindChips")->isVisible(), kWait);
        auto* bar = part("gridFilterBar"); auto* button = part("gridOpenFilterButton"); QVERIFY(bar && button);
        QTRY_COMPARE_WITH_TIMEOUT(bar->isVisible(), kept, kWait);
        QVERIFY(!focused("gridFilterInput"));
        const auto click = [&] { laidOut(); QTest::mouseClick(h->window, Qt::LeftButton, {}, sceneCenter(button)); };
        click();
        QTRY_VERIFY_WITH_TIMEOUT(bar->isVisible() && focused("gridFilterInput"), kWait);
        click();
        if (kept) { QTRY_VERIFY_WITH_TIMEOUT(bar->isVisible() && focused("gridFilterInput"), kWait); return; }
        QTRY_VERIFY_WITH_TIMEOUT(!bar->isVisible() && focused("photoGridView"), kWait);
    }
    // Beside the photo, in the smallest window, the grid is 280 px wide. A filter by marks then gives its words up for the field, not before.
    void theFilterKeepsItsField_data() {
        QTest::addColumn<int>("percent"); QTest::addColumn<QString>("marks"); QTest::addColumn<QString>("words");
        for (const int percent : {100, 150, 200}) for (const auto& [marks, words] : {std::pair{"rejected", "Rejected"}, std::pair{"stars-3", "3 stars or more"}})
            QTest::addRow("%s, %d %%", marks, percent) << percent << QString(marks) << QString(words);
    }
    void theFilterKeepsItsField() {
        QFETCH(int, percent); QFETCH(QString, marks); QFETCH(QString, words);
        const auto back = qScopeGuard([&] { h->viewer.setTextScale(1); });
        QVERIFY(showing(true)); h->viewer.setTextScale(percent / 100.0); QVERIFY(sized(540, 360));
        h->viewer.culling()->setProperty("filter", marks); QCOMPARE(h->viewer.culling()->property("filter").toString(), marks);
        QMetaObject::invokeMethod(part("photoGrid"), "openFilter");
        QTRY_VERIFY_WITH_TIMEOUT(focused("gridFilterInput"), kWait);
        QTest::keyClick(h->window, Qt::Key_P); // the cross comes with it
        QTRY_VERIFY_WITH_TIMEOUT(part("gridFilterClearButton")->isVisible(), kWait);
        laidOut();
        const QRectF bar = inScene(part("gridFilterBar")); QVERIFY(bar.width() > 0 && bar.width() < 300);
        auto* name = part("gridMarkFilterName");
        for (auto* one : {part("gridFilterInput"), name, part("gridFilterPersistenceButton"), part("gridFilterClearButton")}) {
            const QRectF box = inScene(one);
            QVERIFY2(one->isVisible() && bar.contains(box), qPrintable(QString("%1 is at %2 to %3, in a line from %4 to %5").arg(one->objectName()).arg(box.left()).arg(box.right()).arg(bar.left()).arg(bar.right())));
        }
        const qreal least = 4 * 12 * percent / 100.0; // four times the height of its letters
        QVERIFY2(part("gridFilterInput")->width() >= least - 1, qPrintable(QString("the field has %1 px").arg(part("gridFilterInput")->width())));
        if (percent == 100 && marks == "rejected") QVERIFY(!name->property("iconOnly").toBool()); // here the words have room
        auto* spoken = QAccessible::queryAccessibleInterface(name); QVERIFY(spoken);
        QCOMPARE(spoken->text(QAccessible::Name), "Marks: " + words);
        if (name->property("iconOnly").toBool()) QCOMPARE(name->property("tip").toString(), "Marks: " + words); else QCOMPARE(name->property("text").toString(), words);
    }
    void theFilterFieldHasAName() {
        auto* field = QAccessible::queryAccessibleInterface(part("gridFilterInput")); QVERIFY(field);
        QCOMPARE(field->text(QAccessible::Name), QString("Filter by name"));
        QCOMPARE(field->role(), QAccessible::EditableText);
    }
    // A pinned filter comes along into the next folder. In one that is empty, it hides nothing.
    void anEmptyFolderIsNotSaidToBeFiltered() {
        QVERIFY(sized(1180, 780)); QVERIFY(showing(true));
        const QString empty = folder.path + "/day one";
        const auto back = qScopeGuard([&] { // the next test begins in the full folder, with the cursor in its place
            h->fileGrid.setFilter("", false); h->viewer.navigateDirectory(folder.path);
            if (!listed(kItems) || !QTest::qWaitFor([&] { return !h->viewer.navigating() && h->fileGrid.cursorRow() >= 0; }, kWait)) qWarning("the full folder didn't come back");
        });
        h->fileGrid.setFilter("zzz", true); QVERIFY(listed(0));
        h->viewer.navigateDirectory(empty);
        QTRY_VERIFY_WITH_TIMEOUT(QDir(h->fileGrid.directory()) == QDir(empty) && !h->fileGrid.loading() && !h->viewer.navigating(), kWait);
        QCOMPARE(h->fileGrid.filterPattern(), QString("zzz"));
        QTRY_VERIFY_WITH_TIMEOUT(part("previewState")->isVisible() && part("gridStateClearFilter")->isVisible(), kWait);
        laidOut();
        const QString says = textsIn(part("previewState"));
        QVERIFY2(!says.contains("hides"), qPrintable(says));
        QVERIFY2(says.contains("Nothing here matches the filter."), qPrintable(says));
    }

    void noControlMoves_data() {
        QTest::addColumn<bool>("both"); QTest::addColumn<int>("width");
        QTest::newRow("grid, 1180") << false << 1180;
        QTest::newRow("grid, 760") << false << 760;
        QTest::newRow("Both, 1280") << true << 1280;
        QTest::newRow("Both, 1000") << true << 1000;
    }
    void noControlMoves() {
        QFETCH(bool, both); QFETCH(int, width);
        QVERIFY(showing(both)); QVERIFY(sized(width, 800));
        QMap<QString, qreal> place;
        QStringList moved, seen;
        const auto look = [&](const QString& when) {
            laidOut();
            for (const auto& name : kControls) {
                auto* control = named(h->window, name);
                if (!control || !control->isVisible()) continue;
                const qreal x = inScene(control).x();
                if (!place.contains(name)) { place[name] = x; seen << name; }
                else if (qAbs(place[name] - x) > 0.01) moved << QString("%1, %2: %3 to %4").arg(name, when).arg(place[name]).arg(x);
            }
        };
        for (const int count : {0, 1, 2, 12}) {
            const QString with = QString("%1 selected").arg(count);
            pick(count); QCOMPARE(h->fileGrid.selectedCount(), count);
            look(with);
            for (const char* kind : {"folder", "image", "file"}) {
                h->fileGrid.setKindFilter(kind); QCOMPARE(h->fileGrid.kindFilter(), QString(kind));
                look(with + ", only " + kind);
            }
            h->fileGrid.setKindFilter(""); QVERIFY(listed(kItems));
            QMetaObject::invokeMethod(part("photoGrid"), "openFilter");
            QTRY_VERIFY_WITH_TIMEOUT(part("gridFilterBar")->isVisible(), kWait);
            look(with + ", the filter open");
            h->fileGrid.setFilter("zzz", false); QVERIFY(listed(0));
            look(with + ", no match");
            plain(); QVERIFY(listed(kItems));
        }
        QVERIFY2(seen.contains("gridMarkFilterButton") || width != 1180, "in this width there is room for it"); // where there is none, the filter's line has it
        for (const auto& name : kControls) QVERIFY2(seen.contains(name) || name == "gridMarkFilterButton", qPrintable(name + " never showed"));
        QVERIFY2(moved.isEmpty(), qPrintable(moved.join("; ")));
    }

    void theHeaderFitsItsPane_data() {
        QTest::addColumn<int>("width"); QTest::addColumn<bool>("panel"); QTest::addColumn<int>("name");
        QTest::newRow("1280") << 1280 << false << 120;
        QTest::newRow("1000") << 1000 << false << 120;
        // The folder panel takes its part: there the controls come first.
        QTest::newRow("1280 with the folder panel") << 1280 << true << 1;
        QTest::newRow("1000 with the folder panel") << 1000 << true << 1;
    }
    void theHeaderFitsItsPane() {
        QFETCH(int, width); QFETCH(bool, panel); QFETCH(int, name);
        QVERIFY(showing(true)); QVERIFY(sized(width, 800));
        h->viewer.setTreePinned(panel); h->viewer.setTreeVisible(panel);
        QTRY_COMPARE_WITH_TIMEOUT(part("folderTree")->isVisible(), panel, kWait);
        for (const int count : {0, 2, kItems}) {
            pick(count); QCOMPARE(h->fileGrid.selectedCount(), count);
            laidOut();
            const QRectF pane = inScene(part("photoGrid"));
            qreal end = pane.left();
            for (const auto& id : kControls) {
                auto* control = named(h->window, id); QVERIFY2(control, qPrintable(id));
                if (!control->isVisible()) {
                    QVERIFY2(count < 2 || id.startsWith("gridKind") || id == "gridMarkFilterButton", qPrintable(id + " is hidden"));
                    continue;
                }
                const QRectF box = inScene(control);
                QVERIFY2(box.left() >= end - 0.01 && box.right() <= pane.right() + 0.01,
                         qPrintable(QString("%1 with %2 selected is at %3 to %4, after %5, in a pane that ends at %6").arg(id).arg(count).arg(box.left()).arg(box.right()).arg(end).arg(pane.right())));
                end = box.right();
            }
            auto* title = part("gridFolderName"); QVERIFY(title);
            QVERIFY2(title->width() >= name, qPrintable(QString("the name has %1 px with %2 selected").arg(title->width()).arg(count)));
        }
    }

    void theFilterStartsWhereTheHeaderDoes_data() {
        QTest::addColumn<bool>("rtl");
        QTest::newRow("left to right") << false;
        QTest::newRow("right to left") << true;
    }
    void theFilterStartsWhereTheHeaderDoes() {
        QFETCH(bool, rtl);
        const auto back = qScopeGuard([] { QGuiApplication::setLayoutDirection(Qt::LeftToRight); });
        QVERIFY(showing(false)); QVERIFY(sized(1180, 780));
        QGuiApplication::setLayoutDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
        QTRY_COMPARE_WITH_TIMEOUT(flag(*h, "rtl"), rtl, kWait);
        QMetaObject::invokeMethod(part("photoGrid"), "openFilter");
        QTRY_VERIFY_WITH_TIMEOUT(part("gridFilterBar")->isVisible(), kWait);
        laidOut();
        const QRectF field = inScene(part("gridFilterBar")), up = inScene(part("gridParent"));
        QCOMPARE(rtl ? field.right() : field.left(), rtl ? up.right() : up.left());
    }

    void invertHasAnIcon() {
        QVERIFY(showing(false)); QVERIFY(sized(1180, 780));
        pick(2); laidOut();
        auto* invert = part("gridInvertSelection"); QVERIFY(invert && invert->isVisible());
        QList<QQuickItem*> pending{invert};
        QQuickItem* icon = nullptr;
        while (!pending.isEmpty() && !icon) {
            QQuickItem* item = pending.takeFirst();
            if (QByteArray(item->metaObject()->className()).startsWith("UiIcon")) icon = item;
            pending << item->childItems();
        }
        QVERIFY(icon && icon->isVisible()); QVERIFY(!icon->property("name").toString().isEmpty());
        QVERIFY(definedIcons().contains(icon->property("name").toString()));
    }
    // Every icon name that is written in ui/, also in a condition or a table.
    void everyIconIsDefined() {
        const QStringList defined = definedIcons(); QVERIFY(defined.size() > 30);
        static const QRegularExpression place("(?:\\b(?:iconName|icon)\\s*:|\\bUiIcon\\s*\\{[^{}]*?\\bname\\s*:)([^\\n;]*)");
        static const QRegularExpression name("(?<![=!]=)(?<![=!]= )\"([a-z][a-z0-9-]*)\"(?!:)"); // not one that is compared with, nor a table's key
        QStringList unknown; int found = 0;
        for (const QString& file : QDir(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui")).entryList({"*.qml"}, QDir::Files)) {
            if (file == "UiIcon.qml") continue;
            const QString text = source(file); QVERIFY2(!text.isEmpty(), qPrintable(file));
            for (auto at = place.globalMatch(text); at.hasNext();) for (auto it = name.globalMatch(at.next().captured(1)); it.hasNext(); ++found)
                if (const QString id = it.next().captured(1); !defined.contains(id)) unknown << file + ": " + id;
        }
        QVERIFY2(found > 100, qPrintable(QString::number(found)));
        QVERIFY2(unknown.isEmpty(), qPrintable(unknown.join("; ")));
    }
    void anUndefinedIconIsReported() {
        QQmlComponent component(&h->engine, QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/UiIcon.qml")));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("no icon named no-such-icon"));
        std::unique_ptr<QObject> icon(component.createWithInitialProperties({{"name", "no-such-icon"}}));
        QVERIFY2(icon, qPrintable(component.errorString())); // the message that is ignored must come
    }
};
QTEST_MAIN(GridHeaderUiTests)
#include "grid_header_ui_tests.moc"
