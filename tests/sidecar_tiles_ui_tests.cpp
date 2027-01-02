#include "ui_test_support.hpp"
#include "directory_scan.hpp"
#include "hidden_items.hpp"
#include "glancelot/navigation.hpp"

// SIDECARS: the files with ratings and edits aren't files of their own in the grid, in its counts, its filters and in Select all.
// The switch for hidden items shows them.
namespace {
constexpr int kWait = 15000;
namespace fs = std::filesystem;
using directory_scan::nativePath;

bool photo(const QString& path) { QImage image(24, 16, QImage::Format_RGB32); image.fill(Qt::darkCyan); return image.save(path, "PNG"); }
bool bytes(const QString& path) { QFile file(path); return file.open(QIODevice::WriteOnly) && file.write("<x/>") == 4; }
// A folder inside a temporary one.
struct Album {
    QTemporaryDir dir;
    QString root = dir.filePath("album");
    bool good = QDir().mkpath(root);
    explicit Album(const QStringList& names) {
        for (const auto& name : names) good = good && (name.endsWith('/') ? QDir().mkpath(root + '/' + name) : name.endsWith(".png") ? photo(root + '/' + name) : bytes(root + '/' + name));
    }
    QString path(const QString& name) const { return root + '/' + name; }
};
QStringList namesOf(const QStringList& paths) { QStringList names; for (const auto& path : paths) names << QFileInfo(path).fileName(); names.sort(); return names; }
QStringList namesIn(const DirectoryEntryModel& grid) { QStringList paths; for (int i = 0; i < grid.count(); ++i) paths << grid.pathAt(i); return namesOf(paths); }
// A folder of made-up files: so many photos, each with a file beside it, which comes first.
struct Shelf {
    int photos{};
    void install() const {
        directory_scan::testSeam = {};
        directory_scan::testSeam.enumerator = [photos = photos](const fs::path& folder, bool, std::stop_token cancel, std::size_t limit, const directory_scan::Sink& sink) {
            directory_scan::Outcome outcome;
            std::size_t given = 0;
            for (int i = 0; i < 2 * photos; ++i) {
                if (cancel.stop_requested()) { outcome.cancelled = true; return outcome; }
                if (given++ >= limit) { outcome.truncated = true; return outcome; }
                glancelot::DirectoryEntry entry;
                entry.path = folder / nativePath(QString("p%1.%2").arg(i / 2, 6, 10, QChar('0')).arg(i % 2 ? "png" : "xmp"));
                entry.kind = i % 2 ? glancelot::EntryKind::Image : glancelot::EntryKind::File;
                entry.meta = {1, 1, true};
                if (!sink(std::move(entry))) break;
            }
            return outcome;
        };
    }
};
}

class SidecarTilesUiTests final : public QObject {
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

    void theNameDecides_data() {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("sidecar");
        for (const char* name : {"IMG.xmp", "IMG.CR2.xmp", "IMG.XMP", "IMG.Xmp", ".xmp"}) QTest::newRow(name) << QString(name) << true;
        for (const char* name : {"IMG.xmp.jpg", "IMG.xmp.bak", "IMGxmp", "IMG.xm", "xmp", "IMG.pp3", "IMG.xmq", "IMG.xmp2"}) QTest::newRow(name) << QString(name) << false;
        QTest::newRow("another alphabet") << QString(QChar(0x0444)) + ".xmp" << true;
        QTest::newRow("no name") << QString() << false;
    }
    void theNameDecides() {
        QFETCH(QString, name);
        QFETCH(bool, sidecar);
        const fs::path path = nativePath("folder/" + name);
        QCOMPARE(glancelot::detail::isSidecarName(glancelot::detail::nameOf(path)), sidecar);
    }

