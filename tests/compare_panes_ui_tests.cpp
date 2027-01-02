// C3 (F026): comparing photos through the shipped Main.qml with the real decoder. Generated photos in folders made here; one window
// for the whole program. The trash is a stand-in that counts and moves nothing. What a pane decodes: tests/compare_panes_tests.cpp.
#include "ui_test_support.hpp"
#include "fs_revision.hpp"
#include "glancelot/seen_files.hpp"
#include <functional>
#include <QAccessible>
#include <QCryptographicHash>
#include <QDirIterator>
#include <QDropEvent>
#include <QMimeData>
#include <QScopeGuard>
#include <QSignalSpy>
#include <qpa/qwindowsysteminterface.h>
#include <atomic>

namespace {
constexpr int kWait = 15000;
struct CountingTrash final : glancelot::TrashBackend {
    std::shared_ptr<std::atomic_int> calls;
    explicit CountingTrash(std::shared_ptr<std::atomic_int> counter) : calls(std::move(counter)) {}
    glancelot::DeleteResult moveToTrash(const glancelot::MutationTarget& target) override { ++*calls; return {target.path, glancelot::DeleteOutcome::Cancelled, {}}; }
};
QByteArray contentsOf(const QString& path) { QFile file(path); return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray(); }
// Every file below a folder: its name, its time and what is in it.
QStringList everythingIn(const QString& folder) {
    QStringList found;
    for (QDirIterator it(folder, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories); it.hasNext();) {
        const QFileInfo info(it.next());
        found << info.filePath() + " " + QString::number(info.lastModified().toMSecsSinceEpoch()) + " " + QCryptographicHash::hash(contentsOf(info.filePath()), QCryptographicHash::Sha1).toHex();
    }
    found.sort();
    return found;
}
QStringList announcements;
void recordAnnouncements(QAccessibleEvent* event) {
    if (event->type() == QAccessible::Announcement) announcements << static_cast<QAccessibleAnnouncementEvent*>(event)->message();
}
bool paneMode(const QString& mode) { return mode.startsWith(QStringLiteral("compare")); }
} // namespace

#define WAIT_FOR(condition) QTRY_VERIFY_WITH_TIMEOUT(condition, kWait)

class ComparePanesUiTests final : public QObject {
    Q_OBJECT
    QTemporaryDir config;
    std::shared_ptr<std::atomic_int> trashed = std::make_shared<std::atomic_int>(0);
    std::unique_ptr<Harness> h;
    std::unique_ptr<Media> media; // of the running test

    QObject* compare() { return h->viewer.property("compare").value<QObject*>(); }
    QObject* flow() { return h->object("compareFlow"); }
    QObject* deleteFlow() { return h->object("deleteFlow"); }
    int photos() { return compare()->property("photoCount").toInt(); }
    int active() { return compare()->property("activePane").toInt(); }
    QVariantMap row(int pane) { return compare()->property("candidates").toList().value(pane).toMap(); }
    QString activeName() { return QFileInfo(compare()->property("activePath").toString()).fileName(); }
    QString mode() { return h->layout.property("contentMode").toString(); }
    QString notice() { return deleteFlow()->property("noticeText").toString(); }
    void clearNotice() { deleteFlow()->setProperty("noticeText", QString()); }
    QQuickItem* part(const QString& name) { return named(h->window, name); }
    QQuickItem* pane(int index) { return part(QString("comparePane-%1").arg(index)); }
    QQuickItem* in(QQuickItem* root, const QString& name) {
        QList<QQuickItem*> pending{root};
        while (!pending.isEmpty()) { auto* item = pending.takeFirst(); if (item->objectName() == name) return item; pending << item->childItems(); }
        return nullptr;
    }
    ImageCanvas* picture(int index) { return qobject_cast<ImageCanvas*>(in(pane(index), "compareCanvas")); }
    QStringList names() { // in the order in which they stand
        QStringList found;
        for (const auto& value : compare()->property("candidates").toList()) if (value.toMap()["state"].toString() != "empty") found << value.toMap()["name"].toString();
        return found;
    }
    bool allReady() {
        for (const auto& value : compare()->property("candidates").toList()) { const auto state = value.toMap()["state"].toString(); if (state != "empty" && state != "ready") return false; }
        return photos() > 0;
    }
    bool comparing() { return flag(*h, "comparing"); }
    bool closed() { return !comparing() && !compare()->property("open").toBool() && !part("compareView"); }
    QVariant ask(QObject* object, const char* function, const QVariant& value) {
        QVariant answer; QMetaObject::invokeMethod(object, function, Q_RETURN_ARG(QVariant, answer), Q_ARG(QVariant, value)); return answer;
    }
    void run(const QString& id) { QMetaObject::invokeMethod(h->window, "invoke", Q_ARG(QVariant, id)); }
    void press(Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) { QTest::keyClick(h->window, key, modifiers); }
    void click(QQuickItem* item, Qt::MouseButton button = Qt::LeftButton, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QTest::mouseMove(h->window, sceneCenter(item)); QTest::mouseClick(h->window, button, modifiers, sceneCenter(item));
    }
    // What a menu or a list shows gets its place when that is laid out. An item that moves between press and release isn't clicked, so it has
    // to stay where it is for two frames first. `find` is asked each time: a list can make its items anew.
    bool inItsPlace(const std::function<QQuickItem*()>& find) {
        QSignalSpy frames(h->window, &QQuickWindow::frameSwapped);
        QPoint at; int still = 0;
        return QTest::qWaitFor([&] {
            if (frames.isEmpty()) { h->window->update(); return false; }
            frames.clear();
            auto* item = find();
            const QPoint now = item ? sceneCenter(item) : QPoint();
            still = item && item->isVisible() && item->isEnabled() && now == at ? still + 1 : 0;
            at = now;
            return still >= 2;
        }, kWait);
    }
    bool choose(QObject* menu, const QString& id) { // clicks a row of an open menu
        auto* entry = menu->findChild<QQuickItem*>("menuItem-" + id);
        if (!entry || !inItsPlace([&] { return menu->property("opened").toBool() ? entry : nullptr; })) return false;
        click(entry);
        return QTest::qWaitFor([&] { return !menuOpen(menu); }, kWait);
    }
    QString whatShows() { return QString("%1, %2 photos: %3; the window says \"%4\"").arg(mode()).arg(photos()).arg(names().join(' '), notice()); }
    // As the system reports a key that stays down: one press, then its repeats, through the window's shortcuts.
    void holdKey(Qt::Key key, int repeats, bool pressed = true) {
        using Input = QWindowSystemInterface;
        for (int i = pressed ? 0 : 1; i <= repeats; ++i) { Input::handleKeyEvent<Input::SynchronousDelivery>(h->window, QEvent::KeyPress, key, Qt::NoModifier, QString(), i > 0); QCoreApplication::processEvents(); }
        Input::handleKeyEvent<Input::SynchronousDelivery>(h->window, QEvent::KeyRelease, key, Qt::NoModifier);
    }
    void dropFile(const QString& path) { // from another program, onto the middle of the window
        QMimeData mime; mime.setUrls({QUrl::fromLocalFile(path)});
        const QPoint at(h->window->width() / 2, h->window->height() / 2);
        QDragEnterEvent enter(at, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier); QCoreApplication::sendEvent(h->window, &enter);
        QDropEvent drop(QPointF(at), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier); QCoreApplication::sendEvent(h->window, &drop);
    }
    QQuickWindow* infoWindow() { // the info panel's own, while it has one
        for (auto* window : QGuiApplication::topLevelWindows()) if (window->objectName() == "detached-metadata" && window->isVisible()) return qobject_cast<QQuickWindow*>(window);
        return nullptr;
    }
    QString viewerFile() { return QFileInfo(h->viewer.filePath()).fileName(); }
    bool size(QSize wanted) {
        h->window->resize(wanted);
        return QTest::qWaitFor([&] { return h->window->contentItem()->width() == wanted.width() && h->window->contentItem()->height() == wanted.height(); }, kWait);
    }
    bool openPhotos(int count) {
        media = std::make_unique<Media>(count, QSize(1200, 800));
        h->viewer.open(media->path(0));
        return QTest::qWaitFor([&] { return h->viewer.imageReady() && h->viewer.fileCount() == count && QDir::cleanPath(h->viewer.filePath()) == QDir::cleanPath(media->path(0)); }, kWait);
    }
    bool openGrid(const QList<int>& chosen) {
        h->viewer.trigger("view-grid");
        if (!QTest::qWaitFor([&] { return flag(*h, "gridMode") && h->fileGrid.count() == media->count && !part("photoGrid")->property("placeCursor").toBool(); }, kWait)) return false;
        h->fileGrid.clearSelection();
        for (const int photo : chosen) QMetaObject::invokeMethod(part("photoGrid"), "select", Q_ARG(QVariant, h->fileGrid.rowOf(media->path(photo))), Q_ARG(QVariant, photo == chosen.first() ? QVariant() : QVariant(int(DirectoryEntryModel::Toggle))));
        QMetaObject::invokeMethod(h->window, "focusContent");
        return QTest::qWaitFor([&] { return h->fileGrid.selectedPaths().size() == chosen.size(); }, kWait);
    }
    // Photos of a new folder, chosen in the grid and compared; `chosen` counts from 0.
    bool startWith(const QList<int>& chosen, int folder = 6) {
        if (!openPhotos(folder) || !openGrid(chosen)) return false;
        run("compare");
        return QTest::qWaitFor([&] { return comparing() && photos() == chosen.size() && allReady() && pane(active())->hasActiveFocus(); }, kWait);
    }
    QList<QQuickItem*> stripCells() {
        QList<QQuickItem*> cells, pending{part("filmstripList")};
        while (!pending.isEmpty()) { auto* item = pending.takeFirst(); if (item->property("isCurrent").isValid() && item->property("chosen").isValid()) cells << item; pending << item->childItems(); }
        return cells;
    }
    QQuickItem* stripCell(int photo) {
        for (auto* cell : stripCells()) if (QDir::cleanPath(cell->property("path").toString()) == QDir::cleanPath(media->path(photo))) return cell;
        return nullptr;
    }
    bool showStrip() {
        h->viewer.trigger("view-preview"); h->viewer.setFilmstripVisible(true); QMetaObject::invokeMethod(h->window, "wakeHud");
        return QTest::qWaitFor([&] { return part("filmstripList")->isVisible() && stripCell(0) && stripCell(2) && stripCell(2)->width() > 0; }, kWait)
            && inItsPlace([this] { return stripCell(0); }) && inItsPlace([this] { return stripCell(2); });
    }

private slots:
    void initTestCase() {
        QVERIFY(config.isValid()); qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        h = std::make_unique<Harness>(std::make_unique<CountingTrash>(trashed)); QVERIFY(h->window && compare() && flow() && deleteFlow());
        h->layout.setSlot(1); // as in the app's first window
        h->viewer.setFilmstripVisible(false);
        QVERIFY(size({1180, 780})); QVERIFY(activate(*h));
    }
    void cleanup() {
        if (!h) return;
        QGuiApplication::setLayoutDirection(Qt::LeftToRight);
        h->viewer.setTextScale(1); h->viewer.setHighContrast(false); h->viewer.setFilmstripVisible(false);
        QMetaObject::invokeMethod(compare(), "end"); clearNotice();
        QVERIFY(QTest::qWaitFor([&] { return closed() && !flag(*h, "modalOpen"); }, kWait));
        if (infoWindow()) { h->viewer.trigger("toggle-metadata"); QVERIFY(QTest::qWaitFor([&] { return !infoWindow(); }, kWait)); QVERIFY(activate(*h)); }
        h->window->setProperty("layoutEditing", false);
        h->viewer.trigger("view-preview");
        QVERIFY(size({1180, 780}));
        QCOMPARE(trashed->load(), 0); // no test here deletes anything
    }
    void cleanupTestCase() { h.reset(); media.reset(); qunsetenv("GLANCELOT_CONFIG_DIR"); }

