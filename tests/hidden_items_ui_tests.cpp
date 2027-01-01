#include "ui_test_support.hpp"
#include "copy_safety.hpp"
#include "directory_scan.hpp"
#include "hidden_items.hpp"
#include "settings_policy.hpp"
#include "glancelot/navigation.hpp"
#include "glancelot/selection_export.hpp"
#include "glancelot/settings_file.hpp"
#include <QJsonObject>
#include <algorithm>
#ifdef Q_OS_LINUX
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <dlfcn.h>
#include <sys/stat.h>
// Reading the folder with this number breaks off after a few entries and never comes to one of them, as in step_without_listing.
static std::atomic<unsigned long long> brokenFolder{0};
static std::atomic_int entriesLeft{0};
static std::atomic<const char*> missed{nullptr};
template <class Entry> static Entry* nextEntry(DIR* dir, Entry* (*next)(DIR*)) {
    const auto wanted = brokenFolder.load();
    struct stat info {};
    if (!wanted || ::fstat(::dirfd(dir), &info) != 0 || static_cast<unsigned long long>(info.st_ino) != wanted) return next(dir);
    const char* const name = missed;
    Entry* entry = nullptr;
    if (--entriesLeft >= 0) do entry = next(dir); while (entry && name && !std::strcmp(entry->d_name, name));
    if (!entry) { entriesLeft = -1; errno = EIO; }
    return entry;
}
extern "C" __attribute__((visibility("default"))) struct dirent* readdir(DIR* dir) {
    static const auto next = reinterpret_cast<struct dirent* (*)(DIR*)>(::dlsym(RTLD_NEXT, "readdir"));
    return nextEntry(dir, next);
}
extern "C" __attribute__((visibility("default"))) struct dirent64* readdir64(DIR* dir) {
    static const auto next = reinterpret_cast<struct dirent64* (*)(DIR*)>(::dlsym(RTLD_NEXT, "readdir64"));
    return nextEntry(dir, next);
}
#endif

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
// Files of Glancelot's own that can be the only copy of something, so they are hidden items like any other; the file of an export
// that runs, which never shows; and a name that comes close to that.
const QStringList kOwn{".~gb0123abcd.tmp", ".~gl89abcdef.tmp", ".tmp_rename_0123456789abcdef0123456789abcdef"};
const QString kExport = ".glancelot_export_123_456.tmp", kAlike = ".glancelot_export_mine.tmp";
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
        for (const auto& name : kOwn + QStringList{kAlike, kExport}) good = good && bytes(path(name), 3);
        hidden += kOwn + QStringList{kAlike};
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
    bool cut{}, cutWithHidden{};
    std::shared_ptr<QSemaphore> gate; // one for each listing
    std::shared_ptr<QStringList> names = std::make_shared<QStringList>(QStringList{"a.png", ".h.png", "b.png", kExport});
    std::shared_ptr<std::atomic_int> begun = std::make_shared<std::atomic_int>(0);
    void install() const {
        directory_scan::testSeam = {};
        directory_scan::testSeam.enumerator = [self = *this](const fs::path& folder, bool hidden, std::stop_token cancel, std::size_t, const directory_scan::Sink& sink) {
            ++*self.begun;
            directory_scan::Outcome outcome;
            while (self.gate && !self.gate->tryAcquire(1, 5)) if (cancel.stop_requested()) { outcome.cancelled = true; return outcome; }
            for (const auto& name : *self.names) {
                glancelot::DirectoryEntry entry;
                entry.path = folder / nativePath(name); entry.hidden = name.startsWith('.');
                entry.kind = glancelot::isSupportedImage(entry.path) ? glancelot::EntryKind::Image : glancelot::EntryKind::File;
                entry.meta = {1, 1, true};
                if ((hidden || !entry.hidden) && !sink(std::move(entry))) break;
            }
            outcome.truncated = self.cut || (self.cutWithHidden && hidden);
            return outcome;
        };
    }
};
}

