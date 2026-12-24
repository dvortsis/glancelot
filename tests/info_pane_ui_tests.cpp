// INFO-PANE-FIX: the Info button, the I key and the pane's close button show and hide the metadata inspector on any profile, and
// the button always tells which it is. Everything runs through the shipped Main.qml; settings and media are made here.
// Pictures go to GLANCELOT_INFO_PANE_EVIDENCE when it names a folder.
#include "ui_test_support.hpp"
#include <QAccessible>
#include <QBuffer>
#include <QtEndian>
#include <QTextLayout>

namespace {
constexpr int kWait = 15000;
const QString kValue = QStringLiteral("a boat at dawn by the old pier with two men and a red dog on"); // 60 characters
// A PNG with one plain text entry. Qt would compress a text of this length, and the metadata reader reads plain ones.
QByteArray pngWithText(const QImage& image, const QByteArray& key, const QByteArray& text) {
    QByteArray png; QBuffer buffer(&png); buffer.open(QIODevice::WriteOnly); image.save(&buffer, "PNG");
    const QByteArray body = "tEXt" + key + '\0' + text;
    quint32 crc = 0xffffffffu;
    for (const char c : body) { crc ^= uchar(c); for (int i = 0; i < 8; ++i) crc = crc & 1 ? (crc >> 1) ^ 0xedb88320u : crc >> 1; }
    const auto number = [](quint32 value) { QByteArray bytes(4, '\0'); qToBigEndian(value, bytes.data()); return bytes; };
    return png.insert(33, number(quint32(body.size() - 4)) + body + number(~crc)); // after the header chunk
}
struct Window : Harness { // on settings slot 1, as the app's first window
    Window() { layout.setSlot(1); }
};
QQuickItem* inspector(Harness& h) { return h.window->findChild<QQuickItem*>("metadataHud"); }
bool open(Harness& h) { auto* pane = inspector(h); return pane && pane->isVisible() && pane->width() >= 200 && pane->height() > 100; }
QQuickItem* labelled(QQuickItem* root, const QString& text, const char* property = "text") {
    QList<QQuickItem*> pending{root};
    while (!pending.isEmpty()) { auto* item = pending.takeFirst(); if (item->property(property).toString() == text) return item; pending << item->childItems(); }
    return nullptr;
}
QQuickItem* infoButton(Harness& h) { return labelled(h.window->contentItem(), "Info"); } // by its text, so the base's is found too
bool isOn(QQuickItem* button) { return button && button->property("isOn").toBool(); }
void wake(Harness& h) { QMetaObject::invokeMethod(h.window, "wakeHud"); }
void click(Harness& h, QQuickItem* item) { QTest::mouseMove(h.window, sceneCenter(item)); QTest::mouseClick(h.window, Qt::LeftButton, {}, sceneCenter(item)); }
bool settles(Harness& h, bool shown) { return QTest::qWaitFor([&] { return open(h) == shown && isOn(infoButton(h)) == shown; }, 10000); }
QString state(Harness& h) { return QString("pane %1, button %2").arg(open(h) ? "open" : "closed", isOn(infoButton(h)) ? "on" : "off"); }
bool barsHidden(Harness& h) { // the bars stay while the pointer is over them
    const QPoint middle(h.window->width() / 3, h.window->height() / 2);
    QTest::mouseMove(h.window, middle + QPoint(9, 9)); QTest::mouseMove(h.window, middle);
    return QTest::qWaitFor([&] { return !flag(h, "hudVisible") && !named(h.window, "topBar")->isVisible(); }, kWait);
}
void shot(Harness& h, const QString& name) {
    const QString folder = qEnvironmentVariable("GLANCELOT_INFO_PANE_EVIDENCE");
    if (!folder.isEmpty()) h.window->grabWindow().save(QDir(folder).filePath(name + ".png"));
}
} // namespace

#define SETTLES(h, shown, where) QVERIFY2(settles(h, shown), qPrintable(QString("%1: %2").arg(where, state(h))))

class InfoPaneUiTests : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config;
    std::unique_ptr<QTemporaryDir> media;
    bool start(Harness& h, QSize size = {1180, 780}) {
        if (!h.window) return false;
        h.window->resize(size); h.viewer.setFilmstripVisible(false); h.viewer.open(media->filePath("p1.png"));
        const bool ready = QTest::qWaitFor([&] { return h.viewer.imageReady(); }, kWait) && activate(h);
        focusCanvas(h); wake(h);
        return ready;
    }
