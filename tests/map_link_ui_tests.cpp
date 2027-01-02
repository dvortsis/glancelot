// F3 (F072): the position of a photo on a map, through the shipped Main.qml with the real decoder. No browser ever opens: a fake opener
// stands in its place before the first window and records every address. One window for all tests.
#include "main_thread_warnings.hpp"
#include "ui_test_support.hpp"
#include "about_links.hpp"
#include "fs_monitor.hpp"
#include "glancelot/settings_file.hpp"
#include "map_link.hpp"
#include "metadata_inspector_test_support.hpp"
#include "metadata_payload.hpp"
#include <QJsonObject>
#include <QMutex>
#include <QWaitCondition>
#include <memory>

namespace mf = metadata_files;

namespace {
constexpr int kWait = 15000;
QStringList opened;       // what the program handed to the browser
bool browserWorks = true;

// Holds each read of a photo's details for as long as a test wants.
struct Gate {
    QMutex mutex;
    QWaitCondition changed;
    bool closed = false;
    void pass() { QMutexLocker lock(&mutex); while (closed) changed.wait(&mutex); }
    void set(bool close) { QMutexLocker lock(&mutex); closed = close; changed.wakeAll(); }
};
// Degrees as a camera writes them, in millionths; no letter leaves that tag out.
QList<mf::Entry> place(const QByteArray& north, quint32 latitude, const QByteArray& east, quint32 longitude) {
    QList<mf::Entry> tags;
    if (!north.isEmpty()) tags << mf::text(1, north);
    tags << mf::ratio(2, {latitude, 1000000, 0, 1, 0, 1});
    if (!east.isEmpty()) tags << mf::text(3, east);
    return tags << mf::ratio(4, {longitude, 1000000, 0, 1, 0, 1});
}
QByteArray photo(const QList<mf::Entry>& gps) { return mf::jpeg(mf::exifSegment(mf::tiff(mf::mainTags(), {}, gps))); }
glancelot::MetadataRecord parsed(const QByteArray& bytes) {
    glancelot::MetadataRecord record; record.valid = true;
    glancelot::detail::parseMetadataHeader(bytes, record);
    return record;
}
const QString kTower = QStringLiteral("48.858370, 2.294481");
const QString kTowerMap = QStringLiteral("https://www.openstreetmap.org/?mlat=48.858370&mlon=2.294481#map=15/48.858370/2.294481");
const QString kOperaMap = QStringLiteral("https://www.openstreetmap.org/?mlat=-33.856784&mlon=-70.215297#map=15/-33.856784/-70.215297");

QList<QQuickItem*> below(QQuickItem* root) {
    QList<QQuickItem*> found, pending{root};
    while (!pending.isEmpty()) { auto* at = pending.takeFirst(); if (!at->isVisible()) continue; found << at; pending << at->childItems(); }
    return found;
}
// Text that can't be read to its end, or lies past the edge.
QStringList cutOff(QQuickItem* root) {
    QStringList problems;
    for (auto* at : below(root)) {
        const QString text = at->property("text").toString();
        if (!at->inherits("QQuickText") || text.isEmpty()) continue;
        const QRectF box = at->mapRectToItem(root, QRectF(0, 0, at->width(), at->height()));
        if (at->property("truncated").toBool()) problems << "elided: " + text;
        if (at->property("contentWidth").toReal() > at->width() + 1) problems << "wider than its place: " + text;
        if (at->property("contentHeight").toReal() > at->height() + 1) problems << "higher than its place: " + text;
        if (box.left() < -0.5 || box.right() > root->width() + 0.5) problems << "past the edge: " + text;
    }
    return problems;
}
} // namespace

class MapLinkUiTests final : public QObject {
    Q_OBJECT
    QTemporaryDir config, dir;
    std::shared_ptr<Gate> gate = std::make_shared<Gate>();
    std::unique_ptr<Harness> h;
    static constexpr int kPhotos = 5;

