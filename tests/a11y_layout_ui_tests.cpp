// E6-PART2: the shipped Main.qml with text at 200 % in the smallest window, with and without large targets: nothing that can be pressed
// is cut off or covered. And the keyboard: the filmstrip and the view switch are one Tab stop each, and the focus is seen after each Tab.
// One window for the whole program. The trash is a fake, and every file and setting belongs to the test.
// GLANCELOT_A11Y_EVIDENCE=<folder> also saves pictures.
#include "ui_test_support.hpp"
#include <QQmlComponent>
#include <algorithm>
#include <memory>

namespace {
constexpr int kWait = 10000;
const QSize kSmall(540, 360), kLarge(1280, 800);

struct FakeTrash final : glancelot::TrashBackend { // moves nothing
    glancelot::DeleteResult moveToTrash(const glancelot::MutationTarget& target) override { return {target.path, glancelot::DeleteOutcome::InUse, {}}; }
};
QRectF place(const QQuickItem* item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); }
QList<QQuickItem*> within(QQuickItem* root) {
    QList<QQuickItem*> all, pending{root};
    while (!pending.isEmpty()) { auto* item = pending.takeFirst(); if (!item) continue; all << item; pending << item->childItems(); }
    return all;
}
QString text(const QRectF& r) { return QString("(%1, %2, %3 x %4)").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height()); }
bool isControl(QQuickItem* item) {
    for (const char* type : {"QQuickAbstractButton", "QQuickTextField", "QQuickComboBox", "QQuickSlider"}) if (item->inherits(type)) return true;
    return false;
}
// A photo's own tile: its name may be shortened, and its badges have rating_badge_ui.
bool isTile(QQuickItem* item) { return item->objectName() == "photoGridCell" || item->inherits("QQuickItemDelegate"); }
QString nameOf(QQuickItem* item) {
    const QString words = item->property("text").toString();
    return (item->objectName().isEmpty() ? QString(item->metaObject()->className()).section("_QML", 0, 0) : item->objectName()) + (words.isEmpty() ? QString() : " \"" + words + '"');
}
struct Seen { QQuickItem* item; QQuickItem* scroller; QRectF box, shown; bool up = false, aside = false; }; // `shown`: what the clips above it leave; `up`, `aside`: it scrolls that way
Seen seenOf(QQuickItem* item, const QRectF& window) {
    Seen seen{item, nullptr, place(item), place(item).intersected(window)};
    for (auto* above = item->parentItem(); above; above = above->parentItem()) {
        if (above->clip()) seen.shown = seen.shown.intersected(place(above));
        if (!above->inherits("QQuickFlickable")) continue;
        if (!seen.scroller) seen.scroller = above;
        seen.up |= above->property("contentHeight").toReal() > above->height() + 1;
        seen.aside |= above->property("contentWidth").toReal() > above->width() + 1;
    }
    return seen;
}
// What is wrong with the controls below `root`, in words.
QStringList problems(QQuickItem* root, const QRectF& window) {
    QStringList wrong;
    QList<Seen> controls;
    for (auto* item : within(root)) {
        if (!item->isVisible() || !isControl(item) || isTile(item) || item->width() <= 0 || item->height() <= 0) continue;
        const Seen seen = seenOf(item, window);
        if (seen.shown.isEmpty() && (seen.up || seen.aside)) continue; // scrolled away
        const QString who = nameOf(item) + ' ' + text(seen.box);
        if (!seen.aside && (seen.shown.left() > seen.box.left() + 1 || seen.shown.right() < seen.box.right() - 1)) wrong << who + " is cut at a side, " + text(seen.shown);
        if (!seen.up && (seen.shown.top() > seen.box.top() + 1 || seen.shown.bottom() < seen.box.bottom() - 1)) wrong << who + " is cut above or below, " + text(seen.shown);
        for (auto* part : within(item)) {
            if (!part->isVisible() || !part->inherits("QQuickText") || part->property("text").toString().isEmpty()) continue;
            const QRectF words = place(part);
            if (part->property("truncated").toBool()) wrong << who + " shortens \"" + part->property("text").toString() + '"';
            if (part->property("contentHeight").toReal() > item->height() + 0.5) wrong << QString("%1 is lower than its text, %2").arg(who).arg(part->property("contentHeight").toReal());
            if (words.left() < seen.box.left() - 1 || words.right() > seen.box.right() + 1) wrong << who + " is narrower than its text " + text(words);
        }
        controls << seen;
    }
    for (qsizetype i = 0; i < controls.size(); ++i) for (qsizetype j = i + 1; j < controls.size(); ++j) {
        const Seen &a = controls[i], &b = controls[j];
        if (a.item->isAncestorOf(b.item) || b.item->isAncestorOf(a.item)) continue;
        const QRectF shared = a.scroller && a.scroller == b.scroller ? a.box.intersected(b.box) : a.shown.intersected(b.shown);
        if (shared.width() > 1 && shared.height() > 1) wrong << nameOf(a.item) + ' ' + text(a.box) + " lies over " + nameOf(b.item) + ' ' + text(b.box);
    }
    if (controls.isEmpty()) wrong << "no controls are shown";
    return wrong;
}
} // namespace

