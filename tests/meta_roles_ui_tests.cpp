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
};

QTEST_MAIN(MetaRolesUiTests)
#include "meta_roles_ui_tests.moc"