    QString path(const QString& name) const { return dir.filePath("photos/" + name); }
    QObject* flow() const { return h->object("mapFlow"); }
    QObject* question() const { return h->object("mapQuestion"); }
    MapLink* links() const { return qobject_cast<MapLink*>(flow()->property("links").value<QObject*>()); }
    QQuickItem* item(const QString& name) const { return named(h->window, name); }
    QString notice() const { return h->object("deleteFlow")->property("noticeText").toString(); }
    QString message() const { return h->window->property("splitMessage").toString(); }
    void clearTexts() { h->object("deleteFlow")->setProperty("noticeText", QString()); h->window->setProperty("splitMessage", QString()); }
    QString ask(const char* function, const QString& id) const {
        QVariant answer; QMetaObject::invokeMethod(h->window, function, Q_RETURN_ARG(QVariant, answer), Q_ARG(QVariant, id)); return answer.toString();
    }
    void run(const QString& id) { QMetaObject::invokeMethod(h->window, "invoke", Q_ARG(QVariant, id)); }
    bool asking(bool open) const { return QTest::qWaitFor([&] { return question()->property(open ? "opened" : "visible").toBool() == open; }, kWait); }
    bool open(const QString& name) {
        const auto there = [&] { return h->viewer.filePath() == path(name) && h->viewer.imageReady() && !h->viewer.loading() && h->viewer.fileCount() == kPhotos
            && h->viewer.metadataModel()->filePath() == path(name) && !h->viewer.metadataModel()->loading(); };
        if (there()) return true; // opening it again would only begin later
        h->viewer.open(path(name));
        return QTest::qWaitFor(there, kWait);
    }
    bool showPanel() {
        h->layout.setVisible("metadata", true); h->viewer.setMetadataVisible(true);
        return QTest::qWaitFor([&] { auto* hud = item("metadataHud"); return hud && hud->isVisible() && hud->width() >= 200; }, kWait);
    }
    QQuickWindow* infoWindow() const {
        for (auto* window : QGuiApplication::topLevelWindows()) if (window->objectName() == "detached-metadata" && window->isVisible()) return qobject_cast<QQuickWindow*>(window);
        return nullptr;
    }
    // Once it stays in its place for two frames.
    bool click(QQuickWindow* window, const QString& name) {
        QSignalSpy frames(window, &QQuickWindow::frameSwapped);
        QPoint at; int still = 0;
        if (!QTest::qWaitFor([&] {
                if (frames.isEmpty()) { window->update(); return false; }
                frames.clear();
                auto* found = named(window, name);
                const QPoint now = found ? sceneCenter(found) : QPoint();
                still = found && found->isVisible() && found->isEnabled() && now == at ? still + 1 : 0;
                at = now;
                return still >= 2;
            }, kWait)) return false;
        QTest::mouseClick(window, Qt::LeftButton, {}, at);
        return true;
    }
    bool agree() { links()->setAsks(false); return !MapLink::asksNow(); }
private slots:
    void initTestCase() {
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        AboutLinks::setUrlOpener([](const QUrl& url) { opened << url.toString(QUrl::FullyEncoded); return browserWorks; });
        QVERIFY(config.isValid() && dir.isValid() && QDir(dir.path()).mkdir("photos")); qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        QVERIFY(mf::write(path("a tower.jpg"), photo(place("N", 48858370, "E", 2294481))));
        QVERIFY(mf::write(path("b south-west.jpg"), photo(place("S", 33856784, "W", 70215297))));
        QVERIFY(mf::write(path("c none.jpg"), photo({})));
        QVERIFY(mf::write(path("d partial.jpg"), photo(place("N", 48858370, "", 2294481))));
        QVERIFY(mf::write(path("e zero.jpg"), photo(place("N", 0, "E", 0))));
        fs_watch::ControllerTestHooks hooks;
        hooks.beforeMetadataParse = [gate = gate](const QString&) { gate->pass(); };
        const auto* const before = fs_watch::controllerTestHooks;
        fs_watch::controllerTestHooks = &hooks; // the controller copies them
        h = std::make_unique<Harness>();
        fs_watch::controllerTestHooks = before;
        QVERIFY(h->window && flow() && question() && links()); h->viewer.setFilmstripVisible(false);
    }
    void init() {
        failOnMainThreadWarning(QRegularExpression("\\.qml:\\d+.*(TypeError|ReferenceError|Unable to assign)|(MapFlow|MetadataHud|SettingsDialog)\\.qml:.*[Bb]inding loop"));
        h->window->resize(1180, 780); QVERIFY(activate(*h));
        links()->refresh(); links()->setAsks(true); QVERIFY(MapLink::asksNow()); // as on the first day
        h->viewer.trigger("view-preview"); QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "gridMode"), kWait);
        QVERIFY(open("a tower.jpg")); focusCanvas(*h);
        opened.clear(); browserWorks = true; clearTexts(); QGuiApplication::clipboard()->setText("before");
    }
    void cleanup() {
        gate->set(false);
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        QGuiApplication::setLayoutDirection(Qt::LeftToRight);
        h->viewer.setTextScale(1.0);
        QMetaObject::invokeMethod(question(), "close"); QMetaObject::invokeMethod(h->object("settingsDialog"), "close"); closeMenu(h->object("canvasContextMenu"));
        if (infoWindow()) h->viewer.trigger("toggle-metadata");
        QTRY_VERIFY_WITH_TIMEOUT(!infoWindow() && !flag(*h, "modalOpen"), kWait);
    }
    void cleanupTestCase() { AboutLinks::setUrlOpener({}); h.reset(); }

    // ---- what counts as a position, and what goes out of it ----
    void aPosition_data() {
        QTest::addColumn<QByteArray>("file"); QTest::addColumn<QString>("problem"); QTest::addColumn<QString>("coordinates"); QTest::addColumn<QString>("address");
        const auto camera = [](const QList<mf::Entry>& gps) { return mf::tiff(mf::mainTags(), {}, gps); };
        QTest::newRow("north and east") << camera(place("N", 48858370, "E", 2294481)) << "" << kTower << kTowerMap;
        QTest::newRow("south and west") << camera(place("S", 33856784, "W", 70215297)) << "" << "-33.856784, -70.215297" << kOperaMap;
        QTest::newRow("CR3") << mf::cr3(mf::mainTags(), mf::exifTags(), place("N", 48858370, "E", 2294481)) << "" << kTower << kTowerMap;
        QTest::newRow("RAF") << mf::raf(photo(place("N", 48858370, "E", 2294481))) << "" << kTower << kTowerMap;
        QTest::newRow("on the equator") << camera(place("N", 0, "E", 2294481)) << "" << "0.000000, 2.294481" << "https://www.openstreetmap.org/?mlat=0.000000&mlon=2.294481#map=15/0.000000/2.294481";
        QTest::newRow("nothing") << camera({}) << "none" << "" << "";
        QTest::newRow("without north or south") << camera(place("", 48858370, "E", 2294481)) << "partial" << "" << "";
        QTest::newRow("without east or west") << camera(place("N", 48858370, "", 2294481)) << "partial" << "" << "";
        QTest::newRow("another letter") << camera(place("N", 48858370, "Q", 2294481)) << "partial" << "" << "";
        QTest::newRow("one number") << camera(place("N", 48858370, "E", 2294481).first(2)) << "partial" << "" << "";
        QTest::newRow("no place on earth") << camera(place("N", 95000000, "E", 2294481)) << "partial" << "" << "";
        QTest::newRow("a part without a value") << camera({mf::text(1, "N"), mf::ratio(2, {0, 0, 0, 0, 0, 0}), mf::text(3, "E"), mf::ratio(4, {0, 0, 0, 0, 0, 0})}) << "none" << "" << "";
        QTest::newRow("zero") << camera(place("N", 0, "E", 0)) << "zero" << "" << "";
        QTest::newRow("zero, south and west") << camera(place("S", 0, "W", 0)) << "zero" << "" << "";
    }
    void aPosition() {
        QFETCH(QByteArray, file); QFETCH(QString, problem); QFETCH(QString, coordinates); QFETCH(QString, address);
        MetadataModel details; details.setRecord(parsed(file));
        for (const auto language : {QLocale::English, QLocale::German, QLocale::Arabic}) { // some write a comma, or other digits
            QLocale::setDefault(QLocale(language)); opened.clear(); QGuiApplication::clipboard()->setText("before");
            const MapLink link;
            QCOMPARE(link.problem(&details), problem); QCOMPARE(link.coordinates(&details), coordinates);
            QCOMPARE(link.copy(&details), problem.isEmpty()); QCOMPARE(QGuiApplication::clipboard()->text(), problem.isEmpty() ? coordinates : QString("before"));
            QVERIFY(opened.isEmpty());
            QCOMPARE(link.open(&details), problem.isEmpty()); QCOMPARE(opened, problem.isEmpty() ? QStringList{address} : QStringList());
        }
        QCOMPARE(MapLink().problem(nullptr), QString("none"));
    }

    // ---- the question ----
    void nothingOpensBeforeTheAnswer() {
        run("show-on-map"); QVERIFY(asking(true)); QVERIFY(opened.isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(item("mapQuestionCancel")->hasActiveFocus(), kWait); // the safe answer
        const QString text = item("mapQuestionText")->property("text").toString();
        for (const QString& part : {QString("www.openstreetmap.org"), QString("a tower.jpg"), kTower}) QVERIFY2(text.contains(part), qPrintable(text));
        QVERIFY(flag(*h, "modalOpen"));
        QTest::keyClick(h->window, Qt::Key_Escape); QVERIFY(asking(false));
        QTRY_VERIFY_WITH_TIMEOUT(h->canvas()->hasActiveFocus(), kWait);
        QVERIFY(opened.isEmpty()); QVERIFY(MapLink::asksNow());
        run("show-on-map"); QVERIFY(asking(true)); QVERIFY(click(h->window, "mapQuestionCancel")); QVERIFY(asking(false)); // it asks again
        QVERIFY(opened.isEmpty()); QVERIFY(MapLink::asksNow());
        run("show-on-map"); QVERIFY(asking(true)); QVERIFY(click(h->window, "mapQuestionOpen")); QVERIFY(asking(false));
        QCOMPARE(opened, QStringList{kTowerMap}); QVERIFY(notice().contains("opens in your browser"));
        // That was once. Another window, or the next start, knows it too.
        QTRY_VERIFY_WITH_TIMEOUT(!MapLink::asksNow(), kWait); QVERIFY(!MapLink().asks());
        QVERIFY(open("b south-west.jpg")); run("show-on-map"); QCOMPARE(opened, (QStringList{kTowerMap, kOperaMap})); QVERIFY(!question()->property("visible").toBool());
    }
    void theAnswerIsAboutThePhotoThatWasAsked() {
        run("show-on-map"); QVERIFY(asking(true));
        QVERIFY(open("b south-west.jpg")); QVERIFY(asking(false)); // it was replaced in its folder, or a slideshow went on
        QVERIFY(opened.isEmpty()); QVERIFY(MapLink::asksNow()); QVERIFY2(notice().contains("no map was opened"), qPrintable(notice()));
    }
    void aBrowserThatDoesNotOpen() {
        QVERIFY(agree()); browserWorks = false;
        run("show-on-map"); QCOMPARE(opened.size(), 1); QVERIFY2(notice().contains("copy the coordinates instead"), qPrintable(notice()));
    }
    void anotherWindowChangesTheAnswer() {
        QVERIFY(agree());
        QVERIFY(glancelot::updateSettings([](QJsonObject& settings) { settings.remove("mapWithoutAsking"); }).ok());
        run("show-on-map"); QVERIFY(asking(true)); QVERIFY(opened.isEmpty());
    }
    // Nobody agrees by importing a file, and a file for others doesn't tell of it.
    void theAnswerStaysOnThisComputer() {
        const QString file = dir.filePath("exported.json"); QString error;
        QVERIFY(agree()); QVERIFY2(glancelot::exportSettings(file, &error), qPrintable(error));
        QFile exported(file); QVERIFY(exported.open(QIODevice::ReadOnly)); QVERIFY(!exported.readAll().contains("mapWithoutAsking")); exported.close();
        links()->setAsks(true); QVERIFY(MapLink::asksNow());
        QVERIFY(mf::write(file, "{\"schema\": 1, \"nearest\": false, \"mapWithoutAsking\": true}"));
        QVERIFY2(glancelot::importSettings(file, &error), qPrintable(error)); QVERIFY(MapLink::asksNow());
    }

    // ---- the commands ----
    void copyingSendsNothing() {
        QLocale::setDefault(QLocale(QLocale::German));
        run("copy-coordinates"); QCOMPARE(QGuiApplication::clipboard()->text(), kTower); QVERIFY(notice().contains(kTower));
        QVERIFY(opened.isEmpty()); QVERIFY(!question()->property("visible").toBool());
    }
    void withoutAPositionItSaysWhy_data() {
        QTest::addColumn<QString>("name"); QTest::addColumn<QString>("reason");
        QTest::newRow("none") << "c none.jpg" << "No location was found";
        QTest::newRow("partial") << "d partial.jpg" << "is incomplete";
        QTest::newRow("zero") << "e zero.jpg" << "is 0, 0";
    }
    void withoutAPositionItSaysWhy() {
        QFETCH(QString, name); QFETCH(QString, reason);
        QVERIFY(agree()); QVERIFY(open(name));
        for (const char* id : {"show-on-map", "copy-coordinates"}) {
            QVERIFY2(ask("routeBlockedReason", id).contains(reason), qPrintable(ask("routeBlockedReason", id))); QVERIFY(!allowed(*h, id));
            clearTexts(); run(id); QVERIFY2(message().contains(reason), qPrintable(message()));
        }
        QVERIFY(opened.isEmpty()); QCOMPARE(QGuiApplication::clipboard()->text(), QString("before"));
        auto* menu = h->object("canvasContextMenu"); QMetaObject::invokeMethod(menu, "open"); QTRY_VERIFY_WITH_TIMEOUT(menuOpen(menu), kWait);
        QVERIFY(!menu->findChild<QQuickItem*>("menuItem-show-on-map")->isVisible());
    }
    void theMenuHasItForAPhotoWithAPosition() {
        QVERIFY(agree());
        auto* menu = h->object("canvasContextMenu"); QMetaObject::invokeMethod(menu, "open"); QTRY_VERIFY_WITH_TIMEOUT(menuOpen(menu), kWait);
        QVERIFY(click(h->window, "menuItem-show-on-map")); QTRY_COMPARE_WITH_TIMEOUT(opened, QStringList{kTowerMap}, kWait);
    }
    // The next photo is there, and its details aren't yet: the position of the one before it is not taken.
    void whileTheDetailsAreRead() {
        QVERIFY(agree()); gate->set(true);
        h->viewer.open(path("b south-west.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(h->viewer.filePath() == path("b south-west.jpg") && h->viewer.imageReady() && !h->viewer.loading(), kWait);
        QTRY_VERIFY2_WITH_TIMEOUT(ask("routeBlockedReason", "show-on-map").contains("still being read"), qPrintable(ask("routeBlockedReason", "show-on-map")), kWait);
        run("show-on-map"); run("copy-coordinates"); QVERIFY(opened.isEmpty()); QCOMPARE(QGuiApplication::clipboard()->text(), QString("before"));
        gate->set(false); QTRY_COMPARE_WITH_TIMEOUT(flow()->property("problem").toString(), QString(), kWait);
        run("show-on-map"); QCOMPARE(opened, QStringList{kOperaMap});
    }
    // As for a photo that is only online, whose file nobody reads.
    void aPhotoWhoseDetailsAreNotRead() {
        QVERIFY(agree()); h->viewer.metadataModel()->clear();
        QVERIFY(ask("routeBlockedReason", "show-on-map").contains("hasn't been read"));
        run("show-on-map"); QVERIFY(opened.isEmpty()); QVERIFY(h->viewer.metadataModel()->filePath().isEmpty()); // and it doesn't start to
        QVERIFY(open("b south-west.jpg")); // for the next test
    }
    void inTheGridNoPhotoIsMeant() {
        QVERIFY(agree()); h->viewer.trigger("view-grid"); QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "gridMode"), kWait);
        QVERIFY(!allowed(*h, "show-on-map")); QCOMPARE(ask("routeBlockedReason", "show-on-map"), QString("Not in grid view"));
        run("show-on-map"); run("copy-coordinates"); QVERIFY(opened.isEmpty()); QCOMPARE(QGuiApplication::clipboard()->text(), QString("before"));
    }

    // ---- the information panel ----
    void thePanel() {
        QVERIFY(showPanel());
        QVERIFY(click(h->window, "metadataCopyCoordinates")); QCOMPARE(QGuiApplication::clipboard()->text(), kTower); QVERIFY(opened.isEmpty());
        QCOMPARE(item("metadataHud")->property("copiedMessage").toString(), QString("Copied!"));
        QVERIFY(click(h->window, "metadataShowOnMap")); QVERIFY(asking(true)); QVERIFY(opened.isEmpty());
        QTest::keyClick(h->window, Qt::Key_Escape); QVERIFY(asking(false));
        QTRY_VERIFY_WITH_TIMEOUT(item("metadataShowOnMap")->hasActiveFocus(), kWait); // where the person was
        QVERIFY(click(h->window, "metadataShowOnMap")); QVERIFY(asking(true)); QVERIFY(click(h->window, "mapQuestionOpen")); QCOMPARE(opened, QStringList{kTowerMap});
        QVERIFY(asking(false)); QVERIFY(open("e zero.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(item("metadataNoPlace")->isVisible() && !item("metadataShowOnMap")->isVisible(), kWait);
        QVERIFY(open("c none.jpg")); QTRY_VERIFY_WITH_TIMEOUT(!item("metadataPlace")->isVisible(), kWait);
    }
    // Its own window stays while photos are compared. It is about the photo that was open before, says so, and its buttons are too.
    void thePanelsOwnWindowInAComparison() {
        QVERIFY(showPanel()); QVERIFY(h->monitor.detachPane("metadata", h->viewer.displayManager()->displays().first().id));
        QTRY_VERIFY_WITH_TIMEOUT(infoWindow() && infoWindow()->isExposed(), kWait);
        QVERIFY(QMetaObject::invokeMethod(h->object("compareFlow"), "begin", Q_ARG(QVariant, QStringList({path("b south-west.jpg"), path("c none.jpg")}))));
        QTRY_VERIFY_WITH_TIMEOUT(flag(*h, "comparing"), kWait);
        const auto end = qScopeGuard([&] { QMetaObject::invokeMethod(h->viewer.property("compare").value<QObject*>(), "end"); });
        run("show-on-map"); QVERIFY(ask("routeBlockedReason", "show-on-map").contains("while you compare")); QVERIFY(!question()->property("visible").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(named(infoWindow(), "metadataAbout")->property("text").toString().contains("a tower.jpg"), kWait);
        QVERIFY(click(infoWindow(), "metadataCopyCoordinates")); QCOMPARE(QGuiApplication::clipboard()->text(), kTower);
        QVERIFY(click(infoWindow(), "metadataShowOnMap")); QVERIFY(asking(true)); QVERIFY(item("mapQuestionText")->property("text").toString().contains("a tower.jpg"));
        QVERIFY(click(h->window, "mapQuestionOpen")); QCOMPARE(opened, QStringList{kTowerMap});
    }
    void nothingIsCutOff_data() {
        QTest::addColumn<QSize>("size"); QTest::addColumn<qreal>("scale"); QTest::addColumn<bool>("rtl");
        for (const QSize size : {QSize(1180, 780), QSize(560, 400)}) for (const qreal scale : {1.0, 2.0})
            QTest::addRow("%dx%d-%d", size.width(), size.height(), int(scale * 100)) << size << scale << false;
        QTest::newRow("560x400-200-rtl") << QSize(560, 400) << 2.0 << true;
    }
    void nothingIsCutOff() {
        QFETCH(QSize, size); QFETCH(qreal, scale); QFETCH(bool, rtl);
        QGuiApplication::setLayoutDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
        h->viewer.setTextScale(scale); h->window->resize(size); QVERIFY(showPanel());
        QTRY_VERIFY_WITH_TIMEOUT(h->window->contentItem()->size() == QSizeF(size), kWait);
        auto* const spot = item("metadataPlace"); QVERIFY(spot);
        QTRY_VERIFY_WITH_TIMEOUT(spot->isVisible() && item("metadataShowOnMap")->height() >= item("metadataShowOnMap")->property("implicitContentHeight").toReal(), kWait);
        QTRY_VERIFY2_WITH_TIMEOUT(cutOff(spot).isEmpty(), qPrintable(cutOff(spot).join('\n')), kWait);
        run("show-on-map"); QVERIFY(asking(true));
        auto* const body = item("mapQuestionText")->parentItem();
        QTRY_VERIFY2_WITH_TIMEOUT(cutOff(body).isEmpty(), qPrintable(cutOff(body).join('\n')), kWait);
        for (const char* name : {"mapQuestionCancel", "mapQuestionOpen"}) {
            QTRY_VERIFY2_WITH_TIMEOUT(cutOff(item(name)).isEmpty(), qPrintable(cutOff(item(name)).join('\n')), kWait);
            const QRectF box = item(name)->mapRectToScene(QRectF(0, 0, item(name)->width(), item(name)->height()));
            QVERIFY2(QRectF(QPointF(), QSizeF(size)).contains(box), name);
        }
    }

    // ---- the settings ----
    void theSwitch() {
        const auto reveal = [&] { QMetaObject::invokeMethod(h->object("settingsDialog"), "revealItem", Q_ARG(QVariant, QVariant::fromValue(item("mapAsks")))); };
        const auto show = [&] {
            QMetaObject::invokeMethod(h->object("settingsDialog"), "openSection", Q_ARG(QVariant, QString("viewing")), Q_ARG(QVariant, false));
            return QTest::qWaitFor([&] { auto* row = item("mapAsks"); return h->object("settingsDialog")->property("opened").toBool() && row && row->isVisible() && row->width() > 100; }, kWait);
        };
        const auto checked = [&] { return item("mapAsks")->property("checked").toBool(); };
        QVERIFY(show());
        item("settingsSearch")->setProperty("text", "privacy"); QTRY_VERIFY_WITH_TIMEOUT(item("mapAsks")->isVisible() && !item("exactPixels")->isVisible(), kWait); // its rows are found
        item("settingsSearch")->setProperty("text", ""); QTRY_VERIFY_WITH_TIMEOUT(item("exactPixels")->isVisible(), kWait); reveal();
        QVERIFY(checked()); QVERIFY(item("mapAsks")->property("description").toString().contains("www.openstreetmap.org"));
        QVERIFY(click(h->window, "mapAsks")); QTRY_VERIFY_WITH_TIMEOUT(!checked() && !MapLink::asksNow(), kWait);
        QVERIFY(click(h->window, "mapAsks")); QTRY_VERIFY_WITH_TIMEOUT(checked() && MapLink::asksNow(), kWait);
        QVERIFY(click(h->window, "mapAsks")); QTRY_VERIFY_WITH_TIMEOUT(!MapLink::asksNow(), kWait);
        QVERIFY(h->viewer.resetSection("viewing")); QTRY_VERIFY_WITH_TIMEOUT(checked(), kWait); QVERIFY(MapLink::asksNow());
        // The settings of a newer version are never written to.
        QFile file(config.filePath("settings.json")); QVERIFY(file.open(QIODevice::ReadOnly)); const QByteArray kept = file.readAll(); file.close();
        QVERIFY(mf::write(file.fileName(), "{\"schema\":99}"));
        const auto back = qScopeGuard([&] { mf::write(file.fileName(), kept); });
        QVERIFY(click(h->window, "mapAsks")); QTRY_VERIFY_WITH_TIMEOUT(item("mapAsksNotSaved")->isVisible() && checked(), kWait);
    }
};

QTEST_MAIN(MapLinkUiTests)
#include "map_link_ui_tests.moc"
