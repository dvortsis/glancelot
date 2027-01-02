// C2B through the shipped Main.qml: the key for a tag, the menu of the filter by marks, what the grid and its header say, and what next and
// previous pass by. The real sidecar service, journal and decoder, on generated photos. One window for all cases.
#include "culling_ui_support.hpp"
#include "asset_group_internal.hpp"
#include "platform_trash.hpp"
#include <QClipboard>
#include <QDirIterator>
#include <QJSValue>
#include <QScopeGuard>
#include <filesystem>
#include <mutex>

namespace {
// Takes files of the test's own folder only, and keeps them in a folder of its own.
struct Bin {
    QTemporaryDir dir;
    std::mutex mutex;
    QString allowed;
    QStringList names;
    QString refused;                // a file that another program has open
    void allow(const QString& folder, const QString& except = {}) { const std::lock_guard lock(mutex); allowed = QDir(folder).canonicalPath(); refused = except; names.clear(); }
    QStringList taken() { const std::lock_guard lock(mutex); QStringList sorted = names; sorted.sort(); return sorted; }
};
struct TestBin final : TrashBackend {
    std::shared_ptr<Bin> bin;
    explicit TestBin(std::shared_ptr<Bin> to) : bin(std::move(to)) {}
    DeleteResult moveToTrash(const MutationTarget& target) override {
        const std::lock_guard lock(bin->mutex);
        const QFileInfo file(assets::detail::displayPath(target.path));
        if (bin->allowed.isEmpty() || file.canonicalPath() != bin->allowed) return {target.path, DeleteOutcome::Denied, "not a file of this test"};
        if (file.fileName() == bin->refused) return {target.path, DeleteOutcome::InUse, {}};
        bin->names << file.fileName();
        const bool moved = QFile::rename(file.filePath(), bin->dir.filePath(QString("%1-%2").arg(bin->names.size()).arg(file.fileName())));
        return {target.path, moved ? DeleteOutcome::Trashed : DeleteOutcome::Failed, {}};
    }
};
QVariant plain(const QVariant& value) { return value.canConvert<QJSValue>() && value.userType() == qMetaTypeId<QJSValue>() ? value.value<QJSValue>().toVariant() : value; }
}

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
    std::shared_ptr<Bin> bin = std::make_shared<Bin>();
    QObject* deletion() const { return h->object("deleteFlow"); }
    QStringList targets() const {
        QStringList names;
        for (const QVariant& target : plain(deletion()->property("summary")).toMap()["targets"].toList()) names << target.toMap()["name"].toString();
        names.sort();
        return names;
    }
    QStringList planned() const { // the photos
        QStringList names;
        for (const QString& name : targets()) if (!name.endsWith(".xmp")) names << QFileInfo(name).completeBaseName();
        return names;
    }
    QString question() const { return h->object("deleteConfirmation")->property("title").toString(); }
    // The list on screen is complete, and can be agreed to.
    bool asks() const {
        return QTest::qWaitFor([&] { return h->object("deleteConfirmation")->property("opened").toBool() && deletion()->property("phase").toString() == "confirm" && !deletion()->property("replanning").toBool(); }, kWait);
    }
    QQuickItem* seenPart(const QString& name) const { // each confirmation has its own copy of some
        for (auto* item : namedAll(h->window, name)) if (item->isVisible()) return item;
        return nullptr;
    }
    void clickSeen(const QString& name) const {
        QTRY_VERIFY2_WITH_TIMEOUT(seenPart(name) && seenPart(name)->isEnabled(), qPrintable(name), kWait);
        h->window->grabWindow();
        QTest::mouseClick(h->window, Qt::LeftButton, {}, sceneCenter(seenPart(name)));
    }
    void closeDialog(const char* name) const { QMetaObject::invokeMethod(h->object(name), "close"); QTRY_VERIFY_WITH_TIMEOUT(!h->object(name)->property("visible").toBool(), kWait); }
