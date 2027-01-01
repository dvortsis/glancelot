// C2A: rating and sorting through the shipped Main.qml (META-05): the keys on the canvas and in the grid, the culling bar, and what the
// grid's tiles show. The real sidecar service, journal and decoder, on generated photos. One window for all cases.
#include "operation_journal_internal.hpp"   // first: it brings the journal's header and, on Windows, windows.h without min and max
#include "ui_test_support.hpp"
#include "copy_safety.hpp"
#include "culling_controller.hpp"
#include "directory_scan.hpp"
#include "fs_monitor.hpp"
#include "metadata_keys.hpp"
#include "mutation_journal.hpp"
#include "sidecar_service.hpp"
#include <QAccessible>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QQmlProperty>
#include <QSemaphore>
#include <QSignalSpy>
#include <private/qguiapplication_p.h>
#include <qpa/qwindowsysteminterface.h>
#include <map>
#include <memory>
#include <optional>
#include <utility>

using namespace glancelot;
using journal::OperationJournal;
namespace {
constexpr int kWait = 15000;
const QSize kLarge(1180, 780), kSmall(540, 360), kPhoto(480, 320);

QByteArray contentOf(const QString& path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>"); }
bool writeAll(const QString& path, const QByteArray& bytes) { QFile f(path); return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size(); }
QRectF place(QQuickItem* item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); }
QQuickItem* within(QQuickItem* parent, const QString& name) {
    for (auto* child : parent->childItems()) { if (child->objectName() == name) return child; if (auto* found = within(child, name)) return found; }
    return nullptr;
}
QString spoken(QObject* item) { auto* face = QAccessible::queryAccessibleInterface(item); return face ? face->text(QAccessible::Name) : QString(); }
// Photos whose bytes must be the same at the end.
struct Photos : Media {
    std::map<QString, QByteArray> bytes;
    explicit Photos(int photos) : Media(photos, kPhoto) { for (int i = 0; i < photos; ++i) bytes[path(i)] = contentOf(path(i)); }
    bool untouched() const { return std::all_of(bytes.begin(), bytes.end(), [](const auto& photo) { return contentOf(photo.first) == photo.second; }); }
};
}

class CullingUiTests : public QObject {
    Q_OBJECT
    QTemporaryDir profile;
    std::shared_ptr<OperationJournal> journal;
    std::unique_ptr<Harness> h;
    CullingController* culling{};