class HiddenItemsUiTests : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config;
    // Hidden by its name, and by the attribute that Windows has: its place among the photos that aren't hidden, and what is next.
    static void hiddenPhotos() {
        QTest::addColumn<QString>("name"); QTest::addColumn<int>("place"); QTest::addColumn<QString>("after");
        QTest::newRow("a dot") << ".between.png" << 2 << "b.png 2/3";
#ifdef Q_OS_WIN
        QTest::newRow("the attribute") << "marked.png" << 1 << "a.png 1/3";
#endif
    }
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
        // Settings gives the focus to its list of sections a moment after it opens. Before that, the switch would lose it again.
        auto* sections = named(h.window, "settingsNav"); QVERIFY(sections);
        QTRY_VERIFY_WITH_TIMEOUT(sections->hasActiveFocus() || (h.window->activeFocusItem() && sections->isAncestorOf(h.window->activeFocusItem())), kWait);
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

        // What the grid says about a folder that shows nothing.
        QTemporaryDir dir; const QString veiled = dir.filePath("media/veiled"), bare = dir.filePath("media/bare");
        QVERIFY(QDir().mkpath(veiled + "/.x") && QDir().mkpath(bare));
        auto* state = named(h.window, "gridState"); QVERIFY(state);
        const auto says = [&] { QStringList texts; for (auto* item : state->childItems()) texts << item->property("text").toString(); return texts.join('|'); };
        const QString hint = "It has only hidden files and folders, which you can show in Settings, under Browsing.";
        h.viewer.navigateDirectory(bare);
        QTRY_VERIFY_WITH_TIMEOUT(QDir(h.fileGrid.directory()) == QDir(bare) && state->property("stateName").toString() == "empty", kWait);
        QVERIFY2(says().contains("This folder is empty") && !says().contains(hint), qPrintable(says()));
        h.viewer.navigateDirectory(veiled);
        QTRY_VERIFY_WITH_TIMEOUT(QDir(h.fileGrid.directory()) == QDir(veiled) && state->property("stateName").toString() == "empty", kWait);
        QVERIFY2(says().contains(hint) && !says().contains("This folder is empty"), qPrintable(says()));
        h.viewer.setHiddenItemsShown(true);
        QTRY_COMPARE_WITH_TIMEOUT(namesIn(h.fileGrid), QStringList{".x"}, kWait); QCOMPARE(state->property("stateName").toString(), QString());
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
    // Another program saves the hidden photo that is open, and its new size gives it another place. It still goes when it is left.
    void aHiddenPhotoThatWasSavedStillLeaves() {
        Album album; QVERIFY(album.good);
        glancelot::Navigator navigator; std::error_code error; navigator.setSort({glancelot::SortKey::Size});
        const auto at = [&] { return QString("%1/%2").arg(navigator.snapshot().row).arg(navigator.snapshot().files.size()); };
        const auto file = nativePath(album.path(".between.png"));
        QVERIFY2(navigator.open(file, error), error.message().c_str()); QCOMPARE(at(), QString("1/4"));
        QFile saved(album.path(".between.png")); QVERIFY(saved.open(QIODevice::Append) && saved.write(QByteArray(1500, '\0')) == 1500); saved.close();
        QVERIFY(navigator.openKnown(file)); QCOMPARE(at(), QString("2/4"));
        QVERIFY(navigator.stepKnown(1)); QVERIFY(navigator.snapshot().current == nativePath(album.path("c.png"))); QCOMPARE(at(), QString("2/3"));
    }
    // The listing breaks off before it reaches the hidden photo: when that is opened, and when another order is chosen.
    void aHiddenPhotoThatABrokenListingMissedStillLeaves_data() {
        QTest::addColumn<bool>("opened"); QTest::addColumn<QString>("shown"); QTest::addColumn<QString>("after"); QTest::addColumn<QString>("left");
        QTest::newRow("opened") << true << "1/3" << "b.png" << "1/2";
        QTest::newRow("another order") << false << "0/3" << "a.png" << "0/2";
    }
    void aHiddenPhotoThatABrokenListingMissedStillLeaves() {
#ifndef Q_OS_LINUX
        QSKIP("breaks the reading off on Linux only");
#else
        QFETCH(bool, opened); QFETCH(QString, shown); QFETCH(QString, after); QFETCH(QString, left);
        QTemporaryDir dir; const QString folder = dir.filePath("media"); QVERIFY(QDir().mkpath(folder));
        QVERIFY(photo(folder + "/a.png", 1000) && photo(folder + "/.h.png", 2000) && photo(folder + "/b.png", 3000));
        glancelot::Navigator navigator; std::error_code error; navigator.setSort({glancelot::SortKey::Size});
        const auto at = [&] { return QString("%1/%2").arg(navigator.snapshot().row).arg(navigator.snapshot().files.size()); };
        const auto file = nativePath(folder + "/.h.png");
        if (!opened) { QVERIFY2(navigator.open(file, error), error.message().c_str()); QCOMPARE(at(), QString("1/3")); QVERIFY(!navigator.order()->failed); }
        struct stat info {}; QCOMPARE(::stat(QFile::encodeName(folder).constData(), &info), 0);
        missed = ".h.png"; entriesLeft = 4; brokenFolder = static_cast<unsigned long long>(info.st_ino); // ".", ".." and the other two
        const auto whole = qScopeGuard([] { brokenFolder = 0; missed = nullptr; });
        if (opened) QVERIFY2(navigator.open(file, error), error.message().c_str()); else navigator.setSort({glancelot::SortKey::Name});
        QVERIFY(navigator.order()->failed); QVERIFY(navigator.snapshot().current == file); QCOMPARE(at(), shown);
        QVERIFY(navigator.stepKnown(1)); QVERIFY(navigator.snapshot().current == nativePath(folder + '/' + after)); QCOMPARE(at(), left);
#endif
    }
    // The folder was listed before the photo was hidden, or before the switch went off.
    void aPhotoThatIsHiddenByNowIsPassed() {
        Album album; QVERIFY(album.good);
        glancelot::setHiddenItemsListed(true);
        glancelot::Navigator navigator; std::error_code error; navigator.setSort({glancelot::SortKey::Size});
        QVERIFY2(navigator.open(nativePath(album.path("a.png")), error), error.message().c_str());
        glancelot::setHiddenItemsListed(false);
        QVERIFY(navigator.stepKnown(1)); QVERIFY(navigator.snapshot().current == nativePath(album.path("b.png")));
#ifdef Q_OS_WIN
        glancelot::Navigator other; other.setSort({glancelot::SortKey::Size});
        QVERIFY2(other.open(nativePath(album.path("a.png")), error), error.message().c_str()); QCOMPARE(int(other.snapshot().files.size()), 3);
        QVERIFY(mark(album.path("b.png")));
        QVERIFY(other.stepKnown(1)); QVERIFY(other.snapshot().current == nativePath(album.path("c.png"))); QCOMPARE(int(other.snapshot().files.size()), 2);
#endif
    }
    void aFolderWithoutPhotosSaysWhatItLeftOut() {
        QTemporaryDir dir; const QString veiled = dir.filePath("media/veiled"), bare = dir.filePath("media/bare"), hint = "Hidden files and folders were left out";
        QVERIFY(QDir().mkpath(veiled) && QDir().mkpath(bare) && photo(veiled + "/.h.png") && bytes(bare + "/.notes", 3));
        App app; app.viewer.openFolder(bare);
        QTRY_VERIFY_WITH_TIMEOUT(app.viewer.status().startsWith("No supported images"), kWait); QVERIFY2(!app.viewer.status().contains(hint), qPrintable(app.viewer.status()));
        app.viewer.openFolder(veiled);
        QTRY_VERIFY_WITH_TIMEOUT(app.viewer.status().contains(hint), kWait);
        const QString here = "No supported images in this folder."; // as the tree opens a folder
        app.viewer.navigateDirectory(bare);
        QTRY_COMPARE_WITH_TIMEOUT(app.viewer.status(), here, kWait);
        app.viewer.navigateDirectory(veiled);
        QTRY_VERIFY_WITH_TIMEOUT(app.viewer.status().startsWith(here + " Hidden photos were left out"), kWait);
        app.viewer.setHiddenItemsShown(true); app.viewer.openFolder(veiled);
        QTRY_COMPARE_WITH_TIMEOUT(where(app.viewer), QString(".h.png 1/1"), kWait);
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
        QTest::addColumn<bool>("cut"); QTest::addColumn<bool>("cutWithHidden");
        QTest::newRow("whole folder") << false << false; QTest::newRow("a folder that is too large to list") << true << true;
        QTest::newRow("too large only with its hidden items") << false << true;
    }
    void theSelectionLosesOnlyWhatIsHidden() {
        QFETCH(bool, cut); QFETCH(bool, cutWithHidden);
        Shelf shelf; shelf.cut = cut; shelf.cutWithHidden = cutWithHidden; shelf.install(); QTemporaryDir dir;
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
    // That a folder has only hidden items is said when its listing has ended, never while one runs.
    void aFolderSaysThatItHasOnlyHiddenItems() {
        Shelf shelf; shelf.gate = std::make_shared<QSemaphore>(0); *shelf.names = {kExport, ".h.png"}; shelf.install(); QTemporaryDir dir;
        DirectoryEntryModel grid; QSignalSpy changes(&grid, &DirectoryEntryModel::hiddenOnlyChanged);
        grid.setActive(true); grid.setDirectory(dir.path());
        QTRY_COMPARE_WITH_TIMEOUT(shelf.begun->load(), 1, kWait); QVERIFY(grid.loading() && !grid.hiddenOnly());
        shelf.gate->release(1);
        QTRY_COMPARE_WITH_TIMEOUT(shelf.begun->load(), 2, kWait); QVERIFY(grid.loading() && !grid.hiddenOnly()); // the look for a hidden item
        shelf.gate->release(1);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading(), kWait);
        QVERIFY(grid.hiddenOnly()); QCOMPARE(changes.count(), 1);
        grid.setIncludeHidden(true); QVERIFY(!grid.hiddenOnly()); shelf.gate->release(1);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading(), kWait); QCOMPARE(namesIn(grid), QStringList{".h.png"}); QVERIFY(!grid.hiddenOnly());
        grid.setIncludeHidden(false); QVERIFY(!grid.hiddenOnly()); shelf.gate->release(2);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading(), kWait);
        QCOMPARE(grid.count(), 0); QVERIFY(grid.hiddenOnly());
        shelf.names->append("a.png"); grid.refresh(); QVERIFY(!grid.hiddenOnly()); shelf.gate->release(1); // a file appears
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading(), kWait); QCOMPARE(namesIn(grid), QStringList{"a.png"}); QVERIFY(!grid.hiddenOnly());
        *shelf.names = {kExport}; grid.refresh(); shelf.gate->release(2); // nothing that the switch would show
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading(), kWait);
        QCOMPARE(grid.count(), 0); QVERIFY(!grid.hiddenOnly());
    }
    // What can be the only copy of a file is a hidden item like any other, under the names that Glancelot really gives.
    void whatCanBeTheOnlyCopyIsListed() {
        QTemporaryDir dir; const QString folder = dir.filePath("held"); QVERIFY(QDir().mkpath(folder + "/.tmp_rename_0a1b"));
        const QString copy = QFileInfo(glancelot::copy_safety::temporaryPathFor(folder + "/photo.png")).fileName();
        const QString backup = QFileInfo(glancelot::copy_safety::backupPathFor(folder + "/photo.png")).fileName();
        QVERIFY(glancelot::copy_safety::isTemporaryName(copy)); QVERIFY(backup.startsWith(".~gb"));
        for (const auto& name : {copy, backup, kOwn.last(), kExport}) QVERIFY(bytes(folder + '/' + name, 3));
        QStringList all{copy, backup, kOwn.last(), ".tmp_rename_0a1b"}; all.sort();
        App app; app.viewer.navigateDirectory(folder);
        QTRY_VERIFY_WITH_TIMEOUT(QDir(app.grid.directory()) == QDir(folder) && quiet(app.viewer, app.grid), kWait);
        QCOMPARE(namesIn(app.grid), QStringList()); QVERIFY(app.grid.hiddenOnly()); QVERIFY(glancelot::childFolders(nativePath(folder)).folders.empty());
        app.viewer.setHiddenItemsShown(true);
        QTRY_COMPARE_WITH_TIMEOUT(namesIn(app.grid), all, kWait);
        QCOMPARE(int(glancelot::childFolders(nativePath(folder)).folders.size()), 1);
        for (int row = 0; row < app.grid.count(); ++row) app.grid.select(row, row ? DirectoryEntryModel::Toggle : DirectoryEntryModel::Replace);
        QCOMPARE(app.grid.selectedPaths().size(), all.size());
    }
    // The name is taken from an export that runs, so a new form of it shows here.
    void theFileOfAnExportNeverShows() {
        const auto never = [](const QString& name) { const auto path = nativePath(name); return glancelot::detail::isExportInProgress(glancelot::detail::nameOf(path)); };
        QTemporaryDir dir; const QString folder = dir.filePath("out"); QVERIFY(QDir().mkpath(folder) && photo(folder + "/a.png"));
        glancelot::ExportItem item; item.path = nativePath(folder + "/a.png");
        glancelot::ExportRequest request; request.items.push_back(item); request.destination = nativePath(folder + "/list.csv"); request.revalidate = false;
        QStringList running;
        const auto result = glancelot::exportSelection(request, {}, [&](std::size_t, std::size_t) { if (running.isEmpty()) running = QDir(folder).entryList({".*.tmp"}, QDir::Files | QDir::Hidden); });
        QVERIFY2(result.status == glancelot::ExportStatus::Written, result.message.c_str());
        QCOMPARE(running.size(), 1); QVERIFY2(never(running.first()), qPrintable(running.first()));
        QVERIFY(bytes(folder + '/' + running.first(), 3)); // as one that was left behind
        App app; app.viewer.setHiddenItemsShown(true); app.viewer.navigateDirectory(folder);
        QTRY_COMPARE_WITH_TIMEOUT(namesIn(app.grid), (QStringList{"a.png", "list.csv"}), kWait);
        QVERIFY(never(kExport));
        for (const auto& name : kOwn + QStringList{kAlike, "", ".", "glancelot_export_1_2.tmp", ".glancelot_export_1.tmp", ".glancelot_export__2.tmp", ".glancelot_export_1_.tmp", ".glancelot_export_1_2", ".glancelot_export_1_2.TMP",
                                                   ".glancelot_export_1_2.tmp.png", ".glancelot_export_1_2_3.tmp", ".glancelot_export_0a_2.tmp"}) QVERIFY2(!never(name), qPrintable(name));
    }
};

QTEST_MAIN(HiddenItemsUiTests)
#include "hidden_items_ui_tests.moc"