private slots:
    void initTestCase() {
        QVERIFY(bin->dir.isValid());
        trash = std::make_unique<TestBin>(bin);
        openWindow(); if (QTest::currentTestFailed()) return;
        for (const char* key : {"3", "P", "X", "Ins", "Right", "Ctrl+Backspace"}) WAIT_FIRST_KEY(*h, QString::fromLatin1(key));
    }
    void init() {
        QTest::failOnWarning(QRegularExpression("CullingBar.qml|MarkGlyph.qml|MarkChips.qml|MarkFilterMenu.qml|PhotoGrid.qml|ShownPhotos.qml|\\.qml:\\d+.*(TypeError|ReferenceError|Unable to assign)"));
        for (const char* name : {"deleteConfirmation", "transferConfirmation", "renameDialog"}) QMetaObject::invokeMethod(h->object(name), "close"); // after a failure
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "modalOpen"), kWait);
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
    void rejectedPhotosGoThroughTheConfirmation() {
        Photos media(6); QVERIFY(openGrid(media, 6));
        bin->allow(media.dir.path());
        mark(media.path(2), "rate-4");
        for (const int i : {1, 2, 4, 5}) mark(media.path(i), "flag-reject");
        mark(media.path(3), "flag-pick");
        if (QTest::currentTestFailed()) return;
        QVERIFY(allWritten(media));
        culling->setFilter("rejected");                // until all of the folder is read. Before that the command says so, and does nothing
        QTRY_VERIFY_WITH_TIMEOUT(!culling->filling() && !culling->counting(), kWait);
        culling->setFilter("");
        press(Qt::Key_Backspace, Qt::ControlModifier);
        QVERIFY(asks());
        QCOMPARE(culling->filter(), QString("rejected"));
        QCOMPARE(showing(), QStringList({"p2", "p3", "p5", "p6"}));    // the grid behind it has them
        QCOMPARE(targets(), QStringList({"p2.png", "p2.png.xmp", "p5.png", "p5.png.xmp", "p6.png", "p6.png.xmp"}));
        // The question says what they are, where they are, and that their sidecars go as well.
        const QString folder = QFileInfo(media.dir.path()).fileName();
        QVERIFY2(question().startsWith("Move 3 rejected photos in “" + folder + "” to the "), qPrintable(question()));
        QCOMPARE(seenPart("deleteScope")->property("text").toString(), QString("3 photos and 3 .xmp files"));
        QVERIFY(seenPart("deleteNote")->property("text").toString().contains("Each .xmp file goes with its photo"));
        QVERIFY(!seenPart("assetScopeFile") && !seenPart("assetScopeAsset")); // both would mean the same
        QVERIFY(seenPart("deleteWithStars")->property("text").toString().contains("1 rejected photo that has stars"));
        clickSeen("deleteWithStars");
        QTRY_COMPARE_WITH_TIMEOUT(planned(), QStringList({"p2", "p3", "p5", "p6"}), kWait);
        QVERIFY(asks());
        // One of them is no reject any more when the person agrees.
        mark(media.path(4), "flag-none"); if (QTest::currentTestFailed()) return;
        QVERIFY(allWritten(media));
        clickSeen("deleteConfirm");
        QTRY_COMPARE_WITH_TIMEOUT(planned(), QStringList({"p2", "p3", "p6"}), kWait);
        QVERIFY(asks());
        QVERIFY(seenPart("deleteMarksChanged"));
        QVERIFY(seenPart("deleteLeftOut")->property("text").toString().contains("doesn't match"));
        QCOMPARE(bin->taken(), QStringList());
        clickSeen("deleteConfirm");
        QTRY_COMPARE_WITH_TIMEOUT(bin->taken(), QStringList({"p2.png", "p2.png.xmp", "p3.png", "p3.png.xmp", "p6.png", "p6.png.xmp"}), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!h->fileOperations.busy() && !h->object("deleteConfirmation")->property("visible").toBool(), kWait);
        for (const int i : {0, 3, 4}) QCOMPARE(contentOf(media.path(i)), media.bytes[media.path(i)]);
        QVERIFY(QFile::exists(media.dir.filePath("p4.png.xmp")) && QFile::exists(media.dir.filePath("p5.png.xmp")));
        mark(media.path(0), "rate-2");                                 // nothing holds marks back afterwards
        QVERIFY(allWritten(media));
    }
    // A photo that can't be moved keeps its marks, and the list of what stayed says why its sidecar did.
    void aPhotoThatStaysKeepsItsSidecar() {
        Photos media(3); QVERIFY(openGrid(media, 3));
        bin->allow(media.dir.path(), "p2.png");
        for (const int i : {1, 2}) mark(media.path(i), "flag-reject");
        if (QTest::currentTestFailed()) return;
        QVERIFY(allWritten(media));
        QVERIFY(choose("rejected"));
        QTRY_VERIFY_WITH_TIMEOUT(!culling->filling() && showing() == QStringList({"p2", "p3"}), kWait);
        h->viewer.trigger("delete-rejected");
        QVERIFY(asks());
        QCOMPARE(targets(), QStringList({"p2.png", "p2.png.xmp", "p3.png", "p3.png.xmp"})); // so each sidecar was found before the question
        clickSeen("deleteConfirm"); if (QTest::currentTestFailed()) return;
        const auto closed = qScopeGuard([this] { QMetaObject::invokeMethod(h->object("deleteResults"), "close"); });
        QTRY_VERIFY_WITH_TIMEOUT(h->object("deleteResults")->property("opened").toBool(), kWait);
        QCOMPARE(bin->taken(), QStringList({"p3.png", "p3.png.xmp"}));
        QVERIFY(QFile::exists(media.path(1)) && QFile::exists(media.dir.filePath("p2.png.xmp")));
        QStringList stayed, reasons;
        for (const QVariant& one : plain(deletion()->property("failures")).toList()) stayed << one.toMap()["name"].toString() + " " + one.toMap()["kept"].toString();
        stayed.sort();
        QCOMPARE(stayed, QStringList({"p2.png ", "p2.png.xmp needed"}));
        const auto shown = [&] { // the list makes a row when it has the room for it, and its room grows with the rows
            reasons.clear();
            for (auto* reason : namedAll(h->window, "deleteFailureReason")) reasons << reason->property("text").toString();
            return reasons.size();
        };
        QTRY_COMPARE_WITH_TIMEOUT(shown(), 2, kWait);
        QVERIFY2(reasons.contains(QStringLiteral("It stays in place, because “p2.png” may need it.")), qPrintable(reasons.join(" | ")));
    }
    // The switch is pressed with the keyboard, which stays there while the list is made again, and the next press goes back.
    void theSwitchKeepsTheKeyboard() {
        Photos media(3); QVERIFY(openGrid(media, 3));
        bin->allow(media.dir.path());
        mark(media.path(1), "rate-4");
        for (const int i : {1, 2}) mark(media.path(i), "flag-reject");
        if (QTest::currentTestFailed()) return;
        QVERIFY(allWritten(media));
        QVERIFY(choose("rejected"));
        QTRY_VERIFY_WITH_TIMEOUT(!culling->filling() && showing() == QStringList({"p2", "p3"}), kWait);
        h->viewer.trigger("delete-rejected");
        QVERIFY(asks());
        QCOMPARE(planned(), QStringList("p3"));
        const QPointer<QQuickItem> both = seenPart("deleteWithStars"); QVERIFY(both);
        both->forceActiveFocus(Qt::TabFocusReason);
        QTRY_VERIFY_WITH_TIMEOUT(both->hasActiveFocus(), kWait);
        QSignalSpy focus(both, &QQuickItem::activeFocusChanged), seen(both, &QQuickItem::visibleChanged);
        press(Qt::Key_Space);
        QTRY_COMPARE_WITH_TIMEOUT(planned(), QStringList({"p2", "p3"}), kWait); QVERIFY(asks());
        press(Qt::Key_Space);
        QTRY_COMPARE_WITH_TIMEOUT(planned(), QStringList("p3"), kWait); QVERIFY(asks());
        QVERIFY(both && both->hasActiveFocus() && !both->property("checked").toBool());
        QCOMPARE(focus.size(), 0); QCOMPARE(seen.size(), 0);
        // With nothing left to switch it goes, and the keyboard is at Cancel, not nowhere.
        QVERIFY(QFile::remove(media.dir.filePath("p2.png.xmp")));
        press(Qt::Key_Space); QTRY_VERIFY_WITH_TIMEOUT(deletion()->property("withStars").toBool(), kWait); QVERIFY(asks());
        press(Qt::Key_Space); QTRY_VERIFY_WITH_TIMEOUT(!deletion()->property("withStars").toBool(), kWait); QVERIFY(asks());
        QVERIFY(!seenPart("deleteWithStars"));
        QVERIFY(seenPart("deleteCancel")->hasActiveFocus());
        closeDialog("deleteConfirmation");
        QCOMPARE(bin->taken(), QStringList());
    }
    // The person took a rejection back, and it couldn't be saved. The photo stays, and the question says why.
    void aPhotoWhoseMarkWasLostStays() {
        Photos media(3); QVERIFY(openGrid(media, 3));
        bin->allow(media.dir.path());
        for (const int i : {1, 2}) mark(media.path(i), "flag-reject");
        if (QTest::currentTestFailed()) return;
        QVERIFY(allWritten(media));
        QVERIFY(choose("rejected"));
        QTRY_VERIFY_WITH_TIMEOUT(!culling->filling() && showing() == QStringList({"p2", "p3"}), kWait);
        {
            mutation_journal::install(nullptr);
            const auto again = qScopeGuard([this] { installJournal(); });
            mark(media.path(1), "flag-none"); if (QTest::currentTestFailed()) return;
            QTRY_VERIFY2_WITH_TIMEOUT(canvasNotice().contains("p2.png wasn't saved"), qPrintable(canvasNotice()), kWait);
        }
        QTRY_COMPARE_WITH_TIMEOUT(showing(), QStringList({"p2", "p3"}), kWait); // its file still says it
        h->viewer.trigger("delete-rejected");
        QVERIFY(asks());
        QCOMPARE(planned(), QStringList("p3"));
        QVERIFY2(seenPart("deleteLeftOut")->property("text").toString().contains("1 photo stays, because its last mark wasn't saved"), qPrintable(seenPart("deleteLeftOut")->property("text").toString()));
        QVERIFY2(question().startsWith("Move 1 rejected photo in "), qPrintable(question()));
        closeDialog("deleteConfirmation");
        clearNotices();                                                // closed by the person
        h->viewer.trigger("delete-rejected");
        QVERIFY(asks());
        QCOMPARE(planned(), QStringList({"p2", "p3"}));
        closeDialog("deleteConfirmation");
        QCOMPARE(bin->taken(), QStringList());
    }
    // Another program takes the sidecar away while the folder shows. The sidecar has no tile of its own, so nothing in the grid's list changes.
    // The tile and the filter follow all the same what the photo itself says.
    void aSidecarThatGoesTakesItsRejectionAlong() {
        Photos media(3);
        QVERIFY(writeAll(media.dir.filePath("p2.xmp"), contentOf(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/tests/fuzz/corpus/xmp/darktable-list-handwritten.xmp"))));
        QVERIFY2(openGrid(media, 3), qPrintable(gridState()));
        QTRY_COMPARE_WITH_TIMEOUT(tileStars(media.path(1)), -1, kWait);
        const auto role = [&](int which) { return h->fileGrid.data(h->fileGrid.index(h->fileGrid.rowOf(media.path(1))), which); };
        QTRY_COMPARE_WITH_TIMEOUT(role(DirectoryEntryModel::RatingRole), QVariant(-1), kWait); // the row has it from the sidecar
        QVERIFY(!role(DirectoryEntryModel::OwnRatingRole).isValid());
        QVERIFY(choose("rejected"));
        QTRY_VERIFY_WITH_TIMEOUT(!culling->filling() && showing() == QStringList("p2"), kWait);
        QVERIFY(QFile::remove(media.dir.filePath("p2.xmp")));
        QTRY_COMPARE_WITH_TIMEOUT(showing(), QStringList(), kWait);
        QVERIFY(choose("all"));
        QTRY_COMPARE_WITH_TIMEOUT(h->fileGrid.count(), 3, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(tile(media.path(1)), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(tileStars(media.path(1)), 0, kWait);
        QVERIFY(!spoken(tile(media.path(1))).contains("Rejected"));
        QVERIFY(media.untouched());
    }
    // The photo is in a window of its own, which the question in the main window doesn't cover.
    void theBarOfADetachedPhotoWaitsForTheQuestion() {
        Photos media(2); QVERIFY(openPhotos(media));
        bin->allow(media.dir.path());
        auto* bar = part("cullingBar"); QVERIFY(bar && bar->isEnabled());
        h->monitor.setControllerWindow(h->window);
        QVERIFY(h->monitor.detachPane("preview", h->viewer.displayManager()->displays().first().id));
        const auto back = qScopeGuard([&] { h->monitor.redockPane("preview"); QTRY_VERIFY_WITH_TIMEOUT(h->canvas()->window() == h->window, kWait); });
        QTRY_VERIFY_WITH_TIMEOUT(h->canvas()->window() && h->canvas()->window() != h->window, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(bar->parentItem()->property("detached").toBool(), kWait); // the bar's surface is a part of it
        h->viewer.trigger("delete-current-file");
        QVERIFY(asks());
        QVERIFY(!bar->isEnabled());
        closeDialog("deleteConfirmation"); if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(bar->isEnabled(), kWait);
    }
    // IMG.jpg is rejected, and IMG.CR2 isn't. The set of both is offered, and then neither goes.
    void aPairIsNotTakenForOneHalf() {
        Photos media(2);
        const QString jpg = media.dir.filePath("IMG.jpg"), raw = media.dir.filePath("IMG.CR2");
        QImage image(kPhoto, QImage::Format_RGB32); image.fill(Qt::darkGreen);
        QVERIFY(image.save(jpg) && QFile::copy(jpg, raw));
        QVERIFY(writeAll(jpg + ".xmp", contentOf(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/tests/fuzz/corpus/xmp/darktable-list-handwritten.xmp"))));
        h->viewer.open(media.path(0));
        QTRY_VERIFY_WITH_TIMEOUT(h->viewer.imageReady() && h->viewer.fileCount() == 4 && shownPath() == media.path(0), kWait);
        bin->allow(media.dir.path());
        h->viewer.trigger("grid");
        QVERIFY(choose("rejected"));
        QTRY_VERIFY_WITH_TIMEOUT(!culling->filling() && showing() == QStringList("IMG"), kWait);
        h->viewer.trigger("delete-rejected");
        QVERIFY(asks());
        QCOMPARE(targets(), QStringList({"IMG.jpg", "IMG.jpg.xmp"}));
        clickSeen("assetScopeAsset"); if (QTest::currentTestFailed()) return;
        QTRY_COMPARE_WITH_TIMEOUT(planned(), QStringList(), kWait);
        QVERIFY(seenPart("deleteLeftOut")->property("text").toString().contains("pair"));
        QVERIFY(!seenPart("deleteConfirm"));
        clickSeen("assetScopeFile"); if (QTest::currentTestFailed()) return; // and back
        QTRY_COMPARE_WITH_TIMEOUT(planned(), QStringList("IMG"), kWait);
        closeDialog("deleteConfirmation");
        QVERIFY(QFileInfo::exists(raw) && QFileInfo::exists(jpg));
    }
    // One reject has a rating that is no number of stars, and the other is of a format in which nobody looks for stars.
    void theConfirmationSaysWhatNobodyKnows() {
        Photos media(1);
        const QString unread = media.dir.filePath("unread.jpg"), raw = media.dir.filePath("raw.cr3");
        QImage image(kPhoto, QImage::Format_RGB32); image.fill(Qt::darkGreen);
        QVERIFY(image.save(unread));
        QByteArray bytes = contentOf(unread);
        bytes.insert(2, QByteArray::fromHex("ffe10022" "457869660000" "49492a0008000000" "0100" "464703000100000063000000" "00000000")); // EXIF rating 99
        QVERIFY(writeAll(unread, bytes) && writeAll(raw, QByteArray("\0\0\0\x18" "ftypcrx \0\0\0\1crx isom", 24)));
        const QByteArray rejection = contentOf(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/tests/fuzz/corpus/xmp/darktable-list-handwritten.xmp"));
        QVERIFY(writeAll(unread + ".xmp", rejection) && writeAll(raw + ".xmp", rejection));
        h->viewer.open(media.path(0));
        QTRY_VERIFY_WITH_TIMEOUT(h->viewer.imageReady() && h->viewer.fileCount() == 3 && shownPath() == media.path(0), kWait);
        bin->allow(media.dir.path());
        h->viewer.trigger("grid");
        QVERIFY(choose("rejected"));
        QTRY_VERIFY_WITH_TIMEOUT(!culling->filling() && showing() == QStringList({"raw", "unread"}), kWait);
        h->viewer.trigger("delete-rejected");
        QVERIFY(asks());
        QVERIFY(seenPart("deleteNotSearched") && seenPart("deleteNotSearched")->property("text").toString().contains("1 photo"));
        QCOMPARE(planned(), QStringList("raw"));
        QVERIFY(seenPart("deleteLeftOut")->property("text").toString().contains("can't read whether it has stars"));
        QVERIFY(seenPart("deleteWithStars")->property("text").toString().contains("1 rejected photo that may have stars"));
        clickSeen("deleteWithStars"); if (QTest::currentTestFailed()) return;
        QTRY_COMPARE_WITH_TIMEOUT(planned(), QStringList({"raw", "unread"}), kWait);
        QVERIFY(asks());
        QVERIFY(seenPart("deleteNotSearched") && !seenPart("deleteLeftOut"));
        closeDialog("deleteConfirmation");
        QCOMPARE(bin->taken(), QStringList());
    }
    // Delete keeps its meaning, and the commands for all that shows do nothing beside a selection or without a filter.
    void theWordsSayWhatIsTaken() {
        Photos media(5); QVERIFY(openGrid(media, 5));
        for (const int i : {1, 3}) mark(media.path(i), "flag-pick");
        if (QTest::currentTestFailed()) return;
        QVERIFY(allWritten(media));
        h->viewer.trigger("delete-shown");
        QTRY_VERIFY2_WITH_TIMEOUT(canvasNotice().contains("No filter is on"), qPrintable(canvasNotice()), kWait);
        QVERIFY(choose("picked"));
        QTRY_VERIFY_WITH_TIMEOUT(!culling->filling() && showing() == QStringList({"p2", "p4"}), kWait);
        h->fileGrid.select(0);
        h->viewer.trigger("delete-selection");
        QVERIFY(asks()); QCOMPARE(planned(), QStringList("p2"));
        closeDialog("deleteConfirmation");
        h->viewer.trigger("delete-shown");
        QVERIFY(asks()); QCOMPARE(planned(), QStringList({"p2", "p4"}));
        closeDialog("deleteConfirmation");
        h->viewer.trigger("copy-shown-paths");
        const auto copied = [] { return QGuiApplication::clipboard()->text(); };
        QTRY_VERIFY2_WITH_TIMEOUT(copied().contains("p2.png") && copied().contains("p4.png") && !copied().contains("p1.png"), qPrintable(copied()), kWait);
        h->viewer.trigger("cut-shown");
        QTRY_COMPARE_WITH_TIMEOUT(plain(h->object("transferFlow")->property("clipboardPaths")).toStringList().size(), 2, kWait);
        h->fileGrid.selectAll();
        QCOMPARE(h->fileGrid.selectedCount(), 2);
        clearNotices();
        h->viewer.trigger("delete-shown");
        QTRY_VERIFY2_WITH_TIMEOUT(canvasNotice().contains("Clear the selection"), qPrintable(canvasNotice()), kWait);
        QVERIFY(!h->object("deleteConfirmation")->property("visible").toBool());
        // Another mark by the time they are pasted.
        mark(media.path(1), "flag-none"); if (QTest::currentTestFailed()) return;
        QVERIFY(allWritten(media));
        QTemporaryDir there; QVERIFY(there.isValid());
        QVERIFY(writeAll(QDir(there.path()).filePath("p4.png"), "x"));
        QVERIFY(QMetaObject::invokeMethod(h->object("transferFlow"), "paste", Q_ARG(QVariant, there.path())));
        QTRY_COMPARE_WITH_TIMEOUT(h->object("transferFlow")->property("phase").toString(), QString("confirm"), kWait); // for the name that is taken
        const auto targets = plain(h->object("transferFlow")->property("summary")).toMap()["targets"].toList();
        QCOMPARE(targets.size(), 2); QVERIFY(targets[1].toMap()["alongside"].toBool()); QVERIFY(targets[0].toMap()["path"].toString().endsWith("p4.png"));
        QVERIFY(canvasNotice().contains("left out"));
        QTRY_VERIFY_WITH_TIMEOUT(h->object("transferConfirmation")->property("visible").toBool(), kWait);
        closeDialog("transferConfirmation");
        QVERIFY(media.untouched());
    }
    // The command is there before the sidecar. Its list has the sidecar all the same, so nothing stays behind without a word.
    void aMarkThatWaitsIsInTheList_data() {
        QTest::addColumn<QString>("command"); QTest::addColumn<QString>("flow"); QTest::addColumn<QString>("list"); QTest::addColumn<QString>("dialog");
        QTest::newRow("delete") << "delete-selection" << "deleteFlow" << "summary" << "deleteConfirmation";
        QTest::newRow("move") << "cut-selection" << "transferFlow" << "summary" << "transferConfirmation";
        QTest::newRow("rename") << "rename" << "renameFlow" << "renamePlan" << "renameDialog";
    }
    void aMarkThatWaitsIsInTheList() {
        QFETCH(QString, command); QFETCH(QString, flow); QFETCH(QString, list); QFETCH(QString, dialog);
        Photos media(2); QVERIFY(openGrid(media, 2));
        QTemporaryDir there; QVERIFY(there.isValid());
        QVERIFY(writeAll(QDir(there.path()).filePath(QFileInfo(media.path(0)).fileName()), "x")); // or the move would ask nothing
        QSemaphore gate;
        holdWrites(gate);
        const auto open = qScopeGuard([&gate] { gate.release(100); journal::detail::setHookForTesting({}); });
        h->fileGrid.select(0);
        mark(media.path(0), "rate-3"); if (QTest::currentTestFailed()) return;
        h->viewer.trigger(command);
        QObject* at = h->object(qPrintable(flow)); QVERIFY(at);
        if (command == "cut-selection") QVERIFY(QMetaObject::invokeMethod(at, "paste", Q_ARG(QVariant, there.path())));
        QVERIFY(!isWritten(media.path(0)));
        gate.release(100);
        const auto companions = [&] { return plain(at->property(qPrintable(list))).toMap()["companions"].toList(); };
        QTRY_COMPARE_WITH_TIMEOUT(companions().size(), 1, kWait);
        QVERIFY(companions()[0].toMap()["name"].toString().endsWith(".xmp"));
        QCOMPARE(inFile(media.path(0)), 3);
        QTRY_VERIFY_WITH_TIMEOUT(h->object(qPrintable(dialog))->property("visible").toBool(), kWait);
        closeDialog(qPrintable(dialog));
        QVERIFY(allWritten(media)); QVERIFY(media.untouched());
    }
    // Cancel while the command waits for a mark. The mark is written, and nothing comes of the command after that.
    void aCancelledCommandStaysCancelled_data() {
        QTest::addColumn<QString>("command"); QTest::addColumn<QString>("flow"); QTest::addColumn<QString>("dialog"); QTest::addColumn<QString>("cancel"); QTest::addColumn<QString>("plan");
        QTest::newRow("delete") << "delete-selection" << "deleteFlow" << "deleteConfirmation" << "deleteCancel" << "planId";
        QTest::newRow("move") << "cut-selection" << "transferFlow" << "transferConfirmation" << "transferCancel" << "planId";
        QTest::newRow("rename") << "rename" << "renameFlow" << "renameDialog" << "renameCancel" << "renamePlanId";
    }
    void aCancelledCommandStaysCancelled() {
        QFETCH(QString, command); QFETCH(QString, flow); QFETCH(QString, dialog); QFETCH(QString, cancel); QFETCH(QString, plan);
        Photos media(2); QVERIFY(openGrid(media, 2));
        QTemporaryDir there; QVERIFY(there.isValid());
        bin->allow(media.dir.path());
        QSemaphore gate;
        holdWrites(gate);
        const auto open = qScopeGuard([&gate] { gate.release(100); journal::detail::setHookForTesting({}); });
        h->fileGrid.select(0);
        mark(media.path(0), "rate-3"); if (QTest::currentTestFailed()) return;
        QSignalSpy settled(culling, &CullingController::marksSettled);
        h->viewer.trigger(command);
        QObject* at = h->object(qPrintable(flow)); QVERIFY(at);
        if (command == "cut-selection") QVERIFY(QMetaObject::invokeMethod(at, "paste", Q_ARG(QVariant, there.path())));
        QTRY_VERIFY_WITH_TIMEOUT(h->object(qPrintable(dialog))->property("opened").toBool(), kWait);
        clickSeen(cancel); if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(!h->object(qPrintable(dialog))->property("visible").toBool(), kWait);
        QVERIFY(settled.isEmpty() && !isWritten(media.path(0)));
        gate.release(100);
        QTRY_VERIFY_WITH_TIMEOUT(!settled.isEmpty(), kWait);           // the flow has heard it before this does
        QCOMPARE(at->property(qPrintable(plan)).toDouble(), 0.0);
        QVERIFY(!h->object(qPrintable(dialog))->property("visible").toBool());
        mark(media.path(0), "rate-4"); if (QTest::currentTestFailed()) return; // and nothing holds the photo
        QVERIFY(allWritten(media));
        QCOMPARE(inFile(media.path(0)), 4);
        QCOMPARE(bin->taken(), QStringList());
        QVERIFY(QDir(there.path()).isEmpty());
        QVERIFY(media.untouched());
    }
    // The same after the person has agreed: the marks are read once more then, and that waits as well.
    void cancelAfterAgreeingMovesNothing() {
        Photos media(3); QVERIFY(openGrid(media, 3));
        bin->allow(media.dir.path());
        for (const int i : {1, 2}) mark(media.path(i), "flag-reject");
        if (QTest::currentTestFailed()) return;
        QVERIFY(allWritten(media));
        QVERIFY(choose("rejected"));
        QTRY_VERIFY_WITH_TIMEOUT(!culling->filling() && showing() == QStringList({"p2", "p3"}), kWait);
        h->viewer.trigger("delete-rejected");
        QVERIFY(asks());
        QCOMPARE(planned(), QStringList({"p2", "p3"}));
        QSemaphore gate;
        holdWrites(gate);
        const auto open = qScopeGuard([&gate] { gate.release(100); journal::detail::setHookForTesting({}); });
        mark(media.path(1), "label-red"); if (QTest::currentTestFailed()) return; // still a reject
        QSignalSpy settled(culling, &CullingController::marksSettled);
        clickSeen("deleteConfirm"); if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(deletion()->property("confirming").toBool(), kWait);
        clickSeen("deleteCancel"); if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(!h->object("deleteConfirmation")->property("visible").toBool(), kWait);
        QVERIFY(settled.isEmpty());
        gate.release(100);
        QTRY_VERIFY_WITH_TIMEOUT(!settled.isEmpty(), kWait);
        QCOMPARE(deletion()->property("planId").toDouble(), 0.0);
        QCOMPARE(deletion()->property("phase").toString(), QString());
        QVERIFY(!h->fileOperations.busy());
        QCOMPARE(bin->taken(), QStringList());
        QVERIFY(allWritten(media)); QVERIFY(media.untouched());
    }
};
QTEST_MAIN(MarkFilterUiTests)
#include "mark_filter_ui_tests.moc"