    // ---- beginning and ending ----
    void photosChosenInTheGridAreCompared_data() {
        QTest::addColumn<QList<int>>("chosen"); QTest::addColumn<QString>("mode");
        QTest::newRow("two") << QList<int>{1, 3} << "compare2";
        QTest::newRow("three") << QList<int>{1, 2, 4} << "compare4";
        QTest::newRow("four, with the open photo") << QList<int>{1, 0, 3, 5} << "compare4";
    }
    void photosChosenInTheGridAreCompared() {
        QFETCH(QList<int>, chosen); QFETCH(QString, mode);
        QVERIFY(openPhotos(6)); QVERIFY(openGrid(chosen));
        WAIT_FIRST_KEY(*h, "Alt+C");
        press(Qt::Key_C, Qt::AltModifier);
        WAIT_FOR(comparing() && allReady());
        QCOMPARE(this->mode(), mode); QCOMPARE(photos(), int(chosen.size()));
        QStringList wanted; for (const int photo : chosen) wanted << QString("p%1.png").arg(photo + 1);
        QStringList shown = names(); QVERIFY2(!chosen.contains(0) || shown.first() == "p1.png", qPrintable(shown.join(' '))); // the open photo comes first
        wanted.sort(); shown.sort(); QCOMPARE(shown, wanted);
        QVERIFY(h->canvas()->imageValue().value<glancelot::PhotoImage>().isNull()); QVERIFY(h->canvas()->isVisible()); // it lets go of its texture, and for that it is drawn
        WAIT_FOR(pane(active())->hasActiveFocus());
        press(Qt::Key_Escape);
        WAIT_FOR(closed());
        QVERIFY(flag(*h, "gridMode")); QCOMPARE(h->fileGrid.selectedPaths().size(), chosen.size());
        QCOMPARE(QDir::cleanPath(h->viewer.filePath()), QDir::cleanPath(media->path(0)));
        WAIT_FOR(flag(*h, "gridScope") && h->window->activeFocusItem() != nullptr);
    }
    void anotherNumberOfPhotosSaysWhatToSelect() {
        QVERIFY(openPhotos(6));
        for (const auto& chosen : {QList<int>{}, QList<int>{2}, QList<int>{0, 1, 2, 3, 4}}) {
            QVERIFY(openGrid(chosen)); clearNotice(); run("compare");
            QVERIFY(!comparing()); QVERIFY2(notice().contains(chosen.size() > 4 ? "Select fewer" : "Select 2 to 4"), qPrintable(notice()));
        }
        QVERIFY(openGrid({0})); clearNotice(); run("compare-with-current"); // only the open one itself
        QVERIFY(!comparing()); QVERIFY2(notice().contains("Select 1 to 3 other photos"), qPrintable(notice()));
        // The photo view doesn't use a selection that nobody sees.
        QVERIFY(openGrid({1, 2})); h->viewer.trigger("view-preview"); WAIT_FOR(!flag(*h, "gridMode")); clearNotice(); run("compare");
        QVERIFY(!comparing()); QVERIFY2(notice().contains("in the grid"), qPrintable(notice()));
    }
    void theOpenPhotoIsComparedWithTheSelectedOnes() {
        QVERIFY(openPhotos(6)); QVERIFY(openGrid({4}));
        WAIT_FIRST_KEY(*h, "Alt+Shift+C");
        press(Qt::Key_C, Qt::AltModifier | Qt::ShiftModifier);
        WAIT_FOR(comparing() && allReady());
        QCOMPARE(names(), QStringList({"p1.png", "p5.png"}));
    }
    void theGridsMenuOffersIt() {
        QVERIFY(openPhotos(6)); QVERIFY(openGrid({1, 2}));
        QObject* menu = h->object("gridContextMenu"); QVERIFY(menu);
        QVERIFY(QMetaObject::invokeMethod(h->window, "openGridMenu", Q_ARG(QVariant, 200), Q_ARG(QVariant, 200), Q_ARG(QVariant, h->fileGrid.rowOf(media->path(1)))));
        WAIT_FOR(menuOpen(menu));
        auto* entry = menu->findChild<QQuickItem*>("menuItem-compare"); QVERIFY(entry); WAIT_FOR(entry->isVisible()); QVERIFY(entry->isEnabled());
        QVERIFY(choose(menu, "compare"));
        QTRY_VERIFY2_WITH_TIMEOUT(comparing() && allReady(), qPrintable(whatShows()), kWait);
        QCOMPARE(photos(), 2);
        press(Qt::Key_Escape); WAIT_FOR(closed());
        QVERIFY(openGrid({1}));
        QVERIFY(QMetaObject::invokeMethod(h->window, "openGridMenu", Q_ARG(QVariant, 200), Q_ARG(QVariant, 200), Q_ARG(QVariant, h->fileGrid.rowOf(media->path(1)))));
        WAIT_FOR(menuOpen(menu)); QVERIFY(!entry->isVisible()); // one photo: only with the open one
        auto* withOpen = menu->findChild<QQuickItem*>("menuItem-compare-with-current"); QVERIFY(withOpen && withOpen->isVisible());
        closeMenu(menu); WAIT_FOR(!menuOpen(menu));
    }
    void photosAreChosenInTheFilmstripToo() {
        QVERIFY(openPhotos(6)); QVERIFY(showStrip());
        click(stripCell(2), Qt::LeftButton, Qt::ControlModifier);
        QCOMPARE(QFileInfo(h->viewer.filePath()).fileName(), QString("p1.png")); // it doesn't open
        QVERIFY2(stripCell(0)->property("chosen").toBool() && stripCell(2)->property("chosen").toBool(), // the open photo came along
            qPrintable(QString("marked: %1").arg(part("filmstrip")->property("marked").toStringList().join(' '))));
        click(stripCell(1), Qt::LeftButton, Qt::ControlModifier); click(stripCell(1), Qt::LeftButton, Qt::ControlModifier);
        QVERIFY(!stripCell(1)->property("chosen").toBool());
        QObject* menu = h->object("filmstripContextMenu"); QVERIFY(menu);
        click(stripCell(2), Qt::RightButton); WAIT_FOR(menuOpen(menu));
        auto* entry = menu->findChild<QQuickItem*>("menuItem-compare"); QVERIFY(entry && entry->isVisible());
        QVERIFY(choose(menu, "compare"));
        WAIT_FOR(comparing() && allReady()); QCOMPARE(names(), QStringList({"p1.png", "p3.png"}));
        press(Qt::Key_Escape); WAIT_FOR(closed()); QVERIFY(showStrip());
        QVERIFY(!stripCell(2)->property("chosen").toBool());
        // One photo from its own menu, with the open one.
        WAIT_FOR(!menuOpen(menu)); click(stripCell(1), Qt::RightButton); WAIT_FOR(menuOpen(menu));
        QVERIFY(choose(menu, "compare-with-current"));
        WAIT_FOR(comparing() && allReady()); QCOMPARE(names(), QStringList({"p1.png", "p2.png"}));
        // A plain click still opens, and the marks are gone.
        press(Qt::Key_Escape); WAIT_FOR(closed()); QVERIFY(showStrip());
        click(stripCell(1), Qt::LeftButton, Qt::ControlModifier); click(stripCell(2));
        WAIT_FOR(QFileInfo(h->viewer.filePath()).fileName() == "p3.png" && h->viewer.imageReady());
        for (auto* cell : stripCells()) QVERIFY(!cell->property("chosen").toBool());
    }
    // The marks count as long as somebody sees them, so they stay in sight.
    void photosChosenInTheFilmstripStayInSight() {
        QVERIFY(openPhotos(6)); QVERIFY(showStrip());
        auto* strip = part("filmstrip"); QVERIFY(strip);
        click(stripCell(2), Qt::LeftButton, Qt::ControlModifier);
        const QPoint photo(h->window->width() / 2, h->window->height() / 2);
        QTest::mouseMove(h->window, photo + QPoint(9, 9)); QTest::mouseMove(h->window, photo);
        WAIT_FOR(!strip->property("hovered").toBool()); QCOMPARE(strip->property("focusedCells").toInt(), 0);
        QVERIFY(strip->property("keepOpen").toBool());
        QTest::qWait(3000); // sleep-ok: the bars would hide in this time, after 2.4 s
        QVERIFY(flag(*h, "hudVisible") && strip->isVisible() && stripCell(2)->property("chosen").toBool());
        WAIT_FIRST_KEY(*h, "Alt+C"); press(Qt::Key_C, Qt::AltModifier);
        WAIT_FOR(comparing() && allReady()); QCOMPARE(names(), QStringList({"p1.png", "p3.png"}));
        press(Qt::Key_Escape); WAIT_FOR(closed()); QVERIFY(showStrip());
        QVERIFY(strip->property("marked").toList().isEmpty());
        // Escape takes the choice back first, and only then does what it always does.
        h->viewer.setMetadataVisible(true); click(stripCell(1), Qt::LeftButton, Qt::ControlModifier); QCOMPARE(strip->property("marked").toList().size(), 2);
        press(Qt::Key_Escape); WAIT_FOR(strip->property("marked").toList().isEmpty()); QVERIFY(h->viewer.isMetadataVisible() && strip->isVisible());
        press(Qt::Key_Escape); WAIT_FOR(!h->viewer.isMetadataVisible()); QVERIFY(showStrip());
        // A strip that is switched off holds nothing open.
        click(stripCell(1), Qt::LeftButton, Qt::ControlModifier); QCOMPARE(strip->property("marked").toList().size(), 2);
        QTest::mouseMove(h->window, photo); WAIT_FOR(!strip->property("hovered").toBool()); QVERIFY(strip->property("keepOpen").toBool());
        h->viewer.setFilmstripVisible(false); WAIT_FOR(!strip->isVisible() && !strip->property("keepOpen").toBool());
        // Nor does a choice that was taken back.
        QVERIFY(showStrip()); click(stripCell(1), Qt::LeftButton, Qt::ControlModifier); QVERIFY(strip->property("marked").toList().isEmpty());
    }
    void aHeldEscapeEndsOnlyTheComparison() {
        QVERIFY(startWith({1, 2}));
        holdKey(Qt::Key_Escape, 10);
        WAIT_FOR(closed()); QVERIFY(flag(*h, "gridMode")); QCOMPARE(h->fileGrid.selectedPaths().size(), 2);
    }
    // The key went down somewhere else, and its repeats arrive in the folder tree.
    void aHeldEscapeStaysInTheFolderTree() {
        const auto hide = qScopeGuard([&] { h->viewer.setTreeVisible(false); h->viewer.setTreePinned(false); });
        QVERIFY(openPhotos(3)); h->viewer.setTreeVisible(true); h->viewer.setTreePinned(true);
        auto* tree = part("folderTree"); QVERIFY(tree);
        WAIT_FOR([&] { if (h->window->property("focusRegion").toString() != "tree") QMetaObject::invokeMethod(tree, "focusList"); return h->window->property("focusRegion").toString() == "tree"; }());
        holdKey(Qt::Key_Escape, 5, false); QCOMPARE(h->window->property("focusRegion").toString(), QString("tree"));
        press(Qt::Key_Escape); WAIT_FOR(h->window->property("focusRegion").toString() != "tree");
    }
    void photosThatCantBeComparedAreAnswered() {
        QVERIFY(openPhotos(3)); QVERIFY(openGrid({1, 2})); clearNotice();
        QVERIFY(QMetaObject::invokeMethod(flow(), "begin", Q_ARG(QVariant, QStringList({media->path(1), media->path(1)})))); // one photo twice
        QVERIFY(!comparing()); QCOMPARE(mode(), QString("grid")); QVERIFY2(notice().contains("can't be compared"), qPrintable(notice()));
    }
    void arrangingPanesEndsWhenPhotosAreCompared() {
        QVERIFY(openPhotos(3)); QVERIFY(openGrid({1, 2}));
        run("arrange-panes"); WAIT_FOR(flag(*h, "layoutEditing"));
        run("compare"); WAIT_FOR(comparing() && allReady()); QVERIFY(!flag(*h, "layoutEditing"));
        WAIT_FOR(pane(active())->hasActiveFocus());
    }
    void theOpenPhotoComesBackWithoutBeingReadAgain() {
        QVERIFY(openPhotos(4)); QVERIFY(showStrip());
        h->canvas()->zoomTo(2); h->canvas()->panBy(60, 40);
        click(stripCell(1), Qt::LeftButton, Qt::ControlModifier); run("compare"); WAIT_FOR(comparing() && allReady());
        WAIT_FOR(activeName() == "p1.png" && pane(active())->hasActiveFocus());
        QSignalSpy opened(&h->viewer, &ViewerController::photoOpened);
        press(Qt::Key_Return);
        WAIT_FOR(closed() && h->canvas()->hasActiveFocus());
        QCOMPARE(opened.size(), 0); QVERIFY(h->viewer.imageReady()); WAIT_FOR(h->canvas()->zoom() == 2.0);
        QVERIFY(!h->canvas()->imageValue().value<glancelot::PhotoImage>().isNull());
    }
    void theOpenPhotoOpenedAgainEndsItToo() { // as the dialog for opening does it
        QVERIFY(startWith({1, 2}));
        h->viewer.open(media->path(0)); QVERIFY(QMetaObject::invokeMethod(h->window, "showCanvas"));
        WAIT_FOR(closed() && h->viewer.imageReady() && h->canvas()->hasActiveFocus()); QVERIFY(!flag(*h, "gridMode")); QCOMPARE(viewerFile(), QString("p1.png"));
    }
    void aPhotoDroppedOnTheComparison() {
        QVERIFY(startWith({1, 2}));
        press(Qt::Key_Right); WAIT_FOR(active() == 1);
        dropFile(media->path(0)); // the open photo: into the selected place
        WAIT_FOR(names() == QStringList({"p2.png", "p1.png"}) && allReady()); QVERIFY(comparing()); QCOMPARE(active(), 1);
        press(Qt::Key_Left); WAIT_FOR(active() == 0);
        dropFile(media->path(0)); // it is there already, so it is selected
        WAIT_FOR(active() == 1 && pane(1)->hasActiveFocus()); QCOMPARE(names(), QStringList({"p2.png", "p1.png"})); QVERIFY(comparing());
        dropFile(media->path(4)); // another one opens, as always
        WAIT_FOR(closed() && h->viewer.imageReady() && viewerFile() == "p5.png"); QVERIFY(!flag(*h, "gridMode"));
    }
    void thePhotoComesBackAsItWas() {
        QVERIFY(openPhotos(4)); QVERIFY(showStrip());
        h->canvas()->zoomTo(2); h->canvas()->panBy(60, 40);
        const QVariantMap before = h->canvas()->viewState();
        click(stripCell(1), Qt::LeftButton, Qt::ControlModifier); run("compare"); WAIT_FOR(comparing() && allReady());
        QVERIFY(h->canvas()->imageValue().value<glancelot::PhotoImage>().isNull());
        press(Qt::Key_Escape); WAIT_FOR(closed());
        WAIT_FOR(h->canvas()->hasActiveFocus());
        QVERIFY(!h->viewer.photo().isNull()); QCOMPARE(h->canvas()->zoom(), 2.0);
        const QVariantMap after = h->canvas()->viewState();
        for (auto it = before.begin(); it != before.end(); ++it) QVERIFY2(after.value(it.key()) == it.value(), qPrintable(it.key()));
    }
    void anotherViewFolderOrTabEndsIt_data() {
        QTest::addColumn<QString>("command");
        for (const char* command : {"view-grid", "view-preview", "view-combined", "tab-new", "grid"}) QTest::newRow(command) << command;
    }
    void anotherViewFolderOrTabEndsIt() {
        QFETCH(QString, command);
        QVERIFY(startWith({1, 2}));
        h->viewer.trigger(command);
        WAIT_FOR(closed()); QVERIFY(!paneMode(mode()));
        if (command == "view-combined") QCOMPARE(mode(), QString("combined"));
        if (command == "view-grid") QCOMPARE(mode(), QString("grid"));
        if (command == "tab-new") { h->viewer.trigger("tab-close"); WAIT_FOR(h->viewer.tabs().size() <= 1); }
    }
    void openingAnotherPhotoEndsIt() {
        QVERIFY(startWith({1, 2}));
        h->viewer.open(media->path(4));
        WAIT_FOR(closed() && h->viewer.imageReady()); QCOMPARE(QFileInfo(h->viewer.filePath()).fileName(), QString("p5.png"));
    }
    void theReferenceWindowStaysAsItIs() {
        QVERIFY(openPhotos(6)); h->viewer.trigger("view-preview"); run("reference-pin");
        WAIT_FOR(h->viewer.referenceName() == "p1.png" && !h->viewer.referenceImage().isNull());
        auto* other = qobject_cast<QWindow*>(h->object("referenceWindow")); QVERIFY(other); WAIT_FOR(other->isVisible());
        const auto shown = h->viewer.referenceImage().cacheKey();
        QVERIFY(activate(*h)); QVERIFY(openGrid({1, 2})); run("compare"); WAIT_FOR(comparing() && allReady());
        QVERIFY(other->isVisible()); QCOMPARE(h->viewer.referenceImage().cacheKey(), shown);
        run("compare-close"); WAIT_FOR(closed()); QVERIFY(other->isVisible()); QCOMPARE(h->viewer.referenceImage().cacheKey(), shown);
        run("reference-close"); WAIT_FOR(!other->isVisible()); QVERIFY(activate(*h));
    }
    void nothingIsSavedByIt() {
        QVERIFY(openPhotos(6)); QVERIFY(openGrid({1, 2, 3}));
        const auto savedView = [] { PaneLayout saved; saved.setSlot(1); return saved.property("contentMode").toString(); };
        WAIT_FOR(savedView() == "grid"); // all that showing the folder saves: this viewer has no window slot, so it keeps no position
        const QStringList before = everythingIn(config.path()), files = everythingIn(media->dir.path());
        run("compare"); WAIT_FOR(comparing() && allReady());
        press(Qt::Key_L); press(Qt::Key_W); press(Qt::Key_Right); press(Qt::Key_PageDown); WAIT_FOR(allReady()); press(Qt::Key_Delete); WAIT_FOR(photos() == 2);
        PaneLayout other; other.setSlot(1); QVERIFY(!paneMode(other.property("contentMode").toString())); // a window that starts now doesn't compare
        press(Qt::Key_Escape); WAIT_FOR(closed());
        QTest::qWait(1500); // sleep-ok: nothing may be written in this time
        QCOMPARE(everythingIn(media->dir.path()), files);
        QStringList changed;
        for (const QString& entry : everythingIn(config.path())) if (!before.contains(entry) && !entry.contains("session") && !entry.contains("recovery")) changed << entry;
        QVERIFY2(changed.isEmpty(), qPrintable(changed.join('\n')));
    }

