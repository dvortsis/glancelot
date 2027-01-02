// INCOMPLETE-PHOTO: the line that says that a photo is incomplete, through the shipped ui/Main.qml with the real decoder and the real
// folder watcher. One window for all cases. Generated files only.
#include "ui_test_support.hpp"
#include <QBuffer>
#include <QFile>
#include <QRandomGenerator>
#include <memory>

namespace {
constexpr int kWait = 15000;
QByteArray encoded(const char* format, quint32 seed) { // doesn't compress, so half of the file is about half of the picture
    QImage image(400, 300, QImage::Format_RGB32);
    QRandomGenerator random(seed);
    for (int y = 0; y < image.height(); ++y) for (int x = 0; x < image.width(); ++x) image.setPixel(x, y, random.generate() | 0xff000000u);
    QByteArray bytes; QBuffer buffer(&bytes); buffer.open(QIODevice::WriteOnly); image.save(&buffer, format);
    return bytes;
}
bool write(const QString& path, const QByteArray& bytes) { QFile file(path); return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(); }
}

class IncompletePhotoUiTests final : public QObject {
    Q_OBJECT
    QTemporaryDir config, files;
    std::unique_ptr<Harness> h;
    QByteArray whole;

    QString path(const QString& name) const { return files.filePath(name); }
    QQuickItem* note() const { return named(h->window, "changedPhotoNotice"); }
    bool shown() const { auto* item = note(); return item && item->isVisible(); }
    bool calm() const { return shown() && note()->property("calm").toBool() && note()->property("text").toString().contains("incomplete"); }
    bool ready(const QString& name) const { return QTest::qWaitFor([&] { return h->viewer.isCurrentImage(path(name)) && !h->viewer.loading() && !h->viewer.navigating(); }, kWait); }
    bool open(const QString& name) const { h->viewer.open(path(name)); return ready(name); }
    QObject* compare() const { return h->viewer.property("compare").value<QObject*>(); }
    QVariantMap row(int pane) const { return compare()->property("candidates").toList().value(pane).toMap(); }
    // As the command does it: the window changes to the comparison and then starts it. True when both panes show their photo.
    bool comparesWith(const QStringList& names) const {
        QStringList paths; for (const QString& name : names) paths << path(name);
        return QMetaObject::invokeMethod(h->object("compareFlow"), "begin", Q_ARG(QVariant, paths))
            && QTest::qWaitFor([&] { return flag(*h, "comparing") && row(0)["state"] == "ready" && row(1)["state"] == "ready"; }, kWait);
    }
    QString compared() const {
        QStringList rows; for (int pane : {0, 1}) rows << row(pane)["name"].toString() + " " + row(pane)["state"].toString() + " " + row(pane)["message"].toString();
        return QString("comparing %1, %2").arg(flag(*h, "comparing")).arg(rows.join(", "));
    }

private slots:
    void initTestCase() {
        QVERIFY(config.isValid() && files.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        whole = encoded("JPG", 1);
        const QByteArray png = encoded("PNG", 2), other = encoded("JPG", 3);
        QVERIFY(write(path("a.jpg"), whole) && write(path("b.jpg"), other.first(other.size() / 2)) && write(path("c.jpg"), other)
            && write(path("d.png"), png.first(png.size() / 2)) && write(path("e.jpg"), other.first(24)));
        h = std::make_unique<Harness>();
        QVERIFY(h->window);
        h->viewer.setBoundaryMode("stop");
        QVERIFY(open("a.jpg") && activate(*h));
        QTRY_COMPARE_WITH_TIMEOUT(h->viewer.fileCount(), 5, kWait);
    }
    void cleanup() {
        if (compare()->property("open").toBool()) QMetaObject::invokeMethod(compare(), "end");
        h->window->setProperty("focusMode", false);
        h->viewer.trigger("view-preview");
        QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "comparing") && !flag(*h, "combinedMode") && !flag(*h, "gridMode"), kWait);
        QVERIFY(write(path("a.jpg"), whole));
        QVERIFY(open("c.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(!shown(), kWait);
    }
    void cleanupTestCase() { h.reset(); }

    // It comes and goes with its photo, also when that is shown from memory.
    void theLineBelongsToItsPhoto() {
        QVERIFY(open("a.jpg")); QVERIFY(!shown());
        h->viewer.next(); QVERIFY(ready("b.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(calm(), kWait);
        QCOMPARE(h->canvas()->image().size(), QSize(400, 300)); // what arrived is there
        QVERIFY2(!h->viewer.status().contains("incomplete"), qPrintable(h->viewer.status())); // said once
        QCOMPARE(named(h->window, "changedPhotoText")->property("text").toString(), note()->property("text").toString());
        QVERIFY(!named(h->window, "changedPhotoText")->property("truncated").toBool());
        h->viewer.next(); QVERIFY(ready("c.jpg")); QTRY_VERIFY_WITH_TIMEOUT(!shown(), kWait);
        h->viewer.previous(); QVERIFY(ready("b.jpg")); QVERIFY(h->viewer.isLastDecodeCacheHit());
        QTRY_VERIFY_WITH_TIMEOUT(calm(), kWait);
    }
    // While only the photo is meant to be seen, it is there as long as the bars are.
    void itStaysOutOfTheWay() {
        QVERIFY(open("b.jpg")); QTRY_VERIFY_WITH_TIMEOUT(calm(), kWait);
        h->window->setProperty("hudVisible", false); QVERIFY(calm());
        h->window->setProperty("focusMode", true); QTRY_VERIFY_WITH_TIMEOUT(!shown(), kWait);
        h->window->setProperty("hudVisible", true); QTRY_VERIFY_WITH_TIMEOUT(calm(), kWait);
    }
    void itIsInTheBothView() {
        QVERIFY(open("b.jpg"));
        h->viewer.trigger("view-combined"); QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "combinedMode") && calm(), kWait);
        const QRectF canvas = h->canvas()->mapRectToScene(QRectF(0, 0, h->canvas()->width(), h->canvas()->height())), line = note()->mapRectToScene(QRectF(0, 0, note()->width(), note()->height()));
        QVERIFY(canvas.adjusted(-1, -1, 1, 1).contains(line));
        h->viewer.trigger("view-grid"); QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "gridMode") && !shown(), kWait);
    }
    void aComparisonNamesIt() {
        QVERIFY(open("b.jpg")); QTRY_VERIFY_WITH_TIMEOUT(calm(), kWait); // one pane takes its photo from the viewer
        QVERIFY2(comparesWith({"b.jpg", "c.jpg"}), qPrintable(compared()));
        QCOMPARE(row(0)["incomplete"].toBool(), true); QCOMPARE(row(1)["incomplete"].toBool(), false);
        QVERIFY(!shown()); // the pane says it
        QTRY_VERIFY_WITH_TIMEOUT(named(h->window, "comparePane-0") && named(h->window, "comparePane-1"), kWait);
        QVERIFY(named(h->window, "comparePane-0")->property("detail").toString().startsWith("Incomplete"));
        QVERIFY(!named(h->window, "comparePane-1")->property("detail").toString().startsWith("Incomplete"));
        QCOMPARE(namedAll(h->window, "compareTier").value(0)->property("text").toString(), QString("Incomplete"));
    }
    // And one that the panes decode themselves.
    void aComparisonReadsItItself() {
        QVERIFY(open("c.jpg"));
        QVERIFY2(comparesWith({"c.jpg", "b.jpg"}), qPrintable(compared()));
        QCOMPARE(row(0)["incomplete"].toBool(), false); QCOMPARE(row(1)["incomplete"].toBool(), true);
    }
    // A photo that is still being copied: the rest arrives, and the line goes.
    void theRestArrives() {
        QVERIFY(write(path("a.jpg"), whole.first(whole.size() / 2)));
        QVERIFY(open("a.jpg")); QTRY_VERIFY_WITH_TIMEOUT(calm(), kWait);
        QVERIFY(write(path("a.jpg"), whole));
        QTRY_VERIFY_WITH_TIMEOUT(!shown() && h->viewer.imageReady(), kWait);
        QVERIFY(h->viewer.isCurrentImage(path("a.jpg")));
    }
    // A photo that can't be shown says which of the two it is.
    void theReasonsDiffer_data() {
        QTest::addColumn<QString>("name"); QTest::addColumn<QString>("reason");
        QTest::newRow("cut short") << "d.png" << "its file ends too early";
        QTest::newRow("no size") << "e.jpg" << "its size can't be read";
    }
    void theReasonsDiffer() {
        QFETCH(QString, name); QFETCH(QString, reason);
        h->viewer.open(path(name));
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(h->viewer.filePath()).fileName() == name && !h->viewer.loading() && !h->viewer.imageReady(), kWait);
        QTRY_VERIFY2_WITH_TIMEOUT(h->viewer.status().contains(reason), qPrintable(h->viewer.status()), kWait);
        QVERIFY(!shown());
    }
};

QTEST_MAIN(IncompletePhotoUiTests)
#include "incomplete_photo_ui_tests.moc"
