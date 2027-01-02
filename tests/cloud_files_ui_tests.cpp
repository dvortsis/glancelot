// CLOUD-FILES through the shipped Main.qml: what a person does in the grid, in the Both view and with Escape when the content of a
// photo is only online. The worker that plays the sync program's part is in cloud_files_test_support.hpp. One window for each case.
#include "ui_test_support.hpp"
#include "cloud_files_test_support.hpp"
#include "online_fetch.hpp"
#include "../src/core/link_policy.hpp"
#include "../src/core/read_target.hpp"
#include <QAccessible>
#include <QQmlContext>
#include <QQmlExpression>
#include <QFontDatabase>
#include <QSignalSpy>
#include <algorithm>
#include <atomic>

using cloud_test::Place;
using glancelot::detail::OnlineFetch;
namespace {
constexpr int kWait = 15000;
constexpr int kNever = 10 * 60 * 1000; // a rest that no test waits out

// As ThumbnailService: no preview for a photo that is only online, until it is here.
class NoPreviews final : public QQuickImageProvider {
public:
    NoPreviews() : QQuickImageProvider(Image) {}
    static inline std::atomic<bool> none{true};
    QImage requestImage(const QString&, QSize* size, const QSize&) override {
        QImage image;
        if (!none) { image = QImage(40, 30, QImage::Format_RGB32); image.fill(Qt::green); }
        if (size) *size = image.size();
        return image;
    }
};
}

class CloudFilesUiTests final : public QObject {
    Q_OBJECT
    static QString leaf(const QString& path) { return path.section('/', -1); }
    static QString cursor(Harness& h) { return leaf(h.fileGrid.pathAt(h.fileGrid.cursorRow())); }
    // The grid places its cursor only while it is on screen (PhotoGrid.reveal()). Hidden, as in the photo view, it just waits for that.
    static bool gridSettled(Harness& h) { auto* grid = named(h.window, "photoGrid"); return grid->isVisible() && !h.viewer.navigating() && !h.fileGrid.loading() && !grid->property("placeCursor").toBool(); }
    static bool settled(Harness& h) { return named(h.window, "photoGrid")->isVisible() ? gridSettled(h) : !h.viewer.navigating(); }
    static bool shows(Harness& h, const QString& path) {
        return QTest::qWaitFor([&] { return h.viewer.isCurrentImage(path) && h.viewer.imageReady() && !h.viewer.loading() && settled(h); }, kWait);
    }
    static bool offers(Harness& h, const QString& path) {
        return QTest::qWaitFor([&] { return h.viewer.isOpenPhoto(path) && !h.viewer.imageReady() && !h.viewer.loading() && h.viewer.status().contains("only online") && settled(h); }, kWait);
    }
    static QString now(Harness& h) { return leaf(h.viewer.filePath()) + ": " + h.viewer.status() + ", cursor on " + cursor(h); }
#define VERIFY_SHOWS(h, path) QVERIFY2(shows(h, path), qPrintable(now(h)))
#define VERIFY_OFFERS(h, path) QVERIFY2(offers(h, path), qPrintable(now(h)))
    // The Both view with the first photo open, and the keys in the grid.
    static void startBoth(Harness& h, const Place& place) {
        QVERIFY(h.window);
        h.window->resize(1180, 780);
        h.viewer.setFilmstripVisible(false);
        h.viewer.open(place.path(1)); VERIFY_SHOWS(h, place.path(1));
        QVERIFY(activate(h));
        h.viewer.trigger("view-combined");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "combinedMode") && gridSettled(h) && cursor(h) == "p1.png", kWait);
        QVERIFY(QMetaObject::invokeMethod(h.window, "focusPane", Q_ARG(QVariant, QVariant("grid"))));
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridScope"), kWait);
    }
    static QQuickItem* tileOf(Harness& h, const QString& path) {
        for (QQuickItem* item : qvariant_cast<QQuickItem*>(named(h.window, "photoGridView")->property("contentItem"))->childItems())
            if (item->isVisible() && item->property("path").toString() == path) return item;
        return nullptr;
    }
    static QQuickItem* partOf(QQuickItem* tile, const QString& name) {
        QList<QQuickItem*> pending{tile};
        while (!pending.isEmpty()) { QQuickItem* item = pending.takeFirst(); if (item->objectName() == name) return item; pending << item->childItems(); }
        return nullptr;
    }
    // What is drawn over `under` at this place of a window. A plain rectangle over a button lets a click through, so isVisible() and a
    // click don't show that the button is covered.
    static void drawnOver(QQuickItem* item, QQuickItem* under, QPointF scene, bool& reached, QQuickItem*& last) {
        if (item == under) { reached = true; last = nullptr; return; }
        if (!item->isVisible() || item->opacity() <= 0) return;
        const bool inside = QRectF(0, 0, item->width(), item->height()).contains(item->mapFromScene(scene));
        if (item->clip() && !inside) return;
        auto children = item->childItems(); std::stable_sort(children.begin(), children.end(), [](auto* a, auto* b) { return a->z() < b->z(); });
        for (auto* child : children) if (child->z() < 0) drawnOver(child, under, scene, reached, last);
        const bool clear = item->inherits("QQuickRectangle") && item->property("color").value<QColor>().alpha() == 0;
        const bool empty = item->inherits("QQuickText") && item->property("text").toString().isEmpty();
        if (inside && item->flags().testFlag(QQuickItem::ItemHasContents) && !clear && !empty && reached) last = item;
        for (auto* child : children) if (child->z() >= 0) drawnOver(child, under, scene, reached, last);
    }
    // Nothing, or what lies over a corner of the item.
    static QString coverOf(QQuickItem* item) {
        for (const QPointF corner : {QPointF(2, 2), QPointF(item->width() - 2, 2), QPointF(2, item->height() - 2), QPointF(item->width() - 2, item->height() - 2)}) {
            QQuickItem* last = nullptr; bool reached = false; drawnOver(item->window()->contentItem(), item, item->mapToScene(corner), reached, last);
            if (reached && !last) continue;
            QString name = reached ? last->metaObject()->className() : "it isn't drawn, or it is cut off";
            for (auto* at = last; at; at = at->parentItem()) if (!at->objectName().isEmpty()) { name += " in " + at->objectName(); break; }
            return QString("%1 at %2, %3").arg(name).arg(corner.x()).arg(corner.y());
        }
        return {};
    }
    static QRectF sceneRect(QQuickItem* item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); }
    static QString whereIs(QQuickItem* item) { const QRectF at = sceneRect(item); return QString(", the button is at %1,%2, %3 by %4").arg(at.x()).arg(at.y()).arg(at.width()).arg(at.height()); }
    // Laid out, and in the same place for three frames, so that a click meets what was there when its place was taken.
    static bool atRest(QQuickItem* item) {
        QRectF last; int still = 0;
        return QTest::qWaitFor([&] {
            item->window()->grabWindow();
            const QRectF now = sceneRect(item);
            still = item->isVisible() && now == last ? still + 1 : 0;
            last = now;
            return still >= 2;
        }, kWait);
    }
    // The pointer is over the top or the bottom bar of the main window, as its controls see it, and keeps them there.
    static bool overBars(Harness& h) {
        QObject* hide = h.object("hideHud"); if (!hide) return true;
        QQmlExpression ask(qmlContext(hide), hide, "topBar.hovered || bottomHover.hovered");
        const QVariant said = ask.evaluate(); return ask.hasError() || said.toBool();
    }
    // Takes the pointer off them and to the middle. A window that comes up can put it back at 10,10, where the offscreen platform has it, so
    // this moves it until it stays away. It goes between two places, because a move to the same one is none.
    static bool pointerOffBars(Harness& h) {
        int step = 0;
        return QTest::qWaitFor([&] { QTest::mouseMove(h.window, sceneCenter(h.window->contentItem()) + QPoint(++step % 2, 0)); return !overBars(h); }, kWait);
    }
    static constexpr int kImageReady = 1, kImageError = 3; // Image.status in QML
    static QQuickItem* pictureOf(QQuickItem* tile) { // the tile's own preview
        QList<QQuickItem*> pending{tile};
        while (!pending.isEmpty()) { QQuickItem* item = pending.takeFirst(); if (item->property("askAgain").isValid()) return item; pending << item->childItems(); }
        return nullptr;
    }