    // ---- taking a photo out ----
    void takingAPhotoOutNeverTouchesItsFile() {
        QVERIFY(startWith({0, 1, 2, 3}));
        const QStringList before = everythingIn(media->dir.path());
        const auto untouched = [&] { return trashed->load() == 0 && deleteFlow()->property("phase").toString().isEmpty() && !flag(*h, "modalOpen") && everythingIn(media->dir.path()) == before; };
        press(Qt::Key_Delete); WAIT_FOR(photos() == 3); QVERIFY(untouched());
        WAIT_FOR(pane(active())->hasActiveFocus() && allReady());
        click(in(pane(active()), "compareRemove")); WAIT_FOR(photos() == 2); QVERIFY(untouched());
        part("compareFit")->forceActiveFocus(Qt::TabFocusReason); press(Qt::Key_Backspace); // from a button of the bar as well
        WAIT_FOR(photos() == 1); QVERIFY(untouched());
        // The last one stays, however long the key is held. Otherwise the next press would delete in the grid.
        for (const auto key : {Qt::Key_Delete, Qt::Key_Backspace, Qt::Key_Delete}) { holdKey(key, 10); press(key); }
        QCOMPARE(photos(), 1); QVERIFY(comparing()); QVERIFY(untouched());
        QVERIFY2(notice().contains("last photo"), qPrintable(notice()));
        QVERIFY(!in(pane(active()), "compareRemove")->isVisible());
    }
    void aKeyThatStaysDownTakesOnePhotoOut() {
        QVERIFY(startWith({0, 1, 2, 3}));
        holdKey(Qt::Key_Delete, 10); QCOMPARE(photos(), 3);
        WAIT_FOR(pane(active())->hasActiveFocus()); holdKey(Qt::Key_Backspace, 10); QCOMPARE(photos(), 2);
        QCOMPARE(trashed->load(), 0); QVERIFY(!flag(*h, "modalOpen"));
        for (int i = 0; i < 4; ++i) QVERIFY(QFileInfo::exists(media->path(i)));
    }
    void deletingAFileIsAskedAndMeansTheSelectedPhoto() {
        QVERIFY(startWith({1, 2, 3}));
        press(Qt::Key_Right); WAIT_FOR(activeName() == "p3.png");
        for (const char* command : {"delete-current-file", "delete-selection"}) {
            run(command);
            QTRY_COMPARE_WITH_TIMEOUT(deleteFlow()->property("phase").toString(), QString("confirm"), kWait);
            const QStringList asked = deleteFlow()->property("requestPaths").toStringList();
            QCOMPARE(asked.size(), 1); QCOMPARE(QFileInfo(asked.first()).fileName(), QString("p3.png"));
            press(Qt::Key_Delete); QCOMPARE(photos(), 3); // the question has the keys
            QVERIFY(QMetaObject::invokeMethod(deleteFlow(), "closeConfirm"));
            WAIT_FOR(!flag(*h, "modalOpen")); QVERIFY(comparing());
            WAIT_FOR(pane(active())->hasActiveFocus());
        }
    }
    void fileCommandsMeanTheSelectedPhoto() {
        QVERIFY(startWith({1, 2}));
        press(Qt::Key_Right); WAIT_FOR(activeName() == "p3.png");
        const QString third = QDir::cleanPath(media->path(2));
        run("copy-path"); QCOMPARE(QDir::cleanPath(QGuiApplication::clipboard()->text()), third);
        for (const char* command : {"cut-selection", "copy-selection"}) {
            h->object("transferFlow")->setProperty("clipboardPaths", QStringList()); run(command);
            QStringList taken; for (const QString& path : h->object("transferFlow")->property("clipboardPaths").toStringList()) taken << QDir::cleanPath(path);
            QCOMPARE(taken, QStringList{third});
        }
        QVariant targets; QVERIFY(QMetaObject::invokeMethod(h->object("exportFlow"), "targets", Q_RETURN_ARG(QVariant, targets)));
        QCOMPARE(QDir::cleanPath(targets.toStringList().value(0)), third); QCOMPARE(targets.toStringList().size(), 1); // and not what the grid has selected
        run("rename"); WAIT_FOR(h->object("renameFlow")->property("modal").toBool());
        QCOMPARE(QDir::cleanPath(h->object("renameFlow")->property("renameTargetPath").toString()), third);
        press(Qt::Key_Escape); WAIT_FOR(!h->object("renameFlow")->property("modal").toBool()); QVERIFY(comparing());
        clearNotice(); run("copy-image"); QVERIFY2(notice().contains("on its own"), qPrintable(notice())); // the viewer has only its own photo's pixels
        h->object("transferFlow")->setProperty("clipboardPaths", QStringList());
    }
    void everyCommandHasItsPlace() {
        QStringList forgotten; QStringList blocked;
        for (const auto& value : h->viewer.commands()) {
            const QString id = value.toMap()["id"].toString(), use = ask(flow(), "useOf", id).toString();
            if (use.isEmpty()) forgotten << id;
            if (use == "not") blocked << id;
        }
        QVERIFY2(forgotten.isEmpty(), qPrintable("Put them in a list of ui/CompareFlow.qml: " + forgotten.join(' ')));
        QVERIFY(blocked.size() > 10);
        QVERIFY(startWith({1, 2}));
        const QStringList before = names(); const QString open = h->viewer.filePath();
        for (const QString& id : blocked) { clearNotice(); run(id); QVERIFY2(!notice().isEmpty(), qPrintable(id)); }
        QVERIFY(comparing()); QCOMPARE(names(), before); QCOMPARE(h->viewer.filePath(), open);
        clearNotice(); run("a-command-of-tomorrow"); QVERIFY(!notice().isEmpty());
        // A key goes the same way.
        WAIT_FIRST_KEY(*h, "I"); clearNotice(); press(Qt::Key_I);
        WAIT_FOR(!notice().isEmpty()); QVERIFY(!h->viewer.isMetadataVisible()); QVERIFY(comparing());
    }
    // tests/culling_ui_tests.cpp presses them.
    void theMarksMeanTheSelectedPhoto() {
        QVERIFY(startWith({1, 2}));
        press(Qt::Key_Right); WAIT_FOR(activeName() == "p3.png");
        auto* culling = h->viewer.property("culling").value<QObject*>(); QVERIFY(culling);
        QTRY_COMPARE_WITH_TIMEOUT(QDir::cleanPath(culling->property("shown").toMap()["path"].toString()), QDir::cleanPath(media->path(2)), kWait);
        for (const char* id : {"rate-0", "rate-1", "rate-2", "rate-3", "rate-4", "rate-5", "flag-pick", "flag-reject", "flag-none", "label-red", "label-yellow", "label-green", "label-blue"}) {
            QVERIFY2(ask(flow(), "useOf", QString(id)).toString() == "file", id);
            QCOMPARE(ask(flow(), "blockedReason", QString(id)).toString(), QString());
        }
        QVERIFY(comparing()); QCOMPARE(viewerFile(), QString("p1.png"));
    }
    // A command compares the file that has the name when it runs with the one that the pane shows.
    void fileCommandsKnowWhichFileIsShown() {
        QVERIFY(openPhotos(3)); const Media other(2, QSize(600, 400)); // no one watches this folder
        const auto now = [](const QString& path) { return fs_watch::seenFile(fs_watch::probe(fs_watch::native(path))); };
        const auto told = [&](const QString& path) { return glancelot::SeenFiles::from(h->viewer.seenFiles()).find(path); };
        const auto read = now(other.path(0)); QVERIFY(read.known);
        QVERIFY(!told(other.path(0)).known);
        QVERIFY(QMetaObject::invokeMethod(flow(), "begin", Q_ARG(QVariant, QStringList({media->path(0), media->path(1), other.path(0)}))));
        WAIT_FOR(comparing() && photos() == 3 && allReady());
        QVERIFY(told(media->path(0)) == now(media->path(0))); QVERIFY(told(other.path(0)) == read);
        QVERIFY(QFile::remove(other.path(0)) && QFile::rename(other.path(1), other.path(0)));
        QVERIFY(!(now(other.path(0)) == read)); QVERIFY(told(other.path(0)) == read); // its picture still shows
        press(Qt::Key_Escape); WAIT_FOR(closed()); QVERIFY(!told(other.path(0)).known);
    }
    // None of them touches another file that has got the name of the selected photo since its picture was read.
    void fileCommandsLeaveAnotherFileAlone() {
        QVERIFY(openPhotos(3)); const Media other(2, QSize(600, 400)); const QString photo = other.path(0);
        const QTemporaryDir away; QVERIFY(away.isValid());
        QVERIFY(QMetaObject::invokeMethod(flow(), "begin", Q_ARG(QVariant, QStringList({media->path(0), photo})))); WAIT_FOR(comparing() && allReady());
        press(Qt::Key_Right); WAIT_FOR(QDir::cleanPath(compare()->property("activePath").toString()) == QDir::cleanPath(photo) && pane(active())->hasActiveFocus());
        run("cut-selection"); // it is the photo on screen then, however much later it is pasted
        QVERIFY(QFile::remove(photo) && QFile::rename(other.path(1), photo)); const QByteArray bytes = contentsOf(photo); QVERIFY(!bytes.isEmpty());
        const auto refused = [&](QObject* asks) {
            const QVariantMap plan = asks->property("summary").toMap(); const QVariantList rejected = plan["rejected"].toList();
            return asks->property("phase").toString() == "confirm" && plan["targets"].toList().isEmpty() && rejected.size() == 1 && rejected[0].toMap()["reason"].toString() == "anotherFile";
        };
        const int before = trashed->load();
        for (const char* command : {"delete-current-file", "delete-selection"}) {
            run(command); QTRY_VERIFY2_WITH_TIMEOUT(refused(deleteFlow()), command, kWait);
            QMetaObject::invokeMethod(deleteFlow(), "confirmPlan"); QVERIFY(QMetaObject::invokeMethod(deleteFlow(), "closeConfirm")); WAIT_FOR(!flag(*h, "modalOpen"));
        }
        run("rename"); WAIT_FOR(h->object("renameDialog")->property("opened").toBool()); part("renameField")->setProperty("text", "new.png");
        QVERIFY(QMetaObject::invokeMethod(h->object("renameFlow"), "executeRename", Q_ARG(QVariant, true)));
        WAIT_FOR(h->object("renameFlow")->property("renameFailure").toString().startsWith("It's another file by now")); QVERIFY(QMetaObject::invokeMethod(h->object("renameDialog"), "close"));
        WAIT_FOR(!flag(*h, "modalOpen")); auto* transfer = h->object("transferFlow"); QVERIFY(QMetaObject::invokeMethod(transfer, "paste", Q_ARG(QVariant, away.path())));
        WAIT_FOR(refused(transfer)); QVERIFY(QMetaObject::invokeMethod(h->object("transferConfirmation"), "close")); WAIT_FOR(!flag(*h, "modalOpen"));
        run("export-selection"); auto* exporting = h->object("exportFlow")->property("item").value<QObject*>();
        QVERIFY2(exporting, qPrintable(QString("the window says \"%1\", the pane is %2: %3").arg(notice(), row(active())["state"].toString(), row(active())["message"].toString())));
        WAIT_FOR(exporting->property("phase").toString() != "checking" && !exporting->property("summary").toMap().isEmpty());
        QCOMPARE(exporting->property("summary").toMap()["files"].toInt(), 0); QCOMPARE(exporting->property("summary").toMap()["notSeen"].toInt(), 1);
        QVERIFY(QMetaObject::invokeMethod(exporting->findChild<QObject*>("exportDialog"), "close")); WAIT_FOR(!flag(*h, "modalOpen"));
        QCOMPARE(trashed->load(), before); QCOMPARE(contentsOf(photo), bytes); QVERIFY(!QFileInfo::exists(other.dir.filePath("new.png")));
        QVERIFY(QDir(away.path()).entryList(QDir::Files).isEmpty()); QVERIFY(comparing());
        transfer->setProperty("clipboardPaths", QStringList());
    }
    // 144: the folder is listed anew, and that is all.
    void hiddenFilesComeAndGoBehindIt() {
        const auto asBefore = qScopeGuard([&] { h->viewer.setHiddenItemsShown(false); });
        QVERIFY(startWith({1, 2})); QVERIFY(QFile::copy(media->path(0), media->dir.filePath(".p7.png")));
        for (const int count : {7, 6}) {
            h->viewer.setHiddenItemsShown(count == 7); WAIT_FOR(h->viewer.fileCount() == count);
            QVERIFY(comparing() && allReady()); QCOMPARE(names(), QStringList({"p2.png", "p3.png"}));
        }
    }
    // 147: as long as the key is down the pane shows actual size, and then what it showed before.
    void aHeldKeyShowsActualSize() {
        QVERIFY(startWith({1, 2})); WAIT_FIRST_KEY(*h, "Z"); run("zoom-200"); WAIT_FOR(qAbs(picture(0)->zoom() - 2) < 0.001);
        press(Qt::Key_L); WAIT_FOR(!compare()->property("linked").toBool()); press(Qt::Key_Right); WAIT_FOR(active() == 1 && pane(1)->hasActiveFocus());
        QTest::keyPress(h->window, Qt::Key_Z); WAIT_FOR(qAbs(picture(1)->zoom() - 1) < 0.001); QVERIFY(qAbs(picture(0)->zoom() - 2) < 0.001);
        QTest::keyPress(h->window, Qt::Key_Shift); QTest::keyRelease(h->window, Qt::Key_Shift); QVERIFY(qAbs(picture(1)->zoom() - 1) < 0.001); // another key
        QTest::keyRelease(h->window, Qt::Key_Z); WAIT_FOR(qAbs(picture(1)->zoom() - 2) < 0.001);
    }
    void keysInTheInfoPanelsWindowMeanTheComparison() {
        QVERIFY(openPhotos(6)); QVERIFY(openGrid({1, 2, 3, 4}));
        QVERIFY(h->monitor.detachPane("metadata", h->viewer.displayManager()->displays().first().id));
        WAIT_FOR(infoWindow() && infoWindow()->isExposed());
        auto* info = infoWindow(); info->requestActivate(); WAIT_FOR(info->isActive() && h->window->property("keysHost").toString() == "metadata");
        QTest::keyClick(info, Qt::Key_C, Qt::AltModifier);
        WAIT_FOR(comparing() && allReady());
        WAIT_FOR(QGuiApplication::focusWindow() == h->window && pane(active())->hasActiveFocus()); // the keyboard came along. isActive() is true either way
        // Its details are the open photo's, which isn't one of these, so it says whose they are.
        auto* about = named(info, "metadataAbout"); QVERIFY(about); WAIT_FOR(about->isVisible()); QVERIFY2(about->property("text").toString().contains("p1.png"), qPrintable(about->property("text").toString()));
        const QStringList before = everythingIn(media->dir.path());
        info->requestActivate(); WAIT_FOR(info->isActive() && h->window->property("keysHost").toString() == "metadata");
        QTest::keyClick(info, Qt::Key_Right); QCOMPARE(active(), 1); QCOMPARE(photos(), 4);
        for (const auto key : {Qt::Key_Delete, Qt::Key_Backspace}) {
            const int left = photos() - 1;
            QTest::keyClick(info, key); WAIT_FOR(photos() == left);
            QVERIFY(deleteFlow()->property("phase").toString().isEmpty()); QVERIFY(!flag(*h, "modalOpen"));
        }
        QCOMPARE(trashed->load(), 0); QCOMPARE(everythingIn(media->dir.path()), before);
        // It can't be closed now, and says so itself.
        clearNotice(); WAIT_FOR(QGuiApplication::focusWindow() == info); info->close();
        WAIT_FOR(h->window->property("splitMessage").toString().contains("Close the comparison first"));
        QVERIFY(info->isVisible() && comparing()); QVERIFY(notice().isEmpty());
        WAIT_FOR(info->isActive()); QTest::keyClick(info, Qt::Key_Escape); WAIT_FOR(closed()); WAIT_FOR(!about->isVisible());
    }
    void anotherShortcutForTakingOutLeavesDeleteAsItIs() {
        const auto reset = qScopeGuard([&] { h->viewer.resetBindings(); });
        QVERIFY(h->viewer.setBinding("compare-remove-pane", "Ctrl+K, X"));
        QVERIFY(startWith({0, 1, 2, 3}));
        WAIT_FIRST_KEY(*h, "Ctrl+K");
        press(Qt::Key_Delete); WAIT_FOR(photos() == 3);
        WAIT_FOR(pane(active())->hasActiveFocus()); press(Qt::Key_Backspace); WAIT_FOR(photos() == 2);
        QVERIFY(!flag(*h, "chordPending"));
        press(Qt::Key_K, Qt::ControlModifier); WAIT_SECOND_KEY(*h, "X"); press(Qt::Key_X); WAIT_FOR(photos() == 1);
        QCOMPARE(trashed->load(), 0);
    }

