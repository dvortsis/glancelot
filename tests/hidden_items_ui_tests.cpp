#include "ui_test_support.hpp"
#include "copy_safety.hpp"
#include "directory_scan.hpp"
#include "hidden_items.hpp"
#include "settings_policy.hpp"
#include "glancelot/navigation.hpp"
#include "glancelot/settings_file.hpp"
#include <QJsonObject>
#include <algorithm>

// A7A (UX-17): the switch for hidden items, in Settings, the grid, the folder tree, the filmstrip and Next/Previous.
namespace {
constexpr int kWait = 15000;
namespace fs = std::filesystem;
using directory_scan::nativePath;

// A small photo that is `size` bytes long: what follows the image is ignored.
bool photo(const QString& path, int size = 600) {
    QImage image(24, 16, QImage::Format_RGB32);
    image.fill(QColor::fromHsv(size / 10 % 360, 110, 180));
    if (!image.save(path, "PNG")) return false;
    QFile file(path);
    return file.open(QIODevice::Append) && file.size() < size && file.write(QByteArray(size - int(file.size()), '\0')) > 0;
}
bool bytes(const QString& path, int count) { QFile file(path); return file.open(QIODevice::WriteOnly) && file.write(QByteArray(count, 'x')) == count; }
// The names that only Glancelot gives a file, and names of a user's that come close.
const QStringList kOwn{".~gb0123abcd.tmp", ".~gl89abcdef.tmp", ".tmp_rename_0123456789abcdef0123456789abcdef"};
const QStringList kAlike{".~gb0123abcz.tmp", ".~gl0123abcd.tmp.txt", ".tmp_rename_mine"};
bool mark(const QString& path) { // as Windows marks Thumbs.db and desktop.ini
#ifdef Q_OS_WIN
    return SetFileAttributesW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(path).utf16()), FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM);
#else
    Q_UNUSED(path) return true;
#endif
}
// A folder inside a temporary one: three photos, hidden ones between and after them by size, and everything else that counts.
struct Album {
    QTemporaryDir dir;
    QString root = dir.filePath("album");
    QStringList always{"a.png", "b.png", "c.png", "notes.txt", "trip"}, hidden{".between.png", ".last.png", ".private"};
    QStringList photos{"a.png", "b.png", "c.png"}, hiddenPhotos{".between.png", ".last.png"};
    bool good = false;
    Album() {
        good = QDir().mkpath(root + "/trip/day") && QDir().mkpath(root + "/trip/.raw") && QDir().mkpath(root + "/.private/inner")
            && photo(path("a.png"), 1000) && photo(path(".between.png"), 2000) && photo(path("b.png"), 3000) && photo(path("c.png"), 4000) && photo(path(".last.png"), 5000)
            && bytes(path("notes.txt"), 5) && photo(path("trip/day/t.png")) && photo(path(".private/s.png"));
        for (const auto& name : kOwn + kAlike) good = good && bytes(path(name), 3);
        hidden += kAlike;
#ifdef Q_OS_WIN
        good = good && photo(path("marked.png")) && mark(path("marked.png")) && bytes(path("Thumbs.db"), 3) && mark(path("Thumbs.db"))
            && bytes(path("desktop.ini"), 3) && mark(path("desktop.ini")) && QDir(root).mkdir("marked") && mark(path("marked"));
        hidden += {"marked.png", "Thumbs.db", "desktop.ini", "marked"}; hiddenPhotos += "marked.png";
#endif
    }
    QString path(const QString& name) const { return root + '/' + name; }
    QStringList listed(bool all) const { auto names = all ? always + hidden : always; names.sort(); return names; }
    int photoCount(bool all) const { return int(all ? photos.size() + hiddenPhotos.size() : photos.size()); }
};
QStringList namesIn(const DirectoryEntryModel& grid) { QStringList names; for (int i = 0; i < grid.count(); ++i) names << QFileInfo(grid.pathAt(i)).fileName(); names.sort(); return names; }
int rowOf(const FolderTreeModel& tree, const QString& path) { for (int i = 0; i < tree.count(); ++i) if (QDir::fromNativeSeparators(tree.pathAt(i)) == path) return i; return -1; }
bool isOpen(const FolderTreeModel& tree, const QString& path) { return tree.rowInfo(rowOf(tree, path)).value("expanded").toBool(); }
QString shown(const ViewerController& viewer) { return QFileInfo(viewer.filePath()).fileName(); }
QString where(const ViewerController& viewer) { return QString("%1 %2/%3").arg(shown(viewer)).arg(viewer.currentIndex()).arg(viewer.fileCount()); }
bool quiet(const ViewerController& viewer, const DirectoryEntryModel& grid) { return !viewer.navigating() && !grid.loading(); }

