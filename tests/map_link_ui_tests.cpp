// F3 (F072): the position of a photo on a map, through the shipped Main.qml with the real decoder. No browser ever opens: a fake opener
// stands in its place before the first window and records every address. One window for all tests.
#include "main_thread_warnings.hpp"
#include "ui_test_support.hpp"
#include "about_links.hpp"
#include "file_lock.hpp"
#include "fs_monitor.hpp"
#include "glancelot/settings_file.hpp"
#include "map_link.hpp"
#include "metadata_inspector_test_support.hpp"
#include "metadata_payload.hpp"
#include "open_address.hpp"
#include "settings_retry.hpp"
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
QByteArray photo(const QList<mf::Entry>& gps, const QList<mf::Entry>& exif = {}) { return mf::jpeg(mf::exifSegment(mf::tiff(mf::mainTags(), exif, gps))); }
glancelot::MetadataRecord parsed(const QByteArray& bytes) {
    glancelot::MetadataRecord record; record.valid = true;
    glancelot::detail::parseMetadataHeader(bytes, record);
    return record;
}
const QString kTower = QStringLiteral("48.858370, 2.294481");
const QString kTowerInOrder = QChar(0x2066) + kTower + QChar(0x2069); // kept together in a right-to-left sentence
const QString kTowerMap = QStringLiteral("https://www.openstreetmap.org/?mlat=48.858370&mlon=2.294481#map=15/48.858370/2.294481");
const QString kOperaMap = QStringLiteral("https://www.openstreetmap.org/?mlat=-33.856784&mlon=-70.215297#map=15/-33.856784/-70.215297");

