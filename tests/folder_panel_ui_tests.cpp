// FOLDER-PANEL-OVERLAY through the shipped ui/Main.qml: beside a grid an open folder panel has its own space, pinned or not. Over a
// photo, and in a narrow window, an unpinned one floats.
#include "ui_test_support.hpp"

namespace {
constexpr int kWait = 20000;
QRectF inScene(QQuickItem* item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); }
}

class FolderPanelUiTests final : public QObject {
    Q_OBJECT
    QTemporaryDir config;
    std::unique_ptr<Media> media;
    std::unique_ptr<Harness> h; // one window for all rows
    QQuickItem* part(const char* name) const { return named(h->window, name); }
    QQuickItem* firstTile() const {
        for (auto* cell : namedAll(h->window, "photoGridCell")) if (cell->isVisible() && cell->property("index").toInt() == 0) return cell;
        return nullptr;
    }
    bool panel(bool open, bool pinned) const {
        h->viewer.setTreePinned(pinned); h->viewer.setTreeVisible(open);
        if (!QTest::qWaitFor([&] { return part("folderTree")->isVisible() == open; }, kWait)) return false;
        QCoreApplication::processEvents(); h->window->grabWindow(); // the layout is done
        return true;
    }
    bool sized(int width, int height) const {
        h->window->resize(width, height);
        return QTest::qWaitFor([&] { return h->window->width() == width && h->window->height() == height; }, kWait);
    }
private slots:
    void initTestCase() {
        qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        media = std::make_unique<Media>(4, QSize(320, 200));
        h = std::make_unique<Harness>();
        QVERIFY(h->window);
        h->window->resize(1280, 800);
        QVERIFY(activate(*h)); QVERIFY(openFolder(*h, *media));
    }
    void cleanupTestCase() { h.reset(); media.reset(); qunsetenv("GLANCELOT_CONFIG_DIR"); }

    void besideAGridItHasItsOwnSpace_data() {
        QTest::addColumn<QString>("view"); QTest::addColumn<int>("width"); QTest::addColumn<bool>("pinned");
        QTest::newRow("grid") << "view-grid" << 1280 << false;
        QTest::newRow("grid, pinned") << "view-grid" << 1280 << true;
        QTest::newRow("grid, 720 px") << "view-grid" << 720 << false;
        QTest::newRow("Both") << "view-combined" << 1280 << false;
        QTest::newRow("Both, pinned") << "view-combined" << 1280 << true;
    }
    void besideAGridItHasItsOwnSpace() {
        QFETCH(QString, view); QFETCH(int, width); QFETCH(bool, pinned);
        QVERIFY(sized(width, 800)); h->viewer.trigger(view);
        QTRY_VERIFY_WITH_TIMEOUT(part("photoGrid")->isVisible() && flag(*h, "combinedMode") == (view == "view-combined") && !h->fileGrid.loading() && firstTile(), kWait);
        QVERIFY(panel(false, pinned));
        const qreal before = inScene(part("photoGrid")).left();
        QVERIFY(panel(true, pinned));
        const QRectF tree = inScene(part("folderTree"));
        QVERIFY(tree.width() >= 200 && tree.left() < 1);
        for (const char* name : {"gridParent", "gridFolderName"})
            QVERIFY2(inScene(part(name)).left() >= tree.right() - 0.01, qPrintable(QString("%1 is at %2, the panel ends at %3").arg(name).arg(inScene(part(name)).left()).arg(tree.right())));
        QTRY_VERIFY_WITH_TIMEOUT(firstTile(), kWait);
        QVERIFY2(inScene(firstTile()).left() >= tree.right() - 0.01, qPrintable(QString("the tile is at %1").arg(inScene(firstTile()).left())));
        for (const char* name : {"gridOpenFilterButton", "photoGrid"}) QVERIFY2(inScene(part(name)).right() <= width + 0.01, name);
        // It stays there when the controls of a photo would hide.
        h->window->setProperty("hudVisible", false); QCoreApplication::processEvents();
        QVERIFY(part("folderTree")->isVisible() && inScene(part("photoGrid")).left() >= tree.right() - 0.01);
        h->window->setProperty("hudVisible", true);
        QVERIFY(panel(false, pinned));
        QCOMPARE(inScene(part("photoGrid")).left(), before); // and gives the space back
    }

    void elsewhereItFloats_data() {
        QTest::addColumn<QString>("view"); QTest::addColumn<QSize>("size"); QTest::addColumn<QString>("content");
        QTest::newRow("a photo") << "view-preview" << QSize(1280, 800) << "canvas";
        QTest::newRow("a photo in a small window") << "view-preview" << QSize(540, 360) << "canvas";
        QTest::newRow("a grid in a small window") << "view-grid" << QSize(540, 360) << "photoGrid";
    }
    void elsewhereItFloats() {
        QFETCH(QString, view); QFETCH(QSize, size); QFETCH(QString, content);
        QVERIFY(sized(size.width(), size.height())); h->viewer.trigger(view);
        QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "gridMode") == (view == "view-grid") && !flag(*h, "combinedMode") && named(h->window, content)->isVisible(), kWait);
        QVERIFY(panel(false, false));
        const QRectF before = inScene(named(h->window, content));
        QVERIFY(panel(true, false));
        QCOMPARE(inScene(named(h->window, content)), before);
        QVERIFY(inScene(part("folderTree")).right() > before.left() + 100); // over it
        QVERIFY(panel(false, false));
    }
};
QTEST_MAIN(FolderPanelUiTests)
#include "folder_panel_ui_tests.moc"