private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Basic");
        // As the program does. Without them Windows has no font at all here, and each letter is a wide box.
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QVERIFY2(QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face))) >= 0, face);
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    void init() { OnlineFetch::restMs = 30; }

    void inTheBothViewOnlyWhatAPersonPicksIsDownloaded() {
        Place place(4); place.away(2); place.away(3);
        const cloud_test::HookScope hooks(place.hooks); Harness h;
        startBoth(h, place); if (QTest::currentTestFailed()) return;
        QTest::keyClick(h.window, Qt::Key_Right); VERIFY_SHOWS(h, place.path(2));
        QCOMPARE(place.fetches(), QStringList{"p2.png"}); QVERIFY(flag(h, "gridScope")); // the keys stay where they are
        // The cursor only passes p3.
        OnlineFetch::restMs = kNever;
        QTest::keyClick(h.window, Qt::Key_Right); QTRY_VERIFY_WITH_TIMEOUT(h.viewer.isOpenPhoto(place.path(3)) && place.refused(3), kWait);
        QTest::keyClick(h.window, Qt::Key_Right); VERIFY_SHOWS(h, place.path(4));
        QCOMPARE(place.fetches(), QStringList{"p2.png"});
    }
    void aFolderThatOpensInTheBothViewDownloadsNothing() {
        Place place(2); place.away(1);
        const cloud_test::HookScope hooks(place.hooks); Harness h;
        QTemporaryDir start; QImage first(QSize(50, 40), QImage::Format_RGB32); first.fill(Qt::blue); QVERIFY(first.save(start.filePath("s.png")));
        h.window->resize(1180, 780); h.viewer.setFilmstripVisible(false);
        h.viewer.open(start.filePath("s.png")); VERIFY_SHOWS(h, start.filePath("s.png"));
        QVERIFY(activate(h)); h.viewer.trigger("view-combined");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "combinedMode") && gridSettled(h), kWait);
        OnlineFetch::restMs = 0;
        h.viewer.navigateDirectory(place.media.path());
        VERIFY_OFFERS(h, place.path(1));
        QTRY_COMPARE_WITH_TIMEOUT(cursor(h), QString("p1.png"), kWait);
        QCOMPARE(place.fetches(), QStringList());
        // Enter on it is a wish, and so is a click.
        QVERIFY(QMetaObject::invokeMethod(h.window, "focusPane", Q_ARG(QVariant, QVariant("grid"))));
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridScope"), kWait);
        QTest::keyClick(h.window, Qt::Key_Return); VERIFY_SHOWS(h, place.path(1));
        QCOMPARE(place.fetches(), QStringList{"p1.png"});
    }
    void aClickOnTheOfferedPhotoDownloadsIt() {
        Place place(2); place.away(2);
        const cloud_test::HookScope hooks(place.hooks); Harness h;
        startBoth(h, place); if (QTest::currentTestFailed()) return;
        h.viewer.preview(place.path(2), false); VERIFY_OFFERS(h, place.path(2)); // the app's doing
        QTRY_COMPARE_WITH_TIMEOUT(cursor(h), QString("p2.png"), kWait);
        QCOMPARE(place.fetches(), QStringList());
        QQuickItem* tile = nullptr; QTRY_VERIFY_WITH_TIMEOUT((tile = tileOf(h, h.fileGrid.pathAt(h.fileGrid.cursorRow()))) != nullptr, kWait);
        OnlineFetch::restMs = kNever; // the photo is open already, so this is no step past it, and the download begins at once
        QTest::mouseClick(h.window, Qt::LeftButton, Qt::NoModifier, sceneCenter(tile));
        VERIFY_SHOWS(h, place.path(2)); QCOMPARE(place.fetches(), QStringList{"p2.png"});
    }
    // Enter goes to the photo under the cursor. A download that is on its way goes on. A photo that couldn't be shown is read again.
    void enterTakesTheOpenPhoto() {
        Place place(3); place.away(2); place.mode("hold"); QVERIFY(place.media.isValid() && cloud_test::put(place.path(3), "not a photo"));
        const cloud_test::HookScope hooks(place.hooks); Harness h;
        startBoth(h, place); if (QTest::currentTestFailed()) return;
        const auto enter = [&] { QTest::keyClick(h.window, Qt::Key_Return); return QTest::qWaitFor([&] { return !flag(h, "gridScope"); }, kWait); };
        QTest::keyClick(h.window, Qt::Key_Right);
        QTRY_VERIFY2_WITH_TIMEOUT(flag(h, "fetching") && place.fetching(), qPrintable(now(h)), kWait);
        QVERIFY(enter());
        place.mode({}); VERIFY_SHOWS(h, place.path(2));
        QCOMPARE(place.fetches(), QStringList{"p2.png"}); // it didn't begin anew
        QVERIFY(QMetaObject::invokeMethod(h.window, "focusPane", Q_ARG(QVariant, QVariant("grid")))); QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridScope"), kWait);
        QTest::keyClick(h.window, Qt::Key_Right);
        const auto failed = [&] { return h.viewer.isOpenPhoto(place.path(3)) && !h.viewer.loading() && !h.viewer.imageReady() && settled(h); };
        QTRY_VERIFY2_WITH_TIMEOUT(failed(), qPrintable(now(h)), kWait);
        const auto reads = place.of("decode").count("p3.png");
        QVERIFY(enter()); QTRY_VERIFY2_WITH_TIMEOUT(place.of("decode").count("p3.png") > reads && failed(), qPrintable(now(h)), kWait);
    }
    // The same with a click in the filmstrip.
    void aClickInTheFilmstripTakesTheOpenPhoto() {
        Place place(3); place.away(2); place.mode("hold"); QVERIFY(place.media.isValid() && cloud_test::put(place.path(3), "not a photo"));
        const cloud_test::HookScope hooks(place.hooks); Harness h;
        QVERIFY(h.window); h.window->resize(1180, 780); h.viewer.setFilmstripVisible(true);
        h.viewer.open(place.path(1)); VERIFY_SHOWS(h, place.path(1)); QVERIFY(activate(h));
        auto* strip = named(h.window, "filmstripList"); QVERIFY(strip);
        const auto click = [&](int photo) {
            QPoint last(-1, -1); // the strip brings the open photo into sight, and a click on its way goes beside the cell
            if (!QTest::qWaitFor([&] {
                QMetaObject::invokeMethod(h.window, "wakeHud");
                QQuickItem* cell = nullptr; QMetaObject::invokeMethod(strip, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, cell), Q_ARG(int, photo - 1));
                if (!cell || !cell->isVisible() || cell->width() <= 0 || !cell->property("isCurrent").toBool()) return false;
                const QPoint at = sceneCenter(cell); const bool still = at == last; last = at; return still;
            }, kWait)) return false;
            QTest::mouseClick(h.window, Qt::LeftButton, Qt::NoModifier, last); return true;
        };
        h.viewer.next(); QTRY_VERIFY2_WITH_TIMEOUT(flag(h, "fetching") && place.fetching(), qPrintable(now(h)), kWait);
        QSignalSpy clicked(named(h.window, "filmstrip"), SIGNAL(itemActivated(QString)));
        QVERIFY2(click(2), qPrintable(now(h))); QCOMPARE(clicked.size(), 1);
        place.mode({}); VERIFY_SHOWS(h, place.path(2));
        QCOMPARE(place.fetches(), QStringList{"p2.png"}); // it didn't begin anew
        h.viewer.next();
        const auto failed = [&] { return h.viewer.isOpenPhoto(place.path(3)) && !h.viewer.loading() && !h.viewer.imageReady() && settled(h); };
        QTRY_VERIFY2_WITH_TIMEOUT(failed(), qPrintable(now(h)), kWait);
        const auto reads = place.of("decode").count("p3.png");
        QVERIFY2(click(3), qPrintable(now(h))); QCOMPARE(clicked.size(), 2);
        QTRY_VERIFY2_WITH_TIMEOUT(place.of("decode").count("p3.png") > reads && failed(), qPrintable(now(h)), kWait);
    }
    void escapeStopsTheDownloadFirst_data() { QTest::addColumn<QString>("where"); QTest::newRow("grid") << "grid"; QTest::newRow("preview") << "preview"; QTest::newRow("photo view") << "photo"; }
    void escapeStopsTheDownloadFirst() {
        QFETCH(QString, where);
        Place place(2); place.away(2); place.mode("hold");
        const cloud_test::HookScope hooks(place.hooks); Harness h;
        startBoth(h, place); if (QTest::currentTestFailed()) return;
        if (where == "photo") {
            h.viewer.trigger("view-preview"); QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "combinedMode") && !flag(h, "gridMode"), kWait);
            h.viewer.next();
        } else QTest::keyClick(h.window, Qt::Key_Right);
        QTRY_VERIFY2_WITH_TIMEOUT(flag(h, "fetching") && h.viewer.status().contains("Downloading"), qPrintable(now(h)), kWait);
        QQuickItem* cover = named(h.window, "previewLoading");
        QTRY_VERIFY_WITH_TIMEOUT(cover && cover->isVisible() && qFuzzyCompare(cover->property("color").value<QColor>().alphaF(), 1.0f), kWait); // the photo before it is gone
        if (where == "preview") { QVERIFY(QMetaObject::invokeMethod(h.window, "focusPane", Q_ARG(QVariant, QVariant("preview")))); QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "gridScope"), kWait); }
        const bool both = flag(h, "combinedMode"), grid = flag(h, "gridScope");
        QTest::keyClick(h.window, Qt::Key_Escape);
        QTRY_VERIFY2_WITH_TIMEOUT(!h.viewer.loading() && h.viewer.status().contains("stopped the download"), qPrintable(now(h)), kWait);
        QCOMPARE(flag(h, "combinedMode"), both); QCOMPARE(flag(h, "gridScope"), grid); // and that was all it did
        QVERIFY(!flag(h, "fetching")); QCOMPARE(h.window->property("fetchPath").toString(), QString()); QTRY_VERIFY_WITH_TIMEOUT(!place.fetching(), kWait);
        if (where == "grid") { QTest::keyClick(h.window, Qt::Key_Escape); QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "gridScope"), kWait); } // the next one is the usual one
        place.mode({}); h.viewer.trigger("refresh"); VERIFY_SHOWS(h, place.path(2));
    }
    // The same for a mouse or a finger.
    void aButtonStopsTheDownload_data() { QTest::addColumn<QString>("where"); QTest::newRow("both") << "both"; QTest::newRow("photo view") << "photo"; QTest::newRow("own window beside the grid") << "window"; QTest::newRow("own window, main window in the photo view") << "window photo"; }
    void aButtonStopsTheDownload() {
        QFETCH(QString, where); const bool both = where == "both", own = where.startsWith("window"), photoView = where.endsWith("photo");
        Place place(2); place.away(2); place.mode("hold");
        const cloud_test::HookScope hooks(place.hooks); Harness h;
        startBoth(h, place); if (QTest::currentTestFailed()) return;
        QQuickItem* button = named(h.window, "stopDownload"); QVERIFY(button && !button->isVisible());
        QQuickItem *box = named(h.window, "previewProgress"), *toast = named(h.window, "statusToast"); QVERIFY(box && toast);
        if (own) { // the photo is in a window of its own, and the main window has the grid alone or is in the photo view
            h.monitor.setControllerWindow(h.window);
            QVERIFY(h.monitor.detachPane("preview", h.viewer.displayManager()->displays().first().id));
            QTRY_VERIFY_WITH_TIMEOUT(button->window() && button->window() != h.window && button->window()->isExposed(), kWait);
            if (!photoView) { h.viewer.trigger("view-grid"); QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridMode") && gridSettled(h), kWait); }
        }
        if (photoView) {
            h.viewer.trigger("view-preview"); QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "combinedMode") && !flag(h, "gridMode"), kWait);
            QVERIFY(pointerOffBars(h)); // on the top bar it keeps the controls
            h.window->setProperty("hudVisible", false); // the controls have gone, and come with the download
        }
        if (both) QTest::keyClick(h.window, Qt::Key_Right); else h.viewer.next();
        QTRY_VERIFY2_WITH_TIMEOUT(flag(h, "fetching") && button->isVisible(), qPrintable(now(h)), kWait);
        auto* spoken = QAccessible::queryAccessibleInterface(button); QVERIFY(spoken); QCOMPARE(spoken->text(QAccessible::Name), QString("Stop the download"));
        QTRY_VERIFY_WITH_TIMEOUT(button->width() >= 44 && button->height() >= 44, kWait);
        QTRY_VERIFY2_WITH_TIMEOUT(coverOf(button).isEmpty(), qPrintable(coverOf(button)), kWait);
        // The box has the sentence, so no second message says it in that window. The main window in the photo view has no photo then,
        // and says by itself what it waits for.
        QCOMPARE(toast->isVisible(), own && photoView); QVERIFY(!toast->isVisible() || toast->window() != button->window());
        QTRY_VERIFY2_WITH_TIMEOUT(h.viewer.status().contains("3 of 8 MB"), qPrintable(now(h)), kWait);
        QVERIFY(atRest(button));
        QVERIFY(box->contains(box->mapFromItem(button, QPointF(1, 1))) && box->contains(box->mapFromItem(button, QPointF(button->width() - 1, button->height() - 1))));
        // The window's controls are there and don't go, and the pointer that comes brings nothing that takes the button's place.
        QVERIFY2(flag(h, "hudVisible"), "the download didn't bring the controls");
        const QRectF rest = sceneRect(button); QObject* hide = h.object("hideHud"); QVERIFY(hide);
        if (photoView) QVERIFY2(pointerOffBars(h), "the pointer is over a bar and keeps the controls by itself");
        QVERIFY(QMetaObject::invokeMethod(hide, "triggered")); QVERIFY2(flag(h, "hudVisible"), "the controls went during the download");
        QQuickItem* pane = named(button->window(), "previewLoading"); QVERIFY(pane);
        const QPoint middle = sceneCenter(pane); QVERIFY(!sceneRect(box).contains(middle));
        QTest::mouseMove(button->window(), middle);
        if (both) QTRY_VERIFY_WITH_TIMEOUT(named(h.window, "cullingBar")->isVisible(), kWait);
        for (const char* to : {"the photo", "the button"}) {
            QVERIFY(atRest(button));
            QVERIFY2(sceneRect(button) == rest, qPrintable(QString("with the pointer on %1 it left %2,%3").arg(to).arg(rest.x()).arg(rest.y()) + whereIs(button)));
            QTest::mouseMove(button->window(), sceneCenter(button));
        }
        QTest::mouseMove(button->window(), QPoint(2, 2)); QVERIFY(atRest(button));
        const bool grid = flag(h, "gridScope");
        const QPoint center = sceneCenter(button); const QString clicked = QString("%1,%2").arg(center.x()).arg(center.y());
        QSignalSpy clicks(button, SIGNAL(clicked()));
        QTest::mouseClick(button->window(), Qt::LeftButton, Qt::NoModifier, center);
        QTRY_VERIFY2_WITH_TIMEOUT(!h.viewer.loading() && h.viewer.status().contains("stopped the download"), qPrintable(now(h) + whereIs(button) + QString(", clicked at %1, %2 clicks arrived, downloads: %3").arg(clicked).arg(clicks.size()).arg(place.fetches().join(", "))), kWait);
        QVERIFY(!button->isVisible()); QCOMPARE(flag(h, "combinedMode"), both); QCOMPARE(flag(h, "gridScope"), grid);
        QTRY_VERIFY_WITH_TIMEOUT(!place.fetching(), kWait);
        if (photoView) { // and then they go again
            QTest::mouseMove(button->window(), middle);
            QTRY_VERIFY_WITH_TIMEOUT((pointerOffBars(h), QMetaObject::invokeMethod(hide, "triggered"), !flag(h, "hudVisible")), kWait);
        }
    }
    // The numbers grow while somebody reaches for the button. The box and the button stay, whether the sentence has one line, or gets one
    // more. Where that happens depends on the font, so this looks at many widths of the window.
    void growingNumbersLeaveTheButton_data() { QTest::addColumn<bool>("own"); QTest::newRow("both") << false; QTest::newRow("own window") << true; }
    void growingNumbersLeaveTheButton() {
        QFETCH(bool, own);
        Place place(2); place.away(2); place.mode("hold");
        const cloud_test::HookScope hooks(place.hooks); Harness h;
        startBoth(h, place); if (QTest::currentTestFailed()) return;
        QQuickItem *button = named(h.window, "stopDownload"), *box = named(h.window, "previewProgress"), *text = named(h.window, "previewProgressText"); QVERIFY(button && box && text);
        if (own) {
            h.monitor.setControllerWindow(h.window);
            QVERIFY(h.monitor.detachPane("preview", h.viewer.displayManager()->displays().first().id));
            QTRY_VERIFY_WITH_TIMEOUT(button->window() && button->window() != h.window && button->window()->isExposed() && !h.monitor.saving(), kWait);
        }
        h.viewer.next();
        QTRY_VERIFY2_WITH_TIMEOUT(button->isVisible() && text->property("text").toString().contains("3 of 8 MB"), qPrintable(now(h)), kWait);
        auto* window = button->window();
        int oneLine = 0, oneMore = 0;
        for (const double scale : {1.0, 1.5, 2.0}) {
            h.viewer.setTextScale(scale);
            for (int wide = own ? 900 : 1180; wide >= (own ? 420 : 760); wide -= 20) {
                window->resize(wide, 780); QTRY_COMPARE_WITH_TIMEOUT(window->contentItem()->width(), qreal(wide), kWait);
                QRectF boxThen, buttonThen; int linesThen = 0;
                for (const char* numbers : {"3 of 8", "888 of 888"}) {
                    text->setProperty("text", QString("Downloading this photo: %1 MB. Press Esc to stop.").arg(numbers)); // from here on not the app's
                    QVERIFY(atRest(button));
                    const int lines = text->property("lineCount").toInt(); const QString at = QString("text %1, window %2, %3 MB, %4 lines").arg(scale).arg(wide).arg(numbers).arg(lines);
                    QVERIFY2(!text->property("truncated").toBool() && text->property("contentHeight").toReal() <= text->height() + 1, qPrintable(at + ": the sentence is cut off"));
                    if (!linesThen) { boxThen = sceneRect(box); buttonThen = sceneRect(button); linesThen = lines; continue; }
                    QVERIFY2(sceneRect(button) == buttonThen && sceneRect(box) == boxThen, qPrintable(at + QString(": the button was at %1,%2").arg(buttonThen.x()).arg(buttonThen.y()) + whereIs(button)));
                    oneLine += lines == 1; oneMore += lines > linesThen;
                }
            }
        }
        QVERIFY2(oneLine > 0 && oneMore > 0, qPrintable(QString("%1 times one line, %2 times one more").arg(oneLine).arg(oneMore))); // it has seen both
        h.viewer.trigger("stop-download"); QTRY_VERIFY_WITH_TIMEOUT(!place.fetching(), kWait);
    }
    // The sentence is whole, with its numbers, and no other message lies over it or the button. One window for all of it.
    void nothingLiesOverTheDownload() {
        Place place(2); place.away(2); place.mode("hold");
        const cloud_test::HookScope hooks(place.hooks); Harness h;
        startBoth(h, place); if (QTest::currentTestFailed()) return;
        QQuickItem *box = named(h.window, "previewProgress"), *text = named(h.window, "previewProgressText"), *button = named(h.window, "stopDownload");
        QQuickItem *copying = named(h.window, "transferHud"), *notice = named(h.window, "deleteNotice"); QObject* flow = h.object("deleteFlow");
        QQuickItem* marks = named(h.window, "cullingBar"); // in the photo view it shows, and the box is above it
        QVERIFY(box && text && button && copying && notice && flow && marks);
        const auto restore = qScopeGuard([] { QGuiApplication::setLayoutDirection(Qt::LeftToRight); });
        struct Look { const char* name; QSize size; double scale; bool copying, notice, rightToLeft; };
        const Look looks[] = {{"alone", {1180, 780}, 1, false, false, false}, {"with a copy", {1180, 780}, 1, true, false, false},
            {"with a notice", {1180, 780}, 1, false, true, false}, {"with both", {1180, 780}, 1, true, true, false},
            {"right to left", {1180, 780}, 1, true, true, true}, {"narrow", {760, 620}, 1, false, false, false},
            {"narrow, large text", {760, 620}, 2, false, false, false}, {"large text with both", {1180, 780}, 2, true, true, false}};
        for (const bool both : {true, false}) {
            h.window->resize(1180, 780); h.viewer.setTextScale(1); QGuiApplication::setLayoutDirection(Qt::LeftToRight);
            if (!both) {
                h.viewer.trigger("stop-download"); h.viewer.open(place.path(1)); VERIFY_SHOWS(h, place.path(1));
                h.viewer.trigger("view-preview"); QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "combinedMode") && !flag(h, "gridMode"), kWait);
            }
            if (both) QTest::keyClick(h.window, Qt::Key_Right); else h.viewer.next();
            QTRY_VERIFY2_WITH_TIMEOUT(button->isVisible() && text->property("text").toString().contains("3 of 8 MB"), qPrintable(now(h)), kWait);
            for (const Look& look : looks) {
                h.window->resize(look.size); h.viewer.setTextScale(look.scale); QGuiApplication::setLayoutDirection(look.rightToLeft ? Qt::RightToLeft : Qt::LeftToRight);
                copying->setProperty("visible", look.copying);
                QVERIFY(QMetaObject::invokeMethod(h.window, "wakeHud"));
                if (look.notice) QVERIFY(QMetaObject::invokeMethod(flow, "keepNotice", Q_ARG(QVariant, QString("Something that stays until it is closed.")), Q_ARG(QVariant, QString("alert"))));
                else if (!notice->property("text").toString().isEmpty()) QVERIFY(QMetaObject::invokeMethod(flow, "closeNotice"));
                const auto problem = [&]() -> QString {
                    if (h.window->size() != look.size || copying->isVisible() != look.copying || notice->property("text").toString().isEmpty() == look.notice) return "not there yet";
                    if (look.notice && look.scale == 1 && !notice->isVisible()) return "the notice waits, although there is room";
                    if (!both && look.scale == 1 && look.size.width() > 1000 && !marks->isVisible()) return "there are no marks";
                    if (!button->isVisible()) return "there is no button";
                    if (text->property("effectiveHorizontalAlignment").toInt() != (look.rightToLeft ? Qt::AlignRight : Qt::AlignLeft)) return "the sentence stands away from its icon";
                    if (text->property("truncated").toBool() || text->property("contentWidth").toReal() > text->width() + 1 || text->property("contentHeight").toReal() > text->height() + 1) return "the sentence is cut off";
                    const QRectF place = sceneRect(box), words = sceneRect(text), stop = sceneRect(button);
                    if (!QRectF(QPointF(), QSizeF(look.size)).contains(place)) return "the box leaves the window";
                    if (!place.contains(words) || !place.contains(stop) || words.intersects(stop)) return "its parts don't fit";
                    if (stop.height() < 44) return "the button is too low";
                    for (auto* other : {copying, notice, marks}) if (other->isVisible() && sceneRect(other).intersects(place)) return other->objectName() + " lies over it";
                    if (const auto cover = coverOf(button); !cover.isEmpty()) return "over the button: " + cover;
                    if (const auto cover = coverOf(text); !cover.isEmpty()) return "over the sentence: " + cover;
                    if (stop.top() < words.bottom() && look.rightToLeft != (stop.left() < words.left())) return "the button is on the wrong side";
                    if (stop.top() < words.bottom() && qAbs((look.rightToLeft ? stop.left() - place.left() : place.right() - stop.right()) - 4) > 1) return "the wide margin is at the button";
                    return {};
                };
                QTRY_VERIFY2_WITH_TIMEOUT(problem().isEmpty(), qPrintable(QString("%1, %2: %3").arg(both ? "both" : "photo view", look.name, problem())), kWait);
            }
        }
    }
    // A person who starts a slideshow wants its photos, so it downloads them, one at a time. It doesn't stand still for one.
    void theSlideshowGoesOnWithoutAPhotoThatDoesNotCome_data() {
        QTest::addColumn<QByteArray>("mode");
        QTest::newRow("it takes too long") << QByteArray("hold"); QTest::newRow("it fails") << QByteArray("connection");
    }
    void theSlideshowGoesOnWithoutAPhotoThatDoesNotCome() {
        QFETCH(QByteArray, mode);
        Place place(3); place.away(2); place.mode(mode);
        const cloud_test::HookScope hooks(place.hooks); Harness h; QVERIFY(h.window);
        h.window->resize(1180, 780); h.viewer.setFilmstripVisible(false); h.viewer.setBoundaryMode("stop");
        h.viewer.open(place.path(1)); VERIFY_SHOWS(h, place.path(1));
        QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait);
        QVERIFY(activate(h)); focusCanvas(h);
        QVERIFY(QMetaObject::invokeMethod(h.window, "setSlideshowSeconds", Q_ARG(QVariant, 1)));
        h.viewer.trigger("slideshow"); QTRY_VERIFY_WITH_TIMEOUT(flag(h, "slideshowOn"), kWait);
        QTRY_VERIFY2_WITH_TIMEOUT(h.viewer.isOpenPhoto(place.path(2)) && !place.fetches().isEmpty(), qPrintable(now(h)), kWait);
        QTRY_VERIFY2_WITH_TIMEOUT(h.viewer.isCurrentImage(place.path(3)) && h.viewer.imageReady(), qPrintable(now(h)), kWait);
        QCOMPARE(place.fetches(), QStringList{"p2.png"}); QTRY_VERIFY_WITH_TIMEOUT(!place.fetching(), kWait);
    }
