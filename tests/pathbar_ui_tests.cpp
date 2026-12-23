// F002: breadcrumbs and path completion in the path bar.
#include "ui_test_support.hpp"
#include <QDir>

static void typeText(QQuickWindow* w, const char* text) { for (const char* c = text; *c; ++c) QTest::keyClick(w, *c); }

class PathBarUiTests final : public QObject {
    Q_OBJECT
    QTemporaryDir* config{};
private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    void init() { config = new QTemporaryDir; qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8()); }
    void cleanup() { qunsetenv("GLANCELOT_CONFIG_DIR"); delete config; config = nullptr; }

    // The bar shows the end of the path, so a long name pushes the parent partly or wholly out on the left. The folder's
    // name is in wide letters, to keep the path under Windows' limit.
    void breadcrumbsJumpToAncestors_data() {
        QTest::addColumn<int>("parentLength"); QTest::addColumn<int>("folderLength");
        QTest::newRow("short names") << 4 << 6;
        QTest::newRow("parent's middle scrolled out") << 40 << 12;
        QTest::newRow("parent scrolled out") << 12 << 32;
    }
    void breadcrumbsJumpToAncestors() {
        QFETCH(int, parentLength); QFETCH(int, folderLength);
        QTemporaryDir root; QVERIFY(root.isValid());
        const QString folder = root.filePath(QString(parentLength, 'p') + '/' + QString(folderLength, 'm'));
        QVERIFY(QDir().mkpath(folder));
        QImage image(64, 48, QImage::Format_RGB32); image.fill(Qt::red); QVERIFY(image.save(folder + "/p1.png"));
        Harness h; QVERIFY(h.window); h.window->resize(1180, 780);
        h.viewer.setFilmstripVisible(false); h.viewer.open(folder + "/p1.png");
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady(), 15000); QVERIFY(activate(h));
        h.viewer.setTreeVisible(true);
        auto* tree = named(h.window, "folderTree"); QVERIFY(tree); QTRY_VERIFY(tree->isVisible());
        const QString here = QDir::cleanPath(h.viewer.directory());
        const int depth = here.split('/', Qt::SkipEmptyParts).size() + (here.startsWith('/') ? 1 : 0);
        auto* bar = named(h.window, "pathBreadcrumbs"); QVERIFY(bar); QTRY_VERIFY(bar->isVisible());
        int crumbs = 0; while (named(h.window, QString("crumb-%1").arg(crumbs))) ++crumbs;
        QCOMPARE(crumbs, depth);
        QQuickItem* last = named(h.window, QString("crumb-%1").arg(crumbs - 1)); QVERIFY(last);
        QVERIFY(last->property("text").toString() == QFileInfo(here).fileName());
        QQuickItem* parent = named(h.window, QString("crumb-%1").arg(crumbs - 2)); QVERIFY(parent);
        auto inBar = [&](QQuickItem* crumb) { return crumb->mapRectToItem(bar, QRectF(0, 0, crumb->width(), crumb->height())); };
        auto visiblePart = [&](QQuickItem* crumb) { return inBar(crumb).intersected(QRectF(0, 0, bar->width(), bar->height())); };
        // Laid out side by side and scrolled to the end; before that, a click lands somewhere else.
        QTRY_VERIFY_WITH_TIMEOUT(bar->width() > 0 && inBar(parent).right() <= inBar(last).left()
            && qAbs(inBar(last).right() - qMin(bar->width(), bar->property("contentWidth").toReal())) < 1, 10000);
        // As a person would: drag the bar until the parent shows, then click the part that shows.
        for (int drags = 0; visiblePart(parent).width() < 20 && drags < 10; ++drags) {
            const QPoint from = sceneCenter(bar);
            QTest::mousePress(h.window, Qt::LeftButton, {}, from);
            for (int step = 1; step <= 10; ++step) QTest::mouseMove(h.window, from + QPoint(step * 10, 0), 16);
            QTest::mouseRelease(h.window, Qt::LeftButton, {}, from + QPoint(100, 0));
            QTRY_VERIFY_WITH_TIMEOUT(!bar->property("moving").toBool(), 10000);
        }
        QVERIFY(visiblePart(parent).width() >= 20);
        QCOMPARE(QDir::cleanPath(h.viewer.directory()), here); // dragging doesn't click
        const QPoint at = bar->mapToScene(visiblePart(parent).center()).toPoint();
        QTest::mouseMove(h.window, at);
        QTest::mouseClick(h.window, Qt::LeftButton, {}, at, 60);
        const QString expected = QDir::cleanPath(QFileInfo(here).absolutePath());
        QTRY_COMPARE_WITH_TIMEOUT(QDir::cleanPath(h.viewer.directory()), expected, 10000);
    }

    void completionListsTypedScopeAndTabAccepts() {
        QTemporaryDir root; QVERIFY(root.isValid());
        for (const char* name : {"alpha", "alpine", "beta"}) QVERIFY(QDir(root.path()).mkdir(name));
        QFile file(QDir(root.path()).filePath("alone.txt")); QVERIFY(file.open(QIODevice::WriteOnly)); file.close();
        Media media(2, QSize(64, 48)); Harness h; QVERIFY(h.window); h.window->resize(1180, 780);
        QVERIFY(openFolder(h, media)); QVERIFY(activate(h));
        h.viewer.setTreeVisible(true);
        auto* tree = named(h.window, "folderTree"); QTRY_VERIFY(tree->isVisible());
        QTRY_COMPARE(h.window->property("focusRegion").toString(), QString("tree")); // the tree grabs focus when shown; wait it out
        QVERIFY(QMetaObject::invokeMethod(tree, "focusAddress"));
        auto* address = named(h.window, "folderAddress"); QTRY_VERIFY(address->hasActiveFocus());
        address->setProperty("text", root.path() + "/"); address->setProperty("cursorPosition", address->property("text").toString().size());
        typeText(h.window, "al");
        auto names = [&] { return tree->property("suggestions").toStringList(); };
        QTRY_COMPARE(names(), (QStringList{"alpha", "alpine"})); // folders only, prefix match
        QTRY_VERIFY(named(h.window, "pathSuggestions")->isVisible());
        // Newest request wins: the longer prefix replaces the list.
        typeText(h.window, "p");
        QTRY_COMPARE(names(), (QStringList{"alpha", "alpine"}));
        typeText(h.window, "i");
        QTRY_COMPARE(names(), (QStringList{"alpine"}));
        QTest::keyClick(h.window, Qt::Key_Tab);
        QTRY_VERIFY(address->property("text").toString().endsWith("/alpine/"));
        // Escape leaves the field and hides the list; nothing was created or navigated.
        QTest::keyClick(h.window, Qt::Key_Escape);
        QTRY_VERIFY(tree->property("suggestions").toList().isEmpty());
        QVERIFY(!QFileInfo(QDir(root.path()).filePath("alpine/alpine")).exists());
    }
};

QTEST_MAIN(PathBarUiTests)
#include "pathbar_ui_tests.moc"