// The shipped wiring without a window.
struct App {
    ViewerController viewer;
    DirectoryEntryModel grid;
    FolderTreeModel tree;
    FilmstripModel strip;
    FileOperationService operations{std::unique_ptr<glancelot::TrashBackend>{}};
    App() {
        file_operation_wiring::follow(operations, viewer, tree);
        QObject::connect(&viewer, &ViewerController::stateChanged, &tree, [this] { tree.sync(viewer.snapshot()); });
        QObject::connect(&viewer, &ViewerController::stateChanged, &strip, [this] { strip.sync(viewer.snapshot()); });
        file_grid_wiring::followViewer(viewer, grid);
        viewer.setBoundaryMode("stop"); viewer.setTreeVisible(true); grid.setActive(true);
    }
};
bool savedAs(bool on) { QJsonObject settings; return glancelot::readSettings(settings).ok() && settings.value("hiddenItems").toBool() == on; }
// A listing of made-up files. It says that there is more in the folder, and waits while it is held back.
struct Shelf {
    bool cut{};
    std::shared_ptr<QSemaphore> gate; // one for each listing
    std::shared_ptr<std::atomic_int> begun = std::make_shared<std::atomic_int>(0);
    void install() const {
        directory_scan::testSeam = {};
        directory_scan::testSeam.enumerator = [self = *this](const fs::path& folder, bool hidden, std::stop_token cancel, std::size_t, const directory_scan::Sink& sink) {
            ++*self.begun;
            directory_scan::Outcome outcome;
            while (self.gate && !self.gate->tryAcquire(1, 5)) if (cancel.stop_requested()) { outcome.cancelled = true; return outcome; }
            for (const char* name : {"a.png", ".h.png", "b.png", ".~gb0123abcd.tmp"}) {
                glancelot::DirectoryEntry entry;
                entry.path = folder / name; entry.hidden = name[0] == '.';
                entry.kind = glancelot::isSupportedImage(entry.path) ? glancelot::EntryKind::Image : glancelot::EntryKind::File;
                entry.meta = {1, 1, true};
                if ((hidden || !entry.hidden) && !sink(std::move(entry))) break;
            }
            outcome.truncated = self.cut;
            return outcome;
        };
    }
};
}

