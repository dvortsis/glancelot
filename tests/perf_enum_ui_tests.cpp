#include "ui_test_support.hpp"
#include "perf_enum_test_support.hpp"
#include <QAccessibleActionInterface>
#include <QSignalSpy>
#include <QTest>
#include <mutex>
#include <qpa/qwindowsysteminterface.h>

// A1 F016 in the shipped ui/Main.qml. The folder holds one real photo so the viewer can open it; the seam supplies the
// grid's rows, arriving backwards so the definitive order really moves every row.
namespace {
constexpr int kRows = 3000, kHeldAfter = 1024;
void runPlacements();
// Starting the window takes seconds and listing a folder a fraction of one, so the rows of one table share a window. Each
// row opens a folder of its own in it, as a user would.
struct TableWindow {
    struct Source { std::mutex lock; directory_scan::Enumerator list; };
    static inline std::unique_ptr<TableWindow> current;
    static inline std::vector<std::unique_ptr<Media>> folders; // kept as long as the window, which watches them
    const QByteArray table{QTest::currentTestFunction()};
    const int heldAfter, batchRows;
    std::shared_ptr<Source> source{std::make_shared<Source>()};
    SeamScope seam;
    std::unique_ptr<Harness> h;
    QVariantMap fresh; // what the window's first row started from
    TableWindow(int held, int batch) : heldAfter(held), batchRows(batch), seam(nullptr, batch) {
        directory_scan::testSeam.enumerator = enumerated(source); // which the model takes as it starts
        h = std::make_unique<Harness>();
    }
    static void close() { current.reset(); folders.clear(); }
    static Media& newFolder() { return *folders.emplace_back(std::make_unique<Media>(1, QSize(64, 48))); }
    // The seam's source is read once per window. This one asks for the row's folder at each listing.
    static directory_scan::Enumerator enumerated(const std::shared_ptr<Source>& source) {
        return [source](const std::filesystem::path& d, bool hidden, std::stop_token cancel, std::size_t limit, const directory_scan::Sink& sink) {
            directory_scan::Enumerator list;
            { const std::lock_guard held(source->lock); list = source->list; }
            return list(d, hidden, cancel, limit, sink);
        };
    }
    void lists(const FakeFolder& folder) { const std::lock_guard held(source->lock); source->list = folder.enumerator(); }
    QQuickItem* grid() const { return h->window->findChild<QQuickItem*>("photoGrid"); }
    QQuickItem* view() const { return h->window->findChild<QQuickItem*>("photoGridView"); }
    // Undoes what a row can change and a user would have to undo, and leaves the grid, which forgets the rest.
    bool leaveTheGrid() {
        QObject* menu = h->object("gridContextMenu");
        QMetaObject::invokeMethod(menu, "close");
        if (h->window->property("modalOpen").toBool()) QTest::keyClick(h->window, Qt::Key_Escape);
        QMetaObject::invokeMethod(view(), "cancelFlick");
        h->fileGrid.clearFilter(); h->fileGrid.setFilterPersistent(false);
        for (const char* name : {"details", "bucketIndex", "filterExpanded"}) grid()->setProperty(name, fresh.value(QString("photoGrid.") + name));
        h->viewer.setProperty("metadataVisible", fresh.value("viewer.metadataVisible"));
        const auto left = [&] { return !h->window->property("modalOpen").toBool() && !menu->property("visible").toBool() && !grid()->isVisible() && h->fileGrid.count() == 0; };
        if (!QTest::qWaitFor([&] { return !h->window->property("modalOpen").toBool(); }, 10000)) return false;
        if (grid()->isVisible()) h->viewer.trigger("grid");
        const bool done = QTest::qWaitFor(left, 10000);
        runPlacements();
        return done;
    }
    // Every plain property of the grid, its view, its model, the viewer and the window, and whether the grid's object properties are
    // set. `folder` is written as "<folder>". Left out are counters, which only go up,
    // the viewer's cache and file reads, a flag that is up for a moment, and where the pointer last was over the photo.
    QVariantMap state(const QString& folder) const {
        static const QStringList leftOut{"fileGrid.epoch", "photoGrid.pressCount", "window.monitorGeneration", "window.viewportSyncQueued",
            "window.pointerX", "window.pointerY",
            "viewer.activeIoJobs", "viewer.admittedIoBytes", "viewer.decodedCacheBytes", "viewer.decodedCacheCount"};
        QVariantMap all;
        for (const auto& [name, object] : {std::pair<QString, QObject*>{"photoGrid", grid()}, {"view", view()}, {"window", h->window}, {"fileGrid", &h->fileGrid}, {"viewer", &h->viewer}}) {
            const QMetaObject* meta = object->metaObject();
            for (int i = 0; i < meta->propertyCount(); ++i) {
                const QString key = name + '.' + meta->property(i).name();
                if (leftOut.contains(key)) continue;
                const QVariant value = meta->property(i).read(object);
                if (value.canConvert<QJSValue>()) all[key] = value.value<QJSValue>().isNull() || value.value<QJSValue>().isUndefined() ? "null" : "set";
                else if (value.canConvert<QString>()) all[key] = value.toString().replace(folder, "<folder>");
            }
        }
        return all;
    }
    // A row must not lean on the one before it.
    bool isLikeNew(const QString& folder) const {
        QStringList different;
        const bool same = QTest::qWaitFor([&] {
            different.clear();
            const QVariantMap now = state(folder);
            for (auto it = fresh.cbegin(); it != fresh.cend(); ++it) if (now.value(it.key()) != it.value()) different << it.key() + ": " + now.value(it.key()).toString() + ", not " + it.value().toString();
            return different.isEmpty();
        }, 10000);
        if (!same) qWarning().noquote() << "left over from an earlier row:" << different.join("; ");
        return same;
    }
};
struct ArrivalFixture {
    Media& media{TableWindow::newFolder()};
    FakeFolder folder;
    int photoAt{2500}; // arrival position of the real photo's row
    int heldAfter{kHeldAfter}, batchRows{64}, total{kRows};
    std::function<QString(int)> customName;
    Harness* h{};
    bool start() {
        folder.total = total; folder.heldAfter = folder.steps ? -1 : heldAfter;
        folder.name = [photo = photoAt](int i) { return i == photo ? QString("p1.png") : QString("f%1.txt").arg(kRows - i, 5, 10, QChar('0')); };
        if (customName) folder.name = customName;
        auto& window = TableWindow::current;
        const bool reused = window && window->table == QTest::currentTestFunction() && window->heldAfter == heldAfter && window->batchRows == batchRows;
        if (!reused) { window.reset(); window = std::make_unique<TableWindow>(heldAfter, batchRows); }
        h = window->h.get();
        if (!h->window || (reused && !window->leaveTheGrid())) return false;
        window->lists(folder);
        h->window->resize(1180, 780);
        h->viewer.setFilmstripVisible(false);
        h->viewer.open(media.path(0));
        h->viewer.trigger("grid");
        h->window->requestActivate();
        const auto listed = [&] {
            return h->viewer.filePath() == media.path(0) && h->viewer.imageReady() && h->fileGrid.directory() == media.dir.path()
                && h->fileGrid.count() == heldAfter && h->fileGrid.loading() && view() && view()->property("count").toInt() == heldAfter;
        };
        if (!QTest::qWaitFor(listed, 15000)) return false;
        if (reused) return window->isLikeNew(media.dir.path());
        window->fresh = window->state(media.dir.path());
        return true;
    }
    // Rows then arrive only as step() lets them. Each step of 64 brings `foldersPerStep` folders, which go above every file.
    bool startStepped(int foldersPerStep, int photo = 2999) {
        photoAt = photo;
        customName = [foldersPerStep, photo](int i) {
            return i == photo ? QString("p1.png") : i >= kHeldAfter && i % 64 < foldersPerStep ? QString("dir%1").arg(kRows - i, 5, 10, QChar('0')) : QString("f%1.txt").arg(kRows - i, 5, 10, QChar('0'));
        };
        folder.steps = std::make_shared<std::atomic_int>(heldAfter);
        return start();
    }
    bool step(int rows) {
        folder.steps->store(rows);
        const bool arrived = QTest::qWaitFor([&] { return h->fileGrid.count() == rows && view()->property("count").toInt() == rows; }, 10000);
        layOut();
        return arrived;
    }
    bool finish() {
        folder.steps->store(kRows);
        const bool done = QTest::qWaitFor([&] { return settled() && !h->fileGrid.arriving(); }, 10000);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        layOut();
        return done;
    }
    void layOut() const { QMetaObject::invokeMethod(view(), "forceLayout"); }
    qreal scrolled() const { return contentY() - view()->property("originY").toReal(); }
    // Where a file is on screen: pixels from the top of the view to the top of its line.
    qreal onScreen(const QString& path) const { return h->fileGrid.rowOf(path) / columns() * view()->property("cellHeight").toReal() - scrolled(); }
    void userScrollsTo(int row) { QMetaObject::invokeMethod(view(), "movementStarted"); scrollDown(row); layOut(); }
    QQuickItem* view() const { return h->window->findChild<QQuickItem*>("photoGridView"); }
    qreal contentY() const { return view()->property("contentY").toReal(); }
    int rowAtViewTop() const {
        int row = -1;
        QMetaObject::invokeMethod(view(), "indexAt", Q_RETURN_ARG(int, row), Q_ARG(qreal, view()->property("contentX").toReal() + 4), Q_ARG(qreal, contentY() + 4));
        return row;
    }
    QString countText() const { return named(h->window, "gridItemCount")->property("text").toString(); }
    bool settled() const { return !h->fileGrid.loading() && h->fileGrid.count() == kRows; }
    QQuickItem* photoGrid() const { return h->window->findChild<QQuickItem*>("photoGrid"); }
    bool placing() const { return photoGrid()->property("placeCursor").toBool(); }
    int columns() const { return photoGrid()->property("columns").toInt(); }
    void scrollDown(int rows) { view()->setProperty("contentY", view()->property("originY").toReal() + view()->property("cellHeight").toReal() * (rows / columns())); }
    bool anchoredOn(const QString& path) const { const int top = rowAtViewTop(), row = h->fileGrid.rowOf(path); return top >= 0 && row >= 0 && row / columns() == top / columns(); }
    bool readyForInput() { return QTest::qWaitFor([&] { return h->window->isExposed(); }, 10000) && activate(*h); }
};
// Runs the placements waiting behind the last signal, which Qt.callLater has queued.
void runPlacements() { QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall); }
// Scrolls an arriving listing, releases it, and checks the view at the definitive order, which comes before any
// frame, and at every frame after it. The anchor is the row at the top of the view when the user stopped scrolling:
// neither folders inserted above it on the way nor the definitive order may move it.
void checkTheDefinitiveOrderKeepsTheView(ArrivalFixture& f) {
    QObject scope; // the connections below end when the check does
    QMetaObject::invokeMethod(f.view(), "movementStarted");
    f.scrollDown(600);
    QTRY_VERIFY_WITH_TIMEOUT(f.rowAtViewTop() > 0, 10000);
    const int columns = f.columns();
    const qreal cell = f.view()->property("cellHeight").toReal();
    const auto line = [&] { return (f.contentY() - f.view()->property("originY").toReal()) / cell; };
    const QString anchor = f.h->fileGrid.pathAt(f.rowAtViewTop());
    int rowBefore = -1;
    const auto noteRow = [&] { if (f.h->fileGrid.arriving() && rowBefore < 0) rowBefore = f.h->fileGrid.rowOf(anchor); };
    QObject::connect(&f.h->fileGrid, &QAbstractItemModel::layoutAboutToBeChanged, &scope, noteRow);
    QObject::connect(&f.h->fileGrid, &QAbstractItemModel::modelAboutToBeReset, &scope, noteRow);
    qreal linesOff = -1; int rowsMoved = 0;
    QObject::connect(&f.h->fileGrid, &DirectoryEntryModel::arrivingChanged, &scope, [&] {
        if (f.h->fileGrid.arriving() || rowBefore < 0) return;
        rowsMoved = std::abs(f.h->fileGrid.rowOf(anchor) - rowBefore);
        linesOff = std::abs(line() - f.h->fileGrid.rowOf(anchor) / columns);
    });
    QList<int> frameDrift;
    QObject::connect(f.h->window, &QQuickWindow::frameSwapped, &scope, [&] {
        const int row = f.h->fileGrid.rowOf(anchor), top = f.rowAtViewTop();
        if (!f.h->fileGrid.arriving() && row >= 0 && top >= 0) frameDrift << std::abs(row / columns - top / columns);
    }, Qt::DirectConnection);
    f.folder.release();
    QTRY_VERIFY_WITH_TIMEOUT(!f.h->fileGrid.loading() && !f.h->fileGrid.arriving(), 10000);
    QVERIFY2(rowBefore > 0, "the definitive order did not move the rows, or this proves nothing");
    QVERIFY(linesOff >= 0);
    QVERIFY(rowsMoved > 100 * columns); // the order did move rows, or this proves nothing
    QVERIFY2(linesOff < 1, qPrintable(QString("%1 lines from the anchor at the definitive order").arg(linesOff)));
    runPlacements();
    QTRY_VERIFY_WITH_TIMEOUT(f.anchoredOn(anchor), 10000);
    for (const int drift : std::as_const(frameDrift)) QCOMPARE(drift, 0);
}
// A folder browsed to row 1500, whose listing can then fail, succeed, or succeed and hold partway.
struct RetryFixture {
    enum Source { Lists, Fails, FailsPartway, ListsAndHolds };
    Media media{1, QSize(64, 48)};
    std::shared_ptr<std::atomic_int> source = std::make_shared<std::atomic_int>(Lists);
    FakeFolder listing, failing, failingPartway, holding;
    SeamScope seam{nullptr};
    std::unique_ptr<Harness> h;
    QString anchor;
    bool start(bool orderMoves) {
        // With the order unchanged the photo arrives last, where it sorts, and no layout change fires.
        const auto names = [orderMoves](int i) {
            if (i == (orderMoves ? 2500 : kRows - 1)) return QString("p1.png");
            return QString("f%1.txt").arg(orderMoves ? kRows - i : i, 5, 10, QChar('0'));
        };
        listing.total = holding.total = failing.total = failingPartway.total = kRows;
        listing.name = holding.name = failingPartway.name = names;
        failing.failAfter = 0; failingPartway.failAfter = kHeldAfter; holding.heldAfter = kHeldAfter;
        const auto lists = listing.enumerator(), fails = failing.enumerator(), failsPartway = failingPartway.enumerator(), holds = holding.enumerator();
        directory_scan::testSeam.enumerator = [=, which = source](const std::filesystem::path& d, bool hidden, std::stop_token cancel, std::size_t limit, const directory_scan::Sink& sink) {
            const auto& chosen = which->load() == Fails ? fails : which->load() == FailsPartway ? failsPartway : which->load() == ListsAndHolds ? holds : lists;
            return chosen(d, hidden, cancel, limit, sink);
        };
        h = std::make_unique<Harness>();
        if (!h->window) return false;
        h->window->resize(1180, 780);
        h->viewer.setFilmstripVisible(false);
        h->viewer.open(media.path(0));
        h->viewer.trigger("grid");
        if (!QTest::qWaitFor([&] { return !h->fileGrid.loading() && h->fileGrid.count() == kRows && h->viewer.imageReady() && !grid()->property("placeCursor").toBool(); }, 15000)) return false;
        runPlacements();
        QMetaObject::invokeMethod(view(), "positionViewAtIndex", Q_ARG(int, 1500), Q_ARG(int, 1));
        if (!QTest::qWaitFor([&] { return top() >= 1400; }, 10000)) return false;
        anchor = h->fileGrid.pathAt(top());
        return true;
    }
    bool fail(Source how = Fails) {
        source->store(how);
        h->fileGrid.refresh();
        const bool failed = QTest::qWaitFor([&] { return !h->fileGrid.loading() && !h->fileGrid.accessible() && h->fileGrid.count() == 0; }, 10000);
        runPlacements();
        return failed;
    }
    bool recovered() { return QTest::qWaitFor([&] { return !h->fileGrid.loading() && h->fileGrid.accessible() && h->fileGrid.count() == kRows; }, 10000); }
    QQuickItem* grid() const { return h->window->findChild<QQuickItem*>("photoGrid"); }
    QQuickItem* view() const { return h->window->findChild<QQuickItem*>("photoGridView"); }
    int columns() const { return grid()->property("columns").toInt(); }
    int top() const {
        int row = -1;
        QMetaObject::invokeMethod(view(), "indexAt", Q_RETURN_ARG(int, row), Q_ARG(qreal, view()->property("contentX").toReal() + 4), Q_ARG(qreal, view()->property("contentY").toReal() + 4));
        return row;
    }
    bool anchoredOn(const QString& path) const { const int row = h->fileGrid.rowOf(path), at = top(); return at >= 0 && row >= 0 && row / columns() == at / columns(); }
};
// A real folder whose identity probes wait for release: the window between the definitive order and the baseline.
struct ProbeWindow {
    std::shared_ptr<std::atomic_bool> hold = std::make_shared<std::atomic_bool>(false), released = std::make_shared<std::atomic_bool>(false);
    SeamScope seam{nullptr};
    ProbeWindow() {
        directory_scan::testSeam.tuning = {};
        directory_scan::testSeam.beforeProbes = [hold = hold, released = released](std::stop_token stop) {
            if (!hold->load()) return;
            while (!released->load() && !stop.stop_requested()) std::this_thread::yield();
        };
    }
};
QQuickItem* descendant(QQuickItem* root, const QString& name) { // delegates are visual, not QObject, children
    QList<QQuickItem*> pending{root};
    while (!pending.isEmpty()) {
        QQuickItem* item = pending.takeFirst();
        if (item->objectName() == name) return item;
        pending << item->childItems();
    }
    return nullptr;
}
QQuickItem* cellForRow(QQuickItem* view, int row) {
    QQuickItem* item = nullptr;
    QMetaObject::invokeMethod(view, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, row));
    return item;
}
// Mouse events with their own clock: QTest's keeps any two presses too far apart to be a double-click.
struct Mouse {
    ArrivalFixture& f;
    static inline ulong clock = 100000;
    explicit Mouse(ArrivalFixture& fixture) : f(fixture) { clock += 5000; }
    void send(QPoint at, Qt::MouseButtons down, Qt::MouseButton button, QEvent::Type type, Qt::KeyboardModifiers mods) {
        QWindowSystemInterface::handleMouseEvent<QWindowSystemInterface::SynchronousDelivery>(f.h->window, clock += 20, QPointF(at), QPointF(f.h->window->mapToGlobal(at)), down, button, type, mods);
    }
    void press(QPoint at, Qt::MouseButton b = Qt::LeftButton, Qt::KeyboardModifiers mods = {}) { send(at, b, b, QEvent::MouseButtonPress, mods); }
    void move(QPoint at) { send(at, Qt::LeftButton, Qt::NoButton, QEvent::MouseMove, {}); }
    void release(QPoint at, Qt::MouseButton b = Qt::LeftButton, Qt::KeyboardModifiers mods = {}) { send(at, Qt::NoButton, b, QEvent::MouseButtonRelease, mods); }
    void click(QPoint at) { press(at); release(at); }
    void wheel(QPoint at, int angle, Qt::KeyboardModifiers mods = {}) { // on the same clock as the clicks
        QWindowSystemInterface::handleWheelEvent(f.h->window, clock += 20, QPointF(at), QPointF(f.h->window->mapToGlobal(at)), QPoint(), QPoint(0, angle), mods);
        QWindowSystemInterface::sendWindowSystemEvents(QEventLoop::AllEvents);
    }
    static QPointingDevice* finger() { static QPointingDevice* device = QTest::createTouchDevice(); return device; }
    void touch(QPoint at, QEventPoint::State state) {
        QWindowSystemInterface::TouchPoint point;
        point.id = 1; point.state = state; point.pressure = 1;
        point.area = QRectF(f.h->window->mapToGlobal(at) - QPoint(1, 1), QSizeF(2, 2));
        QWindowSystemInterface::handleTouchEvent<QWindowSystemInterface::SynchronousDelivery>(f.h->window, clock += 20, finger(), {point});
    }
    void tap(QPoint at) { touch(at, QEventPoint::Pressed); touch(at, QEventPoint::Released); }
    void cancelTouch() { QWindowSystemInterface::handleTouchCancelEvent<QWindowSystemInterface::SynchronousDelivery>(f.h->window, clock += 20, finger()); }
    QPoint inView(qreal x, qreal y) const { return f.view()->mapToScene(QPointF(f.view()->width() * x, f.view()->height() * y)).toPoint(); }
    // The file on screen there.
    QString fileAt(QPoint at) const {
        const QPointF p = f.view()->mapFromScene(QPointF(at));
        int row = -1;
        QMetaObject::invokeMethod(f.view(), "indexAt", Q_RETURN_ARG(int, row), Q_ARG(qreal, p.x() + f.view()->property("contentX").toReal()), Q_ARG(qreal, p.y() + f.contentY()));
        return f.h->fileGrid.pathAt(row);
    }
};
// The files that the grid's menu is about.
QStringList menuTargets(QObject* menu) {
    const QVariant targets = menu->property("targets");
    return targets.canConvert<QJSValue>() ? targets.value<QJSValue>().toVariant().toStringList() : targets.toStringList();
}
// What happens to the rows while a button is down, or between two clicks.
struct RowsMove {
    int folders; // that one tick brings, or 0 for the definitive order
    int scroll;
    bool filter;
    bool prepare(ArrivalFixture& f) const {
        if (!f.startStepped(folders) || !f.readyForInput()) return false;
        if (filter) f.h->fileGrid.setFilter("0", true); // every name but the photo's
        runPlacements();
        if (!QTest::qWaitFor([&] { return f.view()->property("count").toInt() == kHeldAfter; }, 10000)) return false;
        f.userScrollsTo(scroll);
        return true;
    }
    bool happens(ArrivalFixture& f) const {
        if (folders) return f.step(kHeldAfter + 64);
        f.folder.steps->store(kRows);
        const bool done = QTest::qWaitFor([&] { return !f.h->fileGrid.loading() && !f.h->fileGrid.arriving(); }, 10000);
        runPlacements(); f.layOut();
        return done;
    }
};
}