    // ---- choosing and moving ----
    void keysAndClicksChooseThePhoto_data() { QTest::addColumn<bool>("rtl"); QTest::newRow("left to right") << false; QTest::newRow("right to left") << true; }
    void keysAndClicksChooseThePhoto() {
        QFETCH(bool, rtl);
        QGuiApplication::setLayoutDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight); WAIT_FOR(flag(*h, "rtl") == rtl);
        QVERIFY(startWith({1, 2, 3}));
        QCOMPARE(active(), 0);
        const auto x = [&](int index) { return pane(index)->mapToScene(QPointF(0, 0)).x(); };
        QCOMPARE(x(0) < x(1), !rtl);
        const Qt::Key on = rtl ? Qt::Key_Left : Qt::Key_Right, back = rtl ? Qt::Key_Right : Qt::Key_Left;
        for (const int wanted : {1, 2, 0}) { press(on); QCOMPARE(active(), wanted); WAIT_FOR(pane(wanted)->hasActiveFocus()); QCOMPARE(activeName(), row(wanted)["name"].toString()); }
        press(back); QCOMPARE(active(), 2); WAIT_FOR(pane(2)->hasActiveFocus());
        press(Qt::Key_Tab, Qt::ShiftModifier); WAIT_FOR(pane(1)->hasActiveFocus()); QCOMPARE(active(), 1);
        press(Qt::Key_Tab); WAIT_FOR(pane(2)->hasActiveFocus()); QCOMPARE(active(), 2);
        press(Qt::Key_Tab); WAIT_FOR(!pane(2)->hasActiveFocus()); QCOMPARE(active(), 2); // it goes on, and the selection stays
        click(pane(0)); WAIT_FOR(pane(0)->hasActiveFocus()); QCOMPARE(active(), 0);
        int marked = 0; for (int i = 0; i < 3; ++i) marked += in(pane(i), "compareRing")->isVisible();
        QCOMPARE(marked, 1);
    }
    void aScreenReaderHearsTheSelectionAndTheAnswers() {
        QAccessible::setActive(true); const auto quiet = qScopeGuard([] { QAccessible::setActive(false); });
        QVERIFY(startWith({1, 2}));
        const auto selected = [&](int index) { auto* face = QAccessible::queryAccessibleInterface(pane(index)); return face && face->role() == QAccessible::ListItem && face->state().selectable && face->state().selected; };
        WAIT_FOR(selected(0) && !selected(1));
        part("compareFit")->forceActiveFocus(Qt::TabFocusReason); QVERIFY(selected(0)); // also while the keyboard is somewhere else
        press(Qt::Key_Right); WAIT_FOR(!selected(0) && selected(1));
        announcements.clear();
        const auto previous = QAccessible::installUpdateHandler(recordAnnouncements);
        const auto restore = qScopeGuard([&] { QAccessible::installUpdateHandler(previous); });
        for (int copies = 1; copies < 3; ++copies) { // the second answer is the same, and is told too
            run("copy-path");
            QTRY_COMPARE_WITH_TIMEOUT(announcements.filter("Copied path").size(), copies, kWait);
            WAIT_FOR(part("compareStatus")->property("text").toString().contains("Copied path"));
        }
    }
    void theWheelZoomsAllOrOne() {
        QVERIFY(startWith({1, 2}));
        const qreal fit = picture(0)->zoom(); QVERIFY(fit > 0 && fit < 1);
        sendWheel(*h, sceneCenter(picture(0)), {}, {0, 240}, {});
        WAIT_FOR(picture(0)->zoom() > fit * 1.2 && qAbs(picture(1)->zoom() - picture(0)->zoom()) < 0.001);
        QCOMPARE(names(), QStringList({"p2.png", "p3.png"})); // it doesn't go through the folder
        const qreal both = picture(0)->zoom();
        press(Qt::Key_L); WAIT_FOR(!compare()->property("linked").toBool()); QVERIFY(!part("compareLink")->property("checked").toBool());
        sendWheel(*h, sceneCenter(picture(1)), {}, {0, 240}, {});
        WAIT_FOR(picture(1)->zoom() > both * 1.2); QVERIFY(qAbs(picture(0)->zoom() - both) < 0.001);
        press(Qt::Key_Right); WAIT_FOR(active() == 1); run("fit"); WAIT_FOR(qAbs(picture(1)->zoom() - fit) < 0.001); QVERIFY(qAbs(picture(0)->zoom() - both) < 0.001);
        run("rotate"); QCOMPARE(picture(1)->rotation() % 360, 90); QCOMPARE(picture(0)->rotation(), 0);
    }
    void thePlacesCanBeFilledAnew() {
        QVERIFY(startWith({1, 2}));
        WAIT_FIRST_KEY(*h, "PgDown");
        press(Qt::Key_PageDown); WAIT_FOR(names() == QStringList({"p4.png", "p3.png"}) && allReady()); // p3 is shown already
        press(Qt::Key_PageUp); WAIT_FOR(names() == QStringList({"p2.png", "p3.png"}) && allReady());
        press(Qt::Key_PageUp); WAIT_FOR(names() == QStringList({"p1.png", "p3.png"}) && allReady());
        clearNotice(); press(Qt::Key_PageUp); QVERIFY2(notice().contains("no earlier photo"), qPrintable(notice()));
        press(Qt::Key_W); WAIT_FOR(names() == QStringList({"p3.png", "p1.png"}));
    }
    void aPhotoIsOpenedOnItsOwn_data() { QTest::addColumn<bool>("mouse"); QTest::newRow("Enter") << false; QTest::newRow("double click") << true; }
    void aPhotoIsOpenedOnItsOwn() {
        QFETCH(bool, mouse);
        QVERIFY(startWith({1, 2}));
        if (mouse) QTest::mouseDClick(h->window, Qt::LeftButton, {}, sceneCenter(picture(1)));
        else { press(Qt::Key_Right); WAIT_FOR(pane(1)->hasActiveFocus()); press(Qt::Key_Return); }
        WAIT_FOR(closed() && h->viewer.imageReady() && !flag(*h, "gridMode"));
        QCOMPARE(QFileInfo(h->viewer.filePath()).fileName(), QString("p3.png")); WAIT_FOR(h->canvas()->hasActiveFocus());
    }
    void buttonsAndDialogsKeepTheirKeys() {
        QVERIFY(startWith({1, 2}));
        part("compareLink")->forceActiveFocus(Qt::TabFocusReason); const bool linked = compare()->property("linked").toBool();
        press(Qt::Key_Space); WAIT_FOR(compare()->property("linked").toBool() != linked);
        part("compareClose")->forceActiveFocus(Qt::TabFocusReason); press(Qt::Key_Return);
        WAIT_FOR(closed()); // the button, and not the photo on its own
        QCOMPARE(QFileInfo(h->viewer.filePath()).fileName(), QString("p1.png"));
        QVERIFY(openGrid({1, 2})); run("compare"); WAIT_FOR(comparing() && allReady());
        run("palette"); WAIT_FOR(flag(*h, "modalOpen"));
        press(Qt::Key_Delete); press(Qt::Key_Right); QCOMPARE(photos(), 2); QCOMPARE(active(), 0);
        press(Qt::Key_Escape); WAIT_FOR(!flag(*h, "modalOpen")); QVERIFY(comparing());
    }
    void theMenuActsOnItsPhoto() {
        QVERIFY(startWith({1, 2, 3}));
        QObject* menu = h->object("compareContextMenu"); QVERIFY(menu);
        click(picture(2), Qt::RightButton); WAIT_FOR(menuOpen(menu)); QCOMPARE(active(), 2);
        for (auto* entry : menuRows(menu)) {
            const QString id = entry->objectName().mid(9);
            QVERIFY2(entry->isVisible() && entry->isEnabled() && !entry->property("text").toString().isEmpty() && ask(flow(), "useOf", id).toString().size() > 0, qPrintable(id));
        }
        auto* file = menu->findChild<QQuickItem*>("menuItem-delete-current-file"); QVERIFY(file && file->property("text").toString().contains("p4.png"));
        QVERIFY(choose(menu, "compare-remove-pane"));
        WAIT_FOR(photos() == 2); QCOMPARE(names(), QStringList({"p2.png", "p3.png"})); QVERIFY(QFileInfo::exists(media->path(3)));
    }

    // ---- what it looks like ----
    void aPhotoThatCantBeShownSaysWhyAndCanBeTriedAgain() {
        QVERIFY(openPhotos(3));
        const QString broken = media->path(1); const QByteArray good = contentsOf(broken); QVERIFY(good.size() > 100);
        const auto write = [&](const QByteArray& bytes) { QFile file(broken); return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(); };
        QVERIFY(write("this is no photo")); QVERIFY(openGrid({1, 2})); run("compare");
        WAIT_FOR(comparing() && row(0)["state"].toString() == "failed" && row(1)["state"].toString() == "ready"); // the other one is there
        auto* text = in(pane(0), "compareTroubleText"); WAIT_FOR(text && text->isVisible()); QVERIFY(text->property("text").toString().size() > 10);
        QCOMPARE(compare()->property("activePath").toString(), QString()); // no command reaches a file whose picture isn't there
        clearNotice(); run("delete-current-file"); QVERIFY(deleteFlow()->property("phase").toString().isEmpty()); QVERIFY2(notice().contains("isn't shown"), qPrintable(notice()));
        // While all move together, the others zoom although the selected photo isn't there.
        run("zoom-200"); WAIT_FOR(qAbs(picture(1)->zoom() - 2) < 0.001);
        WAIT_FOR(pane(0)->hasActiveFocus()); WAIT_FIRST_KEY(*h, "Z");
        QTest::keyPress(h->window, Qt::Key_Z); WAIT_FOR(qAbs(picture(1)->zoom() - 1) < 0.001);
        QTest::keyRelease(h->window, Qt::Key_Z); WAIT_FOR(qAbs(picture(1)->zoom() - 2) < 0.001);
        press(Qt::Key_L); WAIT_FOR(!compare()->property("linked").toBool()); run("zoom-400"); QVERIFY(qAbs(picture(1)->zoom() - 2) < 0.001); press(Qt::Key_L);
        QVERIFY(write(good)); press(Qt::Key_Return);
        WAIT_FOR(allReady()); QVERIFY(!text->isVisible()); QCOMPARE(activeName(), QString("p2.png")); QVERIFY(comparing());
    }
    void everythingFits_data() {
        QTest::addColumn<QSize>("size"); QTest::addColumn<double>("text"); QTest::addColumn<bool>("rtl");
        for (const bool rtl : {false, true}) for (const double text : {1.0, 2.0}) for (const QSize size : {QSize(1180, 780), QSize(540, 360), QSize(540, 900)})
            QTest::newRow(qPrintable(QString("%1x%2, text %3%4").arg(size.width()).arg(size.height()).arg(text).arg(rtl ? ", right to left" : ""))) << size << text << rtl;
    }
    void everythingFits() {
        QFETCH(QSize, size); QFETCH(double, text); QFETCH(bool, rtl);
        QGuiApplication::setLayoutDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
        QVERIFY(startWith({0, 1, 2, 3}, 4));
        h->viewer.setTextScale(text); QVERIFY(this->size(size));
        auto* view = part("compareView"); auto* bar = part("compareBar");
        const auto rect = [](QQuickItem* item) { return item->mapRectToScene(item->boundingRect()); };
        const QRectF window(0, 0, size.width(), size.height());
        for (int count = 4; count > 0; --count) {
            if (count < 4) { press(Qt::Key_Delete); WAIT_FOR(photos() == count); }
            const auto problem = [&]() -> QString {
                const QRectF all = rect(view); if (!window.contains(all)) return "the view isn't in the window";
                for (const char* name : {"compareStatus", "comparePrevious", "compareNext", "compareFit", "compareActual", "compareLink", "compareClose"}) {
                    auto* item = part(name); if (!item->isVisible() || !rect(bar).adjusted(-0.5, -0.5, 0.5, 0.5).contains(rect(item))) return QString(name) + " isn't in the bar";
                    if (qstrcmp(name, "compareStatus") != 0 && item->width() + 0.5 < item->implicitWidth()) return QString(name) + " is cut";
                }
                QList<QRectF> taken; qreal least = 1e9, most = 0;
                for (int i = 0; i < 4; ++i) {
                    auto* one = pane(i); if (!one->isVisible()) continue;
                    const QRectF at = rect(one); if (!all.adjusted(-0.5, -0.5, 0.5, 0.5).contains(at) || at.top() < rect(bar).bottom() - 0.5) return QString("pane %1 isn't in the view").arg(i);
                    for (const QRectF& other : taken) if (other.intersects(at)) return QString("pane %1 covers another").arg(i);
                    taken << at; const QRectF photo = rect(picture(i)); least = qMin(least, photo.width() * photo.height()); most = qMax(most, photo.width() * photo.height());
                    if (photo.height() < 60 || photo.width() < 200) return QString("pane %1 leaves %2x%3 for the photo").arg(i).arg(photo.width()).arg(photo.height());
                    auto* name = in(one, "compareName"); if (!name->isVisible() || name->width() < 24 || rect(name).intersects(photo)) return QString("the name in pane %1").arg(i);
                }
                if (taken.size() != count) return QString("%1 panes").arg(taken.size());
                return most - least > 1 ? "the photos have different sizes" : QString();
            };
            QString last; if (!QTest::qWaitFor([&] { last = problem(); return last.isEmpty(); }, kWait)) QFAIL(qPrintable(QString("%1 photos: %2").arg(count).arg(last)));
        }
    }
};
QTEST_MAIN(ComparePanesUiTests)
#include "compare_panes_ui_tests.moc"
