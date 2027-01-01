// CLOUD-FILES through the shipped Main.qml: what a person does in the grid, in the Both view and with Escape when the content of a
// photo is only online. The worker that plays the sync program's part is in cloud_files_test_support.hpp. One window for each case.
#include "ui_test_support.hpp"
#include "cloud_files_test_support.hpp"
#include "online_fetch.hpp"
#include "../src/core/link_policy.hpp"
#include "../src/core/read_target.hpp"
#include <QAccessible>
#include <atomic>

using cloud_test::Place;
using glancelot::detail::OnlineFetch;
namespace {
constexpr int kWait = 30000;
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
    static bool settled(Harness& h) { return !h.viewer.navigating() && !h.fileGrid.loading() && !named(h.window, "photoGrid")->property("placeCursor").toBool(); }
    static bool shows(Harness& h, const QString& path) {
        return QTest::qWaitFor([&] { return h.viewer.isCurrentImage(path) && h.viewer.imageReady() && !h.viewer.loading() && settled(h); }, kWait);
    }
    static bool offers(Harness& h, const QString& path) {
        return QTest::qWaitFor([&] { return h.viewer.isCurrentImage(path) && !h.viewer.imageReady() && !h.viewer.loading() && h.viewer.status().contains("only online") && settled(h); }, kWait);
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
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "combinedMode") && settled(h) && cursor(h) == "p1.png", kWait);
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
    static constexpr int kImageReady = 1, kImageError = 3; // Image.status in QML
    static QQuickItem* pictureOf(QQuickItem* tile) { // the tile's own preview
        QList<QQuickItem*> pending{tile};
        while (!pending.isEmpty()) { QQuickItem* item = pending.takeFirst(); if (item->property("askAgain").isValid()) return item; pending << item->childItems(); }
        return nullptr;
    }
private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Basic");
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
        QTest::keyClick(h.window, Qt::Key_Right); QTRY_VERIFY_WITH_TIMEOUT(h.viewer.isCurrentImage(place.path(3)) && place.refused(3), kWait);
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
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "combinedMode") && settled(h), kWait);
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
        QTest::mouseClick(h.window, Qt::LeftButton, Qt::NoModifier, sceneCenter(tile));
        VERIFY_SHOWS(h, place.path(2)); QCOMPARE(place.fetches(), QStringList{"p2.png"});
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
    void aButtonStopsTheDownload_data() { QTest::addColumn<bool>("both"); QTest::newRow("both") << true; QTest::newRow("photo view") << false; }
    void aButtonStopsTheDownload() {
        QFETCH(bool, both);
        Place place(2); place.away(2); place.mode("hold");
        const cloud_test::HookScope hooks(place.hooks); Harness h;
        startBoth(h, place); if (QTest::currentTestFailed()) return;
        if (!both) { h.viewer.trigger("view-preview"); QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "combinedMode") && !flag(h, "gridMode"), kWait); }
        QQuickItem* button = named(h.window, "stopDownload"); QVERIFY(button && !button->isVisible());
        if (both) QTest::keyClick(h.window, Qt::Key_Right); else h.viewer.next();
        QTRY_VERIFY2_WITH_TIMEOUT(flag(h, "fetching") && button->isVisible(), qPrintable(now(h)), kWait);
        auto* spoken = QAccessible::queryAccessibleInterface(button); QVERIFY(spoken); QCOMPARE(spoken->text(QAccessible::Name), QString("Stop the download"));
        QTRY_VERIFY_WITH_TIMEOUT(button->width() >= 44 && button->height() >= 44, kWait);
        QQuickItem* box = named(h.window, "previewProgress"); QVERIFY(box && box->contains(box->mapFromItem(button, QPointF(1, 1))) && box->contains(box->mapFromItem(button, QPointF(button->width() - 1, button->height() - 1))));
        const bool grid = flag(h, "gridScope");
        QTest::mouseClick(h.window, Qt::LeftButton, Qt::NoModifier, sceneCenter(button));
        QTRY_VERIFY2_WITH_TIMEOUT(!h.viewer.loading() && h.viewer.status().contains("stopped the download"), qPrintable(now(h)), kWait);
        QVERIFY(!button->isVisible()); QCOMPARE(flag(h, "combinedMode"), both); QCOMPARE(flag(h, "gridScope"), grid);
        QTRY_VERIFY_WITH_TIMEOUT(!place.fetching(), kWait);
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
        QTRY_VERIFY2_WITH_TIMEOUT(h.viewer.isCurrentImage(place.path(2)) && !place.fetches().isEmpty(), qPrintable(now(h)), kWait);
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
