// B9 (F057): the question whether the tabs of before a crash should come back, in the shipped Main.qml with the real sidecar service and
// decoder. One window for all tests. The engine is in restore_offer_tests; here the offer is told of a crash directly.
#include "culling_ui_support.hpp"
#include "restore_offer.hpp"

using recovery::TabLocation;

namespace { const QString kLongName = QStringLiteral("Holiday in the mountains with everybody, second week, with the photos from the two cameras and the phone of my sister"); }

class RestoreUiTests final : public QObject, private CullingWindow {
    Q_OBJECT
    std::unique_ptr<Photos> here, there, unrated; // nobody rates a photo in the last one, so no sidecar is counted there
    QTemporaryDir other; // empty/, broken/bad.png
    QObject* flow{};
    RestoreOffer* offer{};

    static TabLocation at(const Photos& photos) { return {QFileInfo(photos.path(0)).absolutePath(), photos.path(0)}; }
    void recover(const QList<TabLocation>& tabs, int active) const {
        recovery::ResumeState state;
        state.priorDirty = state.hasPosition = true;
        state.folder = tabs[active].folder; state.image = tabs[active].image;
        if (tabs.size() > 1) { state.tabs = tabs; state.activeTab = active; }
        offer->recovered(state);
    }
    bool shown(const char* name) const { auto* item = part(name); return item && item->isVisible(); }
    QString text() const { return shown("deleteNotice") ? canvasNotice() : QString(); }
    bool keysIn(const char* name) const { for (auto* at = h->window->activeFocusItem(); at; at = at->parentItem()) if (at->objectName() == name) return true; return false; }
    bool isOpen(const QString& path) const { return h->viewer.isCurrentImage(path) && h->viewer.imageReady() && !h->viewer.loading() && !h->viewer.navigating(); }
    QString blocked() const {
        QVariant reason;
        QMetaObject::invokeMethod(h->window, "routeBlockedReason", Q_RETURN_ARG(QVariant, reason), Q_ARG(QVariant, QString("workspace-restore")));
        return reason.toString();
    }
    void look(QSize size, qreal scale) const { h->viewer.setTextScale(scale); h->window->resize(size); QTRY_COMPARE_WITH_TIMEOUT(h->window->size(), size, kWait); }
    // Empty once the damaged photo has failed and "Try again" is offered, else what is missing. isCurrentImage() is never true for it.
    QString openBroken() const {
        const QString path = other.filePath("broken/bad.png");
        const auto missing = [&] {
            QStringList still;
            if (QFileInfo(h->viewer.filePath()) != QFileInfo(path)) still << "another photo is open: " + h->viewer.filePath();
            if (h->viewer.imageReady()) still << "a picture is shown";
            if (h->viewer.loading()) still << "it is loading";
            if (h->viewer.navigating()) still << "the folder is being read";
            if (!shown("recoveryRetry")) still << "nothing offers to try again; the preview's state is '" + h->window->property("previewState").toString() + "'";
            return still.join("; ");
        };
        h->viewer.open(path);
        (void)QTest::qWaitFor([&] { return missing().isEmpty(); }, kWait);
        return missing();
    }
    // Empty if the notice can be read and pressed, and lies over nothing that somebody needs.
    QString problem(bool hasToShow) const {
        if (canvasNotice().isEmpty()) return "it is gone";
        if (!shown("deleteNotice")) return hasToShow ? "it isn't shown" : "";
        const QRectF box = place(part("deleteNotice"));
        if (!QRectF(0, 0, h->window->width(), h->window->height()).contains(box)) return "it leaves the window";
        for (const char* button : {"deleteNoticeOffer", "deleteNoticeClose"}) {
            if (!shown(button) || !box.contains(place(part(button)))) return QString("no room for %1").arg(button);
            if (part(button)->height() < 20) return QString("%1 is too small").arg(button);
        }
        for (const char* name : {"topBar", "cullingBar", "previewStateTitle", "previewStateDetail", "recoveryRetry", "recoverySkip", "recoveryFolder", "recoveryOpen", "lostFolderNotice",
                                 "emptyStateReason", "emptyStateAction", "emptyStateOpen", "gridRetry", "gridState", "gridParent", "gridOpenFilterButton", "gridFilterBar", "gridTruncated"}) {
            if (!shown(name)) continue;
            const QRectF both = place(part(name)).intersected(box);
            if (both.width() > 1 && both.height() > 1) return QString("it lies over %1").arg(name);
        }
        return {};
    }
private slots:
    void initTestCase() {
        openWindow(); if (QTest::currentTestFailed()) return;
        here = std::make_unique<Photos>(3); there = std::make_unique<Photos>(1); unrated = std::make_unique<Photos>(3);
        QVERIFY(other.isValid() && QDir(other.path()).mkdir("empty") && QDir(other.path()).mkdir("broken") && writeAll(other.filePath("broken/bad.png"), "this is no photo"));
        flow = h->object("deleteFlow"); offer = qobject_cast<RestoreOffer*>(h->viewer.workspaceRestore()); QVERIFY(flow && offer);
    }
    void init() {
        failOnMainThreadWarning(QRegularExpression("\\.qml:\\d+.*(TypeError|ReferenceError|Unable to assign)|(Main|DeleteFlow|WorkspaceRestore)\\.qml:.*[Bb]inding loop"));
        offer->recovered({}); offer->settingsReset({}); h->viewer.setSafeMode(false);
        QMetaObject::invokeMethod(h->viewer.compare(), "end");
        while (h->viewer.tabs().size() > 1) QVERIFY(h->viewer.closeTab(0));
        h->viewer.clearFilter(); h->fileGrid.clearFilter();
        QGuiApplication::setLayoutDirection(Qt::LeftToRight); h->viewer.setHighContrast(false); h->theme.setMode("light");
        h->viewer.trigger("view-preview"); look(kLarge, 1); if (QTest::currentTestFailed()) return;
        QVERIFY(openPhotos(*here)); clearNotices(); QCOMPARE(text(), QString());
    }
    void cleanupTestCase() { QVERIFY(allWritten(*here)); QVERIFY(here->untouched()); closeWindow(); }