class PerfEnumUiTests : public QObject {
    Q_OBJECT
    QTemporaryDir config;
private slots:
    void init() { if (TableWindow::current && TableWindow::current->table != QTest::currentTestFunction()) TableWindow::close(); }
    void cleanup() { if (QTest::currentTestFailed()) TableWindow::close(); }
    void cleanupTestCase() { TableWindow::close(); }
    void initTestCase() {
        QVERIFY(config.isValid()); qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    // Left alone, the view stays on the arriving rows, labelled as partial, then lands on the viewed photo.
    void untouchedArrivalIsLabelledThenRevealsTheCurrentPhoto() {
        ArrivalFixture f; QVERIFY(f.start());
        QTRY_VERIFY_WITH_TIMEOUT(f.countText().contains("so far"), 10000);
        QCOMPARE(f.h->fileGrid.cursorRow(), -1); // nothing placed on a provisional order
        QSignalSpy resets(&f.h->fileGrid, &QAbstractItemModel::modelReset);
        f.folder.release();
        QTRY_VERIFY_WITH_TIMEOUT(f.settled(), 10000);
        QTRY_COMPARE_WITH_TIMEOUT(f.h->fileGrid.selectedPaths(), QStringList{f.media.path(0)}, 10000);
        QCOMPARE(resets.count(), 0);
        QVERIFY(!f.countText().contains("so far"));
        const int row = f.h->fileGrid.rowOf(f.media.path(0));
        QCOMPARE(f.h->fileGrid.cursorRow(), row);
        QTRY_VERIFY_WITH_TIMEOUT(cellForRow(f.view(), row) != nullptr, 10000); // positioned on it
    }
    // The photo being viewed is placed as soon as its row arrives, and stays in view through the definitive order.
    void photoArrivingEarlyIsPlacedAndKeptInView() {
        ArrivalFixture f;
        f.photoAt = 300;
        QVERIFY(f.start());
        QTRY_COMPARE_WITH_TIMEOUT(f.h->fileGrid.selectedPaths(), QStringList{f.media.path(0)}, 10000);
        QVERIFY(f.h->fileGrid.arriving());
        QTRY_VERIFY_WITH_TIMEOUT(cellForRow(f.view(), f.h->fileGrid.cursorRow()) != nullptr, 10000);
        f.folder.release();
        QTRY_VERIFY_WITH_TIMEOUT(f.settled(), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(cellForRow(f.view(), f.h->fileGrid.rowOf(f.media.path(0))) != nullptr, 10000);
        QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{f.media.path(0)});
    }
    // A delegate that keeps its place through the new order shows its new row's thumbnail, not the old row's.
    void definitiveOrderRebindsDelegatesInPlace() {
        ArrivalFixture f; QVERIFY(f.start());
        QMetaObject::invokeMethod(f.view(), "movementStarted"); // the user took over, so nothing moves the view off the top
        QTRY_VERIFY_WITH_TIMEOUT(cellForRow(f.view(), 0) != nullptr, 10000);
        QQuickItem* firstCell = cellForRow(f.view(), 0);
        const QString before = f.h->fileGrid.pathAt(0);
        f.folder.release();
        QTRY_VERIFY_WITH_TIMEOUT(f.settled(), 10000);
        QVERIFY(f.h->fileGrid.pathAt(0) != before);
        QCOMPARE(cellForRow(f.view(), 0), firstCell); // the same delegate, on a different file
        QCOMPARE(firstCell->property("path").toString(), f.h->fileGrid.pathAt(0));
        QQuickItem* thumbnail = descendant(firstCell, "gridThumb0");
        QVERIFY(thumbnail);
        const int edge = f.h->window->findChild<QQuickItem*>("photoGrid")->property("thumbEdge").toInt();
        QTRY_COMPARE_WITH_TIMEOUT(thumbnail->property("source").toUrl().toString(), f.h->fileGrid.thumbnailSource(0, edge), 10000);
    }
    // A row clicked during arrival is the user's choice: the placement that was waiting does not replace it.
    void clickDuringArrivalSurvivesTheDefinitiveOrder() {
        ArrivalFixture f; QVERIFY(f.start());
        QTRY_VERIFY_WITH_TIMEOUT(cellForRow(f.view(), 6) != nullptr && cellForRow(f.view(), 6)->height() > 0, 10000);
        QQuickItem* cell = cellForRow(f.view(), 6);
        const QString chosen = f.h->fileGrid.pathAt(6);
        QVERIFY(QTest::qWaitFor([&] { return f.h->window->isExposed(); }, 10000));
        QTest::mouseClick(f.h->window, Qt::LeftButton, Qt::NoModifier, sceneCenter(cell));
        QTRY_COMPARE_WITH_TIMEOUT(f.h->fileGrid.selectedPaths(), QStringList{chosen}, 10000);
        f.folder.release();
        QTRY_VERIFY_WITH_TIMEOUT(f.settled(), 10000);
        QTRY_COMPARE_WITH_TIMEOUT(f.h->fileGrid.cursorRow(), f.h->fileGrid.rowOf(chosen), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(cellForRow(f.view(), f.h->fileGrid.rowOf(chosen)) != nullptr, 10000);
        QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{chosen});
    }
    // Scrolling during arrival anchors the view on the row at the top, through the definitive order.
    void scrollDuringArrivalKeepsTheVisibleRow() {
        ArrivalFixture f; QVERIFY(f.start());
        QMetaObject::invokeMethod(f.view(), "movementStarted"); // what a wheel or flick reports; offscreen wheels are not reliable here
        // Late in the arrival, so its row lands mid-list in the definitive order rather than clamped at either end.
        const int columns = f.h->window->findChild<QQuickItem*>("photoGrid")->property("columns").toInt();
        f.view()->setProperty("contentY", f.view()->property("originY").toReal() + f.view()->property("cellHeight").toReal() * (900 / columns));
        QTRY_VERIFY_WITH_TIMEOUT(f.rowAtViewTop() > 0, 10000);
        const QString anchor = f.h->fileGrid.pathAt(f.rowAtViewTop());
        QSignalSpy resets(&f.h->fileGrid, &QAbstractItemModel::modelReset);
        f.folder.release();
        QTRY_VERIFY_WITH_TIMEOUT(f.settled(), 10000);
        const auto anchored = [&] { const int top = f.rowAtViewTop(), row = f.h->fileGrid.rowOf(anchor); return top >= 0 && row / columns == top / columns; };
        QTRY_VERIFY_WITH_TIMEOUT(anchored(), 10000);
        QCOMPARE(resets.count(), 0);
        QCOMPARE(f.h->fileGrid.cursorRow(), -1); // browsing with the wheel did not grow a cursor
    }
    // The view learns its new height in a frame. On a busy machine no frame runs between the last rows and the definitive
    // order, and placing the anchor against the old height left the view far above it. A hidden window has no frames.
    // With a filter the definitive order is a reset, and folders that arrived above the view since the last frame must
    // be laid out before the position is read (R3-B1).
    void definitiveOrderBeforeAnyFrameKeepsTheVisibleRow_data() {
        QTest::addColumn<bool>("filteredWithFolders");
        QTest::newRow("files, a layout change") << false;
        QTest::newRow("folders above, a filter's reset") << true;
    }
    void definitiveOrderBeforeAnyFrameKeepsTheVisibleRow() {
        QFETCH(bool, filteredWithFolders);
        ArrivalFixture f;
        if (filteredWithFolders) f.customName = [](int i) {
            return i == 2500 ? QString("p1.png") : i % 7 == 0 ? QString("dir%1").arg(kRows - i, 5, 10, QChar('0')) : QString("f%1.txt").arg(kRows - i, 5, 10, QChar('0'));
        };
        if (filteredWithFolders) f.folder.steps = std::make_shared<std::atomic_int>(kHeldAfter);
        QVERIFY(f.start());
        QSignalSpy resets(&f.h->fileGrid, &QAbstractItemModel::modelReset);
        if (filteredWithFolders) {
            f.h->fileGrid.setFilter("0", true); // every name but the photo's
            QTRY_VERIFY_WITH_TIMEOUT(f.h->fileGrid.count() == kHeldAfter && f.h->fileGrid.arriving() && f.view()->property("count").toInt() == kHeldAfter, 10000);
            runPlacements();
            resets.clear();
        }
        QMetaObject::invokeMethod(f.view(), "movementStarted");
        const int columns = f.h->window->findChild<QQuickItem*>("photoGrid")->property("columns").toInt();
        f.view()->setProperty("contentY", f.view()->property("originY").toReal() + f.view()->property("cellHeight").toReal() * (900 / columns));
        QTRY_VERIFY_WITH_TIMEOUT(f.rowAtViewTop() > 0, 10000);
        const QString anchor = f.h->fileGrid.pathAt(f.rowAtViewTop());
        // Nine or ten folders a tick, which do not fill lines of six: each tick has a remainder to lose.
        for (int rows = kHeldAfter + 64; filteredWithFolders && rows <= kHeldAfter + 10 * 64; rows += 64) QVERIFY(f.step(rows));
        f.h->window->hide();
        if (f.folder.steps) f.folder.steps->store(kRows);
        f.folder.release();
        QTRY_VERIFY_WITH_TIMEOUT(!f.h->fileGrid.loading() && f.h->fileGrid.count() == (filteredWithFolders ? kRows - 1 : kRows), 10000);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall); // the placement waiting behind the definitive order
        f.h->window->show();
        QCOMPARE(resets.count() > 0, filteredWithFolders); // the path this row is meant to take
        const auto anchored = [&] { const int top = f.rowAtViewTop(), row = f.h->fileGrid.rowOf(anchor); return top >= 0 && row / columns == top / columns; };
        QTRY_VERIFY_WITH_TIMEOUT(anchored(), 10000);
    }
    void keyboardDuringArrivalIsNotReplaced() {
        ArrivalFixture f; QVERIFY(f.start()); QVERIFY(f.readyForInput());
        f.view()->forceActiveFocus();
        for (int i = 0; i < 3; ++i) QTest::keyClick(f.h->window, Qt::Key_Right);
        QTRY_COMPARE_WITH_TIMEOUT(f.h->fileGrid.cursorRow(), 2, 10000);
        const QString chosen = f.h->fileGrid.pathAt(2);
        QVERIFY(!f.placing());
        f.folder.release();
        QTRY_VERIFY_WITH_TIMEOUT(f.settled(), 10000);
        runPlacements();
        QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{chosen});
    }
    void selectAllDuringArrivalIsNotReplaced() {
        ArrivalFixture f; QVERIFY(f.start()); QVERIFY(f.readyForInput());
        f.view()->forceActiveFocus();
        QTest::keyPress(f.h->window, Qt::Key_Control);
        QVERIFY(f.placing()); // nothing has happened yet
        QTest::keyRelease(f.h->window, Qt::Key_Control);
        QTest::keyClick(f.h->window, Qt::Key_A, Qt::ControlModifier);
        QTRY_COMPARE_WITH_TIMEOUT(f.h->fileGrid.selectedCount(), kHeldAfter, 10000);
        f.folder.release();
        QTRY_VERIFY_WITH_TIMEOUT(f.settled(), 10000);
        runPlacements();
        QCOMPARE(f.h->fileGrid.selectedCount(), kHeldAfter);
    }
    void menuSelectionDuringArrivalIsNotReplaced_data() {
        QTest::addColumn<QString>("command");
        QTest::addColumn<int>("selected");
        QTest::newRow("select all") << "select-all" << kHeldAfter;
        QTest::newRow("grid menu select all") << "grid-select-all" << kHeldAfter;
        QTest::newRow("invert") << "invert-selection" << kHeldAfter;
        QTest::newRow("clear") << "clear-selection" << 0;
    }
    void menuSelectionDuringArrivalIsNotReplaced() {
        QFETCH(QString, command);
        QFETCH(int, selected);
        ArrivalFixture f; QVERIFY(f.start());
        QCOMPARE(f.h->fileGrid.selectedCount(), 0);
        QVERIFY(f.placing());
        QVERIFY(QMetaObject::invokeMethod(f.h->window, "invoke", Q_ARG(QVariant, command))); // what a menu item does
        QCOMPARE(f.h->fileGrid.selectedCount(), selected);
        QVERIFY(!f.placing());
        f.folder.release();
        QTRY_VERIFY_WITH_TIMEOUT(f.settled(), 10000);
        runPlacements();
        QCOMPARE(f.h->fileGrid.selectedCount(), selected);
    }
    void otherCommandsDuringArrivalKeepThePlacement_data() {
        QTest::addColumn<QString>("command");
        for (const char* id : {"fit", "toggle-metadata", "grid-zoom-in", "filter"}) QTest::newRow(id) << QString(id);
    }
    void otherCommandsDuringArrivalKeepThePlacement() {
        QFETCH(QString, command);
        ArrivalFixture f; QVERIFY(f.start());
        QVERIFY(f.placing());
        f.h->viewer.trigger(command);
        QVERIFY(f.placing());
        f.folder.release();
        QTRY_VERIFY_WITH_TIMEOUT(f.settled(), 10000);
        QTRY_COMPARE_WITH_TIMEOUT(f.h->fileGrid.selectedPaths(), QStringList{f.media.path(0)}, 10000);
    }
    // The grid's own buttons show for a selection kept across leaving and re-entering, with another photo viewed meanwhile.
    void gridButtonsDuringArrivalAreNotReplaced_data() {
        QTest::addColumn<QString>("button");
        QTest::newRow("clear") << "gridClearSelection";
        QTest::newRow("invert") << "gridInvertSelection";
    }
    void gridButtonsDuringArrivalAreNotReplaced() {
        QFETCH(QString, button);
        Media media{2, QSize(64, 48)};
        const auto names = [](int i) { return i == 2500 ? QString("p1.png") : i == 2600 ? QString("p2.png") : QString("f%1.txt").arg(kRows - i, 5, 10, QChar('0')); };
        FakeFolder plain; plain.total = kRows; plain.name = names;
        FakeFolder held; held.total = kRows; held.name = names; held.heldAfter = kHeldAfter;
        auto useHeld = std::make_shared<std::atomic_bool>(false);
        SeamScope seam(nullptr, 64);
        directory_scan::testSeam.enumerator = [a = plain.enumerator(), b = held.enumerator(), useHeld](
            const std::filesystem::path& d, bool hidden, std::stop_token cancel, std::size_t limit, const directory_scan::Sink& sink) {
            return (useHeld->load() ? b : a)(d, hidden, cancel, limit, sink);
        };
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780);
        h.viewer.setFilmstripVisible(false);
        h.viewer.open(media.path(0));
        h.viewer.trigger("grid");
        auto* grid = h.window->findChild<QQuickItem*>("photoGrid");
        QTRY_VERIFY_WITH_TIMEOUT(!h.fileGrid.loading() && h.fileGrid.count() == kRows && h.viewer.imageReady() && !grid->property("placeCursor").toBool(), 15000);
        runPlacements();
        // Rows that arrive first, so they are among the held rows.
        h.fileGrid.select(h.fileGrid.rowOf(media.dir.filePath("f03000.txt")));
        h.fileGrid.select(h.fileGrid.rowOf(media.dir.filePath("f02990.txt")), DirectoryEntryModel::Toggle);
        h.fileGrid.select(h.fileGrid.rowOf(media.dir.filePath("f02980.txt")), DirectoryEntryModel::Toggle);
        QCOMPARE(h.fileGrid.selectedCount(), 3);
        h.viewer.trigger("grid");
        QTRY_VERIFY_WITH_TIMEOUT(!grid->isVisible() && h.fileGrid.count() == 0, 10000);
        h.viewer.open(media.path(1)); // now the placement has somewhere else to go
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady(), 15000);
        useHeld->store(true);
        h.viewer.trigger("grid");
        QTRY_VERIFY_WITH_TIMEOUT(grid->isVisible() && h.fileGrid.count() == kHeldAfter && h.fileGrid.arriving(), 10000);
        QTRY_COMPARE_WITH_TIMEOUT(h.fileGrid.selectedCount(), 3, 10000);
        QVERIFY(grid->property("placeCursor").toBool());
        auto* chip = named(h.window, button);
        QVERIFY(chip);
        QTRY_VERIFY_WITH_TIMEOUT(chip->isVisible() && chip->height() > 0 && h.window->isExposed(), 10000);
        QTest::mouseClick(h.window, Qt::LeftButton, Qt::NoModifier, sceneCenter(chip));
        const int afterClick = h.fileGrid.selectedCount();
        QVERIFY(afterClick != 3);
        QVERIFY(!grid->property("placeCursor").toBool());
        held.release();
        QTRY_VERIFY_WITH_TIMEOUT(!h.fileGrid.loading() && h.fileGrid.count() == kRows, 10000);
        runPlacements();
        QCOMPARE(h.fileGrid.selectedCount(), afterClick);
    }
    // What a screen reader's "press" does on a row. A non-photo stays in the grid, selected, so the placement must not replace it.
    void accessiblePressDuringArrivalIsNotReplaced() {
        ArrivalFixture f;
        f.customName = [](int i) { return i == 2500 ? QString("p1.png") : QString("f%1.dat").arg(kRows - i, 5, 10, QChar('0')); };
        QVERIFY(f.start());
        QTRY_VERIFY_WITH_TIMEOUT(cellForRow(f.view(), 2) != nullptr, 10000);
        const QString path = f.h->fileGrid.pathAt(2);
        QCOMPARE(f.h->fileGrid.kindAt(2), QString("file"));
        QAccessible::setActive(true);
        QAccessibleInterface* cell = QAccessible::queryAccessibleInterface(cellForRow(f.view(), 2));
        QVERIFY(cell); QVERIFY(cell->actionInterface());
        cell->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
        QTRY_COMPARE_WITH_TIMEOUT(f.h->fileGrid.selectedPaths(), QStringList{path}, 10000);
        QVERIFY(!f.placing());
        f.folder.release();
        QTRY_VERIFY_WITH_TIMEOUT(f.settled(), 10000);
        runPlacements();
        QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{path});
    }
    // R2-B2: read at the definitive order itself, which comes before any frame. A frame sampler alone can pass with no frame drawn.
    void theViewIsOnTheAnchorBeforeAnyFrameAfterTheDefinitiveOrder_data() {
        QTest::addColumn<int>("folderEvery");
        QTest::newRow("files only") << 0;
        QTest::newRow("every 10th a folder") << 10;
        QTest::newRow("every 7th a folder") << 7;
    }
    void theViewIsOnTheAnchorBeforeAnyFrameAfterTheDefinitiveOrder() {
        QFETCH(int, folderEvery);
        ArrivalFixture f;
        if (folderEvery) f.customName = [folderEvery](int i) {
            return i == 2500 ? QString("p1.png") : i % folderEvery == 0 ? QString("dir%1").arg(kRows - i, 5, 10, QChar('0')) : QString("f%1.txt").arg(kRows - i, 5, 10, QChar('0'));
        };
        QVERIFY(f.start());
        checkTheDefinitiveOrderKeepsTheView(f);
    }
    // R3-B1: with a text or kind filter on, the definitive order is published through the filter, a model reset, not a
    // layout change. The view is on the anchor inside that signal, before any frame, as it is without a filter.
    void aFilteredListingIsOnTheAnchorBeforeAnyFrameAfterTheDefinitiveOrder_data() {
        QTest::addColumn<QString>("filter");
        QTest::newRow("no filter, a layout change") << QString();
        QTest::newRow("kind filter, a reset") << QString("kind");
        QTest::newRow("persistent text filter, a reset") << QString("text");
    }
    void aFilteredListingIsOnTheAnchorBeforeAnyFrameAfterTheDefinitiveOrder() {
        QFETCH(QString, filter);
        ArrivalFixture f; QVERIFY(f.start());
        if (filter == "kind") f.h->fileGrid.setKindFilter("image");
        if (filter == "text") f.h->fileGrid.setFilter("f", true);
        QTRY_VERIFY_WITH_TIMEOUT(f.h->fileGrid.count() > 900 && f.h->fileGrid.arriving(), 10000);
        runPlacements();
        QSignalSpy resets(&f.h->fileGrid, &QAbstractItemModel::modelReset);
        checkTheDefinitiveOrderKeepsTheView(f);
        if (QTest::currentTestFailed()) return;
        QCOMPARE(resets.count() > 0, !filter.isEmpty()); // the path this row is meant to take
    }
    // R4-B1: folders arriving above a scrolled view, tick after tick. The view makes room in whole lines, so unless the
    // folders fill lines exactly each tick used to lose the remainder, up to a line a tick, and it added up to screens.
    void aScrolledViewKeepsItsRowOverManyTicks_data() {
        QTest::addColumn<int>("foldersPerStep");
        for (const int n : {9, 10, 11, 12, 13, 15}) QTest::newRow(qPrintable(QString("%1 folders a tick").arg(n))) << n;
    }
    void aScrolledViewKeepsItsRowOverManyTicks() {
        QFETCH(int, foldersPerStep);
        ArrivalFixture f; QVERIFY(f.startStepped(foldersPerStep));
        f.userScrollsTo(600);
        const int columns = f.columns(), top = f.rowAtViewTop();
        QVERIFY(top > 0);
        QCOMPARE(columns, 6); // 12 folders is the control that fills its lines; the others must not
        QStringList shown;
        for (int row = top; f.onScreen(f.h->fileGrid.pathAt(row)) < f.view()->height(); ++row) shown << f.h->fileGrid.pathAt(row);
        QVERIFY(shown.size() >= 3 * columns);
        const qreal cell = f.view()->property("cellHeight").toReal();
        QList<qreal> before;
        for (const QString& path : std::as_const(shown)) before << f.onScreen(path);
        QStringList lines; qreal worstTop = 0, worstShown = 0;
        const auto measure = [&] {
            for (int i = 0; i < shown.size(); ++i) {
                const qreal moved = (f.onScreen(shown[i]) - before[i]) / cell;
                if (i == 0) { lines << QString::number(moved, 'f', 1); worstTop = std::max(worstTop, std::abs(moved)); }
                worstShown = std::max(worstShown, std::abs(moved));
            }
        };
        for (int rows = kHeldAfter + 64; rows < 2900; rows += 64) { QVERIFY(f.step(rows)); measure(); }
        QCOMPARE(lines.size(), 29);
        qInfo().noquote() << "DRIFT folders/tick" << foldersPerStep << "top row, lines:" << lines.join(' ') << "worst of the rows shown:" << worstShown;
        QVERIFY2(worstTop < 0.01, qPrintable("the row at the top moved, in lines: " + lines.join(' ')));
        QVERIFY2(worstShown < 1.01, qPrintable(QString("a row that was showing moved %1 lines").arg(worstShown))); // its column changed, once in all
        QVERIFY(f.finish());
        QVERIFY2(std::abs(f.onScreen(shown.first()) - before.first()) < 1, "the definitive order moved the row");
    }
    // The row is kept until the user scrolls, and then the row they scrolled to is.
    void scrollingAgainBetweenTicksChoosesTheNewRow() {
        ArrivalFixture f; QVERIFY(f.startStepped(10));
        f.userScrollsTo(600);
        QVERIFY(f.step(kHeldAfter + 64)); QVERIFY(f.step(kHeldAfter + 128));
        f.userScrollsTo(300);
        const QString chosen = f.h->fileGrid.pathAt(f.rowAtViewTop());
        const qreal at = f.onScreen(chosen);
        for (int rows = kHeldAfter + 192; rows < 2000; rows += 64) {
            QVERIFY(f.step(rows));
            QVERIFY2(std::abs(f.onScreen(chosen) - at) < 1, qPrintable(QString("%1 px at %2 rows").arg(f.onScreen(chosen) - at).arg(rows)));
        }
        QVERIFY(f.finish());
        QVERIFY(std::abs(f.onScreen(chosen) - at) < 1);
    }
    // Moving the cursor without scrolling makes the cursor the user's place.
    void theCursorKeepsItsPlaceWhileFoldersArrive_data() {
        QTest::addColumn<int>("scrollTo");
        QTest::newRow("scrolled") << 600;
        QTest::newRow("at the top") << 0;
    }
    void theCursorKeepsItsPlaceWhileFoldersArrive() {
        QFETCH(int, scrollTo);
        ArrivalFixture f; QVERIFY(f.startStepped(10));
        f.userScrollsTo(scrollTo);
        QVERIFY(f.step(kHeldAfter + 64)); // the row at the top is the one kept so far
        const qreal y = f.scrolled();
        const int row = (int(y / f.view()->property("cellHeight").toReal()) + 2) * f.columns() + 1; // not in the column of the row kept so far
        QVERIFY(QMetaObject::invokeMethod(f.photoGrid(), "select", Q_ARG(QVariant, row), Q_ARG(QVariant, 0)));
        QVERIFY(std::abs(f.scrolled() - y) < 1);
        const QString cursor = f.h->fileGrid.pathAt(row);
        const qreal at = f.onScreen(cursor);
        for (int rows = kHeldAfter + 128; rows < 2900; rows += 64) {
            QVERIFY(f.step(rows));
            QVERIFY2(std::abs(f.onScreen(cursor) - at) < 1, qPrintable(QString("the cursor moved %1 px at %2 rows").arg(f.onScreen(cursor) - at).arg(rows)));
        }
        QVERIFY(f.finish());
        QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{cursor});
        QTRY_VERIFY_WITH_TIMEOUT(cellForRow(f.view(), f.h->fileGrid.cursorRow()) != nullptr, 10000);
    }
    // At the end only folders arrive: the cursor's line can move down when the number of lines does not.
    void aViewAtTheEndStaysInsideTheRows() {
        ArrivalFixture f; QVERIFY(f.startStepped(64));
        const int columns = f.columns(), row = (kHeldAfter / columns) * columns - 1; // last column of the last full line
        QVERIFY(kHeldAfter % columns != 0);
        f.userScrollsTo(0);
        QVERIFY(QMetaObject::invokeMethod(f.photoGrid(), "select", Q_ARG(QVariant, row), Q_ARG(QVariant, 0)));
        QMetaObject::invokeMethod(f.view(), "positionViewAtEnd"); f.layOut();
        const QString cursor = f.h->fileGrid.pathAt(row);
        const qreal cell = f.view()->property("cellHeight").toReal(), at = f.onScreen(cursor);
        for (int rows = kHeldAfter + 64; rows < 2900; rows += 64) {
            QVERIFY(f.step(rows));
            const qreal end = f.view()->property("contentHeight").toReal() - f.view()->height();
            QVERIFY2(f.scrolled() <= end + 1, qPrintable(QString("%1 px past the end at %2 rows").arg(f.scrolled() - end).arg(rows)));
            QVERIFY2(std::abs(f.onScreen(cursor) - at) < cell + 1, qPrintable(QString("the cursor moved %1 px").arg(f.onScreen(cursor) - at)));
        }
    }
    // A new thumbnail size is a new layout: the old place must not be brought back over it.
    void aNewLayoutBetweenTicksChoosesTheRowAgain() {
        ArrivalFixture f; QVERIFY(f.startStepped(10));
        f.userScrollsTo(600);
        QVERIFY(f.step(kHeldAfter + 64));
        const int columns = f.columns();
        f.photoGrid()->setProperty("bucketIndex", 1);
        runPlacements(); f.layOut();
        QTRY_VERIFY_WITH_TIMEOUT(f.columns() != columns, 10000);
        const QString chosen = f.h->fileGrid.pathAt(f.rowAtViewTop());
        const qreal at = f.onScreen(chosen);
        for (int rows = kHeldAfter + 128; rows < 2000; rows += 64) {
            QVERIFY(f.step(rows));
            QVERIFY2(std::abs(f.onScreen(chosen) - at) < 1, qPrintable(QString("%1 px at %2 rows").arg(f.onScreen(chosen) - at).arg(rows)));
        }
    }
    // Rows arriving during a flick leave it running.
    void ticksDuringAFlickDoNotStopIt() {
        ArrivalFixture f; QVERIFY(f.startStepped(10));
        f.userScrollsTo(60);
        f.view()->setProperty("flickDeceleration", 100.0); // long enough for the ticks on a busy machine
        QMetaObject::invokeMethod(f.view(), "flick", Q_ARG(qreal, 0), Q_ARG(qreal, -1500));
        for (int rows = kHeldAfter + 64; rows <= kHeldAfter + 10 * 64; rows += 64) {
            QVERIFY(f.view()->property("flicking").toBool());
            const qreal y = f.contentY();
            QVERIFY(f.step(rows));
            QVERIFY2(f.view()->property("flicking").toBool(), qPrintable(QString("the tick to %1 rows stopped the flick").arg(rows)));
            QTRY_VERIFY_WITH_TIMEOUT(f.contentY() > y, 10000);
        }
        QMetaObject::invokeMethod(f.view(), "cancelFlick");
        const QString chosen = f.h->fileGrid.pathAt(f.rowAtViewTop()); // where it stopped is the place to keep
        const qreal at = f.onScreen(chosen);
        for (int rows = kHeldAfter + 11 * 64; rows < 2900; rows += 64) { QVERIFY(f.step(rows)); QVERIFY(std::abs(f.onScreen(chosen) - at) < 1); }
    }
    // Real input between ticks. A notch moves the rows its own way and no further: a tick in the middle of it neither
    // throws the view back a line nor carries it on by one.
    void ticksDoNotUndoWheelScrolling_data() {
        QTest::addColumn<int>("angle"); QTest::addColumn<int>("notches");
        QTest::newRow("up") << 120 << 6; // while the row the user started on still shows
        QTest::newRow("down") << -120 << 3;
    }
    void ticksDoNotUndoWheelScrolling() {
        QFETCH(int, angle); QFETCH(int, notches);
        ArrivalFixture f; QVERIFY(f.startStepped(10)); QVERIFY(f.readyForInput());
        f.userScrollsTo(300);
        const QString mark = f.h->fileGrid.pathAt(f.rowAtViewTop());
        const qreal cell = f.view()->property("cellHeight").toReal();
        int rows = kHeldAfter, whileMoving = 0;
        QVERIFY(f.step(rows += 64));
        QList<qreal> at{f.onScreen(mark)};
        QStringList trail;
        for (int notch = 0; notch < notches; ++notch) {
            const qreal before = f.contentY();
            QTest::wheelEvent(f.h->window, f.view()->mapToScene(QPointF(f.view()->width() / 2, f.view()->height() / 2)), QPoint(0, angle));
            QTRY_VERIFY_WITH_TIMEOUT(f.contentY() != before, 10000);
            whileMoving += f.view()->property("moving").toBool();
            QVERIFY(f.step(rows += 64)); QVERIFY(f.step(rows += 64));
            QTRY_VERIFY_WITH_TIMEOUT(!f.view()->property("moving").toBool(), 10000);
            at << f.onScreen(mark);
            trail << QString::number(at.last() - at[at.size() - 2], 'f', 0);
        }
        qInfo().noquote() << "WHEEL px per notch:" << trail.join(' ') << "ticks in a notch:" << whileMoving << "line:" << cell;
        QVERIFY(whileMoving > 0);
        for (int i = 1; i < at.size(); ++i) {
            const qreal moved = (at[i] - at[i - 1]) * (angle > 0 ? 1 : -1);
            QVERIFY2(moved > 0 && moved < cell / 2, qPrintable("a notch moved the row by, px: " + trail.join(' ')));
        }
    }
    void ticksDoNotUndoPageDown() {
        ArrivalFixture f; QVERIFY(f.startStepped(10)); QVERIFY(f.readyForInput());
        f.view()->forceActiveFocus();
        f.userScrollsTo(300);
        QVERIFY(QMetaObject::invokeMethod(f.photoGrid(), "select", Q_ARG(QVariant, f.rowAtViewTop() + 2 * f.columns()), Q_ARG(QVariant, 0)));
        int rows = kHeldAfter;
        QVERIFY(f.step(rows += 64));
        for (int i = 0; i < 6; ++i) {
            const int before = f.h->fileGrid.cursorRow();
            QTest::keyClick(f.h->window, Qt::Key_PageDown);
            QVERIFY(f.h->fileGrid.cursorRow() > before);
            f.layOut();
            const QString cursor = f.h->fileGrid.pathAt(f.h->fileGrid.cursorRow());
            const qreal at = f.onScreen(cursor);
            QVERIFY(at >= -1 && at < f.view()->height());
            for (int tick = 0; tick < 4; ++tick) {
                QVERIFY(f.step(rows += 64));
                QVERIFY2(std::abs(f.onScreen(cursor) - at) < 1, qPrintable(QString("the cursor moved %1 px").arg(f.onScreen(cursor) - at)));
            }
        }
    }
    // Rows arriving under a press must not move what a drag starts from, so contentY is only written with no button down.
    // Holding still is not scrolling either: once the button is up, the rows are back where they were.
    void ticksUnderAPressDoNotMoveTheView_data() {
        QTest::addColumn<bool>("scrollBar");
        QTest::newRow("scroll bar") << true;
        QTest::newRow("item") << false;
    }
    void ticksUnderAPressDoNotMoveTheView() {
        QFETCH(bool, scrollBar);
        ArrivalFixture f; QVERIFY(f.startStepped(10)); QVERIFY(f.readyForInput());
        f.userScrollsTo(600);
        int rows = kHeldAfter;
        QVERIFY(f.step(rows += 64));
        // On the thumb: a press on the track is a scroll to that place.
        const auto *area = f.view()->property("visibleArea").value<QObject *>();
        QVERIFY(area);
        const qreal thumb = area->property("yPosition").toReal() + area->property("heightRatio").toReal() / 2;
        const QPoint at = f.view()->mapToScene(scrollBar ? QPointF(f.view()->width() - 3, f.view()->height() * thumb) : QPointF(60, f.view()->height() * 0.2)).toPoint();
        QTest::mousePress(f.h->window, Qt::LeftButton, Qt::NoModifier, at);
        bool down = true;
        // Off the item, so that letting go does not click it.
        const auto letGo = [&] { if (down) QTest::mouseRelease(f.h->window, Qt::LeftButton, Qt::NoModifier, scrollBar ? at : QPoint(-5, at.y())); down = false; };
        const auto release = qScopeGuard(letGo);
        f.layOut();
        const QString mark = f.h->fileGrid.pathAt(f.rowAtViewTop());
        const qreal cell = f.view()->property("cellHeight").toReal(), before = f.onScreen(mark);
        QSignalSpy moved(f.view(), SIGNAL(contentYChanged()));
        QStringList trail{QString::number(f.contentY())};
        for (int tick = 0; tick < 4; ++tick) { QVERIFY(f.step(rows += 64)); trail << QString::number(f.contentY()); }
        QVERIFY2(moved.isEmpty(), qPrintable("contentY went " + trail.join(' ')));
        // GridView's own shift can carry a pressed item out of view meanwhile. Then the press can no longer start a drag here.
        for (int tick = 0; tick < 6; ++tick) QVERIFY(f.step(rows += 64));
        const qreal underPress = f.onScreen(mark) - before;
        letGo();
        if (scrollBar) QVERIFY2(std::abs(f.onScreen(mark) - before) < cell + 1, qPrintable(QString("letting go moved the row %1 lines").arg((f.onScreen(mark) - before) / cell)));
        QVERIFY(f.h->fileGrid.selectedPaths().isEmpty());
        QVERIFY(f.step(rows += 64));
        qInfo().noquote() << "PRESS row moved, lines: under the press" << underPress / cell << "after it" << (f.onScreen(mark) - before) / cell;
        QVERIFY2(std::abs(f.onScreen(mark) - before) < cell + 1, qPrintable(QString("the press lost %1 lines").arg((f.onScreen(mark) - before) / cell)));
    }
    // The other side of the scroll bar's row above: a thumb that was moved has scrolled, and letting go keeps it there.
    void aThumbDraggedWhileFoldersArriveScrolls() {
        ArrivalFixture f; QVERIFY(f.startStepped(10)); QVERIFY(f.readyForInput());
        f.userScrollsTo(600);
        int rows = kHeldAfter;
        QVERIFY(f.step(rows += 64));
        f.layOut();
        const auto *area = f.view()->property("visibleArea").value<QObject *>();
        QVERIFY(area);
        const qreal thumb = area->property("yPosition").toReal() + area->property("heightRatio").toReal() / 2;
        const QPoint at = f.view()->mapToScene(QPointF(f.view()->width() - 3, f.view()->height() * thumb)).toPoint();
        QTest::mousePress(f.h->window, Qt::LeftButton, Qt::NoModifier, at);
        for (int tick = 0; tick < 3; ++tick) QVERIFY(f.step(rows += 64));
        const QPoint to = at + QPoint(0, 60);
        QTest::mouseMove(f.h->window, to);
        const qreal dragged = f.scrolled();
        QTest::mouseRelease(f.h->window, Qt::LeftButton, Qt::NoModifier, to);
        QVERIFY2(std::abs(f.scrolled() - dragged) < 1, qPrintable(QString("letting go moved the view %1 px").arg(f.scrolled() - dragged)));
        const QString mark = f.h->fileGrid.pathAt(f.rowAtViewTop());
        const qreal cell = f.view()->property("cellHeight").toReal(), before = f.onScreen(mark);
        for (int tick = 0; tick < 4; ++tick) QVERIFY(f.step(rows += 64));
        QVERIFY2(std::abs(f.onScreen(mark) - before) < cell + 1, qPrintable(QString("then lost %1 lines").arg((f.onScreen(mark) - before) / cell)));
    }
    // R4-I1: at the very top with no cursor in view, neither the ticks nor the definitive order move the view, whether
    // that order comes as a layout change or, with a filter on, as a reset.
    void aViewAtTheTopStaysThere_data() {
        QTest::addColumn<bool>("filtered");
        QTest::newRow("layout change") << false;
        QTest::newRow("filter, a reset") << true;
    }
    void aViewAtTheTopStaysThere() {
        QFETCH(bool, filtered);
        ArrivalFixture f; QVERIFY(f.startStepped(10));
        if (filtered) f.h->fileGrid.setFilter("0", true); // every name but the photo's, which comes last
        runPlacements();
        QTRY_VERIFY_WITH_TIMEOUT(f.view()->property("count").toInt() == kHeldAfter, 10000);
        f.userScrollsTo(0);
        QVERIFY(f.step(kHeldAfter + 64)); // the first folders, above the file that was first
        QVERIFY(std::abs(f.scrolled()) < 1);
        f.userScrollsTo(2 * f.columns()); // past those folders, so the row there moves down
        QVERIFY(f.step(kHeldAfter + 128));
        QVERIFY(f.scrolled() > 1);
        f.userScrollsTo(0); // back up, with the row kept until now still showing
        QCOMPARE(f.h->fileGrid.cursorRow(), -1);
        for (int rows = kHeldAfter + 192; rows < 2900; rows += 64) { QVERIFY(f.step(rows)); QVERIFY(std::abs(f.scrolled()) < 1); }
        const QString top = f.h->fileGrid.pathAt(0);
        QSignalSpy resets(&f.h->fileGrid, &QAbstractItemModel::modelReset);
        f.folder.steps->store(kRows);
        QTRY_VERIFY_WITH_TIMEOUT(!f.h->fileGrid.loading() && !f.h->fileGrid.arriving(), 10000);
        runPlacements(); f.layOut();
        QCOMPARE(resets.count() > 0, filtered); // the path this row is meant to take
        QVERIFY(f.h->fileGrid.rowOf(top) > 100); // the order did move the row that was there
        QVERIFY2(std::abs(f.scrolled()) < 1, qPrintable(QString("thrown to row %1").arg(f.rowAtViewTop())));
    }
    // Opt-in: what keeping the place costs on each tick, with few and with many rows already there. `idle` calls the two
    // handlers alone; `tick` runs from the model's last insert to a view laid out over the new rows, which without
    // the handlers would happen in the next frame, so runs with and without them compare like with like.
    void traceArrivalAnchorCost() {
        if (qEnvironmentVariableIsEmpty("GLANCELOT_PERF_ENUM_ANCHOR")) QSKIP("set GLANCELOT_PERF_ENUM_ANCHOR to measure");
        for (const int start : {5120, 49984, 94976}) {
            ArrivalFixture f; f.heldAfter = start; f.photoAt = 99999;
            f.total = 100000; // with the photo last
            f.customName = [](int i) { return i == 99999 ? QString("p1.png") : i % 64 < 10 ? QString("dir%1").arg(100000 - i, 6, 10, QChar('0')) : QString("f%1.txt").arg(100000 - i, 6, 10, QChar('0')); };
            f.folder.steps = std::make_shared<std::atomic_int>(start);
            QVERIFY(f.start());
            f.userScrollsTo(start / 2);
            const auto report = [&](const char* what, std::vector<qint64> times) {
                std::sort(times.begin(), times.end());
                qInfo().noquote() << QString("PERF_ENUM_ANCHOR rows=%1 %2 runs=%3 median_us=%4 p90_us=%5 worst_us=%6").arg(start).arg(what).arg(times.size()).arg(times[times.size() / 2] / 1000).arg(times[times.size() * 9 / 10] / 1000).arg(times.back() / 1000);
            };
            QVERIFY(f.step(start + 64));
            std::vector<qint64> idle, tick;
            QElapsedTimer clock;
            for (int i = 0; i < 41; ++i) {
                clock.start();
                QMetaObject::invokeMethod(f.photoGrid(), "holdArrivalAnchor"); QMetaObject::invokeMethod(f.photoGrid(), "keepArrivalAnchor");
                idle.push_back(clock.nsecsElapsed());
            }
            QObject scope;
            QObject::connect(&f.h->fileGrid, &QAbstractItemModel::rowsInserted, &scope, [&] { clock.start(); });
            QObject::connect(&f.h->fileGrid, &DirectoryEntryModel::countChanged, &scope, [&] { f.layOut(); tick.push_back(clock.nsecsElapsed()); });
            for (int i = 2; i <= 42; ++i) QVERIFY(f.step(start + i * 64));
            report("idle", idle); report("tick", tick);
        }
    }
    void escapeFromTypeAheadReturnsToTheSameFile() {
        ArrivalFixture f;
        f.customName = [](int i) { return i == 2500 ? QString("p1.png") : QString("f%1.dat").arg(kRows - i, 5, 10, QChar('0')); }; // on a photo, 2 is a rating
        QVERIFY(f.start()); QVERIFY(f.readyForInput());
        f.view()->forceActiveFocus();
        QTRY_VERIFY_WITH_TIMEOUT(f.view()->hasActiveFocus(), 10000);
        for (int i = 0; i < 3; ++i) QTest::keyClick(f.h->window, Qt::Key_Right);
        QTRY_COMPARE_WITH_TIMEOUT(f.h->fileGrid.cursorRow(), 2, 10000);
        const QString before = f.h->fileGrid.pathAt(2);
        QTest::keyClick(f.h->window, Qt::Key_2);
        QTRY_VERIFY_WITH_TIMEOUT(f.photoGrid()->property("searchQuery").toString() == "2", 10000);
        f.folder.release();
        QTRY_VERIFY_WITH_TIMEOUT(f.settled(), 10000);
        runPlacements();
        QVERIFY(f.h->fileGrid.rowOf(before) != 2); // the order did move it
        if (f.photoGrid()->property("searchQuery").toString() != "2") QSKIP("the 3 s search timer ran out: this run proves nothing");
        QTest::keyClick(f.h->window, Qt::Key_Escape);
        QCOMPARE(f.photoGrid()->property("searchQuery").toString(), QString());
        QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{before});
    }
    void theFooterSaysSoFarWhileRowsArrive() {
        const auto footerShows = [](QQuickWindow* window, const QString& text) {
            const auto items = window->findChildren<QQuickItem*>();
            const auto* grid = window->findChild<QQuickItem*>("photoGrid"); // its header says "1,024 selected" too
            return std::any_of(items.cbegin(), items.cend(), [&](QQuickItem* item) { return item->isVisible() && !grid->isAncestorOf(item) && item->property("text").toString() == text; });
        };
        ArrivalFixture f; QVERIFY(f.start()); QVERIFY(f.readyForInput());
        const QString arrived = QLocale().toString(kHeldAfter);
        f.view()->forceActiveFocus();
        QTRY_VERIFY_WITH_TIMEOUT(f.view()->hasActiveFocus(), 10000);
        QTest::keyClick(f.h->window, Qt::Key_Right);
        QTRY_VERIFY_WITH_TIMEOUT(f.h->fileGrid.cursorRow() >= 0, 10000);
        const int cursor = f.h->fileGrid.cursorRow() + 1;
        QTRY_VERIFY_WITH_TIMEOUT(footerShows(f.h->window, QString("%1 of %2 so far").arg(cursor).arg(arrived)), 10000);
        QTest::keyClick(f.h->window, Qt::Key_A, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(footerShows(f.h->window, QString("%1 selected of %2 so far").arg(arrived, arrived)), 10000);
        f.folder.release();
        QTRY_VERIFY_WITH_TIMEOUT(f.settled(), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(footerShows(f.h->window, QString("%1 selected").arg(arrived)), 10000);
        f.h->fileGrid.select(4);
        QTRY_VERIFY_WITH_TIMEOUT(footerShows(f.h->window, QString("5 of %1").arg(QLocale().toString(kRows))), 10000);
        f.h->fileGrid.select(1999);
        QTRY_VERIFY_WITH_TIMEOUT(footerShows(f.h->window, QString("%1 of %2").arg(QLocale().toString(2000), QLocale().toString(kRows))), 10000);
    }
    // Opt-in measure of what one selectionChanged costs in a settled 100k grid, against the 6 ms drain budget.
    void traceSelectionChangedCost() {
        if (qEnvironmentVariableIsEmpty("GLANCELOT_PERF_ENUM_SELECTION")) QSKIP("set GLANCELOT_PERF_ENUM_SELECTION to measure");
        Media media{1, QSize(64, 48)};
        FakeFolder folder; folder.total = 100000;
        folder.name = [](int i) { return i == 99999 ? QString("p1.png") : QString("f%1.txt").arg(100000 - i, 6, 10, QChar('0')); };
        SeamScope seam(&folder);
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780);
        h.viewer.setFilmstripVisible(false);
        h.viewer.open(media.path(0));
        h.viewer.trigger("grid");
        QTRY_VERIFY_WITH_TIMEOUT(!h.fileGrid.loading() && h.fileGrid.count() == 100000 && h.viewer.imageReady(), 30000);
        runPlacements();
        const auto report = [](const char* what, std::vector<qint64> times) {
            std::sort(times.begin(), times.end());
            qInfo().noquote() << QString("PERF_ENUM_SELECTION %1 runs=%2 median_us=%3 worst_us=%4").arg(what).arg(times.size()).arg(times[times.size() / 2] / 1000).arg(times.back() / 1000);
        };
        const auto timed = [](int runs, const std::function<void(int)>& work) {
            std::vector<qint64> times;
            for (int i = 0; i < runs; ++i) { QElapsedTimer clock; clock.start(); work(i); times.push_back(clock.nsecsElapsed()); }
            return times;
        };
        const auto emission = [&](int) { QMetaObject::invokeMethod(&h.fileGrid, "selectionChanged"); };
        h.fileGrid.clearSelection();
        report("emit-no-selection", timed(41, emission));
        h.fileGrid.select(10);
        report("emit-one-selected", timed(41, emission));
        report("select-next-row", timed(41, [&](int i) { h.fileGrid.select(11 + i % 2); }));
        h.fileGrid.selectAll();
        report("emit-all-selected", timed(41, emission));
    }
    void aKeyBeforeAnyRowKeepsThePlacement() {
        ArrivalFixture f; f.heldAfter = 0; QVERIFY(f.start()); QVERIFY(f.readyForInput());
        f.view()->forceActiveFocus();
        QTest::keyClick(f.h->window, Qt::Key_Right);
        QVERIFY(f.placing());
        f.folder.release();
        QTRY_VERIFY_WITH_TIMEOUT(f.settled(), 10000);
        QTRY_COMPARE_WITH_TIMEOUT(f.h->fileGrid.selectedPaths(), QStringList{f.media.path(0)}, 10000);
    }
    void scrollbarDuringArrivalKeepsTheView() {
        ArrivalFixture f; QVERIFY(f.start()); QVERIFY(f.readyForInput());
        const QPoint track = f.view()->mapToScene(QPointF(f.view()->width() - 3, f.view()->height() * 0.6)).toPoint();
        const qreal before = f.contentY();
        QTest::mousePress(f.h->window, Qt::LeftButton, Qt::NoModifier, track);
        QTest::mouseRelease(f.h->window, Qt::LeftButton, Qt::NoModifier, track);
        QTRY_VERIFY_WITH_TIMEOUT(f.contentY() > before + 100, 10000);
        QVERIFY(!f.placing());
        QTRY_VERIFY_WITH_TIMEOUT(f.rowAtViewTop() > 0, 10000);
        const QString anchor = f.h->fileGrid.pathAt(f.rowAtViewTop());
        f.folder.release();
        QTRY_VERIFY_WITH_TIMEOUT(f.settled(), 10000);
        runPlacements();
        QTRY_VERIFY_WITH_TIMEOUT(f.anchoredOn(anchor), 10000);
        QVERIFY(f.h->fileGrid.selectedPaths().isEmpty());
    }
    void rightClickDuringArrivalIsNotReplaced() {
        ArrivalFixture f; QVERIFY(f.start()); QVERIFY(f.readyForInput());
        QTRY_VERIFY_WITH_TIMEOUT(cellForRow(f.view(), 2) != nullptr, 10000);
        const QString chosen = f.h->fileGrid.pathAt(2);
        QTest::mouseClick(f.h->window, Qt::RightButton, Qt::NoModifier, sceneCenter(cellForRow(f.view(), 2)));
        QTRY_COMPARE_WITH_TIMEOUT(f.h->fileGrid.selectedPaths(), QStringList{chosen}, 10000);
        QVERIFY(!f.placing());
        f.folder.release();
        QTRY_VERIFY_WITH_TIMEOUT(f.settled(), 10000);
        runPlacements();
        QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{chosen});
    }
    // Folders landing with the definitive order, in one call: the position read has to be against the rows just inserted.
    void foldersInTheLastRowsKeepTheAnchor() {
        ArrivalFixture f;
        f.customName = [](int i) { return i == 2500 ? QString("p1.png") : i % 10 == 0 ? QString("dir%1").arg(kRows - i, 5, 10, QChar('0')) : QString("f%1.txt").arg(kRows - i, 5, 10, QChar('0')); };
        QVERIFY(f.start());
        QMetaObject::invokeMethod(f.view(), "movementStarted");
        f.scrollDown(600);
        QTRY_VERIFY_WITH_TIMEOUT(f.rowAtViewTop() > 0, 10000);
        const QString anchor = f.h->fileGrid.pathAt(f.rowAtViewTop());
        f.h->window->hide(); // no frames, so everything lands in what the view sees as one step
        f.folder.release();
        QTRY_VERIFY_WITH_TIMEOUT(f.settled(), 10000);
        runPlacements();
        f.h->window->show();
        QTRY_VERIFY_WITH_TIMEOUT(f.anchoredOn(anchor), 10000);
    }
    void tryAgainOnAnArrivingFolderReturnsToTheBrowsedPosition() {
        RetryFixture f; QVERIFY(f.start(true));
        QVERIFY(f.fail());
        f.source->store(RetryFixture::Lists);
        QSignalSpy arriving(&f.h->fileGrid, &DirectoryEntryModel::arrivingChanged);
        f.h->fileGrid.refresh();
        QVERIFY(f.recovered());
        QVERIFY(arriving.count() >= 2);
        runPlacements();
        QTRY_VERIFY_WITH_TIMEOUT(f.anchoredOn(f.anchor), 10000);
    }
    // No layout change fires here, and the rows may not have reached the view: the return has to manage on its own.
    void tryAgainWithTheOrderUnchangedReturnsToTheBrowsedPosition() {
        RetryFixture f; QVERIFY(f.start(false));
        QSignalSpy layouts(&f.h->fileGrid, &QAbstractItemModel::layoutChanged);
        QVERIFY(f.fail());
        f.source->store(RetryFixture::Lists);
        f.h->window->hide();
        f.h->fileGrid.refresh();
        QVERIFY(f.recovered());
        runPlacements();
        f.h->window->show();
        QCOMPARE(layouts.count(), 0);
        QTRY_VERIFY_WITH_TIMEOUT(f.anchoredOn(f.anchor), 10000);
    }
    // Partway, so rows were showing when it failed again: their position is not the one to return to.
    void failingAgainKeepsTheBrowsedPositionForTheNextTry() {
        RetryFixture f; QVERIFY(f.start(true));
        QVERIFY(f.fail());
        QVERIFY(f.fail(RetryFixture::FailsPartway));
        f.source->store(RetryFixture::Lists);
        f.h->fileGrid.refresh();
        QVERIFY(f.recovered());
        runPlacements();
        QTRY_VERIFY_WITH_TIMEOUT(f.anchoredOn(f.anchor), 10000);
    }
    void scrollingDuringTryAgainWinsOverTheBrowsedPosition() {
        RetryFixture f; QVERIFY(f.start(true));
        QVERIFY(f.fail());
        f.source->store(RetryFixture::ListsAndHolds);
        f.h->fileGrid.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(f.h->fileGrid.count() == kHeldAfter && f.view()->property("count").toInt() == kHeldAfter, 10000);
        QMetaObject::invokeMethod(f.view(), "movementStarted");
        f.view()->setProperty("contentY", f.view()->property("originY").toReal() + f.view()->property("cellHeight").toReal() * (300 / f.columns()));
        QTRY_VERIFY_WITH_TIMEOUT(f.top() > 0, 10000);
        const QString chosen = f.h->fileGrid.pathAt(f.top());
        QVERIFY(chosen != f.anchor);
        f.holding.release();
        QVERIFY(f.recovered());
        runPlacements();
        QTRY_VERIFY_WITH_TIMEOUT(f.anchoredOn(chosen), 10000);
    }
    void renamedWhileHiddenKeepsTheCursor() {
        Media media{6, QSize(64, 48)};
        ProbeWindow probes;
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780);
        h.viewer.setFilmstripVisible(false);
        h.viewer.open(media.path(0));
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady(), 15000);
        h.viewer.trigger("grid");
        auto* grid = h.window->findChild<QQuickItem*>("photoGrid");
        QTRY_VERIFY_WITH_TIMEOUT(!h.fileGrid.loading() && h.fileGrid.count() == 6 && grid->isVisible() && !grid->property("placeCursor").toBool(), 15000);
        h.fileGrid.select(h.fileGrid.rowOf(media.path(3)));
        h.viewer.trigger("grid");
        QTRY_VERIFY_WITH_TIMEOUT(!grid->isVisible() && h.fileGrid.count() == 0, 10000);
        const QString renamed = media.dir.filePath("renamed.png");
        QVERIFY(QFile::rename(media.path(3), renamed));
        probes.hold->store(true);
        h.viewer.trigger("grid");
        QTRY_VERIFY_WITH_TIMEOUT(grid->isVisible() && h.fileGrid.count() == 6 && !h.fileGrid.arriving() && h.fileGrid.loading(), 10000);
        runPlacements();
        QVERIFY(grid->property("placeCursor").toBool()); // still waiting: the baseline decides
        probes.released->store(true);
        QTRY_VERIFY_WITH_TIMEOUT(!h.fileGrid.loading(), 10000);
        runPlacements();
        QCOMPARE(h.fileGrid.selectedPaths(), QStringList{renamed});
    }
    void aClickInTheProbeWindowDecidesThePlacement() {
        Media media{6, QSize(64, 48)};
        ProbeWindow probes;
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780);
        h.viewer.setFilmstripVisible(false);
        h.viewer.open(media.path(0));
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady(), 15000);
        h.viewer.trigger("grid");
        auto* grid = h.window->findChild<QQuickItem*>("photoGrid");
        QTRY_VERIFY_WITH_TIMEOUT(!h.fileGrid.loading() && h.fileGrid.count() == 6 && grid->isVisible() && !grid->property("placeCursor").toBool(), 15000);
        h.fileGrid.select(h.fileGrid.rowOf(media.path(3)));
        h.viewer.trigger("grid");
        QTRY_VERIFY_WITH_TIMEOUT(!grid->isVisible() && h.fileGrid.count() == 0, 10000);
        QVERIFY(QFile::rename(media.path(3), media.dir.filePath("renamed.png")));
        probes.hold->store(true);
        h.viewer.trigger("grid");
        QTRY_VERIFY_WITH_TIMEOUT(grid->isVisible() && h.fileGrid.count() == 6 && !h.fileGrid.arriving() && h.fileGrid.loading(), 10000);
        runPlacements();
        const int row = h.fileGrid.rowOf(media.path(1));
        QVERIFY(QMetaObject::invokeMethod(grid, "clickRow", Q_ARG(QVariant, row), Q_ARG(QVariant, 0)));
        QVERIFY(!grid->property("placeCursor").toBool());
        probes.released->store(true);
        QTRY_VERIFY_WITH_TIMEOUT(!h.fileGrid.loading(), 10000);
        runPlacements();
        QCOMPARE(h.fileGrid.selectedPaths(), QStringList{media.path(1)});
    }
    // The placement is queued when the listing ends. A key that comes before it runs isn't undone by it.
    void aKeyAfterTheListingDecidesThePlacement() {
        Media media{6, QSize(64, 48)};
        ProbeWindow probes;
        // The cursor's file is gone when the grid is entered again, so the placement waits for the end of the listing.
        FakeFolder first; first.total = 7; first.name = [](int i) { return i == 6 ? QString("gone.txt") : QString("p%1.png").arg(i + 1); };
        FakeFolder second = first; second.total = 6;
        auto useSecond = std::make_shared<std::atomic_bool>(false);
        directory_scan::testSeam.enumerator = [a = first.enumerator(), b = second.enumerator(), useSecond](
            const std::filesystem::path& d, bool hidden, std::stop_token cancel, std::size_t limit, const directory_scan::Sink& sink) {
            return (useSecond->load() ? b : a)(d, hidden, cancel, limit, sink);
        };
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        h.viewer.setFilmstripVisible(false);
        h.viewer.open(media.path(0));
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady(), 15000);
        h.viewer.trigger("grid");
        auto* grid = h.window->findChild<QQuickItem*>("photoGrid");
        auto* view = h.window->findChild<QQuickItem*>("photoGridView");
        QTRY_VERIFY_WITH_TIMEOUT(!h.fileGrid.loading() && h.fileGrid.count() == 7 && grid->isVisible() && !grid->property("placeCursor").toBool(), 15000);
        h.fileGrid.select(h.fileGrid.rowOf(media.dir.filePath("gone.txt")));
        h.viewer.trigger("grid");
        QTRY_VERIFY_WITH_TIMEOUT(!grid->isVisible() && h.fileGrid.count() == 0, 10000);
        useSecond->store(true); probes.hold->store(true);
        h.viewer.trigger("grid");
        QTRY_VERIFY_WITH_TIMEOUT(grid->isVisible() && view->hasActiveFocus() && h.fileGrid.count() == 6 && !h.fileGrid.arriving() && h.fileGrid.loading(), 10000);
        const auto state = [&] { return QString("loading %1, to place %2, keys %3, cursor %4, selected %5").arg(h.fileGrid.loading()).arg(grid->property("placeCursor").toBool())
            .arg(view->hasActiveFocus()).arg(h.fileGrid.cursorRow()).arg(h.fileGrid.selectedPaths().join(' ')); };
        runPlacements(); // the one that the definitive order has queued: it finds no row yet, and must not find the next photo's
        QVERIFY2(h.fileGrid.loading() && grid->property("placeCursor").toBool(), qPrintable(state()));
        h.viewer.open(media.path(4)); // what the placement goes to
        QTRY_VERIFY_WITH_TIMEOUT(h.fileGrid.currentImage() == media.path(4) && h.viewer.imageReady(), 15000);
        runPlacements();
        QVERIFY2(h.fileGrid.loading() && grid->property("placeCursor").toBool() && view->hasActiveFocus(), qPrintable(state()));
        bool waiting = false; QObject scope;
        QObject::connect(&h.fileGrid, &DirectoryEntryModel::loadingChanged, &scope, [&] {
            if (h.fileGrid.loading() || waiting) return;
            waiting = grid->property("placeCursor").toBool();
            sendKey(h.window, Qt::Key_Home, false);
        });
        probes.released->store(true);
        QTRY_VERIFY_WITH_TIMEOUT(!h.fileGrid.loading(), 10000);
        QVERIFY2(waiting, "the placement came first, so this proves nothing");
        runPlacements();
        QCOMPARE(h.fileGrid.selectedPaths(), QStringList{media.path(0)});
        QVERIFY(!grid->property("placeCursor").toBool());
    }
    // The cursor already has its row at the definitive order, so the view need not wait for the baseline to show it.
    void reenteringPlacesTheCursorAtTheDefinitiveOrder() {
        Media media{1, QSize(64, 48)};
        FakeFolder folder; folder.total = kRows;
        folder.name = [](int i) { return i == 2500 ? QString("p1.png") : QString("f%1.txt").arg(kRows - i, 5, 10, QChar('0')); };
        ProbeWindow probes;
        directory_scan::testSeam.tuning.patienceMs = 0; directory_scan::testSeam.tuning.minArrivalRows = 1;
        directory_scan::testSeam.tuning.batchRows = 64; directory_scan::testSeam.tuning.flushMs = 60000;
        directory_scan::testSeam.enumerator = folder.enumerator();
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780);
        h.viewer.setFilmstripVisible(false);
        h.viewer.open(media.path(0));
        h.viewer.trigger("grid");
        auto* grid = h.window->findChild<QQuickItem*>("photoGrid");
        auto* view = h.window->findChild<QQuickItem*>("photoGridView");
        QTRY_VERIFY_WITH_TIMEOUT(!h.fileGrid.loading() && h.fileGrid.count() == kRows && h.viewer.imageReady() && !grid->property("placeCursor").toBool(), 15000);
        h.fileGrid.select(2000);
        h.viewer.trigger("grid");
        QTRY_VERIFY_WITH_TIMEOUT(!grid->isVisible() && h.fileGrid.count() == 0, 10000);
        probes.hold->store(true);
        h.viewer.trigger("grid");
        QTRY_VERIFY_WITH_TIMEOUT(grid->isVisible() && h.fileGrid.count() == kRows && !h.fileGrid.arriving() && h.fileGrid.loading(), 10000);
        const int cursor = h.fileGrid.cursorRow();
        QVERIFY(cursor > 1000);
        const auto top = [&] {
            int row = -1;
            QMetaObject::invokeMethod(view, "indexAt", Q_RETURN_ARG(int, row), Q_ARG(qreal, view->property("contentX").toReal() + 4), Q_ARG(qreal, view->property("contentY").toReal() + 4));
            return row;
        };
        QTRY_VERIFY_WITH_TIMEOUT(top() > 1000, 10000);
        QVERIFY(h.fileGrid.loading());
        probes.released->store(true);
        QTRY_VERIFY_WITH_TIMEOUT(!h.fileGrid.loading(), 10000);
    }
    // R5-B1: rows that move under a still pointer must not change which file a click acts on, or a double-click opens. The
    // definitive order at the top without a filter is in aPressDecides.
    void movingRowsDoNotChangeTheFile_data() {
        QTest::addColumn<int>("folders"); QTest::addColumn<int>("scroll"); QTest::addColumn<bool>("filter"); QTest::addColumn<bool>("twice");
        for (const bool twice : {false, true}) for (const int scroll : {0, 600}) {
            const char* act = twice ? "double-click" : "click";
            for (const int n : {1, 3, 6, 10}) QTest::addRow("tick of %d folders, row %d, %s", n, scroll, act) << n << scroll << false << twice;
            for (const bool filter : {false, true}) if (scroll || filter)
                QTest::addRow("definitive order, row %d%s, %s", scroll, filter ? ", filter" : "", act) << 0 << scroll << filter << twice;
        }
    }
    void movingRowsDoNotChangeTheFile() {
        QFETCH(int, folders); QFETCH(int, scroll); QFETCH(bool, filter); QFETCH(bool, twice);
        const RowsMove rows{folders, scroll, filter};
        ArrivalFixture f; QVERIFY(rows.prepare(f));
        Mouse mouse(f);
        QSignalSpy opened(f.photoGrid(), SIGNAL(itemActivated(QString)));
        const QPoint at = mouse.inView(0.42, 0.45);
        const QString file = mouse.fileAt(at); QVERIFY(!file.isEmpty());
        if (twice) { mouse.click(at); QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{file}); } else mouse.press(at);
        QVERIFY(rows.happens(f));
        if (folders != 6) QVERIFY(mouse.fileAt(at) != file); // or this proves nothing; six fill a line, so nothing moves
        if (twice) {
            mouse.click(at);
            QCOMPARE(opened.size(), 1);
            QCOMPARE(opened.first().first().toString(), file);
            return;
        }
        mouse.move(at + QPoint(1, 0)); // a hand is never quite still
        mouse.release(at + QPoint(1, 0));
        QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{file});
        QCOMPARE(f.h->fileGrid.pathAt(f.h->fileGrid.cursorRow()), file);
    }
    // The pressed or clicked file can leave the listing meanwhile. Another one now has its place, and must be left alone.
    void aFileThatHasGoneIsNotReplacedByAnother_data() {
        QTest::addColumn<bool>("twoClicks");
        QTest::newRow("press and release") << false;
        QTest::newRow("double-click") << true;
    }
    void aFileThatHasGoneIsNotReplacedByAnother() {
        QFETCH(bool, twoClicks);
        ArrivalFixture f; QVERIFY(f.startStepped(10)); QVERIFY(f.readyForInput());
        f.userScrollsTo(0);
        Mouse mouse(f);
        QSignalSpy opened(f.photoGrid(), SIGNAL(itemActivated(QString)));
        const QPoint at = mouse.inView(0.42, 0.45);
        const QString pressed = mouse.fileAt(at); QVERIFY(pressed.contains("f029"));
        if (twoClicks) mouse.click(at); else mouse.press(at);
        f.h->fileGrid.setFilter("f028", true);
        QCOMPARE(f.h->fileGrid.rowOf(pressed), -1);
        QTRY_COMPARE_WITH_TIMEOUT(f.view()->property("count").toInt(), f.h->fileGrid.count(), 10000);
        f.layOut();
        QTRY_VERIFY_WITH_TIMEOUT(mouse.fileAt(at).contains("f028"), 10000);
        const QString cursor = f.h->fileGrid.pathAt(f.h->fileGrid.cursorRow());
        const QStringList selected = f.h->fileGrid.selectedPaths();
        if (twoClicks) mouse.click(at); else mouse.release(at);
        QCOMPARE(opened.size(), 0);
        QCOMPARE(f.h->fileGrid.selectedPaths(), selected);
        QCOMPARE(f.h->fileGrid.pathAt(f.h->fileGrid.cursorRow()), cursor);
    }
    // Two quick clicks at one place are a double-click, unless something other than the view's movement came between them.
    void twoClicksOnTwoFilesOpenNothing_data() {
        QTest::addColumn<QString>("between");
        QTest::newRow("Page Down") << "key";
        QTest::newRow("pressed between the items") << "gap";
        QTest::newRow("zoomed") << "zoom";
        QTest::newRow("window resized") << "resize";
    }
    void twoClicksOnTwoFilesOpenNothing() {
        QFETCH(QString, between);
        ArrivalFixture f; QVERIFY(f.startStepped(1)); QVERIFY(f.readyForInput());
        f.userScrollsTo(0);
        Mouse mouse(f);
        QSignalSpy opened(f.photoGrid(), SIGNAL(itemActivated(QString)));
        // Just inside the right edge of an item in the second line, so that the gap after it is within a double-click's reach.
        QQuickItem* cell = cellForRow(f.view(), f.columns() + 2); QVERIFY(cell);
        const QPoint at = cell->mapToScene(QPointF(cell->width() - 2, cell->height() / 2)).toPoint();
        const QString first = mouse.fileAt(at);
        mouse.click(at);
        QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{first});
        if (between == "key") { QTest::keyClick(f.h->window, Qt::Key_PageDown); QTest::keyClick(f.h->window, Qt::Key_PageDown); f.layOut(); }
        else if (between == "zoom" || between == "resize") {
            const int columns = f.columns();
            if (between == "zoom") mouse.wheel(at, 120, Qt::ControlModifier); else f.h->window->resize(760, 700);
            QTRY_VERIFY_WITH_TIMEOUT(f.columns() != columns, 10000);
            f.layOut();
        }
        else {
            QVERIFY(f.step(kHeldAfter + 64)); // one folder: every file moves one place on
            mouse.clock += 5000; // a press long after that click, then a quick one on the item
            mouse.click(at + QPoint(4, 0));
        }
        const QString second = mouse.fileAt(at);
        QVERIFY(!second.isEmpty() && second != first);
        mouse.click(at);
        QCOMPARE(opened.size(), 0);
        QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{second});
    }
    // A wheel notch moves the view for a moment, and neither cancels a double-click beside it nor changes its file.
    void aDoubleClickBesideAWheelNotch_data() {
        QTest::addColumn<bool>("leaves"); QTest::addColumn<QString>("order");
        QTest::newRow("notch, two clicks") << false << "notch, two clicks";
        for (const bool leaves : {false, true}) for (const char* order : {"click, notch, click", "notch, click, notch, click"})
            QTest::addRow("%s, %s", order, leaves ? "with another file there" : "still on the file") << leaves << order;
        QTest::newRow("notch, click, click on the next photo") << false << "notch, click, next";
        QTest::newRow("notch, click, a folder arrives, click") << false << "notch, click, folder";
    }
    void aDoubleClickBesideAWheelNotch() {
        QFETCH(bool, leaves); QFETCH(QString, order);
        const bool arriving = order.endsWith("folder"), next = order.endsWith("next");
        ArrivalFixture f; QVERIFY(f.startStepped(1)); QVERIFY(f.readyForInput());
        if (!arriving) QVERIFY(f.finish());
        f.userScrollsTo(600);
        Mouse mouse(f);
        QSignalSpy opened(f.photoGrid(), SIGNAL(itemActivated(QString)));
        const auto moving = [&] { return f.view()->property("moving").toBool(); };
        QPoint at = mouse.inView(0.42, 0.45);
        const auto notch = [&] {
            const qreal before = f.contentY();
            mouse.wheel(at, -120);
            return QTest::qWaitFor([&] { return f.contentY() != before; }, 10000);
        };
        if (order.startsWith("notch")) {
            QVERIFY(notch());
            QVERIFY(moving());
        }
        QQuickItem* cell = cellForRow(f.view(), f.h->fileGrid.rowOf(mouse.fileAt(at))); QVERIFY(cell);
        // The rows go up, so the pointer goes down in the item: it stays in it from near its top, and leaves it from near its foot.
        at = cell->mapToScene(QPointF(cell->width() / 2, leaves ? cell->height() - 4 : 12)).toPoint();
        const QString first = mouse.fileAt(at);
        mouse.click(at);
        QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{first});
        if (order.contains("click, notch")) {
            QVERIFY(notch());
            QTRY_VERIFY_WITH_TIMEOUT(!moving(), 10000);
        }
        if (arriving) QVERIFY(f.step(kHeldAfter + 64));
        if (next) at += QPoint(f.view()->property("cellWidth").toInt(), 0);
        const QString second = mouse.fileAt(at);
        QCOMPARE(second == first, !leaves && !arriving && !next);
        mouse.click(at);
        QCOMPARE(opened.size(), next ? 0 : 1);
        if (!next) QCOMPARE(opened.first().first().toString(), first); // opening it leaves the grid
        else QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{second});
    }
    // A press decides everything: whatever moves the rows or the view, and whenever, a click and a double-click act on the
    // file that was under the first press. `before`: the view is still moving, or the rows have just moved, at the press.
    void aPressDecides_data() {
        QTest::addColumn<bool>("details"); QTest::addColumn<QString>("moves"); QTest::addColumn<int>("folders");
        QTest::addColumn<QString>("when"); QTest::addColumn<QStringList>("acts");
        const QStringList all{"click", "ctrl", "shift", "right", "tap", "double"};
        for (const bool details : {false, true}) for (const auto& [moves, folders] : {std::pair{"rows", 0}, {"rows", 12}, {"rows", 24}, {"wheel", 1}, {"flick", 1}})
            for (const char* when : {"before", "during", "between", "second"}) {
                const bool one = QString(when) == "before" || QString(when) == "during";
                const auto add = [&, moves = moves, folders = folders](const char* act, const QStringList& acts) {
                    QTest::addRow("%s, %s %d, %s, %s", details ? "details" : "tiles", moves, folders, when, act) << details << QString(moves) << folders << QString(when) << acts;
                };
                if (!one) add("double", {"double"});
                // Ticks leave folders at the top, and a double-click on one opens no photo: it gets a fixture of its own.
                else if (folders && QString(moves) == "rows" && QString(when) == "during") { add("single", all.first(5)); add("double", {"double"}); }
                else if (folders) add("all", all);
                else for (const QString& act : all) add(qPrintable(act), {act}); // the definitive order comes once
            }
    }
    void aPressDecides() {
        QFETCH(bool, details); QFETCH(QString, moves); QFETCH(int, folders); QFETCH(QString, when); QFETCH(QStringList, acts);
        ArrivalFixture f; QVERIFY(f.startStepped(folders)); QVERIFY(f.readyForInput());
        if (details) { f.photoGrid()->setProperty("details", true); QTRY_COMPARE_WITH_TIMEOUT(f.columns(), 1, 10000); runPlacements(); f.layOut(); }
        Mouse mouse(f);
        auto& grid = f.h->fileGrid;
        QObject* menu = f.h->object("gridContextMenu"); QVERIFY(menu);
        QSignalSpy opened(f.photoGrid(), SIGNAL(itemActivated(QString)));
        const auto moving = [&] { return f.view()->property("moving").toBool(); };
        QPoint at;
        // The middle of the item that is there now, not the gap beside it.
        const auto onItem = [&](qreal x, qreal y) {
            const QPoint point = mouse.inView(x, y);
            QQuickItem* cell = cellForRow(f.view(), grid.rowOf(mouse.fileAt(point)));
            return cell ? cell->mapToScene(QPointF(cell->width() / 2, cell->height() / 2)).toPoint() : point;
        };
        int rows = kHeldAfter;
        const auto move = [&] {
            if (moves == "rows") return folders ? f.step(rows += 64) : f.finish();
            const qreal y = f.contentY();
            if (moves == "wheel") mouse.wheel(when == "before" ? mouse.inView(0.42, 0.45) : at, -120); else QMetaObject::invokeMethod(f.view(), "flick", Q_ARG(qreal, 0), Q_ARG(qreal, -1500));
            return QTest::qWaitFor([&] { return std::abs(f.contentY() - y) > 1; }, 10000) && moving();
        };
        for (const QString& act : std::as_const(acts)) {
            QTRY_VERIFY_WITH_TIMEOUT(!moving(), 10000);
            // From the top, arriving folders push the pressed file down and, 24 at a time, out of the view.
            f.userScrollsTo(moves == "rows" && when != "before" ? 0 : 600);
            grid.clearSelection();
            mouse.clock += 5000;
            const auto mods = act == "ctrl" ? Qt::ControlModifier : act == "shift" ? Qt::ShiftModifier : Qt::NoModifier;
            const auto button = act == "right" ? Qt::RightButton : Qt::LeftButton;
            const bool tap = act == "tap", twice = act == "double";
            QString anchor;
            if (mods) { const QPoint first = onItem(0.08, 0.15); anchor = mouse.fileAt(first); mouse.click(first); QCOMPARE(grid.selectedPaths(), QStringList{anchor}); mouse.clock += 5000; }
            if (when == "before") QVERIFY(move());
            at = onItem(0.42, 0.45);
            if (tap) mouse.touch(at, QEventPoint::Pressed); else mouse.press(at, button, mods);
            const QString file = mouse.fileAt(at);
            QVERIFY(!file.isEmpty() && file != anchor);
            const qreal y = f.contentY();
            const bool onlyStops = tap && when == "before" && moves == "flick"; // a finger's press on a flicked view, as on any touch screen
            QVERIFY(onlyStops ? !f.view()->property("flicking").toBool() : !moving());
            if (when == "before" && moves != "rows") { QTest::qWait(50); QCOMPARE(f.contentY(), y); } // sleep-ok: the view must stay where the press stopped it
            if (when == "during") QVERIFY(move());
            if (act == "click") mouse.move(at += QPoint(1, 0)); // a hand is never quite still
            if (tap) mouse.touch(at, QEventPoint::Released); else mouse.release(at, button, mods);
            if (twice) {
                QCOMPARE(grid.selectedPaths(), QStringList{file});
                if (when == "between") QVERIFY(move());
                mouse.press(at);
                if (when == "second" && opened.isEmpty()) QVERIFY(move());
                mouse.release(at);
                QCOMPARE(opened.size(), 1);
                QCOMPARE(opened.first().first().toString(), file);
                return; // opening it leaves the grid
            }
            QCOMPARE(opened.size(), 0);
            if (onlyStops) { QVERIFY(grid.selectedPaths().isEmpty()); continue; }
            QStringList expected{file};
            if (mods) {
                const int from = std::min(grid.rowOf(anchor), grid.rowOf(file)), to = std::max(grid.rowOf(anchor), grid.rowOf(file));
                expected.clear();
                for (int row = from; row <= to; ++row) if (act == "shift" || row == from || row == to) expected << grid.pathAt(row);
            }
            QVERIFY2(grid.selectedPaths() == expected, qPrintable(act + ": " + grid.selectedPaths().join(' ') + ", not " + expected.join(' ')));
            QCOMPARE(grid.pathAt(grid.cursorRow()), file);
            if (act == "right") {
                QVERIFY(menu->property("visible").toBool());
                QCOMPARE(menuTargets(menu), expected);
                QMetaObject::invokeMethod(menu, "close");
                QTRY_VERIFY_WITH_TIMEOUT(!menu->property("visible").toBool(), 10000);
            }
        }
    }
    // On a touch screen, a tap that stops a flick only stops it, and a drag from there scrolls. The next tap is a first tap.
    void aTapThatStopsAFlickSelectsNothing_data() {
        QTest::addColumn<bool>("drags");
        QTest::newRow("tap") << false;
        QTest::newRow("drag and back") << true;
    }
    void aTapThatStopsAFlickSelectsNothing() {
        QFETCH(bool, drags);
        ArrivalFixture f; QVERIFY(f.startStepped(1)); QVERIFY(f.readyForInput());
        f.userScrollsTo(600);
        Mouse mouse(f);
        QSignalSpy opened(f.photoGrid(), SIGNAL(itemActivated(QString)));
        QMetaObject::invokeMethod(f.view(), "flick", Q_ARG(qreal, 0), Q_ARG(qreal, -1500));
        const qreal start = f.contentY();
        QTRY_VERIFY_WITH_TIMEOUT(f.contentY() > start + 1, 10000);
        const QPoint at = mouse.inView(0.42, 0.45);
        mouse.touch(at, QEventPoint::Pressed);
        QVERIFY(!f.view()->property("flicking").toBool());
        if (drags) {
            for (int i = 1; i < 6; ++i) mouse.touch(at - QPoint(0, 15 * i), QEventPoint::Updated);
            QTRY_VERIFY_WITH_TIMEOUT(f.view()->property("dragging").toBool(), 10000);
            for (int i = 4; i >= 0; --i) mouse.touch(at - QPoint(0, 15 * i), QEventPoint::Updated);
        }
        mouse.touch(at, QEventPoint::Released);
        QVERIFY(f.h->fileGrid.selectedPaths().isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(!f.view()->property("moving").toBool(), 10000);
        QQuickItem* cell = cellForRow(f.view(), f.h->fileGrid.rowOf(mouse.fileAt(at))); QVERIFY(cell);
        const QPoint next = cell->mapToScene(QPointF(cell->width() / 2, cell->height() / 2)).toPoint();
        const QString file = mouse.fileAt(next);
        mouse.tap(next);
        QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{file});
        QCOMPARE(opened.size(), 0);
        mouse.tap(next); // and these two are a double-tap
        QCOMPARE(opened.size(), 1);
        QCOMPARE(opened.first().first().toString(), file);
    }
    // A press the system takes back, or let go behind a dialog, is not a click, wherever its item is by then.
    void aCancelledPressSelectsNothing_data() {
        QTest::addColumn<QString>("rows"); QTest::addColumn<QString>("end");
        for (const char* rows : {"still", "tick", "definitive order"}) for (const char* end : {"touch cancelled", "dialog", "drag"})
            QTest::addRow("%s, %s", rows, end) << QString(rows) << QString(end);
    }
    void aCancelledPressSelectsNothing() {
        QFETCH(QString, rows); QFETCH(QString, end);
        ArrivalFixture f; QVERIFY(f.startStepped(1)); QVERIFY(f.readyForInput());
        if (rows == "still") QVERIFY(f.finish());
        f.userScrollsTo(600);
        f.h->fileGrid.select(3, DirectoryEntryModel::Replace);
        f.userScrollsTo(600);
        const QStringList selected = f.h->fileGrid.selectedPaths();
        Mouse mouse(f);
        const QPoint at = mouse.inView(0.42, 0.45);
        const QString file = mouse.fileAt(at);
        QVERIFY(!file.isEmpty() && file != selected.first());
        const bool touch = end == "touch cancelled";
        if (touch) mouse.touch(at, QEventPoint::Pressed); else mouse.press(at);
        QVERIFY(f.photoGrid()->property("pressIsHeld").toBool());
        if (rows == "tick") QVERIFY(f.step(kHeldAfter + 64)); // the item moves on and stays in view
        if (rows == "definitive order") QVERIFY(f.finish());
        if (rows != "still") QVERIFY(mouse.fileAt(at) != file);
        if (touch) mouse.cancelTouch();
        else if (end == "dialog") {
            f.h->viewer.trigger("rename");
            QTRY_VERIFY_WITH_TIMEOUT(f.h->window->property("modalOpen").toBool(), 10000);
            mouse.release(at);
        } else {
            for (int i = 1; i < 6; ++i) mouse.move(at - QPoint(0, 15 * i));
            QTRY_VERIFY_WITH_TIMEOUT(f.view()->property("dragging").toBool(), 10000);
            mouse.move(at);
            mouse.release(at);
        }
        QCOMPARE(f.h->fileGrid.selectedPaths(), selected);
        QVERIFY(!f.photoGrid()->property("pressIsHeld").toBool());
        if (end == "dialog") return;
        // The next click is an ordinary one.
        mouse.clock += 5000;
        const QString next = mouse.fileAt(at);
        mouse.click(at);
        QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{next});
    }
    // The first click is forgotten when the grid is left, shows another folder or a dialog, or when a touch is cancelled.
    void aClickIsForgotten_data() {
        QTest::addColumn<QString>("when");
        for (const char* when : {"left and opened again", "another folder", "dialog", "touch cancelled"}) QTest::newRow(when) << QString(when);
    }
    void aClickIsForgotten() {
        QFETCH(QString, when);
        ArrivalFixture f; QVERIFY(f.startStepped(1)); QVERIFY(f.readyForInput()); QVERIFY(f.finish());
        f.userScrollsTo(600);
        Mouse mouse(f);
        QSignalSpy opened(f.photoGrid(), SIGNAL(itemActivated(QString)));
        QPoint at = mouse.inView(0.42, 0.45);
        mouse.click(at);
        QCOMPARE(f.h->fileGrid.selectedPaths().size(), 1);
        if (when == "dialog") {
            f.h->viewer.trigger("rename");
            QTRY_VERIFY_WITH_TIMEOUT(f.h->window->property("modalOpen").toBool(), 10000);
            mouse.clock += 5000;
            mouse.click(at); // on the dialog, and the first of two for Qt
            QTest::keyClick(f.h->window, Qt::Key_Escape);
            QTRY_VERIFY_WITH_TIMEOUT(!f.h->window->property("modalOpen").toBool(), 10000);
        } else if (when == "touch cancelled") {
            mouse.clock += 5000;
            at = mouse.inView(0.42, 0.75);
            mouse.touch(at, QEventPoint::Pressed); // for Qt, the first of two
            mouse.cancelTouch();
            const QString second = mouse.fileAt(at); QVERIFY(!second.isEmpty());
            mouse.tap(at);
            QCOMPARE(opened.size(), 0);
            QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{second});
            return;
        } else if (when == "another folder") {
            f.h->fileGrid.setDirectory(QDir::cleanPath(f.media.dir.path() + "/.."));
            QTRY_VERIFY_WITH_TIMEOUT(f.settled() && !f.placing(), 10000);
            f.userScrollsTo(600);
        } else {
            f.h->viewer.trigger("grid");
            QTRY_VERIFY_WITH_TIMEOUT(!f.photoGrid()->isVisible(), 10000);
            f.h->viewer.trigger("grid");
            QTRY_VERIFY_WITH_TIMEOUT(f.photoGrid()->isVisible() && f.settled() && !f.placing(), 10000);
        }
        runPlacements(); f.layOut();
        const QString second = mouse.fileAt(at); QVERIFY(!second.isEmpty());
        mouse.click(at);
        QCOMPARE(opened.size(), 0);
        QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{second});
    }
    // Two quick Ctrl or Shift clicks are one: the first has made the selection, and nothing opens.
    void aDoubleClickWithAModifierOpensNothing() {
        ArrivalFixture f; QVERIFY(f.startStepped(1)); QVERIFY(f.readyForInput());
        f.userScrollsTo(600);
        Mouse mouse(f);
        QSignalSpy opened(f.photoGrid(), SIGNAL(itemActivated(QString)));
        const QPoint at = mouse.inView(0.42, 0.45);
        for (const auto mods : {Qt::ControlModifier, Qt::ShiftModifier}) {
            f.h->fileGrid.clearSelection();
            mouse.clock += 5000;
            const QString file = mouse.fileAt(at);
            for (int i = 0; i < 2; ++i) { mouse.press(at, Qt::LeftButton, mods); mouse.release(at, Qt::LeftButton, mods); }
            QCOMPARE(opened.size(), 0);
            QVERIFY(f.h->fileGrid.selectedPaths().contains(file));
        }
    }
    // A press that becomes a drag is not a click, even when its item is gone by the release.
    void aDragSelectsNothing_data() {
        QTest::addColumn<bool>("touch");
        QTest::newRow("mouse") << false;
        QTest::newRow("touch") << true;
    }
    void aDragSelectsNothing() {
        QFETCH(bool, touch);
        ArrivalFixture f; QVERIFY(f.startStepped(10)); QVERIFY(f.readyForInput());
        f.userScrollsTo(600);
        Mouse mouse(f);
        QPoint at = mouse.inView(0.42, 0.8);
        const QPoint start = at;
        const qreal y = f.contentY();
        const auto move = [&](QPoint to) { if (touch) mouse.touch(to, QEventPoint::Updated); else mouse.move(to); };
        if (touch) mouse.touch(at, QEventPoint::Pressed); else mouse.press(at);
        // Qt merges a finger's moves until the next frame, so the drag goes on until it shows.
        const QPoint step(0, 5);
        const auto dragOn = [&] { if (at.y() > start.y() - 300) move(at -= step); return f.contentY() > y + 30; };
        QVERIFY(QTest::qWaitFor(dragOn, 10000));
        QVERIFY(f.view()->property("dragging").toBool());
        move(start);
        QVERIFY(f.finish());
        if (touch) mouse.touch(start, QEventPoint::Released); else mouse.release(start);
        QVERIFY(f.h->fileGrid.selectedPaths().isEmpty());
    }
    // The area that takes the clicks lies over the items, which still show the pointer: their hover colour and tool tip.
    void anItemUnderTheClickAreaIsHovered() {
        ArrivalFixture f; QVERIFY(f.startStepped(1)); QVERIFY(f.readyForInput());
        f.userScrollsTo(600);
        Mouse mouse(f);
        const QPoint at = mouse.inView(0.42, 0.45);
        QQuickItem* cell = cellForRow(f.view(), f.h->fileGrid.rowOf(mouse.fileAt(at))); QVERIFY(cell);
        cell->setProperty("hoverEnabled", true); // off by default on the offscreen platform
        QVERIFY(!cell->property("hovered").toBool());
        for (const QPoint to : {QPoint(5, 5), at}) mouse.send(to, Qt::NoButton, Qt::NoButton, QEvent::MouseMove, {}); // Qt drops a move to where the last test left the pointer
        QTRY_VERIFY_WITH_TIMEOUT(cell->property("hovered").toBool(), 10000);
    }
    // A press let go on another item chooses neither.
    void aReleaseOnAnotherItemSelectsNothing() {
        ArrivalFixture f; QVERIFY(f.startStepped(1)); QVERIFY(f.readyForInput());
        f.userScrollsTo(0);
        Mouse mouse(f);
        const QPoint at = mouse.inView(0.42, 0.45);
        mouse.press(at);
        QVERIFY(f.step(kHeldAfter + 64));
        mouse.release(mouse.inView(0.08, 0.45));
        QVERIFY(f.h->fileGrid.selectedPaths().isEmpty());
    }
    // After a zoom the item's old place means nothing: the pointer is on another file, so this is a release elsewhere.
    void aPressLetGoAfterAZoomSelectsNothing() {
        ArrivalFixture f; QVERIFY(f.startStepped(1)); QVERIFY(f.readyForInput());
        f.userScrollsTo(0);
        Mouse mouse(f);
        const QPoint at = mouse.inView(0.42, 0.45);
        const QString file = mouse.fileAt(at); QVERIFY(!file.isEmpty());
        const int columns = f.columns();
        mouse.press(at);
        mouse.wheel(at, 120, Qt::ControlModifier);
        QTRY_VERIFY_WITH_TIMEOUT(f.columns() != columns, 10000);
        f.layOut();
        QVERIFY(mouse.fileAt(at) != file);
        mouse.release(at);
        QVERIFY(f.h->fileGrid.selectedPaths().isEmpty());
    }
    // The definitive order at the top is in aPressDecides.
    void aRightClickActsOnTheFileThatWasPressed_data() {
        QTest::addColumn<int>("folders"); QTest::addColumn<int>("scroll"); QTest::addColumn<bool>("gone");
        QTest::newRow("definitive order, scrolled") << 0 << 600 << false;
        QTest::newRow("tick, scrolled") << 1 << 600 << false;
        QTest::newRow("the file has gone") << 0 << 0 << true;
    }
    void aRightClickActsOnTheFileThatWasPressed() {
        QFETCH(int, folders); QFETCH(int, scroll); QFETCH(bool, gone);
        const RowsMove rows{folders, scroll, false};
        ArrivalFixture f; QVERIFY(rows.prepare(f));
        Mouse mouse(f);
        const QPoint at = mouse.inView(0.42, 0.45);
        const QString pressed = mouse.fileAt(at); QVERIFY(gone ? pressed.contains("f029") : !pressed.isEmpty());
        QObject* menu = f.h->object("gridContextMenu"); QVERIFY(menu);
        const QStringList before = menuTargets(menu);
        mouse.press(at, Qt::RightButton);
        if (gone) { f.h->fileGrid.setFilter("f028", true); f.layOut(); QTRY_VERIFY_WITH_TIMEOUT(mouse.fileAt(at).contains("f028"), 10000); }
        else { QVERIFY(rows.happens(f)); QVERIFY(mouse.fileAt(at) != pressed); }
        mouse.release(at, Qt::RightButton);
        QCOMPARE(menu->property("visible").toBool(), !gone);
        QCOMPARE(f.h->fileGrid.selectedPaths(), gone ? QStringList() : QStringList{pressed});
        QCOMPARE(menuTargets(menu), gone ? before : QStringList{pressed});
    }
    // R8-N2: a tick's rows are in the model at once and in the view a frame later. Until then the view's row numbers name
    // other files, for the Recycle Bin too, than the ones on screen. Only at the top does nothing lay the view out at once.
    void aPressBeforeTheNextFrameIsForTheFileOnScreen_data() {
        QTest::addColumn<bool>("right");
        QTest::newRow("left") << false;
        QTest::newRow("right") << true;
    }
    void aPressBeforeTheNextFrameIsForTheFileOnScreen() {
        QFETCH(bool, right);
        ArrivalFixture f; QVERIFY(f.startStepped(4)); QVERIFY(f.readyForInput());
        f.userScrollsTo(0);
        Mouse mouse(f);
        const QPoint at = mouse.inView(0.42, 0.45);
        const QString before = mouse.fileAt(at); QVERIFY(!before.isEmpty());
        const auto button = right ? Qt::RightButton : Qt::LeftButton;
        QString drawn, byRow;
        QObject scope;
        // The signal's last listener: the grid has done all that it does for a tick, and no frame has come.
        QObject::connect(&f.h->fileGrid, &DirectoryEntryModel::countChanged, &scope, [&] {
            if (!drawn.isEmpty()) return;
            const QPointF p = f.view()->mapFromScene(QPointF(at));
            QQuickItem* cell = nullptr;
            QMetaObject::invokeMethod(f.view(), "itemAt", Q_RETURN_ARG(QQuickItem*, cell), Q_ARG(qreal, p.x() + f.view()->property("contentX").toReal()), Q_ARG(qreal, p.y() + f.contentY()));
            drawn = cell ? cell->property("path").toString() : QString("none");
            byRow = mouse.fileAt(at);
            mouse.press(at, button);
        });
        QVERIFY(f.step(kHeldAfter + 64));
        QCOMPARE(drawn, before);
        QVERIFY(byRow != before); // or the view was laid out, and this proves nothing
        mouse.release(at, button);
        QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{before});
        if (right) QCOMPARE(menuTargets(f.h->object("gridContextMenu")), QStringList{before});
    }
    // The pressed file can also be let go where a tick has moved it to.
    void aReleaseOnThePressedFileInItsNewPlaceSelectsIt() {
        ArrivalFixture f; QVERIFY(f.startStepped(1)); QVERIFY(f.readyForInput());
        f.userScrollsTo(0);
        Mouse mouse(f);
        const QPoint at = mouse.inView(0.42, 0.45);
        const QString file = mouse.fileAt(at); QVERIFY(!file.isEmpty());
        mouse.press(at);
        QVERIFY(f.step(kHeldAfter + 64)); // one folder: every file moves one place to the right
        const QPoint to = at + QPoint(f.view()->property("cellWidth").toInt(), 0);
        QVERIFY(mouse.fileAt(at) != file);
        QCOMPARE(mouse.fileAt(to), file);
        mouse.move(to);
        mouse.release(to);
        QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{file});
    }
    // R8-N1: a press on something over or beside the items ends what an earlier click began. When the next one reaches the
    // items as the second of a double-click, it is a click on the file that is there.
    void aPressElsewhereForgetsTheClick_data() {
        QTest::addColumn<QString>("on");
        QTest::newRow("an entry of the menu that a right-click opened") << "right";
        QTest::newRow("an entry of the menu that the menu key opened") << "key";
        QTest::newRow("beside the menu, which closes it") << "beside";
        QTest::newRow("the scroll bar") << "scroll bar";
    }
    void aPressElsewhereForgetsTheClick() {
        QFETCH(QString, on);
        ArrivalFixture f; QVERIFY(f.startStepped(1)); QVERIFY(f.readyForInput()); QVERIFY(f.finish());
        f.userScrollsTo(600);
        Mouse mouse(f);
        QSignalSpy opened(f.photoGrid(), SIGNAL(itemActivated(QString)));
        QObject* menu = f.h->object("gridContextMenu"); QVERIFY(menu);
        QPoint first = mouse.inView(0.08, 0.12), at = mouse.inView(0.9, 0.88);
        if (on == "scroll bar") { // the bar's edge, and the item's beside it
            at = f.view()->mapToScene(QPointF(f.view()->width() - 7, f.view()->height() * 0.1)).toPoint();
            first = at - QPoint(3, 0);
        }
        const QString clicked = mouse.fileAt(first); QVERIFY(!clicked.isEmpty());
        mouse.click(first);
        QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{clicked});
        mouse.clock += 5000;
        if (on == "right") { mouse.press(first, Qt::RightButton); mouse.release(first, Qt::RightButton); }
        else if (on != "scroll bar") QTest::keyClick(f.h->window, Qt::Key_Menu);
        if (on != "scroll bar") {
            QTRY_VERIFY_WITH_TIMEOUT(menu->property("opened").toBool(), 10000);
            if (on != "beside") {
                QQuickItem* entry = nullptr;
                QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, entry), Q_ARG(int, 2)); QVERIFY(entry); // Select all
                at = sceneCenter(entry);
            }
        }
        const QString beside = mouse.fileAt(at);
        mouse.clock += 5000;
        mouse.click(at);
        QTRY_VERIFY_WITH_TIMEOUT(!menu->property("visible").toBool(), 10000);
        QCOMPARE(opened.size(), 0);
        if (on == "right" || on == "key") QCOMPARE(f.h->fileGrid.selectedCount(), kRows);
        mouse.click(on == "scroll bar" ? first : at);
        if (on == "beside") { // the press that closed the menu went on to the file there, and so did the second
            QCOMPARE(opened.size(), 1);
            QCOMPARE(opened.first().first().toString(), beside);
            return;
        }
        QCOMPARE(opened.size(), 0);
        QCOMPARE(f.h->fileGrid.selectedPaths(), QStringList{mouse.fileAt(on == "scroll bar" ? first : at)});
    }
    // Keys act from the cursor's file, whatever has arrived since the last one.
    void keysActFromTheCursorsFile() {
        ArrivalFixture f; QVERIFY(f.startStepped(7)); QVERIFY(f.readyForInput());
        f.view()->forceActiveFocus(); f.userScrollsTo(600);
        QVERIFY(QMetaObject::invokeMethod(f.photoGrid(), "select", Q_ARG(QVariant, f.rowAtViewTop() + 8), Q_ARG(QVariant, 0)));
        const auto& grid = f.h->fileGrid;
        int rows = kHeldAfter;
        for (const auto& [key, by] : {std::pair{Qt::Key_Right, 1}, {Qt::Key_Down, f.columns()}, {Qt::Key_Left, -1}, {Qt::Key_Up, -f.columns()}}) {
            const QString from = grid.pathAt(grid.cursorRow());
            QVERIFY(f.step(rows += 64));
            QCOMPARE(grid.pathAt(grid.cursorRow()), from);
            const QString expected = grid.pathAt(grid.rowOf(from) + by);
            QTest::keyClick(f.h->window, key);
            QCOMPARE(grid.pathAt(grid.cursorRow()), expected);
        }
        const QString chosen = grid.pathAt(grid.cursorRow());
        QVERIFY(f.finish());
        QSignalSpy opened(f.photoGrid(), SIGNAL(itemActivated(QString)));
        QTest::keyClick(f.h->window, Qt::Key_Return);
        QCOMPARE(opened.size(), 1);
        QCOMPARE(opened.first().first().toString(), chosen);
    }
    void oneItemSoFarReadsInTheSingular() {
        ArrivalFixture f; f.heldAfter = 1; f.batchRows = 1; QVERIFY(f.start());
        QTRY_COMPARE_WITH_TIMEOUT(f.countText(), QString("1 item so far"), 10000);
    }
    void oneMatchSoFarReadsInTheSingular() {
        ArrivalFixture f; QVERIFY(f.start());
        f.h->fileGrid.setFilter("f02000", true); // i == 1000: already here
        QTRY_COMPARE_WITH_TIMEOUT(f.countText(), QString("1 match so far"), 10000);
    }
};
QTEST_MAIN(PerfEnumUiTests)
#include "perf_enum_ui_tests.moc"