class A11yLayoutUiTests : public QObject {
    Q_OBJECT
    QTemporaryDir config;
    std::unique_ptr<Media> media;
    std::unique_ptr<Harness> h;

    QQuickItem* item(const QString& name) const { return named(h->window, name); }
    QRectF window() const { return {0, 0, qreal(h->window->width()), qreal(h->window->height())}; }
    QObject* settings() const { return h->object("settingsDialog"); }
    QObject* question() const { return h->object("deleteConfirmation"); }
    bool invoke(const char* command) { return QMetaObject::invokeMethod(h->window, "invoke", Q_ARG(QVariant, QString(command))); }
    static QQuickItem* frameOf(QObject* dialog) { auto* content = dialog->property("contentItem").value<QQuickItem*>(); return content ? content->parentItem() : nullptr; }
    void shape(QSize size, double scale, bool large) {
        h->viewer.setTextScale(scale); QVERIFY(h->viewer.setProperty("largeTargets", large)); h->window->resize(size);
        QTRY_VERIFY_WITH_TIMEOUT(h->window->size() == size && qFuzzyCompare(h->viewer.textScale(), scale), kWait);
        settle();
    }
    void settle() { for (int i = 0; i < 3; ++i) { QCoreApplication::processEvents(); (void)h->window->grabWindow(); } }
    void capture(const QString& name) {
        const QString folder = qEnvironmentVariable("GLANCELOT_A11Y_EVIDENCE");
        if (!folder.isEmpty()) QVERIFY(QDir().mkpath(folder) && h->window->grabWindow().save(QDir(folder).filePath(name + ".png")));
    }
    void openPhotos() {
        if (media) return;
        media = std::make_unique<Media>(36, QSize(320, 240));
        h->viewer.open(media->path(0));
        QTRY_VERIFY_WITH_TIMEOUT(h->viewer.imageReady() && h->viewer.fileCount() == 36, 20000);
    }
    void closeAll() {
        for (QObject* dialog : {settings(), question()}) {
            QMetaObject::invokeMethod(dialog, "close");
            QTRY_VERIFY_WITH_TIMEOUT(!dialog->property("visible").toBool(), kWait);
        }
    }
    void showBars() { QMetaObject::invokeMethod(h->window, "wakeHud"); QTRY_VERIFY_WITH_TIMEOUT(item("topBar")->isVisible() && item("infoButton")->isVisible(), kWait); }
    void askToDelete(int photos) {
        QStringList paths; for (int i = 0; i < photos; ++i) paths << media->path(i);
        QMetaObject::invokeMethod(h->object("deleteFlow"), "request", Q_ARG(QVariant, paths), Q_ARG(QVariant, QStringLiteral("command")), Q_ARG(QVariant, QString()));
        QTRY_VERIFY_WITH_TIMEOUT(question()->property("opened").toBool() && item("deleteConfirm") && item("deleteConfirm")->isVisible() && item("deleteConfirm")->isEnabled(), kWait);
    }
    QQuickItem* focused() const { return h->window->activeFocusItem(); }
    QString focusText() const { auto* at = focused(); return at ? nameOf(at) + ' ' + text(place(at)) : QString("nothing"); }

private slots:
    void initTestCase() {
        QVERIFY(config.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        h = std::make_unique<Harness>(std::make_unique<FakeTrash>());
        QVERIFY(h->window);
        h->window->show(); h->window->resize(kLarge);
        QVERIFY(h->viewer.setProperty("reducedMotion", true));
        h->viewer.setTreePinned(false); h->viewer.setTreeVisible(false);
        QVERIFY(activate(*h));
    }
    void cleanup() {
        if (!h || !h->window) return;
        closeAll();
        h->viewer.setTextScale(1); h->viewer.setProperty("largeTargets", false); h->viewer.setFilmstripVisible(false);
        h->layout.setContentMode("preview");
        h->window->resize(kLarge);
    }

    // First, because no photo is open yet.
    void theEmptyScreenKeepsItsHint_data() {
        QTest::addColumn<double>("scale");
        for (const int percent : {100, 125, 150, 200}) QTest::addRow("%d %%", percent) << percent / 100.0;
    }
    void theEmptyScreenKeepsItsHint() {
        QFETCH(double, scale);
        QVERIFY2(!media, "a photo is open");
        shape(kSmall, scale, false);
        auto* state = item("emptyState"); auto* hint = item("emptyStateHint"); auto* action = item("emptyStateAction"); QVERIFY(state && hint && action);
        QTRY_VERIFY_WITH_TIMEOUT(hint->isVisible() && action->isVisible(), kWait);
        const qreal from = place(item("topBar")).bottom(), to = h->window->property("workspace").toMap().value("statusbar").toMap().value("y").toReal();
        QVERIFY(from > 0 && to > from);
        for (auto* part : within(state)) if (part != state && part->isVisible() && part->height() > 0) {
            const QRectF box = place(part);
            QVERIFY2(box.top() >= from - 0.5 && box.bottom() <= to + 0.5, qPrintable(QString("%1 %2 isn't between %3 and %4").arg(nameOf(part), text(box)).arg(from).arg(to)));
        }
        QCOMPARE(state->scale(), 1.0); // large text stays large
        QCOMPARE(item("emptyStatePicture")->isVisible(), scale == 1.0);
        capture(QString("empty-%1").arg(int(scale * 100)));
    }

    void textGoesTo200InTheSettings() {
        openPhotos();
        QVERIFY(QMetaObject::invokeMethod(settings(), "openSection", Q_ARG(QVariant, QStringLiteral("appearance")), Q_ARG(QVariant, false)));
        QTRY_VERIFY_WITH_TIMEOUT(settings()->property("opened").toBool(), kWait);
        auto* choice = item("textSize-200"); QVERIFY(choice);
        QVERIFY(item("textSize-100")->property("selected").toBool() && !choice->property("selected").toBool());
        const qreal before = item("openButton")->height();
        settle(); QTest::mouseClick(h->window, Qt::LeftButton, {}, sceneCenter(choice));
        QTRY_COMPARE_WITH_TIMEOUT(h->viewer.textScale(), 2.0, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(choice->property("selected").toBool() && item("openButton")->height() > before, kWait);
        // One Tab stop. Left and Right move and choose nothing, the other keys choose.
        choice->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(h->window, Qt::Key_Left); QTest::keyClick(h->window, Qt::Key_Left);
        QCOMPARE(focused(), item("textSize-125")); QCOMPARE(h->viewer.textScale(), 2.0);
        QTest::keyClick(h->window, Qt::Key_Space); QTRY_COMPARE_WITH_TIMEOUT(h->viewer.textScale(), 1.25, kWait);
        int stops = 0; for (const char* name : {"textSize-100", "textSize-125", "textSize-150", "textSize-200"}) stops += item(name)->activeFocusOnTab();
        QCOMPARE(stops, 1);
    }

    void nothingIsCutOrCovered_data() {
        QTest::addColumn<QString>("view"); QTest::addColumn<bool>("large");
        for (const bool large : {false, true}) for (const char* view : {"photo", "photo with the filmstrip", "grid", "grid with a selection", "both", "settings: appearance", "settings: viewing", "settings: browsing", "settings: controls",
                                                                       "settings: capabilities", "settings: about", "question about one photo", "question about three photos"})
            QTest::addRow("%s%s", view, large ? ", large targets" : "") << QString(view) << large;
    }
    void nothingIsCutOrCovered() {
        QFETCH(QString, view); QFETCH(bool, large);
        openPhotos();
        h->viewer.setFilmstripVisible(view.contains("filmstrip"));
        QVERIFY(invoke(view.startsWith("grid") ? "view-grid" : view == "both" ? "view-combined" : "view-preview"));
        shape(kSmall, 2, large);
        QQuickItem* root = h->window->contentItem();
        if (view.startsWith("settings")) {
            QVERIFY(QMetaObject::invokeMethod(settings(), "openSection", Q_ARG(QVariant, view.section(": ", 1)), Q_ARG(QVariant, false)));
            QTRY_VERIFY_WITH_TIMEOUT(settings()->property("opened").toBool(), kWait);
            root = frameOf(settings());
        } else if (view.startsWith("question")) {
            askToDelete(view.contains("one") ? 1 : 3);
            root = frameOf(question());
        } else if (view.startsWith("grid") || view == "both") {
            QTRY_VERIFY_WITH_TIMEOUT(!h->fileGrid.loading() && h->fileGrid.count() == 36 && h->fileGrid.cursorRow() >= 0, kWait);
            if (view.contains("selection")) { h->fileGrid.selectAll(); QTRY_VERIFY_WITH_TIMEOUT(item("gridSelectionCount")->isVisible(), kWait); }
        } else showBars();
        settle();
        const QStringList wrong = problems(root, window()); // once: with a wait in each of the 26 rows, a bad layout would take the program past its time
        capture(QString(view).replace(": ", "-").replace(' ', '-') + (large ? "-large" : ""));
        QVERIFY2(wrong.isEmpty(), qPrintable('\n' + wrong.join('\n')));
    }

    // With panels open there is little room between them. The bar keeps its most needed button whole, and a notice is never a column of words.
    void openPanelsLeaveRoomForTheRest_data() {
        QTest::addColumn<bool>("folders"); QTest::addColumn<bool>("strip"); QTest::addColumn<bool>("details");
        QTest::newRow("details") << false << false << true;
        QTest::newRow("folders and filmstrip") << true << true << false;
        QTest::newRow("folders and details") << true << false << true;
    }
    void openPanelsLeaveRoomForTheRest() {
        QFETCH(bool, folders); QFETCH(bool, strip); QFETCH(bool, details);
        openPhotos(); QVERIFY(invoke("view-preview"));
        auto* flow = h->object("deleteFlow"); QVERIFY(flow);
        const auto back = qScopeGuard([&] { flow->setProperty("noticeText", ""); h->viewer.setTreeVisible(false); h->viewer.setMetadataVisible(false); });
        h->viewer.setTreeVisible(folders); h->viewer.setFilmstripVisible(strip); h->viewer.setMetadataVisible(details);
        shape(kSmall, 2, false); showBars(); settle();
        QTRY_VERIFY_WITH_TIMEOUT(item("folderTree")->isVisible() == folders && item("filmstrip")->isVisible() == strip && item("metadataHud")->isVisible() == details, kWait);
        capture(QString("panels-%1").arg(QLatin1String(QTest::currentDataTag())).replace(' ', '-'));
        const Seen info = seenOf(item("infoButton"), window());
        QVERIFY2(item("infoButton")->isVisible() && info.shown == info.box, qPrintable(QString("Info is %1, and %2 of it shows").arg(text(info.box), text(info.shown))));
        for (auto* part : within(info.item)) if (part->inherits("QQuickText") && part->isVisible()) QVERIFY(!part->property("truncated").toBool());
        auto* adapted = item("layoutRecoveryNotice"); QVERIFY(adapted);
        if (folders && details) QVERIFY(h->window->property("workspace").toMap().value("_recovered").toBool());
        if (adapted->isVisible()) for (const char* panel : {"folderTree", "filmstrip", "metadataHud"}) {
            if (!item(panel)->isVisible()) continue;
            const QRectF shared = place(adapted).intersected(place(item(panel)));
            QVERIFY2(shared.width() <= 1 || shared.height() <= 1, qPrintable(QString("over %1: %2").arg(QLatin1String(panel), text(shared))));
        }
        const QString words = adapted->property("text").toString(); QVERIFY(!words.isEmpty());
        QVERIFY2(!adapted->isVisible() || adapted->property("lineCount").toInt() <= 1 + words.count(' ') / 2, qPrintable(QString("%1 lines").arg(adapted->property("lineCount").toInt())));
        QVERIFY(QMetaObject::invokeMethod(flow, "showNotice", Q_ARG(QVariant, QString("The photo is still loading. Press the key again when it shows.")), Q_ARG(QVariant, QString("info"))));
        QTRY_VERIFY_WITH_TIMEOUT(item("deleteNotice")->isVisible(), kWait); settle();
        QVERIFY2(window().contains(place(item("deleteNotice"))) && item("deleteNoticeScroller")->width() >= 4 * 24, qPrintable(text(place(item("deleteNotice")))));
    }

    // A photo that the graphics card couldn't draw, in one of two compared panes: large text stays large there.
    void theWordsForALeftOutPhotoStayLarge() {
        h->viewer.setTextScale(2);
        QQmlComponent component(&h->engine);
        component.setData("import QtQuick\nItem { width: 270; height: 240; LeftOutPhoto { place: parent; photoName: 'p4.png'; view: QtObject { property bool visible: true; property bool photoHeldBack: false;"
                          " property bool photoLeftOut: true; property bool photoWaiting: false; function tryPhotoAgain() {} } } }", QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/LeftOutProbe.qml")));
        const std::unique_ptr<QObject> made(component.create()); auto* pane = qobject_cast<QQuickItem*>(made.get());
        QVERIFY2(pane, qPrintable(component.errorString()));
        pane->setParentItem(h->window->contentItem()); settle();
        auto* notice = pane->childItems().value(0); QVERIFY(notice && notice->objectName() == "leftOutPhoto" && notice->isVisible());
        QVERIFY2(notice->scale() >= 0.9, qPrintable(QString::number(notice->scale())));
        for (auto* part : within(notice)) if (part->isVisible() && part->width() > 0) QVERIFY2(place(pane).adjusted(-0.5, -0.5, 0.5, 0.5).contains(place(part)), qPrintable(nameOf(part) + ' ' + text(place(part))));
    }

    // The buttons of a pane that has a window of its own, and those that the window adds, look like the others.
    void aPaneInItsOwnWindowHasTheAppsFont() {
        openPhotos(); QVERIFY(invoke("view-preview")); h->viewer.setTreeVisible(true);
        const auto back = qScopeGuard([&] { h->monitor.redockPane("tree"); h->viewer.setTreeVisible(false); });
        QVERIFY(h->monitor.detachPane("tree", h->viewer.displayManager()->displays().first().id));
        const auto host = [&]() -> QQuickWindow* {
            for (auto* one : QGuiApplication::topLevelWindows()) if (one->objectName() == "detached-tree" && one->isVisible()) return qobject_cast<QQuickWindow*>(one);
            return nullptr;
        };
        QTRY_VERIFY_WITH_TIMEOUT(host(), kWait);
        QStringList wrong; int seen = 0;
        for (auto* control : within(host()->contentItem())) {
            if (!control->isVisible() || !isControl(control)) continue;
            for (auto* part : within(control)) {
                if (!part->isVisible() || !part->inherits("QQuickText") || part->property("text").toString().isEmpty()) continue;
                ++seen;
                if (const auto family = part->property("font").value<QFont>().family(); family != "Geist") wrong << nameOf(control) + " in " + family;
            }
        }
        QVERIFY2(seen >= 5, qPrintable(QString::number(seen))); // those of the window itself
        QVERIFY2(wrong.isEmpty(), qPrintable(wrong.join("; ")));
    }

    // One photo and two are counted in their own words.
    void theQuestionCountsInWords() {
        openPhotos();
        const QString bin = trashName();
        askToDelete(1);
        QCOMPARE(question()->property("title").toString(), QString("Move this file to the %1?").arg(bin)); QCOMPARE(item("deleteScope")->property("text").toString(), QString("1 file"));
        closeAll(); askToDelete(2);
        QCOMPARE(question()->property("title").toString(), QString("Move 2 items to the %1?").arg(bin)); QCOMPARE(item("deleteScope")->property("text").toString(), QString("2 files"));
    }

    // In a folder of 36 photos the strip doesn't stand between the bars like a wall, and the focus is always seen.
    void tabGoesFromBarToBar() {
        openPhotos(); h->viewer.setFilmstripVisible(true); QVERIFY(invoke("view-preview")); shape(kLarge, 1, false); showBars();
        auto* strip = item("filmstrip"); QTRY_VERIFY_WITH_TIMEOUT(strip->isVisible(), kWait);
        item("settingsButton")->forceActiveFocus(Qt::TabFocusReason); // the last one of the bar
        QStringList way; bool there = false, inStrip = false;
        for (int i = 0; i < 4 && !there; ++i) {
            QTest::keyClick(h->window, Qt::Key_Tab);
            auto* at = focused(); way << focusText(); QVERIFY2(at, qPrintable(way.join(", ")));
            QVERIFY2(at->property("visualFocus").toBool(), qPrintable(way.join(", ")));
            QVERIFY2(window().contains(place(at)), qPrintable(way.join(", ")));
            inStrip |= strip->isAncestorOf(at); there = at->objectName().startsWith("status");
        }
        QVERIFY2(there && inStrip, qPrintable(way.join(", ")));
        QTest::keyClick(h->window, Qt::Key_Backtab); QVERIFY2(strip->isAncestorOf(focused()) && focused()->property("visualFocus").toBool(), qPrintable(focusText()));
        QTest::keyClick(h->window, Qt::Key_Backtab); QVERIFY2(item("topBar")->isAncestorOf(focused()), qPrintable(focusText()));
    }
    void arrowsGoAlongTheFilmstrip_data() {
        QTest::addColumn<bool>("aside");
        QTest::newRow("across") << false; QTest::newRow("down the side") << true;
    }
    void arrowsGoAlongTheFilmstrip() {
        QFETCH(bool, aside);
        openPhotos(); h->viewer.open(media->path(0)); QTRY_VERIFY_WITH_TIMEOUT(h->viewer.imageReady() && h->viewer.isCurrentImage(media->path(0)), kWait);
        h->viewer.setFilmstripVisible(true); QVERIFY(invoke("view-preview")); shape(kLarge, 1, false); showBars();
        const auto back = qScopeGuard([&] { h->layout.move("filmstrip", "top", 0); });
        if (aside) QVERIFY(h->layout.move("filmstrip", "left", 0));
        auto* strip = item("filmstrip"); auto* list = item("filmstripList"); QTRY_VERIFY_WITH_TIMEOUT(strip->isVisible() && strip->property("vertical").toBool() == aside, kWait);
        const auto onPhoto = [&](int number) {
            auto* at = focused();
            return at && strip->isAncestorOf(at) && QFileInfo(at->property("path").toString()).fileName() == QString("p%1.png").arg(number)
                && at->property("visualFocus").toBool() && place(list).adjusted(-1, -4, 1, 4).contains(place(at));
        };
        QMetaObject::invokeMethod(strip, "focusCurrent"); QTRY_VERIFY2_WITH_TIMEOUT(onPhoto(1), qPrintable(focusText()), kWait);
        for (int number = 2; number <= 20; ++number) {
            QTest::keyClick(h->window, aside ? Qt::Key_Down : Qt::Key_Right);
            QTRY_VERIFY2_WITH_TIMEOUT(onPhoto(h->viewer.currentIndex()) && h->viewer.currentIndex() == number, qPrintable(QString("photo %1: %2").arg(number).arg(focusText())), kWait);
        }
        QTest::keyClick(h->window, aside ? Qt::Key_Up : Qt::Key_Left); QTRY_VERIFY2_WITH_TIMEOUT(onPhoto(19), qPrintable(focusText()), kWait);
        // Scrolled away by the wheel, the open photo still takes the focus that Tab brings.
        item("settingsButton")->forceActiveFocus(Qt::TabFocusReason);
        list->setProperty(aside ? "contentY" : "contentX", 0); settle();
        QTest::keyClick(h->window, Qt::Key_Tab); QTRY_VERIFY2_WITH_TIMEOUT(onPhoto(19), qPrintable(focusText()), kWait);
    }

    void theViewSwitchIsOneTabStop() {
        openPhotos(); QVERIFY(invoke("view-preview")); shape(kLarge, 1, false); showBars();
        QTRY_VERIFY_WITH_TIMEOUT(item("contentModeSegments")->isVisible(), kWait);
        const QString photo = h->viewer.filePath();
        item("foldersToggle")->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(h->window, Qt::Key_Tab); QCOMPARE(focused(), item("contentMode-preview"));
        QTest::keyClick(h->window, Qt::Key_Tab); QVERIFY2(!focused()->objectName().startsWith("contentMode-"), qPrintable(focusText()));
        QTest::keyClick(h->window, Qt::Key_Backtab); QCOMPARE(focused(), item("contentMode-preview"));
        QTest::keyClick(h->window, Qt::Key_Right); QCOMPARE(focused(), item("contentMode-grid")); QVERIFY(focused()->property("visualFocus").toBool());
        QCOMPARE(h->viewer.filePath(), photo); QCOMPARE(h->layout.contentMode(), QString("preview")); // it only moved
        QTest::keyClick(h->window, Qt::Key_Space); QTRY_COMPARE_WITH_TIMEOUT(h->layout.contentMode(), QString("grid"), kWait);
    }
};

QTEST_MAIN(A11yLayoutUiTests)
#include "a11y_layout_ui_tests.moc"