    // It takes no key away. Tab gets there, Return brings the tabs, and the keyboard is back at the photo.
    void itAsksAndTheKeyboardAnswers() {
        QCOMPARE(blocked(), QString("There are no tabs to restore."));
        recover({at(*there), {other.filePath("empty"), {}}}, 0);
        QTRY_COMPARE_WITH_TIMEOUT(text(), QString("Glancelot closed unexpectedly while 2 tabs were open."), kWait);
        QVERIFY(h->canvas()->hasActiveFocus()); QCOMPARE(blocked(), QString());
        QCOMPARE(part("deleteNoticeOffer")->property("text").toString(), QString("Restore")); QCOMPARE(spoken(part("deleteNoticeOffer")), QString("Restore 2 tabs"));
        press(Qt::Key_Right); QTRY_VERIFY_WITH_TIMEOUT(isOpen(here->path(1)), kWait); // the photos go on as always, and it stays
        QVERIFY(shown("deleteNotice"));
        for (int i = 0; i < 200 && !part("deleteNoticeOffer")->hasActiveFocus(); ++i) {
            QMetaObject::invokeMethod(h->window, "wakeHud");
            auto* const before = h->window->activeFocusItem();
            press(Qt::Key_Tab); QTRY_VERIFY_WITH_TIMEOUT(h->window->activeFocusItem() != before, kWait);
        }
        QVERIFY(part("deleteNoticeOffer")->hasActiveFocus());
        press(Qt::Key_Return);
        QCOMPARE(h->viewer.tabs().size(), qsizetype(3)); QCOMPARE(h->viewer.activeTab(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(isOpen(there->path(0)) && h->canvas()->hasActiveFocus(), kWait);
        QCOMPARE(text(), QString()); QCOMPARE(blocked(), QString("There are no tabs to restore."));
        QVERIFY(h->viewer.activateTab(0)); QTRY_VERIFY_WITH_TIMEOUT(isOpen(here->path(1)), kWait);
    }
    // Closing it is no answer for good: the command still brings them.
    void afterClosingTheCommandStillRestores() {
        recover({at(*there)}, 0);
        QTRY_COMPARE_WITH_TIMEOUT(text(), QString("Glancelot closed unexpectedly while “%1” was open.").arg(QFileInfo(at(*there).folder).fileName()), kWait);
        click("deleteNoticeClose"); QTRY_COMPARE_WITH_TIMEOUT(text(), QString(), kWait);
        QVERIFY(h->viewer.tabs().isEmpty()); QCOMPARE(blocked(), QString());
        h->viewer.trigger("workspace-restore");
        QTRY_VERIFY_WITH_TIMEOUT(isOpen(there->path(0)), kWait); QCOMPARE(h->viewer.tabs().size(), qsizetype(2));
        h->viewer.trigger("workspace-restore"); QCOMPARE(h->viewer.tabs().size(), qsizetype(2));
    }
    // The same button brings the last one, once a tab is closed.
    void itSaysWhatHasNoRoom() {
        QList<TabLocation> tabs{at(*there)};
        for (int i = 1; i < recovery::MaxTabs; ++i) tabs << TabLocation{other.filePath(QString("t%1").arg(i)), {}};
        recover(tabs, 0); QTRY_COMPARE_WITH_TIMEOUT(text(), QString("Glancelot closed unexpectedly while 8 tabs were open."), kWait);
        click("deleteNoticeOffer");
        QTRY_COMPARE_WITH_TIMEOUT(text(), QString("There is no room for the tab “t7”. Close another tab, then restore it."), kWait);
        QVERIFY(shown("deleteNoticeOffer")); QCOMPARE(h->viewer.tabs().size(), qsizetype(recovery::MaxTabs));
        QTRY_VERIFY_WITH_TIMEOUT(isOpen(there->path(0)), kWait);
        QVERIFY(h->viewer.closeTab(2)); QCOMPARE(text(), QString("There is no room for the tab “t7”. Close another tab, then restore it."));
        click("deleteNoticeOffer");
        QTRY_COMPARE_WITH_TIMEOUT(h->viewer.tabs().size(), qsizetype(recovery::MaxTabs), kWait); QCOMPARE(h->viewer.activeTab(), recovery::MaxTabs - 1);
        QVERIFY(h->viewer.tabs().last().toMap().value("folder").toString().endsWith("t7")); QTRY_COMPARE_WITH_TIMEOUT(text(), QString(), kWait);
    }
    void itEndsAComparisonAsAnyTabDoes() {
        QMetaObject::invokeMethod(h->object("compareFlow"), "begin", Q_ARG(QVariant, QStringList({here->path(0), here->path(1)})));
        QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "comparing"), kWait);
        recover({at(*there)}, 0); QTRY_VERIFY_WITH_TIMEOUT(offer->available(), kWait); QCOMPARE(blocked(), QString());
        h->viewer.trigger("workspace-restore");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "comparing") && isOpen(there->path(0)), kWait);
    }
    // Everything else that stays comes before it, but not while the keyboard is on its buttons.
    void whatMattersMoreGoesFirst() {
        const auto keep = [&](const char* words) { QMetaObject::invokeMethod(flow, "keepNotice", Q_ARG(QVariant, QString(words)), Q_ARG(QVariant, QString("alert"))); };
        recover({at(*there), at(*here)}, 0); QTRY_VERIFY_WITH_TIMEOUT(text().contains("2 tabs"), kWait);
        keep("Something went wrong."); QCOMPARE(text(), QString("Something went wrong.")); QVERIFY(!shown("deleteNoticeOffer"));
        QMetaObject::invokeMethod(flow, "closeNotice"); QTRY_VERIFY_WITH_TIMEOUT(text().contains("2 tabs"), kWait);
        QMetaObject::invokeMethod(flow, "focusNotice", Q_ARG(QVariant, int(Qt::TabFocusReason))); QVERIFY(part("deleteNoticeOffer")->hasActiveFocus());
        keep("And something else."); QVERIFY(text().contains("2 tabs")); QVERIFY(part("deleteNoticeOffer")->hasActiveFocus());
        QMetaObject::invokeMethod(flow, "closeNotice"); QTRY_COMPARE_WITH_TIMEOUT(text(), QString("And something else."), kWait);
    }
    // A rating waits for a slow drive while the tabs come. It is neither lost nor written to another photo.
    void aMarkThatWaitsIsStillSaved() {
        QSemaphore gate{0}; // outlives the writes
        const auto calm = qScopeGuard([&] { gate.release(1000); (void)allWritten(*here); journal::detail::setHookForTesting({}); });
        holdWrites(gate);
        QCOMPARE(culling->mark("rate-4", {here->path(0)}), 1); QCOMPARE(culling->unsaved(), 1);
        recover({at(*there)}, 0); QTRY_VERIFY_WITH_TIMEOUT(offer->available(), kWait);
        h->viewer.trigger("workspace-restore");
        QTRY_VERIFY_WITH_TIMEOUT(isOpen(there->path(0)), kWait);
        QCOMPARE(culling->unsaved(), 1); QVERIFY(!isWritten(here->path(0))); QCOMPARE(h->viewer.tabs().size(), qsizetype(2));
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(isWritten(here->path(0)) && !culling->saving(), kWait);
        QCOMPARE(inFile(here->path(0)), 4); QVERIFY(inFile(there->path(0)) <= 0);
        QVERIFY(h->viewer.activateTab(0)); QTRY_VERIFY_WITH_TIMEOUT(isOpen(here->path(0)) && shownStars() == 4, kWait);
    }
    void itLiesOverNothing_data() {
        QTest::addColumn<QSize>("size"); QTest::addColumn<qreal>("scale"); QTest::addColumn<bool>("rtl"); QTest::addColumn<QString>("mode"); QTest::addColumn<bool>("contrast");
        for (const QSize size : {kLarge, kSmall}) for (const qreal scale : {1.0, 2.0}) {
            const auto row = [&](const char* what) -> QTestData& { return QTest::addRow("%d at %d%s", size.width(), int(scale * 100), what) << size << scale; };
            row("") << false << "light" << false;
            row(" rtl") << true << "light" << false;
            row(" dark") << false << "dark" << false;
            row(" contrast") << false << "dark" << true;
        }
    }
    void itLiesOverNothing() {
        QFETCH(QSize, size); QFETCH(qreal, scale); QFETCH(bool, rtl); QFETCH(QString, mode); QFETCH(bool, contrast);
        QGuiApplication::setLayoutDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight); h->theme.setMode(mode); h->viewer.setHighContrast(contrast);
        look(size, scale); if (QTest::currentTestFailed()) return;
        const bool roomy = size == kLarge && scale == 1;
        const auto check = [&](const char* where, bool hasToShow) {
            QMetaObject::invokeMethod(h->window, "wakeHud");
            QTRY_VERIFY2_WITH_TIMEOUT(problem(hasToShow).isEmpty(), qPrintable(QString("%1: %2").arg(where, problem(hasToShow))), kWait);
            QVERIFY2(!keysIn("deleteNotice"), where);
        };
        recover({{other.filePath("Holiday in the mountains with everybody, second week"), {}}}, 0);
        check("photo", true); if (QTest::currentTestFailed()) return;
        QCOMPARE(openBroken(), QString()); check("failed", roomy); if (QTest::currentTestFailed()) return;
        h->viewer.navigateDirectory(other.filePath("empty")); QTRY_VERIFY_WITH_TIMEOUT(shown("emptyState") && !h->viewer.navigating(), kWait);
        check("empty", roomy); if (QTest::currentTestFailed()) return;
        h->viewer.trigger("view-grid"); QTRY_VERIFY_WITH_TIMEOUT(shown("gridState") && !h->fileGrid.loading(), kWait); check("grid", roomy);
    }
    // The filter has a line of its own in the grid's header. A long notice reaches up to it in a small window.
    void itStaysOffTheHeaderAndTheFilter_data() {
        QTest::addColumn<QSize>("size"); QTest::addColumn<qreal>("scale"); QTest::addColumn<bool>("hasToShow");
        QTest::newRow("there is room") << kLarge << 1.0 << true;
        QTest::newRow("there is none") << kSmall << 2.0 << false;
    }
    void itStaysOffTheHeaderAndTheFilter() {
        QFETCH(QSize, size); QFETCH(qreal, scale); QFETCH(bool, hasToShow);
        QVERIFY(openPhotos(*unrated)); look(size, scale); if (QTest::currentTestFailed()) return;
        recover({{other.filePath(kLongName), {}}}, 0); QTRY_VERIFY_WITH_TIMEOUT(shown("deleteNotice"), kWait);
        h->viewer.trigger("view-grid"); QTRY_VERIFY_WITH_TIMEOUT(shown("photoGridView") && h->fileGrid.count() == 3 && !h->fileGrid.loading(), kWait);
        h->fileGrid.setFilter("p", false); // every photo has it in its name, so the tiles stay
        QTRY_VERIFY_WITH_TIMEOUT(shown("gridFilterBar") && !shown("gridState") && h->fileGrid.count() == 3, kWait);
        h->window->grabWindow();
        QTRY_VERIFY2_WITH_TIMEOUT(problem(hasToShow).isEmpty(), qPrintable(problem(hasToShow)), kWait);
        h->viewer.trigger("view-preview"); QTRY_VERIFY2_WITH_TIMEOUT(problem(true).isEmpty(), qPrintable(problem(true)), kWait); // it has only waited
    }
    // With the photo below the grid, its pane says that nothing matches the filter. That is lower than what the grid says.
    void itStaysOffWhatThePreviewSaysOfTheFilter() {
        look(kLarge, 2); if (QTest::currentTestFailed()) return;
        recover({{other.filePath(kLongName), {}}}, 0); QTRY_VERIFY_WITH_TIMEOUT(shown("deleteNotice"), kWait);
        h->viewer.trigger("view-grid"); QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "gridScope") && part("photoGridView")->hasActiveFocus() && !h->fileGrid.loading() && h->fileGrid.pathAt(h->fileGrid.cursorRow()) == here->path(0), kWait);
        // The pane goes with a cursor that somebody has moved, until that opens another photo. So there and back.
        press(Qt::Key_Right); QTRY_COMPARE_WITH_TIMEOUT(h->fileGrid.cursorRow(), 1, kWait);
        press(Qt::Key_Left); QTRY_COMPARE_WITH_TIMEOUT(h->fileGrid.cursorRow(), 0, kWait);
        QCOMPARE(h->window->property("previewSource").toString(), QString("cursor"));
        h->viewer.trigger("view-combined"); QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "combinedMode"), kWait);
        const auto stacked = [&] { return h->layout.centerSplit().value("orientation").toString() == "vertical"; };
        const bool before = stacked();
        const auto back = qScopeGuard([&] { if (stacked() != before) h->viewer.trigger("combined-orientation"); });
        if (!before) h->viewer.trigger("combined-orientation");
        QTRY_VERIFY_WITH_TIMEOUT(stacked(), kWait);
        h->fileGrid.setFilter("nothing has this name", false);
        QTRY_VERIFY_WITH_TIMEOUT(shown("gridStateClearFilter") && shown("previewStateDetail"), kWait);
        QCOMPARE(part("previewStateDetail")->property("text").toString(), QString("Nothing here matches the filter."));
        QVERIFY(place(part("previewStateDetail")).top() > place(part("gridState")).bottom());
        h->window->grabWindow();
        QTRY_VERIFY2_WITH_TIMEOUT(problem(false).isEmpty(), qPrintable(problem(false)), kWait);
        h->fileGrid.clearFilter(); h->viewer.trigger("view-preview"); QTRY_VERIFY2_WITH_TIMEOUT(problem(true).isEmpty(), qPrintable(problem(true)), kWait); // it has only waited
    }
    // Where it would cover the buttons of a failed photo, it waits, and it lets go of the keyboard. What went wrong doesn't wait.
    void itWaitsUntilThereIsRoom() {
        QCOMPARE(openBroken(), QString()); recover({at(*there)}, 0);
        QTRY_VERIFY_WITH_TIMEOUT(shown("deleteNotice"), kWait);
        QMetaObject::invokeMethod(flow, "focusNotice", Q_ARG(QVariant, int(Qt::TabFocusReason))); QVERIFY(keysIn("deleteNotice"));
        look(kSmall, 2); if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(!shown("deleteNotice") && !keysIn("deleteNotice"), kWait); QVERIFY(h->window->activeFocusItem()); QCOMPARE(blocked(), QString());
        QMetaObject::invokeMethod(flow, "keepNotice", Q_ARG(QVariant, QString("Something went wrong.")), Q_ARG(QVariant, QString("alert"))); QVERIFY(shown("deleteNotice"));
        QMetaObject::invokeMethod(flow, "closeNotice"); QTRY_VERIFY_WITH_TIMEOUT(!shown("deleteNotice"), kWait);
        look(kLarge, 1); if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(text().startsWith("Glancelot closed unexpectedly"), kWait); QVERIFY(!keysIn("deleteNotice"));
    }
    void aStartWithoutTheSettingsSaysSo() {
        const auto begin = [&] { QMetaObject::invokeMethod(h->object("workspaceRestore"), "begin"); };
        h->viewer.setSafeMode(true); recover({at(*there)}, 0); begin();
        QVERIFY2(text().startsWith("Safe mode starts without your folders, tabs and settings."), qPrintable(text())); QVERIFY(!shown("deleteNoticeOffer")); QVERIFY(!offer->available());
        clearNotices(); h->viewer.setSafeMode(false);
        offer->settingsReset(other.filePath("settings.json.old")); begin();
        QVERIFY2(text().contains("“settings.json.old”"), qPrintable(text())); QVERIFY(!shown("deleteNoticeOffer")); QVERIFY(h->canvas()->hasActiveFocus());
    }
    // PRESETS-UNREADABLE
    void presetsThatCouldntBeReadAreSaidOnce() {
        offer->presetsAside("They are kept in “here”.");
        QTRY_COMPARE_WITH_TIMEOUT(text(), QString("They are kept in “here”."), kWait); QVERIFY(!shown("deleteNoticeOffer")); QVERIFY(h->canvas()->hasActiveFocus());
        clearNotices(); QMetaObject::invokeMethod(h->object("workspaceRestore"), "begin"); QCOMPARE(text(), QString());
    }
};

QTEST_MAIN(RestoreUiTests)
#include "restore_ui_tests.moc"
