// D2 (docs/contracts/CAPABILITY.md): Settings > Capabilities, the lines of the metadata inspector and the check of the reference window,
// through the shipped Main.qml with the real service and the real decoder. Monitors, the drive and the display system are made up.
// With GLANCELOT_CAPABILITY_SHOTS set, pictures go to the log as text.
#include "main_thread_warnings.hpp"
#include "ui_test_support.hpp"
#include "capability_service.hpp"
#include <QAccessible>
#include <QBuffer>
#include <QColorSpace>
#include <QDataStream>
#include <QDirIterator>
#include <QFont>
#include <QSignalSpy>
#include <QtMath>
#include <algorithm>
#include <cstdio>

using namespace glancelot;

namespace {
constexpr int kWait = 15000;
const char* const kGroups[] = {"decoder", "colour", "display", "source"};

struct Facts { // what the made-up machine says
    std::atomic_int readOnly{-1}; // -1: couldn't tell
    SecondaryWindowFacts windows{true, true, false};
    QList<DisplayInfo> displays;
    Facts() {
        for (const char* name : {"U2720Q", "XB271HU"}) {
            DisplayInfo info; info.id = QString("ID-") + name; info.name = name; info.model = name; info.colorSpace = displays.isEmpty() ? "Display P3" : "Unknown";
            displays.append(info);
        }
    }
};
struct App : Harness {
    Facts facts;
    std::unique_ptr<CapabilityService> service;
    App() {
        CapabilityService::Options options;
        options.askAfterStartMs = 0; options.askAfterPhotoMs = 0;
        options.lookAtSource = [this](const QString&) {
            detail::SourceFacts found; found.reach = detail::SourceFacts::Reach::Here; found.storage = StorageDeviceType::Ssd;
            if (facts.readOnly >= 0) found.readOnly = facts.readOnly == 1;
            return found;
        };
        options.windowFacts = [this] { return facts.windows; };
        options.displays = [this] { return facts.displays; };
        service = std::make_unique<CapabilityService>(viewer, options);
        engine.rootContext()->setContextProperty("capabilities", service.get());
        if (window) { service->setWindow(window); service->setScreenScope("ID-U2720Q"); }
    }
    ~App() { engine.rootContext()->setContextProperty("capabilities", static_cast<QObject*>(nullptr)); service.reset(); }
    bool decoderAnswered() { return QTest::qWaitFor([&] { return service->support("decoder.jpeg.still") == "supported"; }, kWait); }
};

QObject* settings(Harness& h) { return h.object("settingsDialog"); }
QQuickItem* item(Harness& h, const QString& name) { return named(h.window, name); }
bool shown(Harness& h, const QString& name) { auto* found = item(h, name); return found && found->isVisible(); }
QString textOf(Harness& h, const QString& name) { auto* found = item(h, name); return found ? found->property("text").toString() : QString("(not there)"); }
bool openPage(Harness& h) {
    QMetaObject::invokeMethod(settings(h), "openSection", Q_ARG(QVariant, QString("capabilities")), Q_ARG(QVariant, false));
    return QTest::qWaitFor([&] { // open, and laid out for the size that the window has now
        const auto* page = item(h, "capabilityPage");
        return settings(h)->property("opened").toBool() && page && page->isVisible() && page->width() > 0
            && settings(h)->property("width").toInt() == std::min(800, h.window->width() - 32) && page->width() < settings(h)->property("width").toReal();
    }, kWait);
}
QQuickItem* scroller(QQuickItem* from) {
    for (QQuickItem* at = from->parentItem(); at; at = at->parentItem()) if (at->property("contentY").isValid()) return at;
    return nullptr;
}
bool inside(QQuickItem* what) {
    const QRectF box = what->mapRectToItem(scroller(what), QRectF(0, 0, what->width(), what->height()));
    return box.top() >= -0.5 && (box.bottom() <= scroller(what)->height() + 0.5 || box.height() > scroller(what)->height());
}
QList<QQuickItem*> visibleItems(QQuickItem* root) {
    QList<QQuickItem*> found, pending{root};
    while (!pending.isEmpty()) {
        auto* at = pending.takeFirst();
        if (!at->isVisible()) continue;
        found << at; pending << at->childItems();
    }
    return found;
}
QList<QQuickItem*> rows(Harness& h, const QString& group = {}) { // from top to bottom
    QList<QQuickItem*> found;
    auto* root = group.isEmpty() ? item(h, "capabilityPage") : item(h, "capabilityGroup-" + group);
    for (auto* at : root ? visibleItems(root) : QList<QQuickItem*>()) if (at->objectName().startsWith("capabilityRow-")) found << at;
    std::sort(found.begin(), found.end(), [](QQuickItem* a, QQuickItem* b) { return a->mapToScene(QPointF()).y() < b->mapToScene(QPointF()).y(); });
    return found;
}
QString spoken(QQuickItem* what) { auto* access = QAccessible::queryAccessibleInterface(what); return access ? access->text(QAccessible::Name) : QString(); }
// Text that can't be read to its end, lies past the edge, or lies over another one.
QStringList cutOff(QQuickItem* root) {
    QStringList problems; QList<std::pair<QRectF, QString>> places;
    for (auto* at : visibleItems(root)) {
        const QString text = at->property("text").toString();
        if (!at->inherits("QQuickText") || text.isEmpty()) continue;
        const QRectF box = at->mapRectToItem(root, QRectF(0, 0, at->width(), at->height()));
        if (at->property("truncated").toBool()) problems << "elided: " + text;
        if (at->property("contentWidth").toReal() > at->width() + 1) problems << "wider than its place: " + text;
        if (at->property("contentHeight").toReal() > at->height() + 1) problems << "higher than its place: " + text;
        if (box.left() < -0.5 || box.right() > root->width() + 0.5) problems << "past the edge: " + text;
        for (const auto& [other, what] : places) if (const QRectF both = other.intersected(box); both.width() > 1 && both.height() > 1) problems << "over another: " + text + " / " + what;
        places.append({box, text});
    }
    return problems;
}
// A RAW file with nothing but its preview, a JPEG photo.
QByteArray rawFile(const QColorSpace& profile = {}) {
    QImage image(64, 48, QImage::Format_RGB32); image.fill(QColor(200, 90, 40)); if (profile.isValid()) image.setColorSpace(profile);
    QByteArray jpeg; QBuffer buffer(&jpeg); buffer.open(QIODevice::WriteOnly); image.save(&buffer, "JPEG"); buffer.close();
    if (jpeg.size() < 1024) jpeg.append(QByteArray(1024 - jpeg.size(), '\0'));
    QByteArray tiff; QDataStream out(&tiff, QIODevice::WriteOnly); out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("II", 2); out << quint16(42) << quint32(8) << quint16(2) << quint16(0x201) << quint16(4) << quint32(1) << quint32(38)
        << quint16(0x202) << quint16(4) << quint32(1) << quint32(jpeg.size()) << quint32(0);
    return tiff + jpeg;
}
// A TIFF file with two small grey pages.
QByteArray twoPages() {
    QByteArray bytes; QDataStream out(&bytes, QIODevice::WriteOnly); out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("II", 2); out << quint16(42) << quint32(8);
    constexpr quint32 kEntries = 9, kDirectory = 2 + 12 * kEntries + 4, kPage = kDirectory + 64;
    for (const quint32 at : {8u, 8u + kPage}) {
        out << quint16(kEntries);
        for (const auto& [tag, number] : {std::pair<int, quint32>{256, 8}, {257, 8}, {258, 8}, {259, 1}, {262, 1}, {273, at + kDirectory}, {277, 1}, {278, 8}, {279, 64}})
            out << quint16(tag) << quint16(tag == 273 || tag == 279 ? 4 : 3) << quint32(1) << number;
        out << (at == 8 ? at + kPage : 0u);
        out.writeRawData(QByteArray(64, char(90)).constData(), 64);
    }
    return bytes;
}
void shot(Harness& h, const QString& name) {
    if (qEnvironmentVariableIsEmpty("GLANCELOT_CAPABILITY_SHOTS")) return;
    QTest::qWait(300); // sleep-ok: only for pictures, past the colour transitions
    QByteArray png; QBuffer buffer(&png); buffer.open(QIODevice::WriteOnly); h.window->grabWindow().save(&buffer, "PNG");
    const QByteArray text = png.toBase64();
    std::printf("\nSHOT %s\n", qPrintable(name));
    for (qsizetype i = 0; i < text.size(); i += 3000) std::printf("PNG:%s\n", text.mid(i, 3000).constData());
    std::printf("SHOTEND\n"); std::fflush(stdout);
}
bool showInspector(Harness& h) {
    h.layout.setVisible("metadata", true); h.viewer.setMetadataVisible(true);
    return QTest::qWaitFor([&] { auto* pane = item(h, "metadataHud"); return pane && pane->isVisible() && pane->width() >= 200; }, kWait);
}
QQuickWindow* reference(Harness& h) { return h.window->findChild<QQuickWindow*>("referenceWindow"); }
QString notice(Harness& h) { return h.object("deleteFlow")->property("noticeText").toString(); }
} // namespace

