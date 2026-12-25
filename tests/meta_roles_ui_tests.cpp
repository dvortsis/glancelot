#include "ui_test_support.hpp"
#include "meta_roles_test_support.hpp"

// A2: the shipped window. The grid asks for what it shows, no delegate reads, and the two orders can be chosen and are named.
namespace {
constexpr int kPhotos = 400;
QString photo(const QTemporaryDir& dir, int i) { return dir.filePath(QString("p%1.jpg").arg(i, 3, 10, QChar('0'))); }
int ready(const DirectoryEntryModel& model, int from, int to) {
    int count = 0;
    for (int row = from; row <= to; ++row) count += model.data(model.index(row), DirectoryEntryModel::MetaStateRole) == "ready";
    return count;
}
}
class MetaRolesUiTests : public QObject {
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
    void init() { config = std::make_unique<QTemporaryDir>(); qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8()); glancelot::installSortKeyReader(); }
    void cleanup() { qunsetenv("GLANCELOT_CONFIG_DIR"); config.reset(); }
    void theGridReadsWhatItShows() {
        QTemporaryDir dir;
        // The camera's date runs against the names. Headers only: the previews come from the harness.
        for (int i = 0; i < kPhotos; ++i) {
            Exif exif; exif.date = QString("2026:03:01 %1:%2:00").arg(23 - i / 60, 2, 10, QChar('0')).arg(59 - i % 60, 2, 10, QChar('0')).toLatin1();
            QVERIFY(writeFile(photo(dir, i), jpeg(QSize(40, 30), exifSegment(exif))));
        }
        ReadGate gate;
        Harness h; QVERIFY(h.window);
        h.window->resize(1200, 800); h.window->show();
        h.viewer.navigateDirectory(dir.path()); h.viewer.trigger("grid");
        QQuickItem* grid = nullptr; QTRY_VERIFY_WITH_TIMEOUT((grid = named(h.window, "photoGridView")), 15000);
        QTRY_COMPARE_WITH_TIMEOUT(grid->property("count").toInt(), kPhotos, 15000);
        const auto columns = [&] { return qRound(grid->width() / grid->property("cellWidth").toReal()); };
        const auto shown = [&] { return int(std::ceil(grid->height() / grid->property("cellHeight").toReal())) * columns(); };
        QTRY_COMPARE_WITH_TIMEOUT(ready(h.fileGrid, 0, shown() - 1), shown(), 15000);
        QVERIFY2(gate.reads() <= shown() + 2 * columns(), qPrintable(QString("%1 reads for %2 photos on screen").arg(gate.reads()).arg(shown())));
        QCOMPARE(ready(h.fileGrid, kPhotos / 2, kPhotos - 1), 0);
        // While reads are held, scrolling makes delegates and reads nothing itself.
        gate.close(); const int before = gate.reads();
        const qreal bottom = grid->property("contentHeight").toReal() - grid->height();
        for (int step = 1; step <= 20; ++step) { grid->setProperty("contentY", bottom * step / 20); QCoreApplication::processEvents(); }
        QTRY_COMPARE_WITH_TIMEOUT(gate.reads(), before + 1, 15000);
        gate.open();
        QTRY_COMPARE_WITH_TIMEOUT(ready(h.fileGrid, kPhotos - columns(), kPhotos - 1), columns(), 15000);
        QVERIFY2(gate.reads() < kPhotos / 2 + shown(), qPrintable(QString::number(gate.reads())));

        // The order is chosen in Settings and named on the button.
        h.viewer.setSortKey("captured");
        QTRY_COMPARE_WITH_TIMEOUT(h.fileGrid.pathAt(0), photo(dir, kPhotos - 1), 15000);
        QTRY_COMPARE_WITH_TIMEOUT(h.viewer.snapshot().files.empty() ? QString() : QString::fromStdString(h.viewer.snapshot().files.front().filename().string()), QString("p399.jpg"), 15000);
        auto* button = h.object("sortButton"); QVERIFY(button);
        QCOMPARE(button->property("text").toString(), QString("Date taken")); QCOMPARE(button->property("orderName").toString(), QString("date taken"));
        h.viewer.setSortKey("modified");
        QCOMPARE(button->property("text").toString(), QString("Date modified")); QCOMPARE(button->property("orderName").toString(), QString("date modified"));
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.status().startsWith("Sorted by date modified"), 15000);
        h.viewer.setSortKey("dimensions");
        QCOMPARE(button->property("text").toString(), QString("Dimensions")); QCOMPARE(button->property("orderName").toString(), QString("dimensions"));
        QMetaObject::invokeMethod(h.window, "invoke", Q_ARG(QVariant, "settings"));
        QObject* order = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((order = h.object("fileOrder")), 15000);
        const auto keys = order->property("keys").toStringList();
        QCOMPARE(keys.size(), order->property("count").toInt());
        QCOMPARE(keys.value(order->property("currentIndex").toInt()), QString("dimensions"));
        for (const auto& key : keys) {
            order->setProperty("currentIndex", int(keys.indexOf(key)));
            QMetaObject::invokeMethod(order, "activated", Q_ARG(int, int(keys.indexOf(key))));
            QCOMPARE(h.viewer.sortKey(), key); QVERIFY(!button->property("text").toString().isEmpty());
        }
    }
    void noStatusMovesAHeaderButton() {
        QTemporaryDir dir;
        for (int i = 0; i < 40; ++i) QVERIFY(writeFile(photo(dir, i), jpeg(QSize(40, 30))));
        ReadGate gate;
        Harness h; QVERIFY(h.window);
        h.window->resize(1200, 800); h.window->show();
        h.viewer.navigateDirectory(dir.path()); h.viewer.trigger("grid");
        QTRY_COMPARE_WITH_TIMEOUT(h.fileGrid.count(), 40, 15000); QTRY_VERIFY_WITH_TIMEOUT(!h.fileGrid.loading() && !h.viewer.navigating(), 15000);
        QTRY_VERIFY_WITH_TIMEOUT(h.fileGrid.cursorRow() >= 0, 15000); // the grid has placed its cursor, which ends a selection
        h.fileGrid.selectAll(); QCOMPARE(h.fileGrid.selectedCount(), 40);
        auto* notice = named(h.window, "gridSorting"); auto* name = named(h.window, "gridFolderName"); QVERIFY(notice && name);
        // Where each button is, in every size, and that it is inside the window.
        const auto places = [&](bool said) {
            QStringList all;
            for (const qreal scale : {1.0, 2.0}) for (const int width : {540, 660, 760, 1200}) {
                h.viewer.setTextScale(scale); h.window->resize(width, 800);
                const QString at = QString("%1 px, %2 %").arg(width).arg(scale * 100);
                if (!QTest::qWaitFor([&] { return h.window->width() == width && qFuzzyCompare(h.viewer.textScale(), scale); }, 15000)) return QStringList{at + ": no such size"};
                QCoreApplication::processEvents(); h.window->grabWindow(); // the layout is done
                if (notice->isVisible() != said) return QStringList{at + ": the line's visibility"};
                if (said && notice->width() < 1) return QStringList{at + ": no room for the line"};
                if (name->width() < 1) return QStringList{at + ": no room for the folder's name"};
                for (const QString& id : QStringList{"gridParent", "gridKind-folder", "gridKind-image", "gridKind-file", "gridOpenFilterButton", "gridInvertSelection", "gridClearSelection", "gridMoveToTrash"}) {
                    auto* button = named(h.window, id);
                    if (!button) return QStringList{at + ": no " + id};
                    if (!button->isVisible() && !id.startsWith("gridKind")) return QStringList{at + ": hidden " + id};
                    if (!button->isVisible()) { all << QString("%1, %2: hidden").arg(at, id); continue; }
                    const auto box = button->mapRectToScene(QRectF(0, 0, button->width(), button->height()));
                    if (box.left() < 0 || box.right() > width) return QStringList{QString("%1: %2 is at %3 to %4").arg(at, id).arg(box.left()).arg(box.right())};
                    all << QString("%1, %2: %3 to %4").arg(at, id).arg(box.left()).arg(box.right());
                }
            }
            return all;
        };
        const auto before = places(false); QVERIFY2(before.size() == 64, qPrintable(before.join("; ")));
        glancelot::MetadataKeyCache::instance().clear(); glancelot::detail::forgetSortKeys(); gate.close();
        h.viewer.setSortKey("captured");
        QTRY_VERIFY_WITH_TIMEOUT(notice->isVisible(), 15000);
        const auto during = places(true); QVERIFY2(during.size() == 64, qPrintable(during.join("; ")));
        for (int i = 0; i < before.size(); ++i) QCOMPARE(during[i], before[i]);
        gate.open();
    }
    void aLongSortSaysSoAndKeepsThePlace() {
        QTemporaryDir dir;
        for (int i = 0; i < kPhotos; ++i) {
            Exif exif; exif.date = QString("2026:03:01 %1:%2:00").arg(23 - i / 60, 2, 10, QChar('0')).arg(59 - i % 60, 2, 10, QChar('0')).toLatin1();
            QVERIFY(writeFile(photo(dir, i), jpeg(QSize(40, 30), exifSegment(exif))));
        }
        ReadGate gate(true, 100, 600000);
        Harness h; QVERIFY(h.window);
        h.window->resize(1200, 800); h.window->show();
        h.viewer.navigateDirectory(dir.path()); h.viewer.trigger("grid");
        QQuickItem* grid = nullptr; QTRY_VERIFY_WITH_TIMEOUT((grid = named(h.window, "photoGridView")), 15000);
        QTRY_COMPARE_WITH_TIMEOUT(grid->property("count").toInt(), kPhotos, 15000); QTRY_VERIFY_WITH_TIMEOUT(!h.fileGrid.loading() && !h.viewer.navigating(), 15000);
        auto* notice = named(h.window, "gridSorting"); QVERIFY(notice); QVERIFY(!notice->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(h.fileGrid.cursorRow() >= 0, 15000);
        gate.close();
        QSignalSpy shown(notice, &QQuickItem::visibleChanged);
        h.viewer.setSortKey("captured");
        QCoreApplication::processEvents(); QVERIFY(!notice->isVisible()); // not at once, so that a short one never flashes
        QTRY_VERIFY_WITH_TIMEOUT(notice->isVisible(), 15000); QCOMPARE(notice->property("text").toString(), QString("Sorting by date taken…"));
        // The partial order. A few at a time, because the photos on screen take some of them.
        const auto partial = [&] { return h.fileGrid.sortPartial() && !h.fileGrid.sortPending() && !h.fileGrid.loading(); };
        QTRY_VERIFY_WITH_TIMEOUT(partial() || (gate.allow(10), false), 15000);
        QCoreApplication::processEvents(); QVERIFY(notice->isVisible()); // the rest is still being read
        // The user looks at a row far down, with the cursor out of sight.
        const qreal cell = grid->property("cellHeight").toReal();
        grid->setProperty("contentY", grid->property("originY").toReal() + 12 * cell); QCoreApplication::processEvents();
        const auto columns = qRound(grid->width() / grid->property("cellWidth").toReal());
        const auto top = [&] { return h.fileGrid.pathAt(qRound((grid->property("contentY").toReal() - grid->property("originY").toReal()) / cell) * columns); };
        const auto line = [&](const QString& path) { return h.fileGrid.rowOf(path) / columns; };
        const QString seen = top(), cursor = h.fileGrid.pathAt(h.fileGrid.cursorRow()), open = h.viewer.filePath();
        QSignalSpy resets(&h.fileGrid, &QAbstractItemModel::modelReset);
        gate.open();
        QTRY_VERIFY_WITH_TIMEOUT(!h.fileGrid.sortPartial() && !h.fileGrid.loading(), 15000);
        QCOMPARE(h.fileGrid.pathAt(0), photo(dir, kPhotos - 1)); QCOMPARE(resets.count(), 0);
        QCOMPARE(line(top()), line(seen)); QCOMPARE(h.fileGrid.pathAt(h.fileGrid.cursorRow()), cursor); QCOMPARE(h.viewer.filePath(), open);
        QVERIFY(!notice->isVisible()); QCOMPARE(shown.count(), 2); // shown once
    }
};

QTEST_MAIN(MetaRolesUiTests)
#include "meta_roles_ui_tests.moc"