#ifdef Q_OS_WIN
    void aFolderIsCheckedInSightOfThePerson() {
        const Place place(1); const QDir album(place.media.filePath("album"));
        QVERIFY(QDir().mkpath(album.filePath("deep")) && cloud_test::put(album.filePath("deep/a.png"), "1"));
        struct Bin final : glancelot::TrashBackend { // takes nothing away
            glancelot::DeleteResult moveToTrash(const glancelot::MutationTarget& target) override { return {target.path, glancelot::DeleteOutcome::Trashed, {}}; }
        };
        Harness h(std::make_unique<Bin>()); QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        QObject* flow = h.object("deleteFlow"); QVERIFY(flow);
        QVERIFY(QMetaObject::invokeMethod(flow, "request", Q_ARG(QVariant, QStringList{album.path()}), Q_ARG(QVariant, QString("command")), Q_ARG(QVariant, QString())));
        QTRY_COMPARE_WITH_TIMEOUT(flow->property("phase").toString(), QString("confirm"), kWait);
        static QSemaphore came, go;
        const auto restore = qScopeGuard([] { go.release(); glancelot::detail::folderHookForTesting = nullptr; });
        glancelot::detail::folderHookForTesting = [](const std::filesystem::path& folder) { if (folder.filename() == L"deep") { came.release(); (void)go.tryAcquire(1, kWait); } return false; };
        QVERIFY(QMetaObject::invokeMethod(flow, "confirmPlan"));
        QTRY_VERIFY_WITH_TIMEOUT(came.available() > 0, kWait); came.acquire(); // the look goes on, and the window still answers
        QQuickItem *words = nullptr, *stop = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((words = named(h.window, "deleteChecking")) && words->isVisible() && words->property("text").toString().contains("first checks"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT((stop = named(h.window, "deleteCancel")) && stop->hasActiveFocus() && stop->property("text").toString() == "Stop", kWait);
        QTest::keyClick(h.window, Qt::Key_Space);
        QTRY_VERIFY_WITH_TIMEOUT(flow->property("stopping").toBool(), kWait);
        go.release();
        QTRY_COMPARE_WITH_TIMEOUT(flow->property("phase").toString(), QString(), kWait);
        const auto failures = flow->property("failures").toList(); QCOMPARE(failures.size(), 1);
        QCOMPARE(failures[0].toMap()["outcome"].toString(), QString("cancelled")); QCOMPARE(flow->property("movedCount").toInt(), 0);
    }
    void aTileSaysThatItsPhotoIsOnline() {
        Place place(2);
        const auto mark = [&](bool on) { return SetFileAttributesW(QDir::toNativeSeparators(place.path(2)).toStdWString().c_str(), on ? FILE_ATTRIBUTE_OFFLINE : FILE_ATTRIBUTE_NORMAL) != 0; };
        QVERIFY(mark(true)); NoPreviews::none = true;
        const cloud_test::HookScope hooks(place.hooks); Harness h;
        h.engine.addImageProvider("thumb", new NoPreviews);
        startBoth(h, place); if (QTest::currentTestFailed()) return;
        QQuickItem *tile = nullptr, *words = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((tile = tileOf(h, h.fileGrid.pathAt(1))) && (words = partOf(tile, "gridOnlineOnly")) && words->isVisible(), kWait);
        QCOMPARE(words->property("text").toString(), QString("Online only")); QVERIFY(words->width() > 0 && !words->property("truncated").toBool());
        QQuickItem* picture = pictureOf(tile); QVERIFY(picture);
        QTRY_COMPARE_WITH_TIMEOUT(picture->property("status").toInt(), kImageError, kWait); // it was asked for, and refused
        QVERIFY(!tile->property("previewFailed").toBool()); // which is no failure
        auto* spoken = QAccessible::queryAccessibleInterface(tile); QVERIFY(spoken);
        QCOMPARE(spoken->text(QAccessible::Name), QString("p2.png, online only")); QVERIFY(spoken->text(QAccessible::Description).contains("download"));
        QQuickItem* other = tileOf(h, h.fileGrid.pathAt(0)); QVERIFY(other && !partOf(other, "gridOnlineOnly")->isVisible());
        // Its content comes, and its preview with it.
        NoPreviews::none = false; QVERIFY(mark(false)); h.fileGrid.refresh();
        QTRY_VERIFY_WITH_TIMEOUT((tile = tileOf(h, h.fileGrid.pathAt(1))) && !partOf(tile, "gridOnlineOnly")->isVisible() && !partOf(tile, "gridGlyph")->isVisible(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT((tile = tileOf(h, h.fileGrid.pathAt(1))) && (picture = pictureOf(tile)) && picture->property("status").toInt() == kImageReady, kWait);
        QVERIFY(!tile->property("previewFailed").toBool());
    }
#endif
};
int main(int argc, char** argv) {
    CLOUD_WORKER(argc, argv);
    glancelot::detail::showOnlineOnlyFiles(); // as both programs do
    QGuiApplication app(argc, argv);
    CloudFilesUiTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "cloud_files_ui_tests.moc"