class CapabilityUiTests final : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config;
private slots:
    void initTestCase() {
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        QAccessible::setActive(true);
    }
    void init() {
        config = std::make_unique<QTemporaryDir>(); QVERIFY(config->isValid()); qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8());
        failOnMainThreadWarning(QRegularExpression("\\.qml:\\d+.*(TypeError|ReferenceError|Unable to assign)|(CapabilityPage|MetadataHud)\\.qml:.*[Bb]inding loop"));
    }

    void settingsListAllFourSections() {
        App h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h));
        QVERIFY(h.decoderAnswered()); QVERIFY(openPage(h));
        for (const char* group : kGroups) {
            QVERIFY2(shown(h, QString("capabilityGroup-") + group), group);
            QTRY_COMPARE_WITH_TIMEOUT(rows(h, group).size(), h.service->section(group).size(), kWait);
            QVERIFY(QString(group) == "source" || rows(h, group).size() > 2);
        }
        QCOMPARE(textOf(h, "capabilitySummary-decoder"), h.service->decoderSummary()); QVERIFY(textOf(h, "capabilitySummary-decoder").startsWith("Opens "));
        QCOMPARE(textOf(h, "capabilitySummary-colour"), QString("Colours are shown in sRGB.")); QCOMPARE(textOf(h, "capabilitySummary-source"), QString("No folder is open."));
        // Each row says its state in words, on screen and to a screen reader.
        const auto row = [&](const char* id) { return item(h, QString("capabilityRow-") + id); };
        for (const auto& [id, says] : {std::pair{"decoder.png.still", "PNG: Yes"}, {"decoder.png.animated", "Animated PNG: No. Only the first picture is shown."},
                 {"decoder.raw", "Camera RAW: Partly. RAW files show their embedded preview."}, {"colour.physical", "How exact the monitor's colours are: Unknown. Only a measurement at the monitor can tell."},
                 {"display.ID-U2720Q.colorSpace", "Colour space (U2720Q): Display P3"}, {"display.ID-XB271HU.colorSpace", "Colour space (XB271HU): Unknown. The system doesn't say."}}) {
            QVERIFY2(row(id), id); QCOMPARE(spoken(row(id)), QString(says));
            QString seen; for (auto* at : visibleItems(row(id))) if (at->objectName() == "capabilityAnswer") seen = at->property("text").toString();
            QVERIFY2(!seen.isEmpty() && QString(says).contains(": " + seen), qPrintable(seen));
        }
    }
    // Before the decoder has answered, and in a program without the model.
    void whatIsNotKnownYetSaysSo() {
        Harness plain; QVERIFY(plain.window); plain.window->resize(1180, 780); QVERIFY(activate(plain)); QVERIFY(openPage(plain));
        for (const char* group : kGroups) QCOMPARE(textOf(plain, QString("capabilitySummary-") + group), QString("Not checked yet."));
        QVERIFY(rows(plain).isEmpty());
    }
    void noFixedClaimIsLeft() {
        int files = 0;
        for (const char* folder : {"ui", "src"})
            for (QDirIterator it(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/") + folder, {"*.qml", "*.cpp", "*.hpp"}, QDir::Files, QDirIterator::Subdirectories); it.hasNext();) {
                QFile file(it.next()); QVERIFY(file.open(QIODevice::ReadOnly)); const QString text = QString::fromUtf8(file.readAll()); ++files;
                for (const char* claim : {"SDR in sRGB", "display profile not yet managed"}) QVERIFY2(!text.contains(claim, Qt::CaseInsensitive), qPrintable(file.fileName()));
            }
        QVERIFY(files > 50);
    }
    void theKeyboardReachesEveryLine() {
        Media media(1, QSize(64, 48)); App h; QVERIFY(h.window); QVERIFY(h.decoderAnswered()); QVERIFY(openFolder(h, media));
        for (const qreal scale : {1.0, 2.0}) {
            int headings = 0, tall = 0; QQuickItem* before = nullptr; // the first line of the group before
            h.window->resize(540, 360); h.viewer.setTextScale(scale); QVERIFY(activate(h)); QVERIFY(openPage(h));
            QTRY_VERIFY_WITH_TIMEOUT(h.window->activeFocusItem() && h.window->activeFocusItem()->property("text").toString() == "Capabilities", kWait);
            if (scale > 1) { // the name of a monitor takes more lines than the page has, whatever font the system gives
                const QString id = "capabilityRow-display.ID-XB271HU.refresh"; QTRY_VERIFY_WITH_TIMEOUT(item(h, id), kWait);
                const auto texts = visibleItems(item(h, id));
                const auto label = std::find_if(texts.begin(), texts.end(), [](QQuickItem* at) { return at->property("text").toString().startsWith("Refresh rate"); }); QVERIFY(label != texts.end());
                const int letters = (*label)->property("font").value<QFont>().pixelSize(); QVERIFY(letters > 0); // no line is lower than that
                h.facts.displays[1].model = QStringList(qCeil(scroller(*label)->height() / letters) + 1, "XB271HU").join('\n'); emit h.viewer.displayManager()->displaysChanged();
                QTRY_VERIFY_WITH_TIMEOUT(item(h, id)->height() > scroller(item(h, id))->height(), kWait);
            }
            for (const char* group : kGroups) {
                const auto expected = rows(h, group); QVERIFY(expected.size() > 1);
                const auto here = [&] { return expected.contains(h.window->activeFocusItem()); };
                for (int i = 0; i < 3 && !here(); ++i) QTest::keyClick(h.window, Qt::Key_Tab); // over the sections that follow in the list
                QVERIFY2(here(), group);
                // One step, as a person reads: a line that is higher than the page is scrolled through to its end first.
                const auto step = [&](Qt::Key key) {
                    auto* from = h.window->activeFocusItem(); auto* flick = scroller(from); bool whole = false;
                    for (int i = 0; i < 20 && h.window->activeFocusItem() == from; ++i) {
                        const QRectF box = from->mapRectToItem(flick, QRectF(0, 0, from->width(), from->height())); const qreal at = flick->property("contentY").toReal();
                        whole = key == Qt::Key_Down ? box.bottom() <= flick->height() + 1 : box.top() >= -1;
                        QTest::keyClick(h.window, key);
                        if (h.window->activeFocusItem() == from && flick->property("contentY").toReal() == at) break; // the end of the list
                    }
                    return whole;
                };
                for (qsizetype i = 0; i < expected.size() && h.window->activeFocusItem() != expected[0]; ++i) step(Qt::Key_Up); // Tab comes back to the line left last
                for (qsizetype i = 0; i < expected.size(); ++i) {
                    if (i) QVERIFY2(step(Qt::Key_Down), qPrintable("left before its end was seen: " + expected[i - 1]->objectName()));
                    auto* focus = h.window->activeFocusItem(); tall += expected[i]->height() > scroller(expected[i])->height();
                    QVERIFY2(focus == expected[i], qPrintable(QString("%1 %2: %3").arg(group).arg(i).arg(focus ? focus->objectName() : QString("nothing"))));
                    QTRY_VERIFY2_WITH_TIMEOUT(inside(expected[i]), qPrintable(QString("%1 at %2 %: from %3, %4 high, in a page of %5").arg(expected[i]->objectName()).arg(100 * scale)
                        .arg(expected[i]->mapToItem(scroller(expected[i]), QPointF()).y()).arg(expected[i]->height()).arg(scroller(expected[i])->height())), kWait);
                    QVERIFY(std::count_if(expected.begin(), expected.end(), [](QQuickItem* row) { return row->activeFocusOnTab(); }) == 1); // Tab leaves the group
                    QVERIFY(!spoken(expected[i]).isEmpty());
                }
                const auto where = [&] {
                    auto* at = h.window->activeFocusItem(); auto* flick = at ? scroller(at) : nullptr;
                    return flick ? QString("%1 at %2 %: on %3, from %4, %5 high, in a page of %6 at %7 of %8").arg(group).arg(100 * scale).arg(at->objectName()).arg(at->mapToItem(flick, QPointF()).y())
                        .arg(at->height()).arg(flick->height()).arg(flick->property("contentY").toReal()).arg(flick->property("contentHeight").toReal()) : QString(group) + ": no line";
                };
                step(Qt::Key_Down); QVERIFY2(h.window->activeFocusItem() == expected.last(), qPrintable(where())); // the end
                step(Qt::Key_Up); QVERIFY2(h.window->activeFocusItem() == expected[expected.size() - 2], qPrintable(where()));

                // Back to the first line: its heading and summary come along where all of it fits.
                for (qsizetype i = 0; i < expected.size() && h.window->activeFocusItem() != expected[0]; ++i) step(Qt::Key_Up);
                QVERIFY(h.window->activeFocusItem() == expected[0]);
                auto* heading = item(h, QString("capabilityHeading-") + group); auto* flick = scroller(expected[0]); QVERIFY(heading && flick);
                const auto top = [&] { return heading->mapToItem(flick, QPointF()).y(); };
                const qreal together = expected[0]->mapToItem(heading, QPointF(0, expected[0]->height())).y();
                if (together + 20 <= flick->height()) { ++headings; QTRY_VERIFY2_WITH_TIMEOUT(top() >= -0.5 && inside(expected[0]), qPrintable(QString("%1 at %2 %: heading at %3").arg(group).arg(100 * scale).arg(top())), kWait); }

                // Shift+Tab goes to the group before, and Tab comes back.
                if (before) {
                    QTest::keyClick(h.window, Qt::Key_Backtab, Qt::ShiftModifier); QVERIFY2(h.window->activeFocusItem() == before, group);
                    QTRY_VERIFY_WITH_TIMEOUT(inside(before), kWait);
                    QTest::keyClick(h.window, Qt::Key_Tab); QVERIFY2(h.window->activeFocusItem() == expected[0], group);
                }
                before = expected[0];
            }
            QVERIFY(headings > 0 || scale > 1); QVERIFY(tall > 0 || scale < 2); // or this proved nothing
            QVERIFY(QMetaObject::invokeMethod(settings(h), "close")); QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "modalOpen"), kWait);
        }
    }
    void aNewFactKeepsTheFocus() {
        App h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h)); QVERIFY(h.decoderAnswered()); QVERIFY(openPage(h));
        const QPointer<QQuickItem> row = item(h, "capabilityRow-display.ID-XB271HU.refresh"); QVERIFY(row); row->forceActiveFocus(Qt::TabFocusReason);
        h.facts.displays[1].refreshRate = 144; emit h.viewer.displayManager()->displaysChanged();
        QTRY_COMPARE_WITH_TIMEOUT(spoken(item(h, "capabilityRow-display.ID-XB271HU.refresh")), QString("Refresh rate (XB271HU): 144 Hz"), kWait);
        QVERIFY2(row && row->hasActiveFocus(), "the line was built anew");
    }
    void theSearchFindsALine() {
        App h; QVERIFY(h.window); h.window->resize(1280, 800); QVERIFY(activate(h)); QVERIFY(h.decoderAnswered()); QVERIFY(openPage(h));
        auto* search = item(h, "settingsSearch"); QVERIFY(search);
        const auto matches = [&] { QVariant result; QMetaObject::invokeMethod(settings(h), "sectionMatches", Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, QString("capabilities"))); return result.toBool(); };
        const auto show = [&](const char* query) { search->setProperty("text", QString(query)); settings(h)->setProperty("section", "capabilities"); };
        const auto all = rows(h).size();
        show("camera raw"); QVERIFY(matches());
        QTRY_COMPARE_WITH_TIMEOUT(rows(h).size(), 1, kWait); QCOMPARE(rows(h).first()->objectName(), QString("capabilityRow-decoder.raw"));
        QVERIFY(!shown(h, "capabilityGroup-display"));
        for (const char* query : {"capabilities", "Capab", "cpb"}) { show(query); QVERIFY2(matches(), query); QTRY_COMPARE_WITH_TIMEOUT(rows(h).size(), all, kWait); } // the last one: letters in order
        for (const char* query : {"refresh", "HDR", "webp", "open folder", "sRGB"}) { show(query); QVERIFY2(matches(), query); QTRY_VERIFY2_WITH_TIMEOUT(!visibleItems(item(h, "capabilityPage")).isEmpty(), query, kWait); }
        show("wheel zoom"); QVERIFY(!matches());
    }
    void nothingIsCutOff_data() {
        QTest::addColumn<QSize>("size"); QTest::addColumn<qreal>("scale"); QTest::addColumn<QString>("mode"); QTest::addColumn<bool>("rtl");
        for (const QSize size : {QSize(1280, 800), QSize(540, 360)}) for (const qreal scale : {1.0, 2.0}) for (const char* mode : {"dark", "light"})
            QTest::addRow("%dx%d-%d-%s", size.width(), size.height(), int(scale * 100), mode) << size << scale << QString(mode) << false;
        QTest::newRow("1280x800-100-light-rtl") << QSize(1280, 800) << 1.0 << QString("light") << true;
        QTest::newRow("540x360-200-dark-rtl") << QSize(540, 360) << 2.0 << QString("dark") << true;
    }
    void nothingIsCutOff() {
        QFETCH(QSize, size); QFETCH(qreal, scale); QFETCH(QString, mode); QFETCH(bool, rtl);
        static std::unique_ptr<QTemporaryDir> kept; static std::unique_ptr<Media> media; static std::unique_ptr<App> shared;
        const QString name = QString::fromLatin1(QTest::currentDataTag());
        const auto done = qScopeGuard([&] {
            QGuiApplication::setLayoutDirection(Qt::LeftToRight);
            if (name == "540x360-200-dark-rtl" || QTest::currentTestFailed()) { shared.reset(); media.reset(); kept.reset(); }
        });
        if (!shared) {
            kept = std::move(config); media = std::make_unique<Media>(1, QSize(1200, 800)); shared = std::make_unique<App>(); QVERIFY(shared->window);
            shared->facts.readOnly = 1; shared->facts.displays[0].colorSpace = "Adobe RGB (1998), measured by the maker for print work at 120 nits"; // wider than a narrow page
            QVERIFY(activate(*shared)); QVERIFY(openFolder(*shared, *media)); QVERIFY(shared->decoderAnswered());
            emit shared->viewer.displayManager()->displaysChanged();
            QTRY_COMPARE_WITH_TIMEOUT(shared->service->sourceReadOnly(), QString("yes"), kWait);
        }
        App& h = *shared;
        QGuiApplication::setLayoutDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
        h.window->resize(size); h.theme.setMode(mode); h.viewer.setTextScale(scale);
        if (size.width() >= 720) { // a smaller window has no room for the inspector beside the photo
            QVERIFY(showInspector(h));
            QTRY_VERIFY_WITH_TIMEOUT(shown(h, "metadataShownAs") && shown(h, "metadataReadOnly"), kWait);
            QTRY_VERIFY2_WITH_TIMEOUT(cutOff(item(h, "metadataShownAs")).isEmpty(), qPrintable(cutOff(item(h, "metadataShownAs")).join('\n')), kWait);
            shot(h, "inspector-" + name);
            h.viewer.setMetadataVisible(false); h.layout.setVisible("metadata", false);
        }
        QVERIFY(openPage(h));
        auto* page = item(h, "capabilityPage");
        QTRY_VERIFY2_WITH_TIMEOUT(cutOff(page).isEmpty(), qPrintable(cutOff(page).join('\n')), kWait);
        auto* wide = item(h, "capabilityRow-decoder.raw"); QVERIFY(wide);
        QQuickItem* answer = nullptr; for (auto* at : visibleItems(wide)) if (at->objectName() == "capabilityAnswer") answer = at;
        QVERIFY(answer);
        const qreal middle = answer->mapToItem(wide, QPointF(answer->width() / 2, 0)).x(); // at the end of the line, or under its name at the start
        const bool atTheEnd = !page->property("narrow").toBool();
        QVERIFY2((middle > wide->width() / 2) == (atTheEnd != rtl), qPrintable(QString("%1 of %2").arg(middle).arg(wide->width())));
        auto* flick = scroller(page); const qreal more = std::max(0.0, flick->property("contentHeight").toReal() - flick->height());
        flick->setProperty("contentY", 0); shot(h, "settings-" + name + "-1");
        if (more > 0) { flick->setProperty("contentY", std::min(more, flick->height())); shot(h, "settings-" + name + "-2"); flick->setProperty("contentY", more); shot(h, "settings-" + name + "-3"); }
        QVERIFY(QMetaObject::invokeMethod(settings(h), "close")); QTRY_VERIFY_WITH_TIMEOUT(!flag(h, "modalOpen"), kWait);
    }

    void theInspectorSaysHowThePhotoIsShown() {
        Media media(2, QSize(64, 48));
        { QImage tagged(64, 48, QImage::Format_RGB32); tagged.fill(Qt::red); tagged.setColorSpace(QColorSpace(QColorSpace::DisplayP3)); QVERIFY(tagged.save(media.path(1))); }
        App h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h)); QVERIFY(showInspector(h));
        QVERIFY(!shown(h, "metadataShownAs")); // no photo yet
        QVERIFY(openFolder(h, media));
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "metadataShownAs"), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(textOf(h, "metadataDetail"), QString("Shown in full detail."), kWait);
        QCOMPARE(textOf(h, "metadataColours"), QString("It has no colour profile, so sRGB is assumed. Colours are shown in sRGB."));
        QCOMPARE(textOf(h, "metadataBitDepth"), QString("Bits per colour: unknown"));
        QMetaObject::invokeMethod(h.window, "wakeHud"); QVERIFY(h.window->property("hudVisible").toBool());
        QCOMPARE(h.viewer.status(), QString()); QVERIFY(!shown(h, "statusToast")); // all is as expected, so nothing lies over the photo
        h.viewer.next();
        QTRY_COMPARE_WITH_TIMEOUT(textOf(h, "metadataColours"), QString("Converted from its colour profile. Colours are shown in sRGB."), kWait);
    }
    void aRawPhotoSaysThatItIsAPreview() {
        QTemporaryDir media; QVERIFY(media.isValid() && QDir(media.path()).mkdir("sub")); const auto path = [&](const QString& name) { return media.filePath(name); };
        const auto write = [&](const QString& name, const QByteArray& bytes) { QFile file(path(name)); return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(); };
        QImage large(2400, 1600, QImage::Format_RGB32); large.fill(Qt::darkGreen);
        QVERIFY(write("a.dng", rawFile()) && write("b.dng", rawFile(QColorSpace(QColorSpace::DisplayP3))) && large.save(path("c.jpg"), "JPEG"));
        App h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        const auto shows = [&](const QString& name) { return h.viewer.fileName() == name && h.viewer.imageReady() && !h.viewer.navigating(); };
        const auto words = [&] { return item(h, "statusToast")->childItems().constFirst()->property("text").toString(); };
        const auto pill = [&] { QMetaObject::invokeMethod(h.window, "wakeHud"); return shown(h, "statusToast") ? words() : QString("(no pill)"); };
        const auto bar = [&] { return textOf(h, "gridSummary"); };
        QStringList early; QObject scope; connect(&h.viewer, &ViewerController::stateChanged, &scope, [&] { if (h.viewer.fileName() == "c.jpg") early << words(); });

        // The photo: without a colour profile, with one, and from the cache.
        h.viewer.open(path("a.dng")); QTRY_VERIFY_WITH_TIMEOUT(shows("a.dng") && h.viewer.fileCount() == 3, kWait);
        QCOMPARE(pill(), QString("RAW preview")); QCOMPARE(h.service->item("colour.source").value("value").toString(), QString("sRGB"));
        h.viewer.next(); QTRY_VERIFY_WITH_TIMEOUT(shows("b.dng"), kWait);
        QCOMPARE(pill(), QString("RAW preview")); QCOMPARE(h.service->item("colour.source").value("value").toString(), QString("profile"));
        h.viewer.next(); QTRY_VERIFY_WITH_TIMEOUT(shows("c.jpg") && h.viewer.imageFinal(), kWait);
        QVERIFY(h.viewer.imageTier() != "preview"); QCOMPARE(pill(), QString("(no pill)")); QVERIFY(!early.isEmpty()); QVERIFY2(early.filter("RAW").isEmpty(), qPrintable(early.join('\n'))); // nor on the way, when a smaller step shows first
        for (const char* name : {"b.dng", "a.dng"}) { h.viewer.previous(); QTRY_VERIFY_WITH_TIMEOUT(shows(name), kWait); }
        QVERIFY(h.viewer.isLastDecodeCacheHit()); QCOMPARE(pill(), QString("RAW preview"));

        // A message comes after it, and what others read from the viewer is the message alone.
        QVERIFY(h.viewer.copyFilePath()); QCOMPARE(pill(), QString("RAW preview · Copied path to clipboard."));
        QVERIFY(!h.viewer.setBinding("next", "Escape")); // Settings shows this status beside the shortcut
        QVERIFY2(h.viewer.status().startsWith("That shortcut is invalid"), qPrintable(h.viewer.status()));

        // The grid covers the photo. Its keys count once the listing is in, the cursor is on the photo, the grid has the
        // keyboard, and it won't place the cursor once more: it lists the folder again for the Both view.
        const auto settled = [&] { return !h.fileGrid.loading() && h.fileGrid.count() == 4 && h.fileGrid.cursorRow() == h.fileGrid.rowOf(path("a.dng")) && item(h, "photoGridView")->hasActiveFocus()
            && !item(h, "photoGrid")->property("placeCursor").toBool(); };
        const auto grid = [&] { return QString("loading %1, %2 rows, cursor %3, photo %4, keys %5, still to place %6").arg(h.fileGrid.loading()).arg(h.fileGrid.count()).arg(h.fileGrid.cursorRow())
            .arg(h.fileGrid.rowOf(path("a.dng"))).arg(item(h, "photoGridView")->hasActiveFocus()).arg(item(h, "photoGrid")->property("placeCursor").toBool()); };
        h.viewer.trigger("view-grid"); QTRY_VERIFY2_WITH_TIMEOUT(flag(h, "gridMode") && settled(), qPrintable(grid()), kWait);
        QVERIFY(h.viewer.imageReady() && h.viewer.imageTier() == "preview"); QVERIFY2(!bar().contains("RAW"), qPrintable(bar())); QCOMPARE(pill(), QString("(no pill)"));

        // Both: only while the preview shows that photo.
        h.viewer.trigger("view-combined"); QTRY_VERIFY2_WITH_TIMEOUT(flag(h, "combinedMode") && settled(), qPrintable(grid()), kWait);
        const auto state = [&] { return h.window->property("previewState").toString(); };
        QTest::keyClick(h.window, Qt::Key_Home); QTRY_COMPARE_WITH_TIMEOUT(state(), QString("folder"), kWait);
        QVERIFY(h.viewer.imageReady()); QVERIFY2(!bar().contains("RAW"), qPrintable(bar()));
        QTest::keyClick(h.window, Qt::Key_Right); QTRY_VERIFY_WITH_TIMEOUT(shows("a.dng") && state().isEmpty(), kWait);
        QVERIFY2(bar().startsWith("RAW preview · "), qPrintable(bar()));
    }
    // C3: "this photo" is none of those that are compared, or one of several. A pane says itself that it shows a RAW file's preview.
    void comparedPhotosSayWhatTheyShow() {
        QTemporaryDir media; QVERIFY(media.isValid()); const auto path = [&](const QString& name) { return media.filePath(name); };
        { QFile file(path("a.dng")); QVERIFY(file.open(QIODevice::WriteOnly)); const QByteArray bytes = rawFile(); QCOMPARE(file.write(bytes), bytes.size()); }
        for (const char* name : {"b.png", "c.png"}) { QImage image(600, 400, QImage::Format_RGB32); image.fill(Qt::darkGreen); QVERIFY(image.save(path(name))); }
        App h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h));
        h.viewer.open(path("c.png")); QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && h.viewer.fileCount() == 3, kWait);
        const auto colours = [&] { return h.service->item("colour.source").value("value").toString(); };
        QCOMPARE(colours(), QString("sRGB"));
        QMetaObject::invokeMethod(h.object("compareFlow"), "begin", Q_ARG(QVariant, QStringList({path("a.dng"), path("b.png")})));
        const auto pane = [&](int index) { return item(h, QString("comparePane-%1").arg(index)); };
        const auto tier = [&](int index) -> QString {
            for (auto* at : visibleItems(pane(index))) if (at->objectName() == "compareTier") return at->property("text").toString();
            return {};
        };
        QTRY_VERIFY_WITH_TIMEOUT(flag(h, "comparing") && tier(0) == "RAW preview", kWait);
        auto* access = QAccessible::queryAccessibleInterface(pane(0)); QVERIFY(access);
        QVERIFY2(access->text(QAccessible::Description).contains("preview inside the file"), qPrintable(access->text(QAccessible::Description)));
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.compare()->property("candidates").toList().value(1).toMap()["state"].toString() == "ready", kWait); QCOMPARE(tier(1), QString());
        QCOMPARE(colours(), QString());
        QMetaObject::invokeMethod(h.viewer.compare(), "end"); QTRY_COMPARE_WITH_TIMEOUT(colours(), QString("sRGB"), kWait);
    }
    void theColoursAreThoseOfTheFirstPage() {
        Media media(1, QSize(64, 48)); const QString path = QFileInfo(media.path(0)).dir().filePath("pages.tif");
        { QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); const QByteArray bytes = twoPages(); QCOMPARE(file.write(bytes), bytes.size()); }
        App h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h)); QVERIFY(showInspector(h));
        h.viewer.open(path);
        QTRY_COMPARE_WITH_TIMEOUT(h.viewer.animationController()->frameCount(), 2, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(textOf(h, "metadataColours"), QString("First page: It has no colour profile, so sRGB is assumed. Colours are shown in sRGB."), kWait);
    }
    void readOnlyIsShownOnlyWhenItIsSure() {
        Media media(1, QSize(64, 48)); App h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(activate(h)); QVERIFY(showInspector(h)); QVERIFY(openFolder(h, media));
        auto& scheduler = IoScheduler::instance();
        for (const auto& [fact, says] : {std::pair{-1, "unknown"}, {0, "no"}, {1, "yes"}, {-1, "unknown"}}) {
            h.facts.readOnly = fact; emit scheduler.profileChanged(scheduler.profile()); // look again
            QTRY_COMPARE_WITH_TIMEOUT(h.service->sourceReadOnly(), QString(says), kWait);
            QTRY_COMPARE_WITH_TIMEOUT(shown(h, "metadataReadOnly"), fact == 1, kWait);
        }
    }

    // ---- the reference window

    void noSecondWindowNoPin() {
        Media media(1, QSize(64, 48)); App h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(openFolder(h, media)); QVERIFY(activate(h)); focusCanvas(h);
        h.facts.windows.multipleWindows = false; emit h.viewer.displayManager()->displaysChanged();
        QCOMPARE(h.service->referenceWindow(), QString("unsupported"));
        const auto bytes = h.viewer.displayManager()->retainedImageBytes(); const auto key = h.viewer.image().cacheKey(); const auto mode = h.viewer.displayManager()->presentationModeString();
        QSignalSpy pinned(&h.viewer, &ViewerController::referenceChanged);
        h.viewer.trigger("reference-pin");
        QTRY_COMPARE_WITH_TIMEOUT(notice(h), QString("This display system can't show a second window, so the reference photo can't open."), kWait);
        QCOMPARE(pinned.count(), 0); QVERIFY(h.viewer.referenceName().isEmpty()); QVERIFY(!reference(h)->isVisible());
        QCOMPARE(h.viewer.displayManager()->retainedImageBytes(), bytes); QCOMPARE(h.viewer.image().cacheKey(), key); QCOMPARE(h.viewer.displayManager()->presentationModeString(), mode);
        h.facts.windows.multipleWindows = true; emit h.viewer.displayManager()->displaysChanged(); // and it does open where it can
        h.viewer.trigger("reference-pin"); QTRY_VERIFY_WITH_TIMEOUT(reference(h)->isVisible(), kWait);
    }
    void aWindowThatNeverAppearsIsGivenUp() {
        Media media(1, QSize(64, 48)); App h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(openFolder(h, media)); QVERIFY(activate(h)); focusCanvas(h);
        const auto bytes = h.viewer.displayManager()->retainedImageBytes(); const auto key = h.viewer.image().cacheKey();
        auto* window = reference(h); QVERIFY(window); int hidden = 0;
        const auto hide = connect(window, &QWindow::visibleChanged, this, [&](bool visible) { if (visible) { ++hidden; window->setVisible(false); } }, Qt::QueuedConnection);
        h.viewer.trigger("reference-pin"); QCOMPARE(h.viewer.referenceName(), QString("p1.png")); // pinned
        QTRY_VERIFY_WITH_TIMEOUT(hidden > 0 && window->visibility() == QWindow::Hidden, kWait); QCOMPARE(h.viewer.referenceName(), QString("p1.png")); // and nobody sees it
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.referenceName().isEmpty(), kWait);
        QCOMPARE(notice(h), QString("The reference window couldn't open on this display system."));
        QCOMPARE(h.service->referenceWindow(), QString("unsupported")); QCOMPARE(h.viewer.displayManager()->retainedImageBytes(), bytes); QCOMPARE(h.viewer.image().cacheKey(), key);
        emit h.viewer.displayManager()->displaysChanged(); QCOMPARE(h.service->referenceWindow(), QString("unsupported"));
        disconnect(hide);
    }
    void aWindowThatIsThereStays() {
        Media media(1, QSize(64, 48)); App h; QVERIFY(h.window); h.window->resize(1180, 780); QVERIFY(openFolder(h, media)); QVERIFY(activate(h)); focusCanvas(h);
        h.viewer.trigger("reference-pin"); QTRY_VERIFY_WITH_TIMEOUT(reference(h)->isVisible(), kWait);
        QObject* timer = nullptr; for (QObject* child : reference(h)->findChildren<QObject*>()) if (child->inherits("QQmlTimer") && child->property("interval").toInt() == kReferenceWindowExposeDeadlineMs) timer = child;
        QVERIFY(timer); QTRY_VERIFY_WITH_TIMEOUT(!timer->property("running").toBool(), kWait); // the check has been made
        QCOMPARE(h.viewer.referenceName(), QString("p1.png")); QVERIFY(reference(h)->isVisible()); QCOMPARE(h.service->referenceWindow(), QString("supported"));
    }
};
QTEST_MAIN(CapabilityUiTests)
#include "capability_ui_tests.moc"