private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        media = std::make_unique<QTemporaryDir>(); QVERIFY(media->isValid());
        QImage image(640, 400, QImage::Format_RGB32); image.fill(Qt::darkCyan);
        QFile file(media->filePath("p1.png")); QVERIFY(file.open(QIODevice::WriteOnly)); QVERIFY(file.write(pngWithText(image, "Description", kValue.toUtf8())) > 0);
    }
    void init() { config = std::make_unique<QTemporaryDir>(); QVERIFY(config->isValid()); qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8()); }
    void cleanup() { config.reset(); }

    // On a new profile, and with the layout locked, which keeps it from being saved.
    void everyWayShowsAndHidesTheInspector() {
        Window h; QVERIFY(start(h));
        SETTLES(h, false, "a new profile");
        for (const bool locked : {false, true}) {
            h.layout.setLocked(locked);
            for (const QSize size : {QSize(1180, 780), QSize(720, 480)}) {
                const QString where = QString("%1 px%2, ").arg(size.width()).arg(locked ? ", locked" : "");
                h.window->resize(size); QTRY_COMPARE_WITH_TIMEOUT(h.window->contentItem()->width(), qreal(size.width()), kWait); focusCanvas(h); wake(h);
                QTest::keyClick(h.window, Qt::Key_I); SETTLES(h, true, where + "I opens");
                shot(h, QString("open-%1").arg(size.width()));
                QTest::keyClick(h.window, Qt::Key_I); SETTLES(h, false, where + "I closes");
                wake(h); click(h, infoButton(h)); SETTLES(h, true, where + "the button opens");
                wake(h); click(h, infoButton(h)); SETTLES(h, false, where + "the button closes");
                focusCanvas(h); QTest::keyClick(h.window, Qt::Key_I); SETTLES(h, true, where + "I opens again");
                auto* close = labelled(inspector(h), "Close metadata inspector"); QVERIFY(close);
                click(h, close); SETTLES(h, false, where + "the pane's button closes");
                wake(h); click(h, infoButton(h)); SETTLES(h, true, where + "the button after the pane's");
                focusCanvas(h); QTest::keyClick(h.window, Qt::Key_Escape); SETTLES(h, false, where + "Escape closes");
            }
        }
        QVERIFY(h.layout.pane("metadata")["visible"].toBool() == false);
    }
    // On has the look of Folders: the selected fill and marker, not the primary button.
    void onIsTheSelectedState() {
        QAccessible::setActive(true);
        Window h; QVERIFY(start(h));
        auto* button = infoButton(h); QVERIFY(button);
        const auto checked = [&] { auto* interface = QAccessible::queryAccessibleInterface(button); return interface && interface->state().checked; };
        QVERIFY(!isOn(button)); QVERIFY(!checked());
        QTest::keyClick(h.window, Qt::Key_I); QTRY_VERIFY_WITH_TIMEOUT(open(h), 10000);
        QVERIFY2(button->property("variant").toString() != "primary", "the button has the primary look");
        QVERIFY(!button->property("filled").toBool()); QVERIFY(isOn(button)); QVERIFY(checked());
        auto* marker = button->findChild<QQuickItem*>("selectionMarker"); QVERIFY(marker && marker->isVisible());
    }
    // The inspector comes back as it was left, with its place in the layout.
    void aRestartKeepsTheSavedLayout() {
        {
            Window h; QVERIFY(start(h));
            QVERIFY(h.layout.resize("metadata", 400));
            QTest::keyClick(h.window, Qt::Key_I); SETTLES(h, true, "opened"); QTRY_COMPARE_WITH_TIMEOUT(inspector(h)->width(), 400., 10000);
        }
        {
            Window h; QVERIFY(start(h)); SETTLES(h, true, "restarted while open"); QTRY_COMPARE_WITH_TIMEOUT(inspector(h)->width(), 400., 10000);
            QVERIFY(h.layout.move("metadata", "left", 0)); QTRY_COMPARE_WITH_TIMEOUT(inspector(h)->x(), 0., 10000);
            QTest::keyClick(h.window, Qt::Key_I); SETTLES(h, false, "closed");
        }
        {
            Window h; QVERIFY(start(h)); SETTLES(h, false, "restarted while closed");
            QTest::keyClick(h.window, Qt::Key_I); SETTLES(h, true, "opened again");
            QTRY_COMPARE_WITH_TIMEOUT(inspector(h)->x(), 0., 10000); QTRY_COMPARE_WITH_TIMEOUT(inspector(h)->width(), 400., 10000);
            // A pane frozen in place can be hidden and shown all the same.
            QVERIFY(h.layout.freeze("metadata", true)); SETTLES(h, true, "frozen");
            QTest::keyClick(h.window, Qt::Key_I); SETTLES(h, false, "frozen, closed");
            QTest::keyClick(h.window, Qt::Key_I); SETTLES(h, true, "frozen, opened");
            QVERIFY(h.layout.freeze("metadata", false));
            QVERIFY(h.layout.applyPreset("Default")); SETTLES(h, false, "the default layout");
        }
    }
    // In a window of its own the inspector shows whatever the docked state is; the same command brings it back and closes it.
    void theButtonKnowsTheDetachedInspector() {
        Window h; QVERIFY(start(h));
        const auto display = h.viewer.displayManager()->displays().first().id;
        QVERIFY(h.monitor.detachPane("metadata", display));
        QTRY_VERIFY_WITH_TIMEOUT(inspector(h)->window() != h.window && inspector(h)->isVisible(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(isOn(infoButton(h)), 10000);
        h.viewer.trigger("toggle-metadata");
        QTRY_VERIFY_WITH_TIMEOUT(inspector(h)->window() == h.window, kWait); SETTLES(h, false, "closed from its own window");
        QVERIFY(h.monitor.detachPane("metadata", display));
        QTRY_VERIFY_WITH_TIMEOUT(inspector(h)->window() != h.window, kWait);
        QMetaObject::invokeMethod(inspector(h), "closeRequested");
        QTRY_VERIFY_WITH_TIMEOUT(inspector(h)->window() == h.window, kWait); SETTLES(h, false, "closed by its own button");
    }
    // The bars come and go over the photo; the inspector's text stays where it is, and its column stays filled.
    void theInspectorStaysWhenTheBarsHide() {
        Window h; QVERIFY(start(h));
        h.layout.setVisible("metadata", true); h.viewer.setMetadataVisible(true); QTRY_VERIFY_WITH_TIMEOUT(open(h), 10000); // both, so that the base opens it too
        auto* header = labelled(inspector(h), "Metadata"); QVERIFY(header);
        const auto y = [&] { return header->mapToScene(QPointF()).y(); };
        for (const char* region : {"right", "left"}) {
            QVERIFY(h.layout.move("metadata", region, 0));
            wake(h); QTRY_VERIFY_WITH_TIMEOUT(named(h.window, "topBar")->isVisible() && y() > 48, 10000);
            const qreal awake = y(), bottom = inspector(h)->mapToScene(QPointF(0, inspector(h)->height())).y();
            shot(h, QString("bars-shown-%1").arg(region));
            QVERIFY(barsHidden(h));
            shot(h, QString("bars-hidden-%1").arg(region));
            QCOMPARE(y(), awake); QCOMPARE(inspector(h)->mapToScene(QPointF(0, inspector(h)->height())).y(), bottom);
            auto* column = named(h.window, "metadataBackdrop"); QVERIFY(column && column->isVisible());
            QCOMPARE(QRectF(column->x(), column->y(), column->width(), column->height()), QRectF(inspector(h)->x(), 0, inspector(h)->width(), h.window->height()));
        }
    }
    void longValuesWrapBetweenWords() {
        QCOMPARE(kValue.size(), 60);
        Window h; QVERIFY(start(h));
        h.layout.setVisible("metadata", true); h.viewer.setMetadataVisible(true); QTRY_VERIFY_WITH_TIMEOUT(open(h), 10000);
        for (const int width : {260, 300, 340}) {
            QVERIFY(h.layout.resize("metadata", width)); QTRY_COMPARE_WITH_TIMEOUT(inspector(h)->width(), qreal(width), 10000);
            QQuickItem* value = nullptr; QTRY_VERIFY_WITH_TIMEOUT((value = labelled(inspector(h), kValue)) != nullptr, kWait);
            QTRY_COMPARE_WITH_TIMEOUT(value->width(), qreal(width - 40), 10000); // it follows the pane later, and a line end belongs to one width
            QTRY_VERIFY_WITH_TIMEOUT(value->property("lineCount").toInt() > 1, 10000);
            // The same layout engine, font, width and mode as the item, because an item does not tell where its lines end.
            QTextLayout text(kValue, value->property("font").value<QFont>());
            QTextOption option; option.setWrapMode(QTextOption::WrapMode(value->property("wrapMode").toInt())); text.setTextOption(option);
            text.beginLayout(); QStringList lines;
            for (auto line = text.createLine(); line.isValid(); line = text.createLine()) { line.setLineWidth(value->width()); lines << kValue.mid(line.textStart(), line.textLength()); }
            text.endLayout();
            QCOMPARE(lines.size(), value->property("lineCount").toInt());
            for (int i = 0; i + 1 < lines.size(); ++i) QVERIFY2(lines[i].endsWith(' ') || lines[i + 1].startsWith(' '), qPrintable(QString("%1 px: \"%2\"").arg(width).arg(lines.join("\" / \""))));
            shot(h, QString("wrap-%1").arg(width));
        }
    }
};

QTEST_MAIN(InfoPaneUiTests)
#include "info_pane_ui_tests.moc"