    // Everything in the shipped window that lists or counts the files of a folder.
    void theyAreNoFilesOfTheirOwn() {
        const QStringList shown{"a.png", "b.png", "notes.txt", "old.xmp.bak", "trip"}, kept{"a.png.xmp", "b.XMP", "without a photo.xmp"};
        Album album({"a.png", "b.png", "notes.txt", "old.xmp.bak", "trip/", "a.png.xmp", "b.XMP", "without a photo.xmp"});
        QVERIFY(album.good);
        QStringList all = shown + kept;
        all.sort();
        Harness h;
        QVERIFY(h.window);
        h.window->resize(1200, 900);
        h.window->show();
        QVERIFY(activate(h));
        h.viewer.open(album.path("a.png"));
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady(), kWait);
        h.viewer.trigger("grid");
        QTRY_COMPARE_WITH_TIMEOUT(namesIn(h.fileGrid), shown, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!h.fileGrid.loading(), kWait);
        const auto counted = [&] { return named(h.window, "gridItemCount")->property("text").toString(); };
        QVERIFY(named(h.window, "gridItemCount"));
        QTRY_COMPARE_WITH_TIMEOUT(counted(), QString("5 items"), kWait);
        h.fileGrid.setKindFilter("file");
        QTRY_COMPARE_WITH_TIMEOUT(namesIn(h.fileGrid), (QStringList{"notes.txt", "old.xmp.bak"}), kWait);
        h.fileGrid.setKindFilter("");
        h.fileGrid.setFilter("xmp");
        QTRY_COMPARE_WITH_TIMEOUT(namesIn(h.fileGrid), QStringList{"old.xmp.bak"}, kWait);
        h.fileGrid.setFilter("");
        QTRY_COMPARE_WITH_TIMEOUT(namesIn(h.fileGrid), shown, kWait);
        h.fileGrid.selectAll();
        QCOMPARE(namesOf(h.fileGrid.selectedPaths()), shown);
        // A photo is rated, here or in another program, and the folder is listed again.
        QVERIFY(bytes(album.path("b.png.xmp")) && photo(album.path("c.png")));
        h.fileGrid.refresh();
        QStringList later = shown;
        later.insert(2, "c.png");
        QTRY_COMPARE_WITH_TIMEOUT(namesIn(h.fileGrid), later, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(counted(), QString("6 items"), kWait);

        h.viewer.setHiddenItemsShown(true);
        all << "b.png.xmp" << "c.png";
        all.sort();
        QTRY_COMPARE_WITH_TIMEOUT(namesIn(h.fileGrid), all, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(h.viewer.fileCount(), 3, kWait); // Next and Previous go to photos only
        QTRY_VERIFY_WITH_TIMEOUT(!h.fileGrid.loading(), kWait);
        h.fileGrid.selectAll();
        QCOMPARE(namesOf(h.fileGrid.selectedPaths()), all);
        h.viewer.setHiddenItemsShown(false);
        QTRY_COMPARE_WITH_TIMEOUT(namesIn(h.fileGrid), later, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(namesOf(h.fileGrid.selectedPaths()), later, kWait); // what doesn't show isn't selected any more
    }

    // Beside photos they aren't worth a word. Only a folder that shows nothing says what it has.
    void whatAFolderSaysOfThem_data() {
        QTest::addColumn<QStringList>("names");
        QTest::addColumn<int>("rows");
        QTest::addColumn<bool>("only");
        QTest::newRow("photos and their files") << QStringList{"a.png", "a.xmp", "b.png", "b.png.xmp"} << 2 << false;
        QTest::newRow("their files only") << QStringList{"a.xmp", "b.png.xmp"} << 0 << true;
        QTest::newRow("nothing") << QStringList{} << 0 << false;
        QTest::newRow("a folder with such a name") << QStringList{"trip.xmp/"} << 1 << false;
    }
    void whatAFolderSaysOfThem() {
        QFETCH(QStringList, names);
        QFETCH(int, rows);
        QFETCH(bool, only);
        Album album(names);
        QVERIFY(album.good);
        DirectoryEntryModel grid;
        grid.setDirectory(album.root);
        grid.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading() && grid.accessible(), kWait);
        QCOMPARE(grid.count(), rows);
        QCOMPARE(grid.hiddenOnly(), only);
    }

    // The limit of 100,000 is for what the grid lists: the files beside the photos don't take their places.
    void theyTakeNoPlaceInALargeFolder_data() {
        QTest::addColumn<int>("photos");
        QTest::addColumn<bool>("all");
        QTest::addColumn<bool>("cut");
        QTest::newRow("as many photos as fit") << 100000 << false << false;
        QTest::newRow("one more") << 100001 << false << true;
        QTest::newRow("as many as fit, and their files show") << 100000 << true << true;
    }
    void theyTakeNoPlaceInALargeFolder() {
        QFETCH(int, photos);
        QFETCH(bool, all);
        QFETCH(bool, cut);
        QTemporaryDir dir;
        Shelf{photos}.install();
        DirectoryEntryModel grid;
        grid.setIncludeHidden(all);
        grid.setDirectory(dir.path());
        grid.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(!grid.loading() && grid.count() > 0, 4 * kWait);
        QCOMPARE(grid.count(), 100000);
        QCOMPARE(grid.truncated(), cut);
        QCOMPARE(grid.pathAt(1).endsWith("p000000.xmp"), all); // after p000000.png
    }
};

QTEST_MAIN(SidecarTilesUiTests)
#include "sidecar_tiles_ui_tests.moc"
