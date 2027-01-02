#include "ui_test_support.hpp"
#include "directory_scan.hpp"
#include <algorithm>
#include <atomic>

// GRID-KEEPS-LIST: from Grid to Both and back, the grid keeps its rows and its tiles, and the folder isn't listed again.
namespace {
constexpr int kWait = 15000;
// What a change of the view has queued, and what that queued in turn, has run.
bool turns() {
    for (int i = 0; i < 5; ++i) {
        bool reached = false;
        QTimer::singleShot(0, qApp, [&] { reached = true; });
        if (!QTest::qWaitFor([&] { return reached; }, kWait)) return false;
    }
    return true;
}
}

class GridKeepsListUiTests : public QObject {
    Q_OBJECT
    QTemporaryDir config;
private slots:
    void initTestCase() {
        QVERIFY(config.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    void cleanup() { directory_scan::testSeam = {}; }

    void theGridKeepsItsRows() {
        const Media media(6, QSize(64, 48));
        const auto listings = std::make_shared<std::atomic_int>(0);
        directory_scan::testSeam.enumerator = [listings](const std::filesystem::path& folder, bool hidden, std::stop_token cancel, std::size_t limit, const directory_scan::Sink& sink) {
            ++*listings;
            return directory_scan::enumerate(folder, hidden, cancel, limit, sink);
        };
        Harness h; QVERIFY(h.window); h.window->resize(1200, 900); h.window->show(); QVERIFY(activate(h));
        QVERIFY(openFolder(h, media));
        h.viewer.trigger("view-grid");
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridMode") && h.fileGrid.count() == 6 && !h.fileGrid.loading() && !h.viewer.navigating() && h.fileGrid.cursorRow() >= 0, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(namedAll(h.window, "photoGridCell").size(), 6, kWait);
        QVERIFY(turns());

        QSignalSpy resets(&h.fileGrid, &QAbstractItemModel::modelReset);
        const QPointer<QQuickItem> tile = namedAll(h.window, "photoGridCell").first(); QVERIFY(tile);
        const QString marked = h.fileGrid.pathAt(h.fileGrid.cursorRow());
        const int listed = *listings; QVERIFY(listed > 0);
        for (const char* view : {"view-combined", "view-grid", "view-combined"}) {
            h.viewer.trigger(view);
            QTRY_VERIFY2_WITH_TIMEOUT(flag(h, "combinedMode") == (qstrcmp(view, "view-combined") == 0), view, kWait);
            QVERIFY(turns());
            QVERIFY2(h.window->findChild<QQuickItem*>("photoGrid")->isVisible(), view);
            QCOMPARE(h.fileGrid.count(), 6); QCOMPARE(resets.count(), 0); QCOMPARE(listings->load(), listed);
            QVERIFY2(tile, view);
            QCOMPARE(h.fileGrid.pathAt(h.fileGrid.cursorRow()), marked);
        }
        // Without the grid on screen there are no rows, and it lists the folder when it comes back.
        h.viewer.trigger("view-preview");
        QTRY_COMPARE_WITH_TIMEOUT(h.fileGrid.count(), 0, kWait); QVERIFY(!h.fileGrid.loading());
        h.viewer.trigger("view-combined");
        QTRY_VERIFY_WITH_TIMEOUT(h.fileGrid.count() == 6 && !h.fileGrid.loading(), kWait);
        QCOMPARE(listings->load(), listed + 1);
    }
};

QTEST_MAIN(GridKeepsListUiTests)
#include "grid_keeps_list_ui_tests.moc"