    QString journalDir() const { return profile.filePath("journal"); }
    void installJournal() { mutation_journal::install(mutation_journal::adapt(journal, journalDir())); }
    QString shownPath() const { return culling->shown().value("path").toString(); }
    int shownStars() const { return culling->shown().value("rating", -100).toInt(); }
    QVariant marks(const QString& path, const char* what) const { return culling->marksOf(path).value(what); }
    bool isWritten(const QString& path) const { return !h->viewer.sidecarService()->pendingEdit(path).has_value(); }
    // What the file says, past everything the window knows.
    int inFile(const QString& path) const {
        const auto said = h->viewer.sidecarService()->reader()({path}, {});
        return said.size() == 1 && said.front().known ? int(said.front().rating().value_or(-100)) : -100;
    }
    bool openPhotos(const Media& media, int at = 0) {
        h->viewer.open(media.path(at));
        h->window->requestActivate();
        if (!QTest::qWaitFor([&] { return QGuiApplication::focusWindow() == h->window; }, kWait)) return false;
        if (!QTest::qWaitFor([&] { return h->viewer.imageReady() && h->viewer.fileCount() == media.count && shownPath() == media.path(at); }, kWait)) return false;
        focusCanvas(*h);
        return QTest::qWaitFor([&] { return h->canvas()->hasActiveFocus() && !flag(*h, "gridScope"); }, kWait);
    }
    bool openGrid(const Media& media, int rows) {
        if (!openPhotos(media)) return false;
        h->viewer.trigger("grid");
        auto* grid = h->window->findChild<QQuickItem*>("photoGridView");
        return grid && QTest::qWaitFor([&] {
            return flag(*h, "gridScope") && grid->hasActiveFocus() && grid->property("count").toInt() == rows && !h->fileGrid.loading() && !h->viewer.navigating()
                && h->fileGrid.pathAt(h->fileGrid.cursorRow()) == media.path(0);
        }, kWait);
    }
    QQuickItem* tile(const QString& path) const {
        for (auto* cell : namedAll(h->window, "photoGridCell")) if (cell->isVisible() && cell->property("path").toString() == path) return cell;
        return nullptr;
    }
    bool showsOnTile(const QString& path, const char* part) const { auto* cell = tile(path); auto* item = cell ? within(cell, part) : nullptr; return item && item->isVisible(); }
    int tileStars(const QString& path) const { auto* cell = tile(path); auto* badge = cell ? within(cell, "gridRatingBadge") : nullptr; return badge && badge->isVisible() ? badge->property("rating").toInt() : 0; }
    QQuickItem* part(const char* name) const { return named(h->window, QString::fromLatin1(name)); }
    QString canvasNotice() const { return h->object("deleteFlow")->property("shownNotice").toString(); } // a short one, or one that stays
    void clearNotices() const { // those that stay as well
        auto* flow = h->object("deleteFlow");
        flow->setProperty("noticeText", "");
        for (int i = 0; i < 20 && !flow->property("keptNotice").toString().isEmpty(); ++i) QMetaObject::invokeMethod(flow, "closeNotice");
    }
    QString gridNotice() const { return h->object("photoGrid")->property("noticeText").toString(); }
    // Before a test's folder goes: a write that fails afterwards would be the next test's notice.
    bool allWritten(const Media& media) const { return QTest::qWaitFor([&] { for (int i = 0; i < media.count; ++i) if (!isWritten(media.path(i))) return false; return true; }, kWait); }
    void click(const char* name) const { QTest::mouseClick(h->window, Qt::LeftButton, Qt::NoModifier, sceneCenter(part(name))); }
    void press(int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) const { QTest::keyClick(h->window, Qt::Key(key), modifiers); }
    // A key as the keyboard sends it, with its scan code and without the repeat mark. True: it ran a shortcut.
    bool keyDown(int key, Qt::KeyboardModifiers modifiers, quint32 scanCode, const QString& text) const {
        static ulong time = 1000;
        return QWindowSystemInterface::handleShortcutEvent(h->window, ++time, key, modifiers, scanCode, 0, 0, text);
    }
    void keyUp(int key, quint32 scanCode) const { QKeyEvent up(QEvent::KeyRelease, key, Qt::NoModifier, scanCode, 0, 0); QCoreApplication::sendEvent(h->window, &up); }
private slots:
    void initTestCase() {
        QVERIFY(profile.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", profile.filePath("config").toUtf8()); QVERIFY(QDir().mkpath(profile.filePath("config")));
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        QAccessible::setActive(true);
        QTest::failOnWarning(QRegularExpression("CullingBar.qml|MarkGlyph.qml|MarkChips.qml|LabelMark.qml|SavingMarks.qml|PhotoGrid.qml"));
        journal = OperationJournal::open(journalDir(), nullptr); QVERIFY(journal);
        installJournal();
        h = std::make_unique<Harness>(); QVERIFY(h->window);
        culling = qobject_cast<CullingController*>(h->viewer.culling()); QVERIFY(culling);
        h->viewer.setFilmstripVisible(false);
        qGuiApp->setQuitOnLastWindowClosed(false);
        h->window->resize(kLarge); h->window->show();
        QVERIFY(QTest::qWaitForWindowExposed(h->window)); QVERIFY(activate(*h));
        for (const char* key : {"0", "1", "2", "3", "4", "5", "6", "9", "N", "P", "U", "X", "Ctrl+1"}) WAIT_FIRST_KEY(*h, QString::fromLatin1(key));
    }
    void init() {
        QTest::failOnWarning(QRegularExpression("CullingBar.qml|MarkGlyph.qml|MarkChips.qml|LabelMark.qml|SavingMarks.qml|PhotoGrid.qml"));
        if (flag(*h, "gridMode")) h->viewer.trigger("grid");
        h->window->setProperty("focusMode", false);
        h->viewer.setTextScale(1); h->viewer.setLargeTargets(false); h->viewer.setHighContrast(false);
        culling->setAdvance(false);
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
    void cleanupTestCase() { h.reset(); mutation_journal::install(nullptr); journal.reset(); setRatingOverlay({}); qunsetenv("GLANCELOT_CONFIG_DIR"); }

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
        for (const auto& [photo, stars] : pressed) QTRY_VERIFY2_WITH_TIMEOUT(isWritten(photo), qPrintable(photo), kWait);
        for (int i = 0; i < 20; ++i) {
            const auto mine = pressed.find(media.path(i));
            QCOMPARE(inFile(media.path(i)), mine == pressed.end() ? -100 : mine->second);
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
        QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "gridScope") && !h->fileGrid.loading() && h->fileGrid.count() == 4 && h->fileGrid.cursorRow() >= 0, kWait);
        QVERIFY(culling->mark("rate-0", {media.path(3)}));
        press(Qt::Key_N);
        QTRY_COMPARE_WITH_TIMEOUT(h->fileGrid.pathAt(h->fileGrid.cursorRow()), media.path(3), kWait);
        QVERIFY(flag(*h, "gridMode")); QVERIFY(allWritten(media));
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
        QTest::addColumn<QSize>("size"); QTest::addColumn<double>("text"); QTest::addColumn<bool>("large"); QTest::addColumn<bool>("contrast");
        QTest::newRow("usual") << kLarge << 1.0 << false << false;
        QTest::newRow("smallest window") << kSmall << 1.0 << false << false;
        QTest::newRow("smallest window, 200 % text") << kSmall << 2.0 << false << false;
        QTest::newRow("smallest window, 200 % text, large controls, high contrast") << kSmall << 2.0 << true << true;
    }
    void theBarFits() {
        QFETCH(QSize, size); QFETCH(double, text); QFETCH(bool, large); QFETCH(bool, contrast);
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
        for (const char* name : {"cullingStar1", "cullingStar5", "cullingPick", "cullingReject", "cullingLabel-red", "cullingLabel-yellow", "cullingLabel-green", "cullingLabel-blue", "cullingNextUnreviewed", "cullingAdvanceButton"}) {
            auto* button = part(name); QVERIFY2(button && button->isVisible(), name);
            const QRectF where = place(button);
            QVERIFY2(bar.contains(where), name); QVERIFY2(where.width() >= (large ? 44 : 24) && where.height() >= (large ? 44 : 24), name);
            QVERIFY2(!spoken(button).isEmpty(), name);
            for (const QRectF& other : taken) QVERIFY2(!other.adjusted(0.5, 0.5, -0.5, -0.5).intersects(where), name);
            taken << where;
        }
        if (text == 1.0) QCOMPARE(taken.back().y(), taken.front().y()); // one row where there is room
        auto* toast = part("statusToast");
        QVERIFY(!toast->isVisible() || place(toast).top() >= place(part("topBar")).bottom()); // no room, no note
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
        QVERIFY(!QFile::exists(media.dir.filePath("p1.xmp"))); QVERIFY(media.untouched());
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
    // Log-off and shutdown: the system is held up until the marks are saved, and nobody is asked, not even about a close meanwhile.
    void theEndOfTheSessionWaitsWithoutAsking() {
        Photos media(1); QVERIFY(openPhotos(media));
        QSemaphore gate{0};
        const auto calm = qScopeGuard([] { journal::detail::setHookForTesting({}); });
        const auto release = qScopeGuard([&] { gate.release(1000); }); // before the hook goes
        journal::detail::setHookForTesting([&gate](journal::detail::Point point, const QString&) {
            if (point == journal::detail::Point::IntentsDurable) gate.tryAcquire(1, 4 * kWait);
            return false;
        });
        QSignalSpy patience(h->object("savingMarksPatience"), SIGNAL(triggered())); QVERIFY(patience.isValid());
        press(Qt::Key_3);
        QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 3, kWait); QVERIFY(culling->saving());
        bool held = false, asked = false, closed = false;
        QTimer meanwhile;
        meanwhile.setInterval(10);
        connect(&meanwhile, &QTimer::timeout, this, [&] {
            if (!held) { held = culling->sessionEnding() && culling->saving(); h->window->close(); closed = !h->window->isVisible(); return; }
            if (patience.isEmpty()) return;            // the moment at which the window would ask
            asked = h->object("savingMarks")->property("visible").toBool();
            meanwhile.stop();
            gate.release(1000);
        });
        meanwhile.start();
        static_cast<QGuiApplicationPrivate*>(QObjectPrivate::get(qGuiApp))->commitData(); // what the platform calls
        QVERIFY(held); QVERIFY(!closed); QCOMPARE(patience.size(), 1); QVERIFY(!asked);
        QVERIFY(!culling->saving()); QVERIFY(!culling->sessionEnding());
        QCOMPARE(inFile(media.path(0)), 3); QVERIFY(media.untouched());
        QTRY_VERIFY_WITH_TIMEOUT(!h->window->isVisible(), kWait);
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
        // Holds the write's thread as a drive that doesn't answer does.
        journal::detail::setHookForTesting([&gate](journal::detail::Point point, const QString&) {
            if (point == journal::detail::Point::IntentsDurable) gate.tryAcquire(1, 4 * kWait);
            return false;
        });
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
        journal::detail::setHookForTesting([&gate](journal::detail::Point point, const QString&) {
            if (point == journal::detail::Point::IntentsDurable) gate.tryAcquire(1, 4 * kWait);
            return false;
        });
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
    // The system wanted to end the session, the drive doesn't answer, and the person told the system to stay. The app still waits for the
    // marks, and the window can be closed all the same. "Before" is a close that came before the drive counted as gone.
    void aDriveThatDoesntAnswerDoesntTrapTheWindow_data() { QTest::addColumn<bool>("before"); QTest::newRow("closed before") << true; QTest::newRow("closed after") << false; }
    void aDriveThatDoesntAnswerDoesntTrapTheWindow() {
        QFETCH(bool, before);
        Photos media(1); QVERIFY(openPhotos(media));
        QSemaphore gate{0};
        const auto calm = qScopeGuard([this] { journal::detail::setHookForTesting({}); culling->setStalledAfterForTesting(60000); });
        const auto release = qScopeGuard([&] { gate.release(1000); }); // before the hook goes
        journal::detail::setHookForTesting([&gate](journal::detail::Point point, const QString&) {
            if (point == journal::detail::Point::IntentsDurable) gate.tryAcquire(1, 4 * kWait);
            return false;
        });
        culling->setStalledAfterForTesting(before ? 3000 : 100);       // the window asks after a second
        press(Qt::Key_3);
        QTRY_COMPARE_WITH_TIMEOUT(shownStars(), 3, kWait); QVERIFY(culling->saving());
        bool tried = false, stayed = false, asked = false, left = false;
        QDeadlineTimer limit(2 * kWait);
        QTimer meanwhile;
        connect(&meanwhile, &QTimer::timeout, this, [&] {
            if (limit.hasExpired()) { meanwhile.stop(); gate.release(1000); return; }
            if (!tried) {
                if (!before && !culling->stalled()) return;
                tried = culling->sessionEnding();
                h->window->close();
                stayed = h->window->isVisible();
                return;
            }
            if (!h->object("savingMarks")->property("opened").toBool()) return;
            asked = culling->stalled();
            meanwhile.stop();
            h->window->close();
            left = !h->window->isVisible();
            gate.release(1000);
        });
        meanwhile.start(10);
        culling->finishForSessionEnd();
        QVERIFY(tried); QVERIFY(stayed); QVERIFY(asked); QVERIFY(left);
        QTRY_VERIFY_WITH_TIMEOUT(!culling->saving(), kWait);
        QCOMPARE(inFile(media.path(0)), 3); QVERIFY(media.untouched());
        h->window->show(); QVERIFY(QTest::qWaitForWindowExposed(h->window));
        QTRY_VERIFY_WITH_TIMEOUT(!h->object("savingMarks")->property("visible").toBool(), kWait);
    }
    // Only the main window waits: the marks are written while it is there.
    void closingTheReferenceWindowDoesntWait() {
        Photos media(1); QVERIFY(openPhotos(media));
        QSemaphore gate{0};
        const auto calm = qScopeGuard([] { journal::detail::setHookForTesting({}); });
        const auto release = qScopeGuard([&] { gate.release(1000); }); // before the hook goes
        journal::detail::setHookForTesting([&gate](journal::detail::Point point, const QString&) {
            if (point == journal::detail::Point::IntentsDurable) gate.tryAcquire(1, 4 * kWait);
            return false;
        });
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
    // Whoever doesn't want to wait is told what that costs.
    void closeAnywaySaysHowManyPhotos() {
        Photos media(2); QVERIFY(openPhotos(media));
        QSemaphore gate{0};
        const auto calm = qScopeGuard([] { journal::detail::setHookForTesting({}); });
        const auto release = qScopeGuard([&] { gate.release(1000); }); // before the hook goes
        journal::detail::setHookForTesting([&gate](journal::detail::Point point, const QString&) {
            if (point == journal::detail::Point::IntentsDurable) gate.tryAcquire(1, 4 * kWait);
            return false;
        });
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
        QVERIFY(culling->saving());
        gate.release(1000);                            // the window is gone, and nothing opens or closes it again
        QTRY_VERIFY_WITH_TIMEOUT(!culling->saving(), kWait);
        QCOMPARE(inFile(media.path(0)), 2); QCOMPARE(inFile(media.path(1)), 4); QVERIFY(media.untouched());
    }
    // How long the window stands still when 20,000 selected photos get a mark, with the grid and its tiles. Without a journal every mark
    // is taken back, which goes the same way as a write that succeeds. What is measured is printed; the limit is for what grows with the
    // square of the number.
    void twentyThousandSelectedPhotos() {
        constexpr int kMany = 20000, kLimitMs = 5000;
        Photos media(1);
        {   const QByteArray bytes = contentOf(media.path(0));
            for (int i = 1; i < kMany; ++i) if (!writeAll(media.path(i), bytes)) QFAIL("can't create the photos");
        }
        h->viewer.open(media.path(0));
        QTRY_VERIFY_WITH_TIMEOUT(h->viewer.imageReady() && h->viewer.fileCount() == kMany && shownPath() == media.path(0), 120000);
        h->viewer.trigger("grid");
        QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "gridScope") && !h->fileGrid.loading() && h->fileGrid.count() == kMany, 120000);
        mutation_journal::install(nullptr);
        const auto again = qScopeGuard([this] { installJournal(); });
        h->fileGrid.selectAll();
        QCOMPARE(h->fileGrid.selectedCount(), kMany);
        QElapsedTimer clock;
        QVariant photos;
        clock.start();
        QVERIFY(QMetaObject::invokeMethod(h->object("photoGrid"), "photoTargets", Q_RETURN_ARG(QVariant, photos)));
        const qint64 targets = clock.restart();
        press(Qt::Key_3);
        const qint64 key = clock.elapsed();
        QVERIFY(culling->saving());
        qint64 longest = 0;
        QDeadlineTimer limit(120000);
        while (culling->saving() && !limit.hasExpired()) {
            clock.restart();
            QCoreApplication::processEvents();         // doesn't wait, so all of the time is work
            longest = std::max(longest, clock.elapsed());
        }
        qInfo("20,000 selected photos: finding them %lld ms, the key press %lld ms, the longest wait until the end %lld ms",
              static_cast<long long>(targets), static_cast<long long>(key), static_cast<long long>(longest));
        QVERIFY(!culling->saving());
        QVERIFY2(canvasNotice().contains(QStringLiteral("%L1 other photos").arg(kMany - 1)), qPrintable(canvasNotice()));
        QVERIFY(key < kLimitMs && longest < kLimitMs);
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
};

QTEST_MAIN(CullingUiTests)
#include "culling_ui_tests.moc"