QList<QQuickItem*> below(QQuickItem* root) {
    QList<QQuickItem*> found, pending{root};
    while (!pending.isEmpty()) { auto* at = pending.takeFirst(); if (!at->isVisible()) continue; found << at; pending << at->childItems(); }
    return found;
}
QRectF place(QQuickItem* item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); }
// What keeps a person from seeing all of the item: the window, or an item around it that cuts it off. Empty if nothing does.
QString hiddenBy(QQuickItem* item) {
    const QRectF box = place(item);
    const auto words = [](const QRectF& r) { return QString("%1,%2 %3x%4").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height()); };
    const auto outside = [&](const QRectF& room) { return !room.adjusted(-0.5, -0.5, 0.5, 0.5).contains(box); };
    if (!item->isVisible() || box.isEmpty()) return "it isn't shown";
    if (outside(QRectF(QPointF(), item->window()->contentItem()->size()))) return words(box) + " is outside the window";
    for (auto* above = item->parentItem(); above; above = above->parentItem())
        if (above->clip() && outside(place(above))) return words(box) + " is cut off by " + above->objectName() + ' ' + words(place(above));
    return {};
}
// Text that can't be read to its end, or lies past an edge.
QStringList cutOff(QQuickItem* root) {
    QStringList problems;
    for (auto* at : below(root)) {
        const QString text = at->property("text").toString();
        if (!at->inherits("QQuickText") || text.isEmpty()) continue;
        const QRectF box = at->mapRectToItem(root, QRectF(0, 0, at->width(), at->height()));
        if (at->property("truncated").toBool()) problems << "elided: " + text;
        if (at->property("contentWidth").toReal() > at->width() + 1) problems << "wider than its place: " + text;
        if (at->property("contentHeight").toReal() > at->height() + 1) problems << "higher than its place: " + text;
        if (box.left() < -0.5 || box.right() > root->width() + 0.5) problems << "past the edge at a side: " + text;
        if (box.top() < -2 || box.bottom() > root->height() + 2) problems << "past the edge above or below: " + text; // a line may be a little higher than its button, its letters aren't
    }
    return problems;
}
struct Room { qreal y = 0, height = 0, content = 0; bool operator==(const Room&) const = default; }; // of a page that scrolls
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
    // The page of the panel, where it scrolls.
    bool scrolls() const { auto* const page = item("metadataPage"); return page && page->property("overflows").toBool(); }
    void toTop() const { if (auto* const page = item("metadataPage")) page->setProperty("contentY", 0); }
    Room room() const { auto* const page = item("metadataPage"); return page ? Room{page->property("contentY").toReal(), page->height(), page->property("contentHeight").toReal()} : Room{}; }
    // The page is the same in three frames that follow each other. A view that has just been chosen gets its height only with the next frames.
    bool rests() const {
        QSignalSpy frames(h->window, &QQuickWindow::frameSwapped);
        Room last; int still = 0;
        return QTest::qWaitFor([&] {
            if (frames.isEmpty()) { h->window->update(); return false; }
            frames.clear();
            const Room now = room();
            still = now == last ? still + 1 : 0;
            last = now;
            return still >= 2;
        }, kWait);
    }
    // On with the Tab key from the button above the page, as far as `name`.
    bool tabTo(const char* name) {
        item("metadataAll")->forceActiveFocus(Qt::TabFocusReason);
        for (int stop = 0; stop < 5 && !item(name)->hasActiveFocus(); ++stop) QTest::keyClick(h->window, Qt::Key_Tab);
        return item(name)->hasActiveFocus();
    }
    bool back(const char* name) { QTest::keyClick(h->window, Qt::Key_Backtab, Qt::ShiftModifier); return item(name)->hasActiveFocus(); }
    // The filmstrip, as the app starts, and the bars. Held, because they would hide after a while and give the panel more room.
    bool holdBars(bool on) {
        h->viewer.setFilmstripVisible(on);
        for (const char* bar : {"topbar", "statusbar", "filmstrip"}) h->layout.freeze(bar, on);
        return !on || QTest::qWaitFor([&] { auto* const strip = item("filmstripList"); return strip && strip->isVisible(); }, kWait);
    }
    bool inSight(const char* name) const { return QTest::qWaitFor([&] { return hiddenBy(item(name)).isEmpty(); }, kWait); }
    // The smallest window with large text and the filmstrip: the panel has room for little more than a button.
    bool lowPanel(bool rtl) {
        QGuiApplication::setLayoutDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
        const QSize smallest(540, 360);
        h->viewer.setTextScale(2); h->window->resize(smallest);
        return holdBars(true) && showPanel() && QTest::qWaitFor([&] { return h->window->contentItem()->size() == QSizeF(smallest) && scrolls(); }, kWait) && rests();
    }
    // The list of all details is there and laid out, and so is the page. Before the next frame the list has lines, but no height.
    bool listShown() const {
        return QTest::qWaitFor([&] { auto* const list = item("metadataDetails"); auto* const row = item("metadataRow"); return list && list->height() > 0 && row && row->isVisible(); }, kWait) && rests();
    }
    static void directions() { QTest::addColumn<bool>("rtl"); QTest::newRow("left to right") << false; QTest::newRow("right to left") << true; }
    QString focusName() const { auto* const found = h->window->activeFocusItem(); return found ? found->objectName() + " (" + found->metaObject()->className() + ')' : QString("nothing"); }
    // With the wheel over the panel, half a notch at a time, down or up. Each one begins and ends with the page at rest. When the page gets
    // another height just then, the scrolling that has begun ends, and the wheel turns again. Any other wheel that moves nothing is a fault.
    QString wheelSays; // each turn, for the failure
    bool wheelTo(const char* name, int turnBy = -60) {
        auto* const panel = item("metadataHud"); auto* const page = item("metadataPage");
        const QPoint at = panel->mapToScene(QPointF(panel->width() / 2, panel->height() - 30)).toPoint();
        const auto words = [](const Room& r) { return QString("%1 of %2, %3 high").arg(r.y).arg(r.content - r.height).arg(r.height); };
        wheelSays.clear();
        for (int turn = 0; turn < 60; ++turn) {
            if (!rests()) { wheelSays += "; the page doesn't come to rest"; return false; }
            if (hiddenBy(item(name)).isEmpty()) return true;
            const Room before = room();
            if (!page || (turnBy < 0 ? before.y >= before.content - before.height : before.y <= 0)) { wheelSays += "; at its end: " + words(before); return false; }
            QSignalSpy content(page, SIGNAL(contentHeightChanged())), height(page, SIGNAL(heightChanged()));
            QTest::wheelEvent(h->window, at, {0, turnBy}); // with a time, as a mouse sends it: a Flickable drops a second event of the same time
            const bool answered = QTest::qWaitFor([&] { h->window->update(); return room().y != before.y || !content.isEmpty() || !height.isEmpty(); }, kWait);
            wheelSays += QString("; wheel %1 at %2,%3: %4 -> %5, moving %6, another height %7").arg(turnBy).arg(at.x()).arg(at.y()).arg(words(before), words(room()))
                .arg(page->property("moving").toBool()).arg(content.size() + height.size());
            if (!answered) return false;
        }
        return false;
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
        QVERIFY(mf::write(path("a tower.jpg"), photo(place("N", 48858370, "E", 2294481), mf::exifTags()))); // the only one with an exposure, a line more in the panel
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
        QTRY_VERIFY_WITH_TIMEOUT(QGuiApplication::focusWindow() == h->window, kWait);
        QVERIFY(open("a tower.jpg"));
        // The command gives the photo the focus a little later, also when the photo is shown already. Not in the middle of the test.
        h->canvas()->setFocus(false); QVERIFY(!h->canvas()->hasActiveFocus());
        h->viewer.trigger("view-preview"); QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "gridMode"), kWait);
        QTRY_VERIFY2_WITH_TIMEOUT(h->canvas()->hasActiveFocus(), qPrintable("the focus is on " + focusName()), kWait);
        focusCanvas(*h);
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
        QTRY_VERIFY_WITH_TIMEOUT(!flow()->property("justOpened").toBool(), kWait); // the next test opens the same place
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

    // The About page and the map share it. Nothing but a web address with https goes out, whoever calls.
    void theOpenerTakesOnlyHttps() {
        for (const char* address : {"http://www.openstreetmap.org/", "file:///C:/Windows/System32/calc.exe", "file:///etc/passwd", "ms-settings:privacy", "mailto:a@example.org", "javascript:alert(1)", "www.openstreetmap.org", "https:", "https:///path", ""}) {
            QVERIFY2(!glancelot::openAddress(QUrl(QString::fromLatin1(address))), address); QVERIFY2(opened.isEmpty(), address);
        }
        QVERIFY(glancelot::openAddress(QUrl("HTTPS://example.org/a"))); QCOMPARE(opened, QStringList{"https://example.org/a"});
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
    // The second press of a double-click is no second request. Another photo is, and so is the same one later.
    void aDoubleClickOpensOneTab() {
        const QVariant usual = flow()->property("doubleClickTime"); const auto back = qScopeGuard([&] { flow()->setProperty("doubleClickTime", usual); });
        flow()->setProperty("doubleClickTime", 600000); // so that a slow computer doesn't make two requests of it
        QVERIFY(agree()); QVERIFY(showPanel());
        QVERIFY(click(h->window, "metadataShowOnMap")); QTest::mouseClick(h->window, Qt::LeftButton, {}, sceneCenter(item("metadataShowOnMap")));
        QCOMPARE(opened, QStringList{kTowerMap});
        QVERIFY(open("b south-west.jpg")); run("show-on-map"); QCOMPARE(opened, (QStringList{kTowerMap, kOperaMap}));
        flow()->setProperty("doubleClickTime", 1); QTRY_VERIFY_WITH_TIMEOUT(!flow()->property("justOpened").toBool(), kWait);
        run("show-on-map"); QCOMPARE(opened, (QStringList{kTowerMap, kOperaMap, kOperaMap}));
    }
    // Another program holds the settings file, so the agreement waits. A reset says that the app asks again, and it does.
    void aResetEndsTheAgreementThatWaits() {
        const QString lock = config.filePath("settings.json.lock");
        {
            FileLock other(lock); QVERIFY(other.acquire(kWait));
            links()->setAsks(false); QVERIFY(glancelot::settings_detail::hasPendingSettings(links()));
        }
        QVERIFY(h->viewer.resetSection("viewing")); glancelot::settings_detail::attemptPendingSettingsNow(links());
        QVERIFY(MapLink::asksNow()); QVERIFY(links()->asks()); QVERIFY(!glancelot::settings_detail::hasPendingSettings(links()));
        // The other way round, the wish to be asked again isn't lost when settings are read again, as after an import.
        QVERIFY(agree());
        {
            FileLock other(lock); QVERIFY(other.acquire(kWait));
            links()->setAsks(true); QVERIFY(glancelot::settings_detail::hasPendingSettings(links()));
        }
        emit h->viewer.configurationReloaded(); glancelot::settings_detail::attemptPendingSettingsNow(links());
        QVERIFY(MapLink::asksNow()); QVERIFY(links()->asks());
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
    // In a right-to-left sentence the numbers would change places. What is copied has nothing added to it.
    void theTwoNumbersKeepTheirOrder() {
        run("copy-coordinates"); QVERIFY2(notice().contains(kTowerInOrder), qPrintable(notice())); QCOMPARE(QGuiApplication::clipboard()->text(), kTower);
        QVERIFY(showPanel()); QCOMPARE(item("metadataCopyCoordinates")->property("tip").toString(), kTowerInOrder);
        run("show-on-map"); QVERIFY(asking(true)); QVERIFY(item("mapQuestionText")->property("text").toString().contains(kTowerInOrder));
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
    // With the keys the overview can be read to its end where it doesn't fit, and the photo stays.
    void theKeysScrollTheOverview() {
        h->viewer.setTextScale(2); h->window->resize(540, 360); QVERIFY(showPanel()); QTRY_VERIFY_WITH_TIMEOUT(scrolls(), kWait);
        auto* const page = item("metadataPage"); item("metadataOverview")->forceActiveFocus(Qt::TabFocusReason); QVERIFY(back("metadataPage")); toTop();
        const auto y = [&] { return page->property("contentY").toReal(); };
        const auto end = [&] { return page->property("contentHeight").toReal() - page->height(); };
        QTest::keyClick(h->window, Qt::Key_Down); QVERIFY(y() > 0 && y() < end());
        QTest::keyClick(h->window, Qt::Key_Up); QCOMPARE(y(), 0.0);
        QTest::keyClick(h->window, Qt::Key_End); QVERIFY(std::abs(y() - end()) < 1);
        QTest::keyClick(h->window, Qt::Key_Home); QCOMPARE(y(), 0.0);
        QCOMPARE(h->viewer.filePath(), path("a tower.jpg")); QVERIFY(page->hasActiveFocus());
        // In a large window nothing scrolls, and the Tab key goes from button to button as before.
        h->viewer.setTextScale(1); h->window->resize(1180, 780); QTRY_VERIFY_WITH_TIMEOUT(!scrolls(), kWait);
        QCOMPARE(y(), 0.0); item("metadataAll")->forceActiveFocus(Qt::TabFocusReason); QTest::keyClick(h->window, Qt::Key_Tab); QVERIFY(item("metadataShowOnMap")->hasActiveFocus());
    }
    // In the lowest panel, too, each of the two views can be reached from the other with the keys, and what has the focus is in sight.
    void theTwoViewsInALowPanel_data() { directions(); }
    void theTwoViewsInALowPanel() {
        QFETCH(bool, rtl);
        const auto end = qScopeGuard([&] { item("metadataHud")->setProperty("showAll", false); holdBars(false); });
        QVERIFY(lowPanel(rtl));
        item("metadataOverview")->forceActiveFocus(Qt::TabFocusReason); QVERIFY(inSight("metadataOverview"));
        QTest::keyClick(h->window, Qt::Key_Tab); QVERIFY(item("metadataAll")->hasActiveFocus()); QVERIFY(inSight("metadataAll"));
        QTest::keyClick(h->window, Qt::Key_Space); QVERIFY(listShown()); QVERIFY(inSight("metadataAll"));
        auto* const list = item("metadataDetails"); const auto inList = [&] { return list->hasActiveFocus() || list->isAncestorOf(h->window->activeFocusItem()); };
        QTest::keyClick(h->window, Qt::Key_Tab); QTRY_VERIFY_WITH_TIMEOUT(inList(), kWait); QVERIFY2(inSight("metadataDetails"), qPrintable(hiddenBy(list)));
        QTest::keyClick(h->window, Qt::Key_Down); QVERIFY(inList()); QVERIFY2(inSight("metadataDetails"), qPrintable(hiddenBy(list)));
        auto* const bar = item("metadataPageBar"); QVERIFY(bar); QCOMPARE(hiddenBy(bar), QString()); QVERIFY(!place(bar).intersects(place(item("metadataPage"))));
        QVERIFY(back("metadataAll")); QVERIFY(inSight("metadataAll")); QVERIFY(back("metadataOverview")); QVERIFY(inSight("metadataOverview"));
        QTest::keyClick(h->window, Qt::Key_Space); QTRY_VERIFY_WITH_TIMEOUT(item("metadataPlace")->isVisible(), kWait);
        QVERIFY(rests()); // a button that gets the focus before that: theFocusStaysInSight
        QVERIFY(tabTo("metadataCopyCoordinates")); QVERIFY2(inSight("metadataCopyCoordinates"), qPrintable(hiddenBy(item("metadataCopyCoordinates")))); QVERIFY(item("filmstripList")->isVisible());
    }
    // The button that has the focus comes into sight again when the page or the window gets another height.
    void theFocusStaysInSight_data() { QTest::addColumn<bool>("grows"); QTest::newRow("the page grows") << true; QTest::newRow("the window gets lower") << false; }
    void theFocusStaysInSight() {
        QFETCH(bool, grows);
        const auto end = qScopeGuard([&] { item("metadataHud")->setProperty("showAll", false); holdBars(false); });
        QVERIFY(lowPanel(false)); auto* const hud = item("metadataHud"); auto* const copy = item("metadataCopyCoordinates");
        const QSize smallest(540, 360), higher(540, 500);
        if (grows) { // the overview was just chosen: the page is still as short as with the list when the button gets the focus
            const qreal overview = room().content;
            hud->setProperty("showAll", true); QVERIFY(listShown()); const qreal list = room().content; QVERIFY(list < overview);
            hud->setProperty("showAll", false); copy->forceActiveFocus(Qt::TabFocusReason); QCoreApplication::sendPostedEvents(); // all that waits, but no frame
            QCOMPARE(room().content, list); QTRY_VERIFY_WITH_TIMEOUT(room().content > list, kWait);
        } else {
            h->window->resize(higher); QTRY_COMPARE_WITH_TIMEOUT(h->window->contentItem()->size(), QSizeF(higher), kWait); QVERIFY(rests());
            copy->forceActiveFocus(Qt::TabFocusReason); QVERIFY(inSight("metadataCopyCoordinates")); const qreal high = room().height;
            h->window->resize(smallest); QTRY_VERIFY_WITH_TIMEOUT(room().height < high, kWait);
        }
        QVERIFY(rests()); QVERIFY2(hiddenBy(copy).isEmpty(), qPrintable(hiddenBy(copy))); QVERIFY2(copy->hasActiveFocus(), qPrintable(focusName()));
    }
    // There a click on "All details" shows the list, not only another mark on the button. The wheel leads back to the buttons.
    void aClickShowsTheListInALowPanel_data() { directions(); }
    void aClickShowsTheListInALowPanel() {
        QFETCH(bool, rtl);
        const auto end = qScopeGuard([&] { item("metadataHud")->setProperty("showAll", false); holdBars(false); });
        QVERIFY(lowPanel(rtl)); focusCanvas(*h); toTop();
        QVERIFY(click(h->window, "metadataAll")); QVERIFY(listShown());
        QVERIFY2(inSight("metadataDetails"), qPrintable(hiddenBy(item("metadataDetails")))); QVERIFY2(item("metadataAll")->hasActiveFocus(), qPrintable(focusName()));
        QVERIFY2(wheelTo("metadataOverview", 60), qPrintable(hiddenBy(item("metadataOverview")) + wheelSays));
        QVERIFY(click(h->window, "metadataOverview")); QTRY_VERIFY_WITH_TIMEOUT(item("metadataPlace")->isVisible(), kWait);
        QCOMPARE(h->viewer.filePath(), path("a tower.jpg"));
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
        // Also in a small window with large text, where the line with the name takes much room.
        clearTexts(); h->viewer.setTextScale(2); infoWindow()->resize(360, 400); infoWindow()->requestActivate();
        QTRY_VERIFY_WITH_TIMEOUT(infoWindow()->isActive() && QGuiApplication::focusWindow() == infoWindow(), kWait);
        auto* const copy = named(infoWindow(), "metadataCopyCoordinates"); copy->forceActiveFocus(Qt::TabFocusReason);
        QTRY_VERIFY2_WITH_TIMEOUT(hiddenBy(copy).isEmpty(), qPrintable(hiddenBy(copy)), kWait);
        h->viewer.setTextScale(1); infoWindow()->resize(480, 640);
        QVERIFY(click(infoWindow(), "metadataCopyCoordinates")); QCOMPARE(QGuiApplication::clipboard()->text(), kTower);
        QVERIFY(click(infoWindow(), "metadataShowOnMap")); QVERIFY(asking(true)); QVERIFY(item("mapQuestionText")->property("text").toString().contains("a tower.jpg"));
        QVERIFY(click(h->window, "mapQuestionOpen")); QCOMPARE(opened, QStringList{kTowerMap});
        QMetaObject::invokeMethod(h->viewer.property("compare").value<QObject*>(), "end"); QTRY_VERIFY_WITH_TIMEOUT(!flag(*h, "comparing"), kWait);
    }
    void nothingIsCutOff_data() {
        QTest::addColumn<QSize>("size"); QTest::addColumn<qreal>("scale"); QTest::addColumn<bool>("rtl"); QTest::addColumn<bool>("strip");
        for (const QSize size : {QSize(1180, 780), QSize(560, 400), QSize(540, 360)}) for (const qreal scale : {1.0, 2.0})
            QTest::addRow("%dx%d-%d", size.width(), size.height(), int(scale * 100)) << size << scale << false << false;
        QTest::newRow("560x400-200-rtl") << QSize(560, 400) << 2.0 << true << false;
        QTest::newRow("540x360-200-rtl") << QSize(540, 360) << 2.0 << true << false;
        QTest::newRow("560x400-200-filmstrip") << QSize(560, 400) << 2.0 << false << true;
        QTest::newRow("540x360-200-filmstrip-rtl") << QSize(540, 360) << 2.0 << true << true;
    }
    void nothingIsCutOff() {
        QFETCH(QSize, size); QFETCH(qreal, scale); QFETCH(bool, rtl); QFETCH(bool, strip);
        QGuiApplication::setLayoutDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
        const auto end = qScopeGuard([&] { holdBars(false); });
        h->viewer.setTextScale(scale); h->window->resize(size); QVERIFY(holdBars(strip)); QVERIFY(showPanel());
        QTRY_VERIFY_WITH_TIMEOUT(h->window->contentItem()->size() == QSizeF(size), kWait);
        auto* const spot = item("metadataPlace"); QVERIFY(spot);
        QTRY_VERIFY_WITH_TIMEOUT(spot->isVisible() && item("metadataShowOnMap")->height() >= item("metadataShowOnMap")->property("implicitContentHeight").toReal(), kWait);
        QTRY_VERIFY2_WITH_TIMEOUT(cutOff(spot).isEmpty(), qPrintable(cutOff(spot).join('\n')), kWait);
        const auto why = [&](const char* name) { return QString("%1: %2; the focus is on %3").arg(QString(name), hiddenBy(item(name)), focusName()); };
        for (const char* button : {"metadataShowOnMap", "metadataCopyCoordinates"}) { // by key, as a screen reader gives the focus, and with the mouse
            toTop(); QVERIFY2(tabTo(button), qPrintable(why(button))); QVERIFY2(inSight(button), qPrintable(why(button)));
            focusCanvas(*h); toTop(); item(button)->forceActiveFocus(Qt::OtherFocusReason); QVERIFY2(inSight(button), qPrintable(why(button)));
            focusCanvas(*h); toTop(); QVERIFY2(wheelTo(button), qPrintable(why(button) + wheelSays));
        }
        QVERIFY(click(h->window, "metadataCopyCoordinates")); QCOMPARE(QGuiApplication::clipboard()->text(), kTower);
        // Where there is more than fits, a bar says so, beside the page and inside the panel.
        if (size.width() < 600 && scale > 1) QVERIFY(scrolls());
        auto* const bar = item("metadataPageBar");
        if (scrolls()) { QVERIFY(bar); QCOMPARE(hiddenBy(bar), QString()); QVERIFY(!place(bar).intersects(place(item("metadataPage")))); }
        else QVERIFY(!bar || !bar->isVisible());
        QCOMPARE(item("filmstripList") && item("filmstripList")->isVisible(), strip);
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
