// C2B through the shipped Main.qml: the key for a tag, the menu of the filter by marks, what the grid and its header say, and what next and
// previous pass by. The real sidecar service, journal and decoder, on generated photos. One window for all cases.
#include "culling_ui_support.hpp"
#include <QDirIterator>

class MarkFilterUiTests : public QObject, private CullingWindow {
    Q_OBJECT
    QStringList showing() const { QStringList names; for (int row = 0; row < h->fileGrid.count(); ++row) names << QFileInfo(h->fileGrid.pathAt(row)).completeBaseName(); return names; }
    QObject* menu() const { return h->object("markFilterMenu"); }
    // As the person does it: the command, then the row.
    bool choose(const QString& filter) const {
        h->viewer.trigger("filter-marks");
        if (!QTest::qWaitFor([&] { return menu()->property("opened").toBool(); }, kWait)) return false;
        auto* row = named(h->window, "markFilter-" + filter);
        if (!row) return false;
        h->window->grabWindow();
        QTest::mouseClick(h->window, Qt::LeftButton, {}, sceneCenter(row));
        return QTest::qWaitFor([&] { return !menu()->property("visible").toBool() && culling->filter() == (filter == "all" ? QString() : filter); }, kWait);
    }
    void mark(const QString& path, const char* command) const { QCOMPARE(culling->mark(QString::fromLatin1(command), {path}), 1); }
    bool isShown(const QString& path) const { return QTest::qWaitFor([&] { return h->viewer.imageReady() && shownPath() == path; }, kWait); }
    static QMap<QString, QByteArray> everythingIn(const QString& folder) {
        QMap<QString, QByteArray> files;
        for (QDirIterator it(folder, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories); it.hasNext();) { const QString path = it.next(); files.insert(path, contentOf(path)); }
        return files;
    }
private slots:
    void initTestCase() {
        openWindow(); if (QTest::currentTestFailed()) return;
        for (const char* key : {"3", "P", "X", "Ins", "Right"}) WAIT_FIRST_KEY(*h, QString::fromLatin1(key));
    }
    void init() {
        QTest::failOnWarning(QRegularExpression("CullingBar.qml|MarkGlyph.qml|MarkChips.qml|MarkFilterMenu.qml|PhotoGrid.qml"));
        if (flag(*h, "gridMode")) h->viewer.trigger("grid");
        h->viewer.clearFilter(); h->fileGrid.clearFilter(); culling->clearTags(); culling->setAdvance(false);
        clearNotices(); h->object("photoGrid")->setProperty("noticeText", "");
        h->window->resize(kLarge);
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "gridMode") && h->window->size() == kLarge, kWait);
    }
    void cleanupTestCase() { closeWindow(); }

    void aTagWritesNoFile() {
        Photos media(3); QVERIFY(openPhotos(media));
        const auto before = everythingIn(media.dir.path());
        const auto operations = journal->list().size();
        press(Qt::Key_Insert);
        QTRY_VERIFY_WITH_TIMEOUT(marks(media.path(0), "tagged").toBool(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(part("cullingTag")->property("selected").toBool(), kWait);
        h->viewer.trigger("grid");
        QTRY_VERIFY_WITH_TIMEOUT(showsOnTile(media.path(0), "gridTag") && !showsOnTile(media.path(1), "gridTag"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "gridScope") && h->fileGrid.cursorRow() == 0, kWait);
        QVERIFY(spoken(tile(media.path(0))).contains("Tagged"));
        h->fileGrid.select(1);
        press(Qt::Key_Insert);
        QTRY_VERIFY_WITH_TIMEOUT(showsOnTile(media.path(1), "gridTag"), kWait);
        QVERIFY(choose("tagged"));
        QTRY_COMPARE_WITH_TIMEOUT(showing(), QStringList({"p1", "p2"}), kWait);
        press(Qt::Key_Escape);                         // back to all of them, as with the other filters
        QTRY_COMPARE_WITH_TIMEOUT(showing().size(), 3, kWait);
        QVERIFY(culling->filter().isEmpty());
        QCOMPARE(everythingIn(media.dir.path()), before);
        QCOMPARE(journal->list().size(), operations);
    }
    void theGridShowsWhatTheFilterSays() {
        Photos media(5); QVERIFY(openGrid(media, 5));
        mark(media.path(1), "flag-reject"); mark(media.path(3), "flag-reject"); mark(media.path(2), "rate-4"); mark(media.path(4), "flag-pick");
        if (QTest::currentTestFailed()) return;
        QVERIFY(choose("rejected"));
        QTRY_COMPARE_WITH_TIMEOUT(showing(), QStringList({"p2", "p4"}), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(part("gridFilterBar")->isVisible() && part("gridMarkFilterName")->isVisible(), kWait);
        QCOMPARE(part("gridMarkFilterName")->property("text").toString(), QString("Rejected"));
        QTRY_COMPARE_WITH_TIMEOUT(part("gridItemCount")->property("text").toString(), QString("2 matches"), kWait);
        h->fileGrid.setFilter("p4", false);            // and the name as well
        QTRY_COMPARE_WITH_TIMEOUT(showing(), QStringList("p4"), kWait);
        h->fileGrid.setFilter("", false);
        QVERIFY(choose("stars-3")); QTRY_COMPARE_WITH_TIMEOUT(showing(), QStringList("p3"), kWait);
        QVERIFY(choose("unmarked")); QTRY_COMPARE_WITH_TIMEOUT(showing(), QStringList("p1"), kWait);
        QVERIFY(choose("stars-5"));
        auto* title = part("gridStateTitle"); QVERIFY(title);
        QTRY_VERIFY2_WITH_TIMEOUT(title->isVisible() && title->property("text").toString().contains("5 stars"), qPrintable(title->property("text").toString()), kWait);
        click("gridStateClearFilter");
        QTRY_COMPARE_WITH_TIMEOUT(showing().size(), 5, kWait);
        QVERIFY(culling->filter().isEmpty() && !part("gridFilterBar")->isVisible());
        QVERIFY(allWritten(media)); QVERIFY(media.untouched());
    }
    // The mark takes the open photo out of the filter. It stays, and the next step goes on from there, past the ones that don't match.
    void nextGoesOnFromThePhotoThatWasMarked() {
        Photos media(5); QVERIFY(openPhotos(media, 2));
        mark(media.path(3), "flag-pick"); if (QTest::currentTestFailed()) return;
        QVERIFY(choose("unmarked"));
        QTRY_VERIFY_WITH_TIMEOUT(!culling->filling(), kWait);
        QVERIFY(h->viewer.hasFilter());
        focusCanvas(*h);
        press(Qt::Key_3);
        QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 3, kWait);
        QCOMPARE(shownPath(), media.path(2));
        h->viewer.next(); QVERIFY(isShown(media.path(4))); // not p1, the first that matches, and not p4
        h->viewer.previous(); QVERIFY(isShown(media.path(1)));
        h->viewer.trigger("clear-filter");
        QVERIFY(culling->filter().isEmpty());
        h->viewer.next(); QVERIFY(isShown(media.path(2)));
        QVERIFY(allWritten(media));
    }
    // With keyboard advance in the grid: the marked photo goes, the cursor is on the next one, and the key marks that.
    void oneKeyAfterTheOtherInTheGrid() {
        Photos media(4); QVERIFY(openGrid(media, 4));
        QVERIFY(choose("unmarked"));
        QTRY_VERIFY_WITH_TIMEOUT(!culling->filling() && h->fileGrid.count() == 4, kWait);
        culling->setAdvance(true);
        h->fileGrid.select(0);
        QTRY_VERIFY_WITH_TIMEOUT(h->window->findChild<QQuickItem*>("photoGridView")->hasActiveFocus(), kWait);
        press(Qt::Key_X); press(Qt::Key_P); press(Qt::Key_3); // no wait between them
        QTRY_COMPARE_WITH_TIMEOUT(showing(), QStringList("p4"), kWait);
        QVERIFY(marks(media.path(0), "rejected").toBool() && marks(media.path(1), "picked").toBool());
        QCOMPARE(marks(media.path(2), "rating").toInt(), 3);
        QCOMPARE(h->fileGrid.pathAt(h->fileGrid.cursorRow()), media.path(3));
        QVERIFY(allWritten(media)); QVERIFY(media.untouched());
    }
    // A small window has no room for the button in the first line.
    void theFilterIsInReach_data() {
        QTest::addColumn<QSize>("size");
        QTest::newRow("large") << kLarge;
        QTest::newRow("small") << kSmall;
    }
    void theFilterIsInReach() {
        QFETCH(QSize, size);
        Photos media(2); QVERIFY(openGrid(media, 2));
        h->window->resize(size);
        QTRY_COMPARE_WITH_TIMEOUT(h->window->size(), size, kWait);
        QMetaObject::invokeMethod(part("photoGrid"), "openFilter");
        QTRY_VERIFY_WITH_TIMEOUT(part("gridFilterBar")->isVisible(), kWait);
        h->window->grabWindow();
        auto* button = part("gridMarkFilterButton")->isVisible() ? part("gridMarkFilterButton") : part("gridMarkFilterName");
        QVERIFY(button->isVisible());
        QVERIFY(place(part("photoGrid")).contains(place(button)));
        QTest::mouseClick(h->window, Qt::LeftButton, {}, sceneCenter(button));
        QTRY_VERIFY_WITH_TIMEOUT(menu()->property("opened").toBool(), kWait);
        auto* row = named(h->window, "markFilter-picked"); QVERIFY(row && row->isVisible());
        QVERIFY(QRectF({0, 0}, QSizeF(size)).contains(place(row)));
        QVERIFY(QMetaObject::invokeMethod(menu(), "close"));
        QTRY_VERIFY_WITH_TIMEOUT(!menu()->property("visible").toBool(), kWait);
        culling->setFilter("rejected");                // the longest names have to fit as well
        h->window->grabWindow();
        QVERIFY(place(part("gridFilterBar")).contains(place(part("gridMarkFilterName"))));
    }
};
QTEST_MAIN(MarkFilterUiTests)
#include "mark_filter_ui_tests.moc"