class HiddenItemsUiTests : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config;
private slots:
    void initTestCase() {
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    void init() { config = std::make_unique<QTemporaryDir>(); qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8()); glancelot::setHiddenItemsListed(false); }
    void cleanup() { directory_scan::testSeam = {}; glancelot::setHiddenItemsListed(false); qunsetenv("GLANCELOT_CONFIG_DIR"); config.reset(); }

    // The switch that the user has, in the shipped window.
    void theSwitchDecidesWhatIsListed() {
        Album album; QVERIFY(album.good);
        Harness h; QVERIFY(h.window); h.window->resize(1200, 900); h.window->show(); QVERIFY(activate(h));
        h.viewer.setTreeVisible(true); h.viewer.setSortKey("size"); h.viewer.open(album.path("a.png"));
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady(), kWait);
        h.viewer.trigger("grid");
        QTRY_VERIFY_WITH_TIMEOUT(h.fileGrid.count() > 0 && quiet(h.viewer, h.fileGrid) && h.fileGrid.cursorRow() >= 0, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(h.folders.pendingLoads() == 0 && h.folders.currentRow() >= 0, kWait);
        h.folders.expand(rowOf(h.folders, album.path("trip")));
        QTRY_VERIFY_WITH_TIMEOUT(rowOf(h.folders, album.path("trip/day")) > 0 && h.folders.pendingLoads() == 0, kWait);

        auto* dialog = h.object("settingsDialog"); QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog, "openSection", Q_ARG(QVariant, QString("browsing")), Q_ARG(QVariant, false)));
        QTRY_VERIFY_WITH_TIMEOUT(dialog->property("opened").toBool() && named(h.window, "hiddenItems") && named(h.window, "hiddenItems")->isVisible(), kWait);
        auto* control = named(h.window, "hiddenItems");
        for (const char* query : {"hidden", "dot"}) { // the search of Settings finds it
            auto* search = named(h.window, "settingsSearch"); QVERIFY(search); search->setProperty("text", QString(query));
            QVariant found; QVERIFY(QMetaObject::invokeMethod(dialog, "sectionMatches", Q_RETURN_ARG(QVariant, found), Q_ARG(QVariant, QString("browsing"))));
            QVERIFY2(found.toBool() && control->isVisible(), query); search->setProperty("text", QString());
        }
        QSignalSpy pictures(&h.viewer, &ViewerController::imageChanged);
        for (const bool on : {false, true, false}) {
            if (h.viewer.hiddenItemsShown() != on) { control->forceActiveFocus(Qt::TabFocusReason); QTRY_VERIFY_WITH_TIMEOUT(control->hasActiveFocus(), kWait); QTest::keyClick(h.window, Qt::Key_Space); }
            QTRY_COMPARE_WITH_TIMEOUT(h.viewer.hiddenItemsShown(), on, kWait); QCOMPARE(control->property("checked").toBool(), on);
            QTRY_COMPARE_WITH_TIMEOUT(namesIn(h.fileGrid), album.listed(on), kWait);
            QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), album.photoCount(on), kWait);
            QTRY_COMPARE_WITH_TIMEOUT(h.model.count(), album.photoCount(on), kWait);
            QTRY_COMPARE_WITH_TIMEOUT(rowOf(h.folders, album.path(".private")) >= 0, on, kWait);
            QTRY_COMPARE_WITH_TIMEOUT(rowOf(h.folders, album.path("trip/.raw")) >= 0, on, kWait);
            QVERIFY(rowOf(h.folders, album.path("trip/day")) > 0); QCOMPARE(shown(h.viewer), QString("a.png"));
            QTRY_VERIFY_WITH_TIMEOUT(savedAs(on), kWait);
        }
        QCOMPARE(pictures.count(), 0); // the photo on screen stays as it is, and isn't decoded again
    }
    void theChoiceSurvivesARestartAndAReset() {
        Album album; QVERIFY(album.good);
        { App app; QVERIFY(!app.viewer.hiddenItemsShown()); app.viewer.setHiddenItemsShown(true); QTRY_VERIFY_WITH_TIMEOUT(savedAs(true), kWait); }
        glancelot::setHiddenItemsListed(false); // a new process
        App app; QVERIFY(app.viewer.hiddenItemsShown());
        app.viewer.open(album.path("b.png"));
        QTRY_COMPARE_WITH_TIMEOUT(namesIn(app.grid), album.listed(true), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(app.viewer.fileCount(), album.photoCount(true), kWait);
        QVERIFY(app.viewer.resetSection("browsing"));
        QVERIFY(!app.viewer.hiddenItemsShown()); app.viewer.setTreeVisible(true); // that was reset too
        QTRY_COMPARE_WITH_TIMEOUT(namesIn(app.grid), album.listed(false), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(where(app.viewer), QString("b.png 2/3"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(rowOf(app.tree, album.path("trip")) > 0 && rowOf(app.tree, album.path(".private")) < 0, kWait);
    }
    void aRecoveryOfTheBrowsingSectionBringsItBack() {
        namespace recovery = glancelot::recovery;
        recovery::policy::Selection browsing; browsing.global = recovery::GlobalSection::Browsing;
        const auto merged = [&](const QJsonObject& now, const QJsonObject& kept) { return recovery::policy::merge(now, kept, browsing); };
        const auto back = merged({{"schema", 1}}, {{"schema", 1}, {"hiddenItems", true}});
        QVERIFY(back.replacement); QCOMPARE(back.replacement->value("hiddenItems"), QJsonValue(true));
        const auto gone = merged({{"schema", 1}, {"hiddenItems", true}}, {{"schema", 1}});
        QVERIFY(gone.replacement); QVERIFY(!gone.replacement->contains("hiddenItems"));
        QCOMPARE(merged({{"schema", 1}}, {{"schema", 1}, {"hiddenItems", "yes"}}).status.code, recovery::Code::Corrupt);
    }
    void nextAndPreviousStepThroughPhotosOnly() {
        Album album; QVERIFY(album.good);
        App app; app.viewer.setSortKey("size"); app.viewer.open(album.path("a.png"));
        QTRY_COMPARE_WITH_TIMEOUT(where(app.viewer), QString("a.png 1/3"), kWait);
        const auto walk = [&](bool on) {
            QStringList seen{shown(app.viewer)};
            for (int i = 1; i < album.photoCount(on); ++i) {
                const QString before = app.viewer.filePath(); app.viewer.next();
                if (!QTest::qWaitFor([&] { return app.viewer.filePath() != before && !app.viewer.navigating(); }, kWait)) break;
                seen << shown(app.viewer);
            }
            seen.sort(); return seen;
        };
        auto all = album.photos + album.hiddenPhotos; all.sort();
        QCOMPARE(walk(false), album.photos);
        QCOMPARE(where(app.viewer), QString("c.png 3/3"));
        app.viewer.setHiddenItemsShown(true);
        QTRY_COMPARE_WITH_TIMEOUT(app.viewer.fileCount(), album.photoCount(true), kWait);
        QCOMPARE(shown(app.viewer), QString("c.png"));
        app.viewer.open(album.path(album.hiddenPhotos.contains("marked.png") ? "marked.png" : "a.png")); // the smallest
        QTRY_COMPARE_WITH_TIMEOUT(app.viewer.currentIndex(), 1, kWait);
        QCOMPARE(walk(true), all);
    }
    // Hidden by its name, and by the attribute that Windows has: its place among the photos that aren't hidden, and what is next.
    static void hiddenPhotos() {
        QTest::addColumn<QString>("name"); QTest::addColumn<int>("place"); QTest::addColumn<QString>("after");
        QTest::newRow("a dot") << ".between.png" << 2 << "b.png 2/3";
#ifdef Q_OS_WIN
        QTest::newRow("the attribute") << "marked.png" << 1 << "a.png 1/3";
#endif
    }
    void aHiddenPhotoStaysUntilItIsLeft_data() { hiddenPhotos(); }
    void aHiddenPhotoStaysUntilItIsLeft() {
        QFETCH(QString, name); QFETCH(int, place); QFETCH(QString, after);
        Album album; QVERIFY(album.good);
        App app; app.viewer.setSortKey("size"); app.viewer.setHiddenItemsShown(true); app.viewer.open(album.path(name));
        QTRY_VERIFY_WITH_TIMEOUT(app.viewer.imageReady() && app.viewer.fileCount() == album.photoCount(true), kWait);
        QSignalSpy pictures(&app.viewer, &ViewerController::imageChanged);
        app.viewer.setHiddenItemsShown(false);
        QTRY_COMPARE_WITH_TIMEOUT(where(app.viewer), QString("%1 %2/4").arg(name).arg(place), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(quiet(app.viewer, app.grid), kWait);
        QCOMPARE(app.strip.count(), 4); QCOMPARE(app.strip.currentRow(), place - 1); QCOMPARE(pictures.count(), 0);
        QCOMPARE(namesIn(app.grid), album.listed(false));
        app.viewer.next();
        QTRY_COMPARE_WITH_TIMEOUT(where(app.viewer), after, kWait);
    }
    void aHiddenPhotoOpenedFromOutsideShows_data() { hiddenPhotos(); }
    void aHiddenPhotoOpenedFromOutsideShows() {
        QFETCH(QString, name); QFETCH(int, place); QFETCH(QString, after);
        Album album; QVERIFY(album.good);
        App app; app.viewer.setSortKey("size"); app.viewer.open(album.path(name));
        QTRY_COMPARE_WITH_TIMEOUT(where(app.viewer), QString("%1 %2/4").arg(name).arg(place), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(app.viewer.imageReady(), kWait);
        app.viewer.next();
        QTRY_COMPARE_WITH_TIMEOUT(where(app.viewer), after, kWait);
    }
    void aHiddenPhotoOfTheOpenFolderShows_data() { hiddenPhotos(); }
    void aHiddenPhotoOfTheOpenFolderShows() {
        QFETCH(QString, name); QFETCH(int, place); QFETCH(QString, after);
        Album album; QVERIFY(album.good);
        App app; app.viewer.setSortKey("size");
        app.viewer.open(album.path("c.png")); QTRY_COMPARE_WITH_TIMEOUT(where(app.viewer), QString("c.png 3/3"), kWait);
        app.viewer.open(album.path(name));
        QTRY_COMPARE_WITH_TIMEOUT(where(app.viewer), QString("%1 %2/4").arg(name).arg(place), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(app.viewer.imageReady(), kWait);
        app.viewer.next();
        QTRY_COMPARE_WITH_TIMEOUT(where(app.viewer), after, kWait);
    }
    // Switched on and off again before the listing with the hidden photos is there: they never show.
    void theLastWordCounts() {
        Album album; QVERIFY(album.good);
        // An order by date taken asks for the dates of every listing, so the test can hold the one with the hidden photos there.
        struct State { QSemaphore gate{0}; std::atomic_int held{0}, others{0}; };
        const auto state = std::make_shared<State>();
        glancelot::setDefaultSortKeyReader([state](const std::vector<fs::path>& files, std::vector<glancelot::FileMeta>& meta, std::stop_token cancel) {
            if (files.size() > 3) { ++state->held; while (!state->gate.tryAcquire(1, 5) && !cancel.stop_requested()) {} } else ++state->others;
            for (std::size_t i = 0; i < files.size(); ++i) { meta[i].capturedKnown = true; meta[i].captured = -std::int64_t(i); } // the reverse of the names
            return true;
        });
        App app; app.grid.setActive(false); // it has a listing of its own
        int most = 0; QObject receiver; // goes before `most` and the viewer
        const auto free = qScopeGuard([state] { glancelot::setDefaultSortKeyReader({}); state->gate.release(1000); });
        app.viewer.setSortKey("captured"); app.viewer.open(album.path("a.png"));
        QTRY_VERIFY_WITH_TIMEOUT(where(app.viewer) == "a.png 3/3" && !app.viewer.navigating(), kWait);
        QObject::connect(&app.viewer, &ViewerController::stateChanged, &receiver, [&] { most = std::max(most, app.viewer.fileCount()); });
        app.viewer.setHiddenItemsShown(true);
        QTRY_COMPARE_WITH_TIMEOUT(state->held.load(), 1, kWait);
        app.viewer.setHiddenItemsShown(false);
        const int before = state->others; state->gate.release(1);
        QTRY_VERIFY_WITH_TIMEOUT(state->others > before && !app.viewer.navigating(), kWait);
        QCOMPARE(where(app.viewer), QString("a.png 3/3")); QCOMPARE(most, 3);
        app.viewer.setHiddenItemsShown(true); state->gate.release(100);
        QTRY_COMPARE_WITH_TIMEOUT(app.viewer.fileCount(), album.photoCount(true), kWait);
    }
    // The hidden photo has a place in the order, and no listing that comes later takes it away or is asked for again and again.
    void theOrderKeepsAHiddenPhotoThatIsCurrent() {
        Album album; QVERIFY(album.good);
        glancelot::Navigator navigator; std::error_code error;
        const auto at = [&] { return QString("%1/%2").arg(navigator.snapshot().row).arg(navigator.snapshot().files.size()); };
        navigator.setSort({glancelot::SortKey::Size});
        const auto file = nativePath(album.path(".between.png"));
        QVERIFY2(navigator.open(file, error), error.message().c_str());
        QCOMPARE(at(), QString("1/4")); QVERIFY(navigator.snapshot().current == file); QVERIFY(!navigator.orderStale());
        const auto files = navigator.snapshot().files;
        QVERIFY(navigator.adopt(glancelot::listFolder(nativePath(album.root), navigator.sort())));
        QCOMPARE(at(), QString("1/4")); QVERIFY(navigator.snapshot().files.same(files)); QVERIFY(!navigator.orderStale());
        navigator.setSort({glancelot::SortKey::Name}); QCOMPARE(at(), QString("0/4"));
        navigator.setSort({glancelot::SortKey::Size, true}); QCOMPARE(at(), QString("2/4"));
        glancelot::setHiddenItemsListed(true); QVERIFY(navigator.orderStale());
        navigator.refresh(); QVERIFY(!navigator.orderStale()); QCOMPARE(int(navigator.snapshot().files.size()), album.photoCount(true));
        glancelot::setHiddenItemsListed(false); navigator.refresh(); QCOMPARE(at(), QString("2/4"));
        QVERIFY(navigator.stepKnown(1)); QVERIFY(navigator.snapshot().current == nativePath(album.path("a.png"))); QCOMPARE(at(), QString("2/3"));
        QVERIFY(navigator.openKnown(file)); QCOMPARE(at(), QString("2/4")); QVERIFY(!navigator.orderStale());
        QVERIFY(QFile::remove(album.path(".between.png"))); navigator.dropMissingCurrent(); QCOMPARE(at(), QString("-1/3"));
        QVERIFY(navigator.stepKnown(1)); QVERIFY(navigator.snapshot().current == nativePath(album.path("a.png")));
    }
    void aHiddenFolderThatIsOpenedListsItsContent() {
        Album album; QVERIFY(album.good);
        const QString secret = album.path(".private");
        App app; app.viewer.navigateDirectory(secret);
        QTRY_COMPARE_WITH_TIMEOUT(where(app.viewer), QString("s.png 1/1"), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(namesIn(app.grid), (QStringList{"inner", "s.png"}), kWait);
        for (const bool on : {true, false}) {
            app.viewer.setHiddenItemsShown(on);
            QTRY_VERIFY_WITH_TIMEOUT(quiet(app.viewer, app.grid), kWait);
            QCOMPARE(where(app.viewer), QString("s.png 1/1")); QCOMPARE(namesIn(app.grid), (QStringList{"inner", "s.png"}));
        }
    }
    void theTreeShowsTheWayToAHiddenFolder_data() {
        QTest::addColumn<QString>("current"); QTest::addColumn<QString>("hidden"); QTest::addColumn<bool>("alone");
        QTest::newRow("beside others") << ".private/inner" << ".private" << false;
        QTest::newRow("the only one in its folder") << "trip/day/.x" << "trip/day/.x" << true;
    }
    void theTreeShowsTheWayToAHiddenFolder() {
        QFETCH(QString, current); QFETCH(QString, hidden); QFETCH(bool, alone);
        Album album; QVERIFY(album.good); QVERIFY(QDir().mkpath(album.path(current)));
        FolderTreeModel tree; glancelot::NavigationSnapshot place; place.root = nativePath(album.root); place.directory = nativePath(album.path(current)); tree.sync(place);
        const auto marked = [&] { return tree.pendingLoads() ? QString() : QDir::fromNativeSeparators(tree.pathAt(tree.currentRow())); };
        QTRY_COMPARE_WITH_TIMEOUT(marked(), album.path(current), kWait);
        QCOMPARE(rowOf(tree, album.path("trip/.raw")), -1); QCOMPARE(rowOf(tree, album.path(".private")) > 0, !alone);
        for (const bool on : {true, false}) {
            glancelot::setHiddenItemsListed(on); tree.relist();
            QTRY_COMPARE_WITH_TIMEOUT(marked(), album.path(current), kWait);
            QCOMPARE(rowOf(tree, album.path(".private")) > 0, on || !alone); QCOMPARE(rowOf(tree, album.path("trip/.raw")) > 0, on && alone);
        }
        // Its parent is closed and opened by hand.
        const QString parent = QFileInfo(album.path(hidden)).path();
        tree.collapse(rowOf(tree, parent)); QCOMPARE(tree.currentRow(), -1);
        tree.expand(rowOf(tree, parent));
        QTRY_VERIFY_WITH_TIMEOUT(rowOf(tree, album.path(hidden)) > 0, kWait);
    }
    void theTreeKeepsWhatIsOpen() {
        Album album; QVERIFY(album.good);
        FolderTreeModel tree; glancelot::NavigationSnapshot place; place.root = place.directory = nativePath(album.root); tree.sync(place);
        QTRY_VERIFY_WITH_TIMEOUT(rowOf(tree, album.path("trip")) == 1 && tree.pendingLoads() == 0, kWait);
        tree.expand(1); QTRY_COMPARE_WITH_TIMEOUT(rowOf(tree, album.path("trip/day")), 2, kWait);
        tree.expand(2); QTRY_VERIFY_WITH_TIMEOUT(tree.pendingLoads() == 0 && !isOpen(tree, album.path("trip/day")), kWait); // it has no folders
        QVERIFY(QDir(album.path("trip/day")).mkdir(".x"));
        const QPersistentModelIndex day = tree.index(2);
        QSignalSpy resets(&tree, &QAbstractItemModel::modelReset);
        glancelot::setHiddenItemsListed(true); tree.relist();
        QTRY_VERIFY_WITH_TIMEOUT(tree.pendingLoads() == 0 && rowOf(tree, album.path("trip/day/.x")) > 0, kWait);
        for (const char* name : {".private", "trip/.raw", "trip/day"}) QVERIFY2(rowOf(tree, album.path(name)) > 0, name);
        QCOMPARE(day.row(), rowOf(tree, album.path("trip/day")));
        for (const auto& name : kOwn) QCOMPARE(rowOf(tree, album.path(name)), -1);
        glancelot::setHiddenItemsListed(false); tree.relist();
        QTRY_VERIFY_WITH_TIMEOUT(tree.pendingLoads() == 0 && tree.count() == 3, kWait);
        QCOMPARE(day.row(), 2); QVERIFY(isOpen(tree, album.path("trip"))); QVERIFY(!isOpen(tree, album.path("trip/day"))); QCOMPARE(resets.count(), 0);
    }
    void aTreeThatDoesNotShowListsNothing() {
        Album album; QVERIFY(album.good);
        App app; app.viewer.open(album.path("a.png"));
        QTRY_VERIFY_WITH_TIMEOUT(rowOf(app.tree, album.path("trip")) > 0 && app.tree.pendingLoads() == 0, kWait);
        QSignalSpy loads(&app.tree, &FolderTreeModel::loadFinished);
        app.viewer.setTreeVisible(false); app.viewer.setHiddenItemsShown(true);
        QTRY_COMPARE_WITH_TIMEOUT(app.viewer.fileCount(), album.photoCount(true), kWait);
        QCOMPARE(app.tree.pendingLoads(), 0); QCOMPARE(loads.count(), 0);
        app.viewer.setTreeVisible(true);
        QTRY_VERIFY_WITH_TIMEOUT(rowOf(app.tree, album.path(".private")) > 0, kWait);
    }
    void theSelectionLosesOnlyWhatIsHidden_data() {
        QTest::addColumn<bool>("cut");
        QTest::newRow("whole folder") << false; QTest::newRow("a folder that is too large to list") << true;
    }
    void theSelectionLosesOnlyWhatIsHidden() {
        QFETCH(bool, cut);
        Shelf shelf; shelf.cut = cut; shelf.install(); QTemporaryDir dir;
        DirectoryEntryModel grid; grid.setActive(true); grid.setDirectory(dir.path());
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading(), kWait); QCOMPARE(namesIn(grid), (QStringList{"a.png", "b.png"}));
        grid.setIncludeHidden(true);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading(), kWait); QCOMPARE(namesIn(grid), (QStringList{".h.png", "a.png", "b.png"}));
        grid.select(grid.rowOf(dir.filePath("b.png"))); grid.select(grid.rowOf(dir.filePath(".h.png")), DirectoryEntryModel::Toggle);
        QCOMPARE(grid.selectedCount(), 2);
        grid.setIncludeHidden(false);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading(), kWait); QCOMPARE(namesIn(grid), (QStringList{"a.png", "b.png"}));
        QCOMPARE(grid.selectedPaths(), QStringList{dir.filePath("b.png")}); QCOMPARE(grid.cursorRow(), -1);
        grid.setIncludeHidden(true); // and it doesn't come back selected
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading(), kWait); QCOMPARE(grid.selectedPaths(), QStringList{dir.filePath("b.png")});
    }
    void aSwitchDuringAListingCounts() {
        Shelf shelf; shelf.gate = std::make_shared<QSemaphore>(0); shelf.install(); QTemporaryDir dir;
        DirectoryEntryModel grid; grid.setActive(true); grid.setDirectory(dir.path());
        QTRY_COMPARE_WITH_TIMEOUT(shelf.begun->load(), 1, kWait);
        grid.setIncludeHidden(true); shelf.gate->release(8);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading(), kWait); QCOMPARE(namesIn(grid), (QStringList{".h.png", "a.png", "b.png"}));
    }
    // Only the journal acts on these files, so no view offers them. A folder that has nothing else is an empty one.
    void ownWorkingFilesAreNeverListed() {
        QTemporaryDir dir; const QString folder = dir.filePath("held"); QVERIFY(QDir().mkpath(folder + "/.tmp_rename_0a1b"));
        for (const auto& name : kOwn) QVERIFY(bytes(folder + '/' + name, 3));
        App app; app.viewer.setHiddenItemsShown(true); app.viewer.navigateDirectory(folder);
        QTRY_VERIFY_WITH_TIMEOUT(QDir(app.grid.directory()) == QDir(folder) && quiet(app.viewer, app.grid), kWait);
        QCOMPARE(namesIn(app.grid), QStringList()); QCOMPARE(app.viewer.fileCount(), 0); QVERIFY(app.grid.accessible());
        QVERIFY(glancelot::childFolders(nativePath(folder)).folders.empty());
        QVERIFY(bytes(folder + '/' + kAlike.first(), 3)); app.grid.refresh();
        QTRY_COMPARE_WITH_TIMEOUT(namesIn(app.grid), QStringList{kAlike.first()}, kWait);
    }
    // The journal's own test of a name isn't reachable from a listing, so the two are compared here.
    void theyAreTheNamesThatTheJournalKnows() {
        QFile source(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/src/app/operation_journal_reconcile.cpp")); QVERIFY(source.open(QIODevice::ReadOnly));
        const auto text = QRegularExpression("bool ownName\\(.*?QStringLiteral\\(\"(.*?)\"\\)", QRegularExpression::DotMatchesEverythingOption).match(QString::fromUtf8(source.readAll()));
        QVERIFY2(text.hasMatch(), "ownName() has changed: compare it with isOwnWorkingName()");
        const QRegularExpression journal(text.captured(1).replace("\\\\", "\\")); QVERIFY(journal.isValid());
        const auto own = [](const QString& name) { const auto path = nativePath(name); return glancelot::detail::isOwnWorkingName(glancelot::detail::nameOf(path)); };
        QStringList names = kOwn + kAlike + QStringList{"", ".", ".~", ".~gb", ".~gb0123abcd", ".~gb0123abc.tmp", ".~gb0123abcde.tmp", ".~gb0123ABCD.tmp", ".~gc0123abcd.tmp", "~gb0123abcd.tmp",
            ".~gb0123abcd.tmq", ".~gb0123abcd.TMP", "x.~gb0123abcd.tmp", ".tmp_rename_", ".tmp_rename_0", ".tmp_rename_0g", ".tmp_rename_0a.png", ".Tmp_rename_0a", "tmp_rename_0a", ".tmp", "photo.png"};
        for (int i = 0; i < 20; ++i) names << QFileInfo(glancelot::copy_safety::temporaryPathFor("/folder/photo.png")).fileName();
        int ours = 0;
        for (const auto& name : names) {
            QVERIFY2(own(name) == journal.match(name).hasMatch(), qPrintable(name));
            if (glancelot::copy_safety::isTemporaryName(name)) QVERIFY2(own(name), qPrintable(name));
            ours += own(name);
        }
        QCOMPARE(ours, int(kOwn.size()) + 1 + 20);
    }
};

QTEST_MAIN(HiddenItemsUiTests)
#include "hidden_items_ui_tests.moc"
