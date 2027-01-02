// C2A: rating and sorting through the shipped Main.qml (META-05): the keys on the canvas and in the grid, the culling bar, and what the
// grid's tiles show. The real sidecar service, journal and decoder, on generated photos. One window for all cases.
#include "culling_ui_support.hpp"
#include "glancelot/window_slot.hpp"
#include "instance_router.hpp"
#include "meta_roles_test_support.hpp"
#include "open_requests.hpp"
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>
#include <thread>

class CullingUiTests : public QObject, private CullingWindow {
    Q_OBJECT
    // C3: photos side by side, in this order.
    bool compared(const QStringList& photos) {
        QMetaObject::invokeMethod(h->object("compareFlow"), "begin", Q_ARG(QVariant, photos));
        return flag(*h, "comparing") && QTest::qWaitFor([&] {
            const auto panes = h->viewer.compare()->property("candidates").toList();
            for (qsizetype i = 0; i < photos.size(); ++i) if (panes.value(i).toMap()["path"].toString() != photos[i] || panes.value(i).toMap()["state"].toString() != "ready") return false;
            return pane(0)->hasActiveFocus() && shownPath() == photos[0];
        }, kWait);
    }
    QQuickItem* pane(int index) const { return named(h->window, QString("comparePane-%1").arg(index)); }
    // The names, all of them: to ask for one that no photo here would get says nothing.
    static QStringList sidecars(const Media& media) { return QDir(media.dir.path()).entryList({"*.xmp"}, QDir::Files | QDir::Hidden, QDir::Name); }
    // Empty if neither shows, else what shows and why.
    QString barAndFeedback() const {
        auto* bar = part("cullingBar"); auto* said = part("cullingFeedback");
        if (!bar || !said) return "missing";
        if (!bar->isVisible() && !said->isVisible()) return {};
        const auto* owner = bar->parentItem(); const auto* timer = h->object("cullingFeedbackTimer");
        const auto yes = [](const QObject* of, const char* what) { return QString("%1 %2").arg(QLatin1String(what), of->property(what).toBool() ? "yes" : "no"); };
        return QStringList{"bar:", yes(bar, "visible"), yes(owner, "allowed"), yes(owner, "shown"), "| feedback:", yes(said, "visible"), QString::number(said->opacity()), yes(said, "wanted"),
            said->property("text").toString(), QFileInfo(said->property("path").toString()).fileName(), "| timer:", yes(timer, "running"), "| window:", yes(h->window, "comparing"), yes(h->window, "hudVisible")}.join(' ');
    }
    bool showsInPane(int index, const char* part) const { auto* item = within(pane(index), part); return item && item->isVisible(); }
    int paneStars(int index) const { return showsInPane(index, "compareRating") ? within(pane(index), "compareRating")->property("rating").toInt() : 0; }
private slots:
    void initTestCase() {
        openWindow(); if (QTest::currentTestFailed()) return;
        for (const char* key : {"0", "1", "2", "3", "4", "5", "6", "9", "N", "P", "U", "X", "Ctrl+1"}) WAIT_FIRST_KEY(*h, QString::fromLatin1(key));
    }
    void init() {
        failOnMainThreadWarning(QRegularExpression("CullingBar.qml|MarkGlyph.qml|MarkChips.qml|LabelMark.qml|SavingMarks.qml|PhotoGrid.qml"));
        if (flag(*h, "gridMode")) h->viewer.trigger("grid");
        h->window->setProperty("focusMode", false);
        h->viewer.setTextScale(1); h->viewer.setLargeTargets(false); h->viewer.setHighContrast(false);
        culling->setAdvance(false);
        QMetaObject::invokeMethod(h->viewer.compare(), "end");
        if (!h->window->isVisible()) { h->window->show(); QVERIFY(QTest::qWaitForWindowExposed(h->window)); } // a test closed it
        clearNotices(); h->object("photoGrid")->setProperty("noticeText", "");
        h->window->resize(kLarge);
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "gridMode") && h->window->size() == kLarge, kWait);
    }
    // After a failure Settings may still be open. It takes every key, and then the next tests would fail, or pass, because of that.
    void cleanup() {
        auto* settings = h->object("settingsDialog");
        if (!settings->property("visible").toBool()) return;
        QMetaObject::invokeMethod(settings, "close");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen"), kWait);
    }
    void cleanupTestCase() { closeWindow(); }

    // It goes past testlib (main_thread_warnings.hpp) and fails nothing.
    void aWarningOfAnotherThreadGoesToTheLog() {
        const std::unique_ptr<QThread> other(QThread::create([] { qWarning("CullingBar.qml: not from the window"); }));
        other->start(); QVERIFY(other->wait(kWait));
    }
    void aKeyOnTheCanvasMarksThePhoto() {
        Photos media(3); QVERIFY(openPhotos(media));
        const auto before = journal->list().size();
        const qreal zoom = h->canvas()->zoom();
        press(Qt::Key_4);
        QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 4, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(part("cullingBar")->isVisible(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(isWritten(media.path(0)), kWait);
        QCOMPARE(inFile(media.path(0)), 4); QCOMPARE(shownStars(), 4);
        QCOMPARE(journal->list().size(), before + 1);
        QCOMPARE(h->viewer.filePath(), media.path(0)); // keyboard advance is off
        press(Qt::Key_X);
        QTRY_VERIFY_WITH_TIMEOUT(culling->shown().value("rejected").toBool(), kWait);
        press(Qt::Key_U);
        QTRY_VERIFY_WITH_TIMEOUT(!culling->shown().value("rejected").toBool(), kWait);
        press(Qt::Key_1);                              // a star, and no longer actual size
        QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 1, kWait); QCOMPARE(h->canvas()->zoom(), zoom);
        press(Qt::Key_1, Qt::ControlModifier);
        QTRY_COMPARE_WITH_TIMEOUT(h->canvas()->fitMode(), QString("actual"), kWait);
        QCOMPARE(shownStars(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(isWritten(media.path(0)), kWait);
        QVERIFY(media.untouched());
    }
    // With keyboard advance, each mark is on the photo that was on the canvas when its key was pressed.
    void twentyQuickKeys_data() { QTest::addColumn<bool>("waits"); QTest::newRow("each when its photo shows") << true; QTest::newRow("without looking") << false; }
    void twentyQuickKeys() {
        QFETCH(bool, waits);
        Photos media(20); QVERIFY(openPhotos(media));
        culling->setAdvance(true);
        std::map<QString, int> pressed;                // the last key of each photo
        bool wrong = false;
        QObject scope;                                 // a mark goes to the photo on the canvas at that moment, before the next one opens
        connect(culling, &CullingController::marked, &scope, [&](const QString& text, const QString& photo, int) { wrong = wrong || photo != shownPath(); pressed[photo] = text.left(1).toInt(); });
        for (int i = 0; i < 20; ++i) {
            const int stars = 1 + i % 5;
            if (!waits) { press(Qt::Key_0 + stars); continue; }
            QTRY_VERIFY_WITH_TIMEOUT(!shownPath().isEmpty() && !pressed.contains(shownPath()), kWait);
            const QString photo = shownPath();
            press(Qt::Key_0 + stars);
            QTRY_VERIFY_WITH_TIMEOUT(pressed.contains(photo), kWait);
            QCOMPARE(pressed.at(photo), stars); QCOMPARE(pressed.size(), std::size_t(i + 1));
        }
        QVERIFY(!pressed.empty()); QVERIFY(!wrong);
        QVERIFY(allWritten(media)); // the service takes a few at a time, so the last ones may not have reached it yet
        for (int i = 0; i < 20; ++i) {
            const auto mine = pressed.find(media.path(i));
            const int wanted = mine == pressed.end() ? -100 : mine->second;
            const auto said = askFile(media.path(i));
            if (starsIn(said) != wanted) QFAIL(qPrintable(QString("photo %1 has %2 instead of %3; %4").arg(i).arg(starsIn(said)).arg(wanted).arg(reportOn(media.path(i), said))));
        }
        QVERIFY(media.untouched());
    }
    // The tile changes at once, and no write lists the folder again.
    void theGridShowsAMarkWithoutANewListing() {
        Photos media(6); QVERIFY(openGrid(media, 6));
        QSignalSpy reset(&h->fileGrid, &QAbstractItemModel::modelReset), inserted(&h->fileGrid, &QAbstractItemModel::rowsInserted), removed(&h->fileGrid, &QAbstractItemModel::rowsRemoved), stale(&h->viewer, &ViewerController::filesInvalidated);
        press(Qt::Key_3);
        QTRY_COMPARE_WITH_TIMEOUT(tileStars(media.path(0)), 3, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(isWritten(media.path(0)), kWait);
        const auto role = [&](int photo) { return h->fileGrid.data(h->fileGrid.index(h->fileGrid.rowOf(media.path(photo))), DirectoryEntryModel::RatingRole).toInt(); };
        QTRY_COMPARE_WITH_TIMEOUT(role(0), 3, kWait);  // the row itself has it too, for sorting and filters
        // Another program's sidecar comes in the same way. When it shows, the watcher has seen our own writes as well.
        QVERIFY(writeAll(media.dir.filePath("p2.xmp"), contentOf(QStringLiteral(GLANCELOT_XMP_SAMPLES "/lightroom-attributes-handwritten.xmp"))));
        QTRY_COMPARE_WITH_TIMEOUT(tileStars(media.path(1)), 4, kWait);
        QCOMPARE(reset.size() + inserted.size() + removed.size() + stale.size(), 0);
        QVERIFY(media.untouched());
    }
    void theGridMarksItsSelection() {
        Photos media(6); QVERIFY(openGrid(media, 6));
        press(Qt::Key_Right, Qt::ShiftModifier); press(Qt::Key_Right, Qt::ShiftModifier);
        QTRY_COMPARE_WITH_TIMEOUT(h->fileGrid.selectedCount(), 3, kWait);
        const QStringList chosen = h->fileGrid.selectedPaths();
        press(Qt::Key_P);
        for (const QString& photo : chosen) QTRY_VERIFY_WITH_TIMEOUT(showsOnTile(photo, "gridPick"), kWait);
        QVERIFY2(gridNotice().contains("3 photos"), qPrintable(gridNotice()));
        press(Qt::Key_6);
        for (const QString& photo : chosen) {
            QTRY_VERIFY_WITH_TIMEOUT(showsOnTile(photo, "gridLabel"), kWait);
            QCOMPARE(within(tile(photo), "labelInitial")->property("text").toString(), QString("R")); // never the colour alone
            QVERIFY2(spoken(tile(photo)).contains("Picked, Red label"), qPrintable(spoken(tile(photo))));
            // Bottom right of the tile, and inside it.
            const QRectF cell = place(tile(photo)), mark = place(within(tile(photo), "gridMarks"));
            QVERIFY(cell.contains(mark)); QVERIFY(mark.center().x() > cell.center().x());
        }
        for (int i = 0; i < media.count; ++i) if (!chosen.contains(media.path(i))) QVERIFY(!marks(media.path(i), "picked").toBool());
        QCOMPARE(h->fileGrid.selectedCount(), 3);
        press(Qt::Key_6); press(Qt::Key_U);
        for (const QString& photo : chosen) QTRY_VERIFY_WITH_TIMEOUT(!showsOnTile(photo, "gridMarks"), kWait);
        for (const QString& photo : chosen) QTRY_VERIFY_WITH_TIMEOUT(isWritten(photo), kWait);
        QVERIFY(media.untouched());
    }
    void advanceInTheGridMovesTheCursor() {
        Photos media(4); QVERIFY(openGrid(media, 4));
        culling->setAdvance(true);
        const QString first = h->fileGrid.pathAt(h->fileGrid.cursorRow()); const int row = h->fileGrid.cursorRow();
        press(Qt::Key_5);
        QTRY_COMPARE_WITH_TIMEOUT(h->fileGrid.cursorRow(), row + 1, kWait);
        QCOMPARE(marks(first, "rating").toInt(), 5);
        press(Qt::Key_2);
        QTRY_COMPARE_WITH_TIMEOUT(h->fileGrid.cursorRow(), row + 2, kWait);
        QCOMPARE(marks(first, "rating").toInt(), 5); QCOMPARE(marks(h->fileGrid.pathAt(row + 1), "rating").toInt(), 2);
        press(Qt::Key_0);                              // taking a mark away doesn't go on
        QCOMPARE(h->fileGrid.cursorRow(), row + 2);
        QVERIFY(allWritten(media));
    }
    // A rating key marks only while no name is being typed and the cursor is on a photo.
    void typingANameStaysTyping() {
        Photos media(3); QVERIFY(QDir(media.dir.path()).mkdir("2 folder")); QVERIFY(openGrid(media, 4));
        const auto typed = [&] { return h->object("photoGrid")->property("searchQuery").toString(); };
        QSignalSpy marked(culling, &CullingController::marked);
        press(Qt::Key_2);
        QTRY_COMPARE_WITH_TIMEOUT(marked.size(), 1, kWait); QCOMPARE(typed(), QString());
        press(Qt::Key_H);
        QTRY_COMPARE_WITH_TIMEOUT(typed(), QString("h"), kWait);
        press(Qt::Key_2);
        QTRY_COMPARE_WITH_TIMEOUT(typed(), QString("h2"), kWait);
        press(Qt::Key_Escape);
        QTRY_COMPARE_WITH_TIMEOUT(typed(), QString(), kWait);
        QMetaObject::invokeMethod(h->object("photoGrid"), "select", Q_ARG(QVariant, h->fileGrid.rowOf(media.dir.filePath("2 folder"))), Q_ARG(QVariant, QVariant()));
        QTRY_COMPARE_WITH_TIMEOUT(h->fileGrid.kindAt(h->fileGrid.cursorRow()), QString("folder"), kWait);
        press(Qt::Key_2);
        QTRY_COMPARE_WITH_TIMEOUT(typed(), QString("2"), kWait);
        QCOMPARE(marked.size(), 1);
        press(Qt::Key_Escape);
        // From a photo, a name that begins with a rating key: the filter field takes every character. The shortcut sheet says so.
        QMetaObject::invokeMethod(h->object("photoGrid"), "select", Q_ARG(QVariant, h->fileGrid.rowOf(media.path(0))), Q_ARG(QVariant, QVariant()));
        QTRY_COMPARE_WITH_TIMEOUT(h->fileGrid.kindAt(h->fileGrid.cursorRow()), QString("image"), kWait);
        press(Qt::Key_F, Qt::ControlModifier);
        auto* field = part("gridFilterInput"); QVERIFY(field);
        QTRY_VERIFY_WITH_TIMEOUT(field->hasActiveFocus(), kWait);
        press(Qt::Key_2);
        QTRY_COMPARE_WITH_TIMEOUT(field->property("text").toString(), QString("2"), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(h->fileGrid.count(), 2, kWait);    // "2 folder" and p2.png
        press(Qt::Key_Escape);
        QTRY_COMPARE_WITH_TIMEOUT(h->fileGrid.count(), 4, kWait);
        QCOMPARE(marked.size(), 1);
        h->viewer.trigger("shortcuts-help");
        QTRY_VERIFY_WITH_TIMEOUT(h->object("shortcutCheatSheet")->property("opened").toBool(), kWait);
        QStringList notes;
        for (auto* note : namedAll(h->window, "shortcutFindNameNote")) if (note->isVisible()) notes << note->property("text").toString();
        QCOMPARE(notes.size(), 1); QVERIFY2(notes[0].contains("use Ctrl+F first"), qPrintable(notes[0]));
        QMetaObject::invokeMethod(h->object("shortcutCheatSheet"), "close");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen"), kWait);
        QVERIFY(allWritten(media));
    }
    void theNextUnreviewed() {
        Photos media(4); QVERIFY(openPhotos(media));
        QVERIFY(culling->mark("flag-reject", {media.path(1)}));
        press(Qt::Key_N);
        QTRY_COMPARE_WITH_TIMEOUT(shownPath(), media.path(2), kWait);
        QVERIFY(culling->mark("rate-1", {media.path(2), media.path(3)}));
        QTRY_VERIFY_WITH_TIMEOUT(culling->progressKnown() && !culling->counting(), kWait);
        auto* progress = part("cullingProgress"); QVERIFY(progress);
        QTRY_COMPARE_WITH_TIMEOUT(progress->property("text").toString(), QString("3 of 4 reviewed"), kWait);
        press(Qt::Key_N);
        QTRY_VERIFY_WITH_TIMEOUT(canvasNotice().contains("before it: 1"), kWait);
        QCOMPARE(h->viewer.filePath(), media.path(2));
        h->viewer.trigger("grid");                     // from the grid, the cursor goes there
        QTRY_VERIFY2_WITH_TIMEOUT(flag(*h, "gridScope") && !h->fileGrid.loading() && h->fileGrid.rowOf(media.path(3)) >= 0 && h->fileGrid.cursorRow() >= 0, qPrintable(gridState()), kWait);
        QVERIFY(culling->mark("rate-0", {media.path(3)}));
        press(Qt::Key_N);
        QTRY_COMPARE_WITH_TIMEOUT(h->fileGrid.pathAt(h->fileGrid.cursorRow()), media.path(3), kWait);
        QVERIFY(flag(*h, "gridMode")); QVERIFY(allWritten(media));
    }
    // C3: the marks are the selected photo's, and no other's. Going on after a mark would end the comparison, so it doesn't.
    void aKeyInAComparisonMarksTheSelectedPhoto_data() { QTest::addColumn<bool>("advance"); QTest::newRow("staying") << false; QTest::newRow("going on after a mark") << true; }
    void aKeyInAComparisonMarksTheSelectedPhoto() {
        QFETCH(bool, advance);
        Photos media(4); QVERIFY(openPhotos(media));
        culling->setAdvance(advance);
        const QStringList photos{media.path(0), media.path(1), media.path(2)};
        QVERIFY(compared(photos));
        QVERIFY2(barAndFeedback().isEmpty(), qPrintable(barAndFeedback()));
        for (const char* key : {"0", "4", "P", "U", "X", "6"}) WAIT_FIRST_KEY(*h, QString::fromLatin1(key));
        const auto stars = [&] { QList<int> all; for (const QString& photo : photos) all << qMax(0, marks(photo, "rating").toInt()); return all; };
        press(Qt::Key_4);                              // the open photo is one of them
        QTRY_COMPARE_WITH_TIMEOUT(stars(), QList<int>({4, 0, 0}), kWait);
        QVERIFY2(barAndFeedback().isEmpty(), qPrintable(barAndFeedback()));
        press(Qt::Key_Right); QTRY_COMPARE_WITH_TIMEOUT(shownPath(), photos[1], kWait);
        for (int key = 1; key <= 5; ++key) { press(Qt::Key_0 + key); QTRY_COMPARE_WITH_TIMEOUT(stars(), QList<int>({4, key, 0}), kWait); }
        press(Qt::Key_0); QTRY_COMPARE_WITH_TIMEOUT(stars(), QList<int>({4, 0, 0}), kWait);
        press(Qt::Key_2); QTRY_COMPARE_WITH_TIMEOUT(stars(), QList<int>({4, 2, 0}), kWait);
        press(Qt::Key_P); QTRY_VERIFY_WITH_TIMEOUT(marks(photos[1], "picked").toBool(), kWait);
        press(Qt::Key_6); QTRY_COMPARE_WITH_TIMEOUT(marks(photos[1], "labelId").toString(), QString("red"), kWait);
        press(Qt::Key_Right); QTRY_COMPARE_WITH_TIMEOUT(shownPath(), photos[2], kWait);
        press(Qt::Key_X); QTRY_VERIFY_WITH_TIMEOUT(marks(photos[2], "rejected").toBool(), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(part("compareStatus")->property("text").toString(), QString("Rejected"), kWait);
        QVERIFY(!marks(photos[0], "picked").toBool() && !marks(photos[0], "rejected").toBool() && !marks(photos[1], "rejected").toBool());
        // Every pane shows its own, selected or not, and says so to a screen reader.
        QTRY_VERIFY_WITH_TIMEOUT(paneStars(0) == 4 && paneStars(1) == 2 && paneStars(2) == -1, kWait);
        QVERIFY(showsInPane(1, "gridPick") && showsInPane(1, "gridLabel") && !showsInPane(0, "gridPick") && !showsInPane(2, "gridLabel"));
        QVERIFY2(spoken(pane(0)).endsWith("Rated 4 of 5"), qPrintable(spoken(pane(0)))); QVERIFY2(spoken(pane(1)).endsWith("Rated 2 of 5, Picked, Red label"), qPrintable(spoken(pane(1))));
        QVERIFY2(spoken(pane(2)).endsWith("Rejected"), qPrintable(spoken(pane(2))));
        QVERIFY2(barAndFeedback().isEmpty(), qPrintable(barAndFeedback()));
        QTRY_VERIFY_WITH_TIMEOUT(isWritten(photos[2]), kWait); // or both keys become one write, which has nothing to say
        press(Qt::Key_U); QTRY_VERIFY_WITH_TIMEOUT(!showsInPane(2, "compareRating"), kWait);
        // No other photo came into the window, and the one that isn't compared has nothing.
        QVERIFY(flag(*h, "comparing")); QCOMPARE(h->viewer.filePath(), photos[0]); QCOMPARE(h->viewer.compare()->property("photoCount").toInt(), 3);
        QVERIFY(allWritten(media));
        for (int i = 0; i < 3; ++i) QCOMPARE(qMax(0, inFile(photos[i])), stars()[i]);
        QCOMPARE(sidecars(media), QStringList({"p1.png.xmp", "p2.png.xmp", "p3.png.xmp"}));
        press(Qt::Key_Escape); QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "comparing") && shownPath() == photos[0], kWait);
        QCOMPARE(shownStars(), 4); QMetaObject::invokeMethod(h->window, "wakeHud"); QTRY_VERIFY_WITH_TIMEOUT(part("cullingBar")->isVisible(), kWait);
        QVERIFY(media.untouched());
    }
    // What a key did is said for a moment. That is about a photo from before, so it isn't said over the compared ones, nor after them.
    void aMarkFromBeforeIsntSaidInAComparison() {
        Photos media(3); QVERIFY(openPhotos(media));
        QVERIFY(culling->mark("rate-2", {media.path(2)})); // not the photo on the canvas, so the bar alone can't say it
        auto* feedback = part("cullingFeedback");
        QTRY_VERIFY_WITH_TIMEOUT(feedback->isVisible(), kWait);
        QVERIFY(QMetaObject::invokeMethod(h->object("compareFlow"), "begin", Q_ARG(QVariant, QStringList({media.path(0), media.path(1)}))));
        QVERIFY(flag(*h, "comparing"));
        QVERIFY2(barAndFeedback().isEmpty(), qPrintable(barAndFeedback())); // at once, and not when it has faded out
        QMetaObject::invokeMethod(h->viewer.compare(), "end");
        QVERIFY(!flag(*h, "comparing"));
        QVERIFY2(!feedback->property("wanted").toBool(), qPrintable(barAndFeedback()));
        QVERIFY(allWritten(media)); QVERIFY(media.untouched());
    }
    // The marks of photos that nobody selected, from a folder that isn't open, in a sidecar and inside a photo.
    void everyPaneShowsItsMarks() {
        Photos media(2), other(2); QVERIFY(openPhotos(media));
        QVERIFY(writeAll(other.dir.filePath("p2.xmp"), contentOf(QStringLiteral(GLANCELOT_XMP_SAMPLES "/lightroom-attributes-handwritten.xmp"))));
        const QString rated = other.dir.filePath("rated.jpg");
        { QImage image(kPhoto, QImage::Format_RGB32); image.fill(Qt::darkCyan); QVERIFY(image.save(rated, "JPEG")); }
        Exif exif; exif.rating = 3;
        QVERIFY(writeAll(rated, contentOf(rated).insert(2, exifSegment(exif)))); // after the two bytes that begin the file
        QVERIFY(compared({media.path(0), other.path(1), rated, other.path(0)}));
        QTRY_VERIFY_WITH_TIMEOUT(paneStars(1) == 4 && paneStars(2) == 3, kWait);
        QVERIFY(paneStars(0) == 0 && paneStars(3) == 0 && !showsInPane(0, "compareMarks"));
        press(Qt::Key_Right); QTRY_COMPARE_WITH_TIMEOUT(shownPath(), other.path(1), kWait);
        WAIT_FIRST_KEY(*h, "1"); press(Qt::Key_1);
        QTRY_COMPARE_WITH_TIMEOUT(paneStars(1), 1, kWait);
        QCOMPARE(paneStars(2), 3);
        QTRY_VERIFY_WITH_TIMEOUT(isWritten(other.path(1)), kWait);
        QCOMPARE(inFile(other.path(1)), 1);
        QVERIFY(media.untouched() && other.untouched());
    }
    // In any size the marks leave the name its room and stay inside the pane's caption.
    void theMarksFitThePanes_data() {
        QTest::addColumn<QSize>("size"); QTest::addColumn<double>("text"); QTest::addColumn<bool>("rtl"); QTest::addColumn<bool>("narrow");
        for (const bool rtl : {false, true}) for (const double text : {1.0, 2.0}) {
            const QString rest = QString("text %1%2").arg(text).arg(rtl ? ", right to left" : "");
            for (const QSize size : {kLarge, kSmall}) QTest::newRow(qPrintable(QString("%1 wide, %2").arg(size.width()).arg(rest))) << size << text << rtl << false;
            QTest::newRow(qPrintable("narrow, " + rest)) << kLarge << text << rtl << true; // as beside open panels
        }
    }
    void theMarksFitThePanes() {
        QFETCH(QSize, size); QFETCH(double, text); QFETCH(bool, rtl); QFETCH(bool, narrow);
        const auto back = qScopeGuard([] { QGuiApplication::setLayoutDirection(Qt::LeftToRight); });
        QGuiApplication::setLayoutDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
        Photos media(4); QVERIFY(openPhotos(media));
        const QStringList photos{media.path(0), media.path(1), media.path(2), media.path(3)};
        for (const char* mark : {"rate-5", "flag-pick", "label-yellow"}) QVERIFY(culling->mark(mark, photos));
        h->viewer.setTextScale(text); h->window->resize(size);
        QVERIFY(compared(photos));
        const auto problem = [&]() -> QString {
            if (h->window->size() != size) return "the window hasn't its size";
            for (int i = 0; i < 4; ++i) {
                const QRectF all = place(pane(i)), photo = place(within(pane(i), "compareCanvas")), name = place(within(pane(i), "compareName"));
                if (name.width() < 24 || !all.contains(name)) return QString("the name in pane %1 has %2").arg(i).arg(name.width());
                if (!all.contains(place(within(pane(i), "compareRemove")))) return QString("the button of pane %1 is outside").arg(i);
                if (all.width() >= 200 && text < 2 && !showsInPane(i, "compareMarks")) return QString("no marks in pane %1").arg(i);
                if (!showsInPane(i, "compareMarks")) continue;
                for (const char* mark : {"compareRating", "gridPick", "gridLabel"}) {
                    const QRectF box = place(within(pane(i), mark));
                    if (!all.contains(box) || box.intersects(photo) || box.intersects(name) || box.intersects(place(within(pane(i), "compareRemove")))) return QString("%1 in pane %2").arg(mark).arg(i);
                }
            }
            return {};
        };
        QString last; if (!narrow && !QTest::qWaitFor([&] { last = problem(); return last.isEmpty(); }, kWait)) QFAIL(qPrintable(last));
        if (narrow) QTRY_VERIFY_WITH_TIMEOUT(within(pane(3), "compareRating") && within(pane(3), "compareRating")->property("rating").toInt() == 5, kWait); // the marks are read
        for (const int width : {200, 180, 160, 140, 120}) {
            if (!narrow) break;
            part("compareView")->setWidth(2 * width + 4);
            const auto fits = [&] { last = place(pane(0)).width() > width + 1 ? QString("the pane is too wide") : problem(); return last.isEmpty(); };
            if (!QTest::qWaitFor(fits, kWait)) QFAIL(qPrintable(QString("%1 wide: %2").arg(width).arg(last)));
            if (width == 120) QVERIFY(!showsInPane(0, "compareMarks"));
        }
        QTRY_VERIFY_WITH_TIMEOUT(spoken(pane(3)).endsWith("Yellow label"), kWait);
        QVERIFY2(spoken(pane(3)).endsWith("Rated 5 of 5, Picked, Yellow label"), qPrintable(spoken(pane(3))));
        QVERIFY(allWritten(media));
    }
    void theBarWorksWithThePointer() {
        Photos media(3); QVERIFY(openPhotos(media));
        press(Qt::Key_U);                              // any key brings the window's controls
        QTRY_VERIFY_WITH_TIMEOUT(part("cullingBar")->isVisible(), kWait);
        QCOMPARE(spoken(part("cullingStar3")), QString("Rate 3 stars")); QCOMPARE(spoken(part("cullingBar")), QString("Rating and sorting"));
        click("cullingStar3");
        QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 3, kWait);
        QCOMPARE(spoken(part("cullingStar3")), QString("Remove the stars"));
        QVERIFY(part("cullingStar1")->property("solid").toBool() && !part("cullingStar4")->property("solid").toBool());
        click("cullingStar3");
        QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 0, kWait);
        click("cullingPick");
        QTRY_VERIFY_WITH_TIMEOUT(culling->shown().value("picked").toBool() && part("cullingPick")->property("selected").toBool(), kWait);
        click("cullingReject");
        QTRY_VERIFY_WITH_TIMEOUT(culling->shown().value("rejected").toBool() && !part("cullingPick")->property("selected").toBool(), kWait);
        click("cullingReject");
        QTRY_VERIFY_WITH_TIMEOUT(!culling->shown().value("rejected").toBool(), kWait);
        click("cullingLabel-green");
        QTRY_COMPARE_WITH_TIMEOUT(culling->shown().value("labelId").toString(), QString("green"), kWait);
        click("cullingLabel-green");
        QTRY_COMPARE_WITH_TIMEOUT(culling->shown().value("labelId").toString(), QString(), kWait);
        QVERIFY(h->canvas()->hasActiveFocus());        // the keys stay with the photo
        click("cullingAdvanceButton");
        QTRY_VERIFY_WITH_TIMEOUT(culling->advance(), kWait);
        click("cullingStar2");
        QTRY_COMPARE_WITH_TIMEOUT(shownPath(), media.path(1), kWait);
        QCOMPARE(marks(media.path(0), "rating").toInt(), 2);
        click("cullingNextUnreviewed");
        QTRY_COMPARE_WITH_TIMEOUT(shownPath(), media.path(2), kWait);
        QVERIFY(allWritten(media));
        QVERIFY(media.untouched());
    }
    void theBarHidesWithTheOtherControls() {
        Photos media(2); QVERIFY(openPhotos(media));
        auto* bar = part("cullingBar"); auto* feedback = part("cullingFeedback"); QVERIFY(bar && feedback);
        press(Qt::Key_U); QTRY_VERIFY_WITH_TIMEOUT(bar->isVisible(), kWait);
        h->window->setProperty("hudVisible", false); QTRY_VERIFY_WITH_TIMEOUT(!bar->isVisible(), kWait);
        h->window->setProperty("hudVisible", true); QTRY_VERIFY_WITH_TIMEOUT(bar->isVisible(), kWait);
        // Without any controls, a key still says what it did.
        h->window->setProperty("focusMode", true); QTRY_VERIFY_WITH_TIMEOUT(!bar->isVisible(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!feedback->isVisible(), kWait);
        focusCanvas(*h);
        press(Qt::Key_3);
        QTRY_VERIFY_WITH_TIMEOUT(feedback->isVisible(), kWait); QCOMPARE(feedback->property("text").toString(), QString("3 stars"));
        QTRY_VERIFY_WITH_TIMEOUT(!feedback->isVisible(), kWait); // and goes by itself
        h->window->setProperty("focusMode", false); QTRY_VERIFY_WITH_TIMEOUT(bar->isVisible(), kWait);
        h->viewer.trigger("grid"); QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "gridMode") && !bar->isVisible(), kWait);
        QVERIFY(allWritten(media));
    }
    void theBarFits_data() {
        QTest::addColumn<QSize>("size"); QTest::addColumn<double>("text"); QTest::addColumn<bool>("large"); QTest::addColumn<bool>("contrast"); QTest::addColumn<int>("rows");
        QTest::newRow("usual") << kLarge << 1.0 << false << false << 1;
        QTest::newRow("smallest window") << kSmall << 1.0 << false << false << 2; // with the tag's button the count has no room beside the marks
        QTest::newRow("smallest window, 200 % text") << kSmall << 2.0 << false << false << 4;
        QTest::newRow("smallest window, 200 % text, large controls, high contrast") << kSmall << 2.0 << true << true << 4;
    }
    void theBarFits() {
        QFETCH(QSize, size); QFETCH(double, text); QFETCH(bool, large); QFETCH(bool, contrast); QFETCH(int, rows);
        Photos media(2); QVERIFY(openPhotos(media));
        h->viewer.setTextScale(text); h->viewer.setLargeTargets(large); h->viewer.setHighContrast(contrast); h->window->resize(size);
        press(Qt::Key_6); press(Qt::Key_P);
        QTRY_VERIFY_WITH_TIMEOUT(part("cullingBar")->isVisible() && h->window->contentItem()->width() == size.width(), kWait);
        QTest::mouseMove(h->window, sceneCenter(part("cullingBar"))); // under the pointer it doesn't hide, however slow the rest is
        QTRY_VERIFY_WITH_TIMEOUT(part("cullingBar")->parentItem()->property("inUse").toBool(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(culling->progressKnown() && !culling->counting(), kWait);
        h->window->grabWindow();                       // the rows are laid out
        const QRectF bar = place(part("cullingBar")), window({0, 0}, QSizeF(size));
        QVERIFY(window.contains(bar)); QVERIFY2(bar.height() < 0.6 * size.height(), qPrintable(QString::number(bar.height())));
        QList<QRectF> taken;
        for (const char* name : {"cullingStar1", "cullingStar5", "cullingPick", "cullingReject", "cullingTag", "cullingLabel-red", "cullingLabel-yellow", "cullingLabel-green", "cullingLabel-blue", "cullingNextUnreviewed", "cullingAdvanceButton"}) {
            auto* button = part(name); QVERIFY2(button && button->isVisible(), name);
            const QRectF where = place(button);
            QVERIFY2(bar.contains(where), name); QVERIFY2(where.width() >= (large ? 44 : 24) && where.height() >= (large ? 44 : 24), name);
            QVERIFY2(!spoken(button).isEmpty(), name);
            for (const QRectF& other : taken) QVERIFY2(!other.adjusted(0.5, 0.5, -0.5, -0.5).intersects(where), name);
            taken << where;
        }
        QList<qreal> lines; // one row where there is room, and never more than the bar counts on
        for (const QRectF& where : taken) if (std::none_of(lines.cbegin(), lines.cend(), [&](qreal y) { return qAbs(y - where.y()) < 1; })) lines << where.y();
        QVERIFY2(lines.size() <= rows, qPrintable(QString("%1 rows").arg(lines.size())));
        auto* toast = part("statusToast");
        QVERIFY(!toast->isVisible() || place(toast).top() >= place(part("topBar")).bottom()); // no room, no note
        QVERIFY(allWritten(media));
    }
    // With large text a low window has no room above the bar. What a key did is then said inside it, and no panel and no button is under it.
    void theAnswerToAMarkHasItsPlace() {
        Photos media(3); QVERIFY(openPhotos(media));
        auto* timer = h->object("cullingFeedbackTimer"); auto* said = part("cullingFeedback"); auto* bar = part("cullingBar"); QVERIFY(timer && said && bar);
        const QVariant before = timer->property("interval");
        const auto back = qScopeGuard([&] {
            QMetaObject::invokeMethod(timer, "stop"); timer->setProperty("interval", before);
            h->viewer.setMetadataVisible(false); h->viewer.setFilmstripVisible(false);
        });
        timer->setProperty("interval", 10 * kWait); // one answer for all sizes
        h->viewer.setTextScale(2); h->viewer.setFilmstripVisible(true);
        QVERIFY(culling->mark("rate-3", {media.path(2)})); // not the photo on the canvas, so the bar alone can't say it
        QTRY_VERIFY_WITH_TIMEOUT(said->isVisible(), kWait);
        QStringList wrong; int inside = 0, above = 0;
        for (const bool details : {false, true}) for (int height = 360; height <= 520; height += 20) {
            h->viewer.setMetadataVisible(details); h->window->resize(540, height);
            QTRY_VERIFY_WITH_TIMEOUT(h->window->size() == QSize(540, height) && part("metadataHud")->isVisible() == details, kWait);
            QMetaObject::invokeMethod(h->window, "wakeHud");
            for (int i = 0; i < 3; ++i) { QCoreApplication::processEvents(); h->window->grabWindow(); }
            const QRectF box = place(said);
            const QString when = QString("540x%1%2: ").arg(height).arg(details ? " with the details" : "");
            if (!said->isVisible()) { wrong << when + "nothing is said"; continue; }
            if (bar->isVisible()) ++(place(bar).contains(box.center()) ? inside : above);
            QStringList others{"topBar", "filmstrip"}; if (details) others << "metadataHud";
            for (const QString& name : others) if (const QRectF shared = box.intersected(place(part(name.toLatin1().constData()))); shared.width() > 1 && shared.height() > 1) wrong << when + "over " + name;
            if (!bar->isVisible()) continue;
            for (const char* name : {"cullingStar1", "cullingStar5", "cullingTag", "cullingLabel-red", "cullingLabel-blue", "cullingNextUnreviewed", "cullingAdvanceButton"}) {
                if (!part(name)->isVisible()) continue;
                const QRectF button = place(part(name)), shared = box.intersected(button).adjusted(2, 2, -2, -2); // the text is a little higher than a row, and may reach into the gap
                if (shared.width() > 0 && shared.height() > 0) wrong << when + "over " + name;
                if (!place(bar).contains(button)) wrong << when + name + " isn't inside the bar";
            }
        }
        QVERIFY2(wrong.isEmpty(), qPrintable(wrong.join("; ")));
        QVERIFY2(inside > 0 && above > 0, qPrintable(QString("%1 inside, %2 above").arg(inside).arg(above))); // or it looked at one place only
        QVERIFY(allWritten(media));
    }
    // The shown mark goes back, and the notice names the photo.
    void aMarkThatCantBeRecordedIsTakenBack() {
        Photos media(2); QVERIFY(openPhotos(media));
        mutation_journal::install(nullptr);
        const auto again = qScopeGuard([this] { installJournal(); });
        press(Qt::Key_5);
        QTRY_VERIFY_WITH_TIMEOUT(canvasNotice().contains("p1.png") && canvasNotice().contains("can't record this change"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(shownStars() <= 0, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(place(part("deleteNotice")).bottom() <= place(part("cullingBar")).top(), kWait); // the bar stays usable
        QVERIFY(!part("statusToast")->isVisible());
        QCOMPARE(sidecars(media), QStringList()); QVERIFY(media.untouched());
    }
    // One notice stays for all of them, above the photo, until it is closed.
    void eachMarkThatWasTakenBackIsAccountedFor() {
        Photos media(3); QVERIFY(openPhotos(media));
        mutation_journal::install(nullptr);
        const auto again = qScopeGuard([this] { installJournal(); });
        auto* flow = h->object("deleteFlow");
        const auto kept = [flow] { return flow->property("keptNotice").toString(); };
        press(Qt::Key_5);
        QTRY_VERIFY2_WITH_TIMEOUT(kept().startsWith("The mark for p1.png wasn't saved."), qPrintable(kept()), kWait);
        QCOMPARE(flow->property("keptKind").toString(), QString("alert")); QCOMPARE(flow->property("noticeText").toString(), QString());
        for (int photo = 1; photo < 3; ++photo) {      // the one before is told already
            h->viewer.next();
            QTRY_VERIFY_WITH_TIMEOUT(h->viewer.imageReady() && shownPath() == media.path(photo), kWait);
            press(Qt::Key_3);
            QTRY_VERIFY2_WITH_TIMEOUT(kept().startsWith(photo == 1 ? "The marks for p1.png and 1 other photo weren't saved." : "The marks for p1.png and 2 other photos weren't saved."), qPrintable(kept()), kWait);
        }
        QMetaObject::invokeMethod(flow, "closeNotice");
        QCOMPARE(kept(), QString());                   // it was one notice
        press(Qt::Key_4);
        QTRY_VERIFY2_WITH_TIMEOUT(kept().startsWith("The mark for p3.png wasn't saved."), qPrintable(kept()), kWait); // what was closed doesn't come back
        QVERIFY(allWritten(media)); QVERIFY(media.untouched());
    }
    // The marks are for the photo, the grid and the filmstrip. Where a name is typed or a folder is chosen, their keys mark nothing.
    void theMarksStayWithThePhotos_data() {
        QTest::addColumn<bool>("grid"); QTest::addColumn<QString>("where"); QTest::addColumn<bool>("types");
        for (const bool grid : {false, true}) {
            const char* view = grid ? "grid" : "photo";
            QTest::addRow("the folder tree, beside the %s", view) << grid << "folderList" << false;
            QTest::addRow("the favorites, beside the %s", view) << grid << "favoritesList" << false;
            QTest::addRow("the address, beside the %s", view) << grid << "folderAddress" << true;
        }
        QTest::newRow("the name filter") << true << "gridFilterInput" << true;
    }
    void theMarksStayWithThePhotos() {
        QFETCH(bool, grid); QFETCH(QString, where); QFETCH(bool, types);
        Photos media(3);
        h->favorites.addFavorite(media.dir.path());
        h->viewer.setTreeVisible(true); h->viewer.setTreePinned(true);
        const auto restore = qScopeGuard([&] { h->favorites.removeFavorite(media.dir.path()); h->viewer.setTreePinned(false); h->viewer.setTreeVisible(false); });
        QVERIFY(grid ? openGrid(media, 3) : openPhotos(media));
        if (grid) { h->fileGrid.selectAll(); QCOMPARE(h->fileGrid.selectedCount(), 3); }
        if (where == "gridFilterInput") press(Qt::Key_F, Qt::ControlModifier);
        auto* item = part(where.toUtf8().constData()); QVERIFY(item); QTRY_VERIFY_WITH_TIMEOUT(item->isVisible(), kWait);
        if (!item->hasActiveFocus()) item->forceActiveFocus(Qt::TabFocusReason);
        QTRY_VERIFY_WITH_TIMEOUT(item->hasActiveFocus(), kWait);
        if (where != "gridFilterInput") QTRY_COMPARE_WITH_TIMEOUT(h->window->property("focusRegion").toString(), QString("tree"), kWait);
        QSignalSpy marked(culling, &CullingController::marked), none(culling, &CullingController::noneUnreviewed), found(culling, &CullingController::unreviewedFound);
        const QString photo = h->viewer.filePath();
        for (const int key : {Qt::Key_2, Qt::Key_0, Qt::Key_6, Qt::Key_X, Qt::Key_P, Qt::Key_N}) press(key);
        if (types) { const QString text = item->property("text").toString(); QVERIFY2(text.endsWith("206xpn"), qPrintable(text)); }
        QVERIFY(!culling->saving()); QCOMPARE(h->viewer.filePath(), photo);
        if (types) press(Qt::Key_Escape);              // takes the text back
        if (grid) QTRY_COMPARE_WITH_TIMEOUT(h->fileGrid.count(), 3, kWait);
        auto* back = grid ? part("photoGridView") : h->canvas();
        back->forceActiveFocus(Qt::TabFocusReason);
        QTRY_COMPARE_WITH_TIMEOUT(h->window->property("focusRegion").toString(), QString(grid ? "grid" : "canvas"), kWait);
        if (grid) QMetaObject::invokeMethod(h->object("photoGrid"), "select", Q_ARG(QVariant, h->fileGrid.rowOf(media.path(0))), Q_ARG(QVariant, QVariant()));
        press(Qt::Key_3);                              // and here they work
        QTRY_COMPARE_WITH_TIMEOUT(marked.size(), 1, kWait);
        QVERIFY2(marked[0][0].toString().startsWith("3"), qPrintable(marked[0][0].toString()));
        QCOMPARE(none.size() + found.size(), 0);
        QVERIFY(allWritten(media)); QCOMPARE(inFile(media.path(0)), 3); QCOMPARE(inFile(media.path(1)), -100); QVERIFY(media.untouched());
    }
    void theFilmstripTakesTheMarksToo() {
        Photos media(3); QVERIFY(openPhotos(media));
        h->viewer.setFilmstripVisible(true); h->window->setProperty("hudVisible", true);
        const auto restore = qScopeGuard([this] { h->viewer.setFilmstripVisible(false); });
        auto* strip = part("filmstripList"); QVERIFY(strip); QTRY_VERIFY_WITH_TIMEOUT(strip->isVisible(), kWait);
        strip->forceActiveFocus(Qt::TabFocusReason);
        QTRY_VERIFY_WITH_TIMEOUT(strip->hasActiveFocus(), kWait);
        press(Qt::Key_3);
        QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 3, kWait);
        QVERIFY(allWritten(media));
    }
    // The advice for marks that contradict each other is there for the keyboard too, and goes when they are settled.
    void theConflictSignWorksWithTheKeyboard() {
        Photos media(1);
        QVERIFY(writeAll(media.path(0) + ".xmp", contentOf(QStringLiteral(GLANCELOT_XMP_SAMPLES "/darktable-list-handwritten.xmp"))));
        QVERIFY(writeAll(media.dir.filePath("p1.xmp"), contentOf(QStringLiteral(GLANCELOT_XMP_SAMPLES "/lightroom-attributes-handwritten.xmp"))));
        QVERIFY(openPhotos(media));
        h->window->setProperty("hudVisible", true);
        auto* sign = part("cullingConflict"); QVERIFY(sign); QTRY_VERIFY_WITH_TIMEOUT(sign->isVisible(), kWait);
        QVERIFY2(spoken(sign).contains("contradict each other"), qPrintable(spoken(sign)));
        sign->forceActiveFocus(Qt::TabFocusReason);
        QTRY_VERIFY_WITH_TIMEOUT(sign->hasActiveFocus(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(QQmlProperty(sign, "ToolTip.visible", qmlContext(sign)).read().toBool(), kWait);
        press(Qt::Key_Return);
        QTRY_VERIFY2_WITH_TIMEOUT(canvasNotice().contains("contradict each other"), qPrintable(canvasNotice()), kWait);
        for (const int key : {Qt::Key_2, Qt::Key_P, Qt::Key_6}) press(key);
        QTRY_VERIFY_WITH_TIMEOUT(!sign->isVisible(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(h->canvas()->hasActiveFocus(), kWait); // the keyboard isn't left on a sign that has gone
        QVERIFY(allWritten(media)); QVERIFY(media.untouched());
    }
    // The list has the marks too, inside their row at every text size.
    void theListShowsTheMarksInTheRow() {
        Photos media(3); QVERIFY(openGrid(media, 3));
        auto* grid = h->object("photoGrid"); grid->setProperty("details", true);
        const auto restore = qScopeGuard([&] { grid->setProperty("details", false); });
        for (const char* id : {"rate-4", "flag-pick", "label-green"}) QVERIFY(culling->mark(id, {media.path(0)}));
        for (const double text : {1.0, 2.0}) {
            h->viewer.setTextScale(text);
            const auto inside = [&](const char* name) {
                auto* row = tile(media.path(0)); auto* mark = row ? within(row, name) : nullptr;
                return mark && mark->isVisible() && place(row).contains(place(mark));
            };
            QTRY_VERIFY_WITH_TIMEOUT(inside("gridMarks"), kWait);
            QTRY_VERIFY_WITH_TIMEOUT(inside("gridRatingBadge"), kWait);
        }
        QVERIFY(allWritten(media));
    }
    void theSettingIsInBrowsing() {
        QMetaObject::invokeMethod(h->object("settingsDialog"), "openSection", Q_ARG(QVariant, "browsing"), Q_ARG(QVariant, false));
        QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "modalOpen"), kWait);
        QQuickItem* row = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((row = h->object("settingsDialog")->findChild<QQuickItem*>("cullingAdvance")) && row->isVisible(), kWait);
        QVERIFY(!row->property("checked").toBool());
        // The dialog gives its focus to the list of sections a moment after it opens, and that must not come between.
        auto* nav = h->window->findChild<QQuickItem*>("settingsNav"); QVERIFY(nav);
        const auto inNav = [&] { for (auto* at = h->window->activeFocusItem(); at; at = at->parentItem()) if (at == nav) return true; return false; };
        QTRY_VERIFY_WITH_TIMEOUT(h->object("settingsDialog")->property("opened").toBool() && inNav(), kWait);
        row->forceActiveFocus(Qt::TabFocusReason); QTRY_VERIFY_WITH_TIMEOUT(row->hasActiveFocus(), kWait);
        press(Qt::Key_Space);
        QTRY_VERIFY_WITH_TIMEOUT(culling->advance(), kWait);
        QMetaObject::invokeMethod(h->object("settingsDialog"), "close");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen"), kWait);
    }
    void theReferenceWindowHasTheNewKey() {
        Photos media(2); QVERIFY(openPhotos(media));
        h->viewer.trigger("reference-pin");
        const auto close = qScopeGuard([this] { h->viewer.trigger("reference-close"); h->window->requestActivate(); }); // also after a failure
        auto* canvas = h->window->findChild<ImageCanvas*>("referenceCanvas"); QVERIFY(canvas);
        QTRY_VERIFY_WITH_TIMEOUT(canvas->window() && canvas->window()->isVisible(), kWait);
        // isActive() is true for it as soon as the main window is active, and then the keys still go there.
        canvas->window()->requestActivate(); QTRY_VERIFY_WITH_TIMEOUT(canvas->hasActiveFocus() && QGuiApplication::focusWindow() == canvas->window(), kWait);
        const QString fit = canvas->fitMode(); QVERIFY(fit != "actual");
        const QString main = h->canvas()->fitMode();
        for (const auto key : {Qt::Key_1, Qt::Key_X, Qt::Key_6}) QTest::keyClick(canvas->window(), key);
        QCOMPARE(canvas->fitMode(), fit);
        QTest::keyClick(canvas->window(), Qt::Key_1, Qt::ControlModifier);
        QTRY_COMPARE_WITH_TIMEOUT(canvas->fitMode(), QString("actual"), kWait);
        QTest::keyClick(canvas->window(), Qt::Key_F);
        QTRY_COMPARE_WITH_TIMEOUT(canvas->fitMode(), fit, kWait);
        // None of these keys reached the photo in the main window.
        QCOMPARE(h->canvas()->fitMode(), main);
        QVERIFY(shownStars() <= 0 && !culling->shown().value("rejected").toBool() && !culling->saving());
        QTest::keyClick(canvas->window(), Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(h->viewer.property("referenceName").toString().isEmpty(), kWait);
    }
    // With the keyboard on a button of the top bar: what presses the button doesn't mark, what doesn't press it still does. And no key
    // marks behind a dialog.
    void aButtonKeepsItsKeys_data() {
        QTest::addColumn<int>("key"); QTest::addColumn<QString>("pick");
        QTest::newRow("Space, the key of an animation") << int(Qt::Key_Space) << QString();
        QTest::newRow("Return, given to a mark") << int(Qt::Key_Return) << QString("Return");
    }
    void aButtonKeepsItsKeys() {
        QFETCH(int, key); QFETCH(QString, pick);
        Photos media(2); QVERIFY(openPhotos(media));
        const auto restore = qScopeGuard([&] { if (!pick.isEmpty()) h->viewer.resetBindings(); });
        if (!pick.isEmpty()) {
            QVERIFY(h->viewer.setBinding("flag-pick", pick)); WAIT_FIRST_KEY(*h, pick);
            press(key); QTRY_VERIFY_WITH_TIMEOUT(culling->shown().value("picked").toBool(), kWait); // on the photo it marks
            press(Qt::Key_U); QTRY_VERIFY_WITH_TIMEOUT(!culling->shown().value("picked").toBool(), kWait);
        }
        h->window->setProperty("hudVisible", true);
        auto* button = part("settingsButton"); QVERIFY(button); QTRY_VERIFY_WITH_TIMEOUT(button->isVisible(), kWait);
        button->forceActiveFocus(Qt::TabFocusReason); QTRY_VERIFY_WITH_TIMEOUT(button->hasActiveFocus() && button->property("visualFocus").toBool(), kWait);
        press(Qt::Key_X); QTRY_VERIFY_WITH_TIMEOUT(culling->shown().value("rejected").toBool(), kWait);
        press(Qt::Key_U); QTRY_VERIFY_WITH_TIMEOUT(!culling->shown().value("rejected").toBool(), kWait);
        press(Qt::Key_3); QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 3, kWait);
        QVERIFY(button->hasActiveFocus() && !flag(*h, "modalOpen"));
        QSignalSpy marked(culling, &CullingController::marked);
        press(key);
        QTRY_VERIFY_WITH_TIMEOUT(h->object("settingsDialog")->property("opened").toBool(), kWait);
        for (const int mark : {Qt::Key_X, Qt::Key_P, Qt::Key_5, Qt::Key_6, Qt::Key_0}) press(mark);
        QCOMPARE(marked.size(), 0); QCOMPARE(shownStars(), 3); QVERIFY(!culling->shown().value("picked").toBool());
        QMetaObject::invokeMethod(h->object("settingsDialog"), "close");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen"), kWait);
        QVERIFY(allWritten(media));
    }
    // Ctrl+1, and Ctrl goes up first: Windows repeats the key as a plain 1, and Qt calls that a new press. It marks nothing until the key
    // has been up once.
    void aHeldKeyMarksNothingWithoutItsModifier_data() {
        QTest::addColumn<int>("held"); QTest::addColumn<Qt::KeyboardModifiers>("modifier"); QTest::addColumn<int>("plain"); QTest::addColumn<int>("scanCode");
        QTest::newRow("a digit after Ctrl") << int(Qt::Key_1) << Qt::KeyboardModifiers(Qt::ControlModifier) << int(Qt::Key_1) << 0x02;
        QTest::newRow("a digit after Shift") << int(Qt::Key_Exclam) << Qt::KeyboardModifiers(Qt::ShiftModifier) << int(Qt::Key_1) << 0x02;
        QTest::newRow("the pick after Ctrl") << int(Qt::Key_P) << Qt::KeyboardModifiers(Qt::ControlModifier) << int(Qt::Key_P) << 0x19;
        QTest::newRow("a label after Shift") << int(Qt::Key_Asterisk) << Qt::KeyboardModifiers(Qt::ShiftModifier) << int(Qt::Key_8) << 0x09;
        QTest::newRow("without a scan code") << int(Qt::Key_P) << Qt::KeyboardModifiers(Qt::ControlModifier) << int(Qt::Key_P) << 0;
    }
    void aHeldKeyMarksNothingWithoutItsModifier() {
        QFETCH(int, held); QFETCH(Qt::KeyboardModifiers, modifier); QFETCH(int, plain); QFETCH(int, scanCode);
        Photos media(3); QVERIFY(openPhotos(media));
        culling->setAdvance(true);
        const auto up = qScopeGuard([&] { keyUp(plain, quint32(scanCode)); });
        const QString text = QChar(plain);
        QSignalSpy marked(culling, &CullingController::marked);
        keyDown(held, modifier, quint32(scanCode), QString());
        QVERIFY(keyDown(plain, Qt::NoModifier, quint32(scanCode), text)); // it reached the shortcut, which did nothing
        QCOMPARE(marked.size(), 0); QCOMPARE(h->viewer.filePath(), media.path(0));
        keyUp(plain, quint32(scanCode));
        QVERIFY(keyDown(plain, Qt::NoModifier, quint32(scanCode), text));
        QCOMPARE(marked.size(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(h->viewer.filePath(), media.path(1), kWait);
        QVERIFY(allWritten(media));
    }
    // The release went to another window, or nowhere. The key works again.
    void aKeyDoesntStayDownWhenTheWindowChanges() {
        Photos media(1); QVERIFY(openPhotos(media));
        QSignalSpy marked(culling, &CullingController::marked);
        QVERIFY(keyDown(Qt::Key_2, Qt::NoModifier, 0x03, "2")); QCOMPARE(marked.size(), 1);
        QVERIFY(keyDown(Qt::Key_2, Qt::NoModifier, 0x03, "2")); QCOMPARE(marked.size(), 1);
        {   QWindow other; other.resize(100, 100); other.show(); other.requestActivate();
            QTRY_VERIFY_WITH_TIMEOUT(QGuiApplication::focusWindow() == &other, kWait);
        }
        h->window->requestActivate();
        QTRY_VERIFY_WITH_TIMEOUT(QGuiApplication::focusWindow() == h->window && shortcutReady(*h, "firstKeys", QStringLiteral("2")), kWait);
        QVERIFY(keyDown(Qt::Key_2, Qt::NoModifier, 0x03, "2")); QCOMPARE(marked.size(), 2);
        keyUp(Qt::Key_2, 0x03);
        QVERIFY(allWritten(media));
    }
    // The marks are saved, and the drive reported an error: that stays until it is closed, above the bar.
    void aWordAboutTheDriveStays() {
        Photos media(1); QVERIFY(openPhotos(media));
        auto* flow = h->object("deleteFlow");
        const QString text = "Your change is saved, but the drive reported an error.";
        emit culling->notice(text, true, true);
        QCOMPARE(flow->property("keptNotice").toString(), text); QCOMPARE(flow->property("keptKind").toString(), QString("warning"));
        QCOMPARE(flow->property("noticeText").toString(), QString()); // not a short one, which would go by itself
        auto* notice = part("deleteNotice"); auto* bar = part("cullingBar"); QVERIFY(notice && bar);
        QTRY_VERIFY_WITH_TIMEOUT(notice->isVisible() && bar->isVisible() && place(notice).bottom() <= place(bar).top(), kWait);
        QVERIFY(!part("statusToast")->isVisible());
    }
    // A photo with two sidecars, of which only one has stars. They stay different behind a rejection, and that is no reason to hide it.
    void aRejectionShowsWithTwoSidecars() {
        Photos media(2);
        const QByteArray plain = "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
                                 "<rdf:Description rdf:about=\"\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\" dc:format=\"image/png\"/></rdf:RDF></x:xmpmeta>";
        QVERIFY(writeAll(media.path(0) + ".xmp", contentOf(QStringLiteral(GLANCELOT_XMP_SAMPLES "/lightroom-attributes-handwritten.xmp"))));
        QVERIFY(writeAll(media.dir.filePath("p1.xmp"), plain));
        QVERIFY(openPhotos(media));
        QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 4, kWait);
        QVERIFY(!marks(media.path(0), "conflicting").toBool());
        press(Qt::Key_X);
        QTRY_VERIFY_WITH_TIMEOUT(isWritten(media.path(0)) && !culling->saving(), kWait);
        QVERIFY(culling->shown().value("rejected").toBool());
        QVERIFY(!marks(media.path(0), "conflicting").toBool());
        QCOMPARE(inFile(media.path(0)), -1);
        h->viewer.trigger("grid");
        QTRY_VERIFY_WITH_TIMEOUT(tile(media.path(0)) && tileStars(media.path(0)) == -1, kWait);
        QVERIFY(!showsOnTile(media.path(0), "gridConflict")); QVERIFY(media.untouched());
    }
    // Log-off and shutdown while marks are being written: the answer is no, at once and each time. The window takes keys and can be
    // closed as before. With nothing to save, the session may end.
    void theEndOfTheSessionIsPutOff() {
        Photos media(2); QVERIFY(openPhotos(media));
        QVERIFY(!systemIsToldNo());
        QSemaphore gate{0};
        const auto calm = qScopeGuard([] { journal::detail::setHookForTesting({}); });
        const auto release = qScopeGuard([&] { gate.release(1000); }); // before the hook goes
        holdWrites(gate);
        press(Qt::Key_3);
        QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 3, kWait); QVERIFY(culling->saving());
        QVERIFY(systemIsToldNo()); QVERIFY(systemIsToldNo());
#ifdef Q_OS_WIN
        QVERIFY(!systemIsToldNo(ENDSESSION_LOGOFF | ENDSESSION_CRITICAL)); // no question: Qt goes on to close the app
#endif
        QVERIFY(culling->saving()); QVERIFY(h->window->isVisible());
#ifndef Q_OS_WIN
        QVERIFY2(canvasNotice().startsWith("The session didn't end"), qPrintable(canvasNotice())); // Windows says it itself
#endif
        press(Qt::Key_4);
        QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 4, kWait);
        h->window->close();
        QVERIFY(h->window->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(h->object("savingMarks")->property("opened").toBool(), kWait);
        QVERIFY(systemIsToldNo());                     // also while the window asks
        press(Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!h->object("savingMarks")->property("visible").toBool(), kWait);
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(!culling->saving(), kWait);
        QVERIFY(h->window->isVisible());               // it can't know whether the session still ends, so it stays
        QVERIFY(!systemIsToldNo());
        QCOMPARE(inFile(media.path(0)), 4); QVERIFY(media.untouched());
    }
    // The notice about marks that failed stands behind the system's screen. So they hold the session up as well, until the person has
    // closed the notice or has marked the photo again. A notice from before the question holds nothing up.
    void lostMarksAreToldBeforeTheSessionEnds_data() {
        QTest::addColumn<QString>("then");
        for (const char* then : {"the notice is closed", "the photo is marked again", "one of two is marked again, then the notice is closed", "it was told before"}) QTest::newRow(then) << then;
    }
    void lostMarksAreToldBeforeTheSessionEnds() {
        QFETCH(QString, then);
        const bool two = then.startsWith("one of two");
        Photos media(2); QVERIFY(openPhotos(media));
        QSemaphore gate{0};                            // these outlive the writes
        std::atomic_bool broken{true};
        const auto calm = qScopeGuard([] { journal::detail::setHookForTesting({}); copy_safety::setFaultHookForTesting({}); });
        const auto release = qScopeGuard([&] { gate.release(1000); }); // before the hooks go
        holdWrites(gate);
        copy_safety::setFaultHookForTesting([&broken](copy_safety::FaultPoint point, const QString&, qint64) { return broken && point == copy_safety::FaultPoint::Replace; });
        const auto kept = [this] { return h->object("deleteFlow")->property("keptNotice").toString(); };
        if (two) QCOMPARE(culling->mark("rate-3", {media.path(0), media.path(1)}), 1);
        else press(Qt::Key_3);
        QTRY_VERIFY_WITH_TIMEOUT(culling->saving(), kWait);
        if (then != "it was told before") QVERIFY(systemIsToldNo());
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(!culling->saving(), kWait);
        QVERIFY2(kept().startsWith(two ? "The marks for p1.png and 1 other photo weren't saved." : "The mark for p1.png wasn't saved."), qPrintable(kept()));
        if (then == "it was told before") { QVERIFY(!systemIsToldNo()); return; }
        QVERIFY(systemIsToldNo()); QVERIFY(systemIsToldNo());
#ifndef Q_OS_WIN
        QVERIFY2(canvasNotice().contains("some ratings couldn't be saved"), qPrintable(canvasNotice()));
#endif
        if (then == "the notice is closed") clearNotices();
        else {
            broken = false;
            press(Qt::Key_3);
            QTRY_VERIFY_WITH_TIMEOUT((two ? kept().startsWith("The mark for p2.png wasn't saved.") : kept().isEmpty()) && !culling->saving(), kWait);
            QCOMPARE(inFile(media.path(0)), 3);
            if (two) { QVERIFY(systemIsToldNo()); clearNotices(); }
        }
        QVERIFY(!systemIsToldNo());
        QVERIFY(h->window->isVisible()); QVERIFY(media.untouched());
    }
    // The window waits to close, a mark fails, and the next one makes up for it. There is no notice to read, so the window closes.
    void aWindowDoesntStayOpenForALossThatIsMadeUpFor() {
        Photos media(1); QVERIFY(openPhotos(media));
        QSemaphore gate{0};                            // these outlive the writes
        std::atomic_bool broken{true};
        const auto calm = qScopeGuard([] { journal::detail::setHookForTesting({}); copy_safety::setFaultHookForTesting({}); });
        const auto release = qScopeGuard([&] { gate.release(1000); }); // before the hooks go
        std::atomic_int began{0};
        journal::detail::setHookForTesting([&](journal::detail::Point point, const QString&) {
            if (point == journal::detail::Point::IntentsDurable) { ++began; gate.tryAcquire(1, 4 * kWait); }
            return false;
        });
        copy_safety::setFaultHookForTesting([&broken](copy_safety::FaultPoint point, const QString&, qint64) { return broken && point == copy_safety::FaultPoint::Replace; });
        press(Qt::Key_3);
        QTRY_COMPARE_WITH_TIMEOUT(began.load(), 1, kWait);
        QCOMPARE(culling->mark("rate-4", {media.path(0)}), 1);
        h->window->close();
        QVERIFY(h->window->isVisible());
        gate.release();
        QTRY_VERIFY2_WITH_TIMEOUT(canvasNotice().startsWith("The mark for p1.png wasn't saved."), qPrintable(canvasNotice()), kWait);
        QVERIFY(h->window->isVisible() && culling->saving());
        broken = false;
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(!h->window->isVisible(), kWait);
        QCOMPARE(inFile(media.path(0)), 4); QVERIFY(media.untouched());
    }
    // A mark that is saved after all takes the notice about its loss away.
    void theNoticeGoesWhenTheMarkIsSaved() {
        Photos media(1); QVERIFY(openPhotos(media));
        mutation_journal::install(nullptr);
        const auto again = qScopeGuard([this] { installJournal(); });
        press(Qt::Key_3);
        QTRY_VERIFY2_WITH_TIMEOUT(canvasNotice().startsWith("The mark for p1.png wasn't saved."), qPrintable(canvasNotice()), kWait);
        installJournal();
        press(Qt::Key_3);
        QTRY_COMPARE_WITH_TIMEOUT(canvasNotice(), QString(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!culling->saving(), kWait);
        QCOMPARE(inFile(media.path(0)), 3); QVERIFY(media.untouched());
    }
    // Closing waits for the marks, says so when it takes long, and keeps the window when one couldn't be saved.
    void closingWaitsForTheMarks_data() {
        QTest::addColumn<bool>("command");
        QTest::addColumn<bool>("fails");
        QTest::newRow("it stays open after a failure") << false << true;
        QTest::newRow("Quit, and it closes by itself") << true << false;
    }
    void closingWaitsForTheMarks() {
        QFETCH(bool, command); QFETCH(bool, fails);
        const auto leave = [&] { if (command) press(Qt::Key_Q, Qt::ControlModifier); else h->window->close(); };
        Photos media(2); QVERIFY(openPhotos(media));
        QSemaphore gate{0};
        const auto calm = qScopeGuard([] { journal::detail::setHookForTesting({}); copy_safety::setFaultHookForTesting({}); });
        const auto release = qScopeGuard([&] { gate.release(1000); }); // before the hook goes
        holdWrites(gate);
        if (fails) copy_safety::setFaultHookForTesting([](copy_safety::FaultPoint point, const QString&, qint64) { return point == copy_safety::FaultPoint::Replace; });
        const auto dialogOpen = [&] { return h->object("savingMarks")->property("opened").toBool(); };
        press(Qt::Key_5);
        QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 5, kWait); QVERIFY(culling->saving());
        QSignalSpy commands(&h->viewer, &ViewerController::viewCommand);
        leave();
        QVERIFY(h->window->isVisible()); QCOMPARE(commands.contains(QVariantList{QStringLiteral("quit")}), command);
        QTRY_VERIFY_WITH_TIMEOUT(dialogOpen(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(h->window->findChild<QQuickItem*>("savingMarksKeepOpen")->hasActiveFocus(), kWait);
        press(Qt::Key_Escape);                         // the user stays, and nothing closes later
        QTRY_VERIFY_WITH_TIMEOUT(!h->object("savingMarks")->property("visible").toBool(), kWait);
        QVERIFY(h->window->isVisible());
        leave();
        QTRY_VERIFY_WITH_TIMEOUT(dialogOpen(), kWait);
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(!culling->saving() && !h->object("savingMarks")->property("visible").toBool(), kWait);
        if (fails) { QVERIFY(h->window->isVisible()); QVERIFY2(canvasNotice().contains("p1.png"), qPrintable(canvasNotice())); return; }
        QTRY_VERIFY_WITH_TIMEOUT(!h->window->isVisible(), kWait);
        QCOMPARE(inFile(media.path(0)), 5); QVERIFY(media.untouched());
    }
    // The drive has gone. The dialog says so, and closing once more is enough, as it is while files are being moved.
    void aDriveThatDoesntAnswerLetsTheWindowClose() {
        Photos media(1); QVERIFY(openPhotos(media));
        QSemaphore gate{0};
        const auto calm = qScopeGuard([this] { journal::detail::setHookForTesting({}); culling->setStalledAfterForTesting(60000); });
        const auto release = qScopeGuard([&] { gate.release(1000); }); // before the hook goes
        holdWrites(gate);
        culling->setStalledAfterForTesting(1000);
        press(Qt::Key_5);
        QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 5, kWait);
        h->window->close();
        QVERIFY(h->window->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(h->object("savingMarks")->property("opened").toBool(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(h->object("savingMarksText")->property("text").toString().contains("The drive is very slow or isn't answering."), kWait);
        QVERIFY(culling->saving());
        h->window->close();
        QTRY_VERIFY_WITH_TIMEOUT(!h->window->isVisible(), kWait); QVERIFY(culling->saving());
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(!culling->saving(), kWait);
        QCOMPARE(inFile(media.path(0)), 5); QVERIFY(media.untouched());
        h->window->show(); QVERIFY(QTest::qWaitForWindowExposed(h->window));
        QTRY_VERIFY_WITH_TIMEOUT(!h->object("savingMarks")->property("visible").toBool(), kWait);
    }
    // Only the main window waits: the marks are written while it is there.
    void closingTheReferenceWindowDoesntWait() {
        Photos media(1); QVERIFY(openPhotos(media));
        QSemaphore gate{0};
        const auto calm = qScopeGuard([] { journal::detail::setHookForTesting({}); });
        const auto release = qScopeGuard([&] { gate.release(1000); }); // before the hook goes
        holdWrites(gate);
        press(Qt::Key_5);
        QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 5, kWait);
        h->viewer.trigger("reference-pin");
        const auto unpin = qScopeGuard([this] { h->viewer.trigger("reference-close"); h->window->requestActivate(); });
        auto* canvas = h->window->findChild<ImageCanvas*>("referenceCanvas"); QVERIFY(canvas);
        QTRY_VERIFY_WITH_TIMEOUT(canvas->window() && canvas->window()->isVisible(), kWait);
        canvas->window()->close();
        QVERIFY(!canvas->window()->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(h->viewer.property("referenceName").toString().isEmpty(), kWait);
        QVERIFY(culling->saving()); QVERIFY(h->window->isVisible());
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(!culling->saving(), kWait);
        QVERIFY(h->window->isVisible()); QCOMPARE(inFile(media.path(0)), 5); QVERIFY(media.untouched());
    }
    // B8A: a photo that is opened in the file manager after the click on close, when nothing shows yet that the window waits for its
    // marks. The window would take the photo along when it closes, so the other process keeps it and opens a window of its own.
    void aWindowThatWaitsForItsMarksTakesNoPhoto_data() { QTest::addColumn<bool>("stays"); QTest::newRow("it closes by itself") << false; QTest::newRow("the person keeps it open") << true; }
    void aWindowThatWaitsForItsMarksTakesNoPhoto() {
        QFETCH(bool, stays);
        Photos media(2), there(1); QVERIFY(openPhotos(media));
        const QTemporaryDir place(QDir::tempPath() + "/gcu-XXXXXX"); // short: a socket's path may have about 100 characters
        QVERIFY(place.isValid());
        const QByteArray runtime = qgetenv("XDG_RUNTIME_DIR");
        const auto restore = qScopeGuard([&] { if (runtime.isNull()) qunsetenv("XDG_RUNTIME_DIR"); else qputenv("XDG_RUNTIME_DIR", runtime); });
        qputenv("XDG_RUNTIME_DIR", place.path().toUtf8());
        auto* patience = h->object("savingMarksPatience"); QVERIFY(patience);
        const QVariant pace = patience->property("interval");
        const auto asBefore = qScopeGuard([&] { patience->setProperty("interval", pace); });
        QVERIFY(patience->setProperty("interval", 20 * kWait)); // the dialog comes when this test says so, however slow the machine is
        InstanceRouter::Options options{.settingsDirectory = place.path(), .answerMs = kWait, .startMs = kWait};
        options.messageMs = kWait;
        InstanceRouter router(options);
        router.listen(false);
        OpenRequests requests(h->viewer);
        QVERIFY(!requests.follow(router, h->window));
        const auto isTaken = [&] { // as the other process asks: 1 if the window has taken the photo, 0 if it opens a window of its own
            std::atomic_int answer{-1};
            std::thread other([&] { InstanceRouter sender(options); answer = sender.handOver({there.path(0)}, false) ? 1 : 0; });
            const bool answered = QTest::qWaitFor([&] { return answer >= 0; }, 3 * kWait);
            other.join();
            return answered ? int(answer) : -1;
        };
        QSemaphore gate{0};
        const auto calm = qScopeGuard([] { journal::detail::setHookForTesting({}); });
        const auto release = qScopeGuard([&] { gate.release(1000); }); // before the hook goes
        holdWrites(gate);
        press(Qt::Key_5);
        QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 5, kWait);
        h->window->close();
        QVERIFY(h->window->isVisible() && culling->saving());
        QCOMPARE(isTaken(), 0);
        QVERIFY(!flag(*h, "modalOpen")); QVERIFY(culling->saving()); // still in the time before the dialog
        QCOMPARE(h->viewer.filePath(), media.path(0));
        if (stays) {
            QVERIFY(patience->setProperty("interval", 1));
            QTRY_VERIFY_WITH_TIMEOUT(h->object("savingMarks")->property("opened").toBool(), kWait);
            press(Qt::Key_Escape);
            QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen"), kWait);
            QCOMPARE(isTaken(), 1);
            QTRY_VERIFY_WITH_TIMEOUT(h->viewer.filePath() == there.path(0) && h->viewer.imageReady(), kWait);
        }
        gate.release(1000);
        QTRY_VERIFY_WITH_TIMEOUT(!culling->saving(), kWait);
        if (!stays) QTRY_VERIFY_WITH_TIMEOUT(!h->window->isVisible(), kWait);
        else QVERIFY(h->window->isVisible());
        QCOMPARE(inFile(media.path(0)), 5); QVERIFY(media.untouched()); QVERIFY(there.untouched());
    }
    // Whoever doesn't want to wait is told what that costs.
    void closeAnywaySaysHowManyPhotos() {
        Photos media(2); QVERIFY(openPhotos(media));
        QSemaphore gate{0};
        const auto calm = qScopeGuard([] { journal::detail::setHookForTesting({}); });
        const auto release = qScopeGuard([&] { gate.release(1000); }); // before the hook goes
        holdWrites(gate);
        const auto text = [&] { return h->object("savingMarksText")->property("text").toString(); };
        press(Qt::Key_2);
        QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 2, kWait);
        h->window->close();
        QTRY_VERIFY_WITH_TIMEOUT(h->object("savingMarks")->property("opened").toBool(), kWait);
        QVERIFY2(text().contains("The marks of 1 photo aren't saved yet."), qPrintable(text()));
        QCOMPARE(culling->mark("rate-4", {media.path(1)}), 1);
        QTRY_VERIFY2_WITH_TIMEOUT(text().contains("The marks of 2 photos aren't saved yet."), qPrintable(text()), kWait);
        click("savingMarksCloseAnyway");
        QTRY_VERIFY_WITH_TIMEOUT(!h->window->isVisible(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen"), kWait); // left open, the question would take the next test's keys
        QVERIFY(culling->saving());
        gate.release(1000);                            // the window is gone, and nothing opens or closes it again
        QTRY_VERIFY_WITH_TIMEOUT(!culling->saving(), kWait);
        QCOMPARE(inFile(media.path(0)), 2); QCOMPARE(inFile(media.path(1)), 4); QVERIFY(media.untouched());
    }
    // The photo was replaced between its opening and the first look at the folder, and then the folder shows a changed sidecar and
    // nothing else. The sidecar is read, and the photo isn't forgotten.
    void aChangedPhotoIsNoticedBesideASidecar_data() { QTest::addColumn<bool>("replaced"); QTest::newRow("only the sidecar") << false; QTest::newRow("the photo too") << true; }
    void aChangedPhotoIsNoticedBesideASidecar() {
        QFETCH(bool, replaced);
        Photos media(2);
        bool looked = false;
        fs_watch::ControllerTestHooks hooks;
        hooks.options.read = [replaced, key = fs_watch::key(media.path(0))](const QString& path, std::stop_token stop) {
            auto seen = fs_watch::snapshot(path, stop);
            if (const auto photo = seen.entries.find(key); replaced && photo != seen.entries.end()) photo->revision.modified += 1; // what the first look finds
            return seen;
        };
        hooks.pending = [&looked](const fs_watch::Observation& value) { looked = looked || value.looked; };
        const auto* before = std::exchange(fs_watch::controllerTestHooks, &hooks);
        const auto restore = qScopeGuard([&] { fs_watch::controllerTestHooks = before; culling->installOverlay(); }); // the other viewer took it
        ViewerController viewer;
        viewer.open(media.path(0));
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady() && !viewer.loading() && viewer.fileCount() == 2 && looked, kWait);
        auto* marks = qobject_cast<CullingController*>(viewer.culling()); QVERIFY(marks);
        QSignalSpy invalidated(&viewer, &ViewerController::filesInvalidated);
        QVERIFY(writeAll(media.dir.filePath("p1.xmp"), contentOf(QStringLiteral(GLANCELOT_XMP_SAMPLES "/lightroom-attributes-handwritten.xmp"))));
        QTRY_COMPARE_WITH_TIMEOUT(marks->shown().value("rating").toInt(), 4, kWait);
        if (replaced) QTRY_VERIFY_WITH_TIMEOUT(!invalidated.isEmpty(), kWait); // which has the photo read again
        else QCOMPARE(invalidated.size(), 0);
        QVERIFY(media.untouched());
    }
    // The last test, because nothing can be written in this window afterwards. The app quits while a mark waits for its drive. The photo that
    // is open and the clean end of the session are saved before that wait: the drive goes on only when they are.
    void theWindowIsSavedBeforeTheMarks() {
        Photos media(2);
        const QString config = profile.filePath("config"), sidecar = media.path(1) + ".xmp"; // the plain name is for RAW and JPEG files
        WindowSlot slot(config, 0); QCOMPARE(slot.number(), 1);
        const auto saved = [config, photo = media.path(1)](const char* state) {
            QFile file(config + "/settings.json");
            if (!file.open(QIODevice::ReadOnly)) return false;
            const QJsonObject all = QJsonDocument::fromJson(file.readAll()).object();
            return all["recovery"].toObject()["windows"].toObject()["1"].toObject()["state"].toString() == QLatin1String(state)
                && (state[0] == 'd' || QDir::fromNativeSeparators(all["windows"].toObject()["1"].toObject()["image"].toString()) == photo);
        };
        h->viewer.setWindowClaim(slot.claimIdentity());
        QTRY_VERIFY_WITH_TIMEOUT(saved("dirty"), kWait);
        QVERIFY(openPhotos(media, 1));
        QSemaphore gate{0};
        const auto calm = qScopeGuard([] { journal::detail::setHookForTesting({}); });
        const auto release = qScopeGuard([&] { gate.release(1000); }); // before the hook goes
        holdWrites(gate);
        press(Qt::Key_5);
        QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 5, kWait); QVERIFY(culling->saving());
        std::atomic_bool inTime{};
        std::thread drive([&] {
            for (const QDeadlineTimer limit(kWait); !inTime && !limit.hasExpired();) { inTime = saved("clean"); QThread::msleep(10); } // sleep-ok: asks again until the deadline
            gate.release(1000);
        });
        QElapsedTimer waited; waited.start();
        const bool quit = QMetaObject::invokeMethod(qApp, "aboutToQuit", Qt::DirectConnection);
        const qint64 ms = waited.elapsed();
        const QByteArray written = contentOf(sidecar); // at once: a mark that came later would be too late
        drive.join();
        QVERIFY(quit && inTime);
        QVERIFY2(written.contains("xmp:Rating=\"5\""), qPrintable(QString("waited %1 ms; sidecars: %2; %3").arg(ms).arg(sidecars(media).join(' '), QString::fromUtf8(written.left(600)))));
        QCOMPARE(sidecars(media), QStringList({"p2.png.xmp"}));
        QVERIFY(media.untouched());
    }
};

QTEST_MAIN(CullingUiTests)
#include "culling_ui_tests.moc"
