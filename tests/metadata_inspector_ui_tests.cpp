// META-01-FULL: the list of all details in the metadata panel, through the shipped Main.qml with the real decoder.
#include "main_thread_warnings.hpp"
#include "ui_test_support.hpp"
#include "fs_monitor.hpp"
#include "metadata_inspector_model.hpp"
#include "metadata_inspector_test_support.hpp"
#include "metadata_payload.hpp"
#include <QAccessible>
#include <QBuffer>
#include <QMutex>
#include <QWaitCondition>
#include <cstdio>
#include <cstdlib>
#include <memory>

namespace mf = metadata_files;
using Role = MetadataInspectorModel::Role;

namespace {
constexpr int kWait = 15000;

// Stands before each read of a photo's metadata, notes its name, and holds it for as long as a test wants.
struct Gate {
    QMutex mutex;
    QWaitCondition opened;
    QStringList read;
    bool closed = false;
    void pass(const QString& path) {
        QMutexLocker lock(&mutex);
        read << QFileInfo(path).fileName();
        while (closed) opened.wait(&mutex);
    }
    void set(bool close) { QMutexLocker lock(&mutex); closed = close; opened.wakeAll(); }
    QStringList seen() { QMutexLocker lock(&mutex); return read; }
};

struct App {
    QTemporaryDir dir;
    QStringList names;
    std::shared_ptr<Gate> gate = std::make_shared<Gate>();
    std::unique_ptr<Harness> h;

    explicit App(const QList<std::pair<QString, QByteArray>>& photos, QSize size = {1280, 800}, bool held = false) {
        bool written = dir.isValid();
        for (const auto& [name, bytes] : photos) { names << name; written = mf::write(path(name), bytes) && written; }
        gate->closed = held;
        fs_watch::ControllerTestHooks hooks;
        hooks.beforeMetadataParse = [gate = gate](const QString& file) { gate->pass(file); };
        const auto* const before = fs_watch::controllerTestHooks;
        fs_watch::controllerTestHooks = &hooks; // the controller copies them
        if (written) h = std::make_unique<Harness>();
        fs_watch::controllerTestHooks = before;
        if (h && h->window) h->window->resize(size);
    }
    ~App() { gate->set(false); h.reset(); }
    QString path(const QString& name) const { return dir.filePath(name); }
    bool ready() const { return h && h->window; }
    bool showing(const QString& name) const { return h->viewer.filePath() == path(name) && h->viewer.imageReady() && !h->viewer.loading(); }
    bool open(const QString& name) {
        h->viewer.setFilmstripVisible(false); h->viewer.open(path(name));
        return QTest::qWaitFor([&] { return showing(name) && h->viewer.fileCount() == names.size(); }, kWait);
    }
    MetadataInspectorModel* details() const { return qobject_cast<MetadataInspectorModel*>(h->viewer.metadataModel()->details()); }
    bool detailsOf(const QString& name) { return QTest::qWaitFor([&] { return h->viewer.metadataModel()->filePath() == path(name) && details()->count() > 0; }, kWait); }
    QQuickItem* item(const char* name) const { return named(h->window, name); }
    bool shown(const char* name) const { auto* found = item(name); return found && found->isVisible(); }
    bool showPanel() {
        h->layout.setVisible("metadata", true); h->viewer.setMetadataVisible(true);
        return QTest::qWaitFor([&] { return shown("metadataHud") && item("metadataHud")->width() >= 200; }, kWait);
    }
    // What has just been shown is laid out with the next frame. Until then a button is elsewhere, and a list has lines but no height.
    bool rests(const char* name) const {
        QSignalSpy frames(h->window, &QQuickWindow::frameSwapped);
        QRectF at; int still = 0;
        return QTest::qWaitFor([&] {
            if (frames.isEmpty()) { h->window->update(); return false; }
            frames.clear();
            auto* const found = item(name);
            const QRectF now = found && found->isVisible() ? found->mapRectToScene(QRectF(0, 0, found->width(), found->height())) : QRectF();
            still = !now.isEmpty() && now == at ? still + 1 : 0;
            at = now;
            return still >= 2;
        }, kWait);
    }
    bool press(const char* name) {
        if (!shown(name) || !rests(name)) return false;
        QTest::mouseClick(h->window, Qt::LeftButton, {}, sceneCenter(item(name)));
        return true;
    }
    // The panel with the list and a photo's details in it, in its place. The button keeps the keyboard.
    bool begin(const QString& name) {
        return ready() && activate(*h) && open(name) && showPanel() && press("metadataAll") && detailsOf(name) && QTest::qWaitFor([&] { return shown("metadataRow"); }, kWait)
            && rests("metadataDetails");
    }
    QQuickItem* focus() const { return h->window->activeFocusItem(); }
    bool onALine() const { return focus() && focus()->objectName() == "metadataRow"; }
    bool enter() { QTest::keyClick(h->window, Qt::Key_Tab); return QTest::qWaitFor([&] { return onALine(); }, kWait); } // from the button
    QString line(int role = Role::LabelRole) const { return onALine() ? details()->data(details()->index(focus()->property("index").toInt()), role).toString() : QString("(no line has the keyboard)"); }
    bool goTo(const QString& label, int role = Role::LabelRole) { // down the list, as far as it goes
        for (int i = 0; i <= details()->count(); ++i) { if (line(role) == label) return true; QTest::keyClick(h->window, Qt::Key_Down); }
        return false;
    }
};
int rowOf(MetadataInspectorModel* list, const QString& label) {
    for (int i = 0; i < list->rowCount(); ++i) if (list->data(list->index(i), Role::LabelRole).toString() == label) return i;
    return -1;
}
QStringList labels(MetadataInspectorModel* list, const QString& kind) {
    QStringList found;
    for (int i = 0; i < list->rowCount(); ++i) if (list->data(list->index(i), Role::KindRole).toString() == kind) found << list->data(list->index(i), Role::LabelRole).toString();
    return found;
}
QString spoken(QQuickItem* what) { auto* access = what ? QAccessible::queryAccessibleInterface(what) : nullptr; return access ? access->text(QAccessible::Name) : QString(); }
QString clipboard() { return QGuiApplication::clipboard()->text(); }
bool inView(QQuickItem* list, QQuickItem* line) {
    const qreal top = line->mapToItem(list, QPointF()).y();
    return top >= -0.5 && (top + line->height() <= list->height() + 0.5 || line->height() > list->height());
}
QList<QQuickItem*> below(QQuickItem* root) {
    QList<QQuickItem*> found, pending{root};
    while (!pending.isEmpty()) { auto* at = pending.takeFirst(); if (!at->isVisible()) continue; found << at; pending << at->childItems(); }
    return found;
}
// Text that can't be read to its end, lies past the edge, or lies over another one.
QStringList cutOff(QQuickItem* root) {
    QStringList problems; QList<std::pair<QRectF, QString>> places;
    for (auto* at : below(root)) {
        const QString text = at->property("text").toString();
        if (!at->inherits("QQuickText") || text.isEmpty()) continue;
        const QRectF box = at->mapRectToItem(root, QRectF(0, 0, at->width(), at->height()));
        if (at->property("truncated").toBool()) problems << "elided: " + text;
        if (at->property("contentWidth").toReal() > at->width() + 1) problems << "wider than its place: " + text;
        if (at->property("contentHeight").toReal() > at->height() + 1) problems << "higher than its place: " + text;
        if (box.left() < -0.5 || box.right() > root->width() + 0.5 || box.top() < -0.5 || box.bottom() > root->height() + 0.5) problems << "past the edge: " + text;
        for (const auto& [other, what] : places) if (const QRectF both = other.intersected(box); both.width() > 1 && both.height() > 1) problems << "over another: " + text + " / " + what;
        places.append({box, text});
    }
    return problems;
}
void shot(App& app, const QString& name) {
    if (qEnvironmentVariableIsEmpty("GLANCELOT_METADATA_SHOTS")) return;
    QTest::qWait(300); // sleep-ok: only for pictures, past the colour transitions
    QByteArray png; QBuffer buffer(&png); buffer.open(QIODevice::WriteOnly); app.h->window->grabWindow().save(&buffer, "PNG");
    const QByteArray text = png.toBase64();
    std::printf("\nSHOT %s\n", qPrintable(name));
    for (qsizetype i = 0; i < text.size(); i += 3000) std::printf("PNG:%s\n", text.mid(i, 3000).constData());
    std::printf("SHOTEND\n"); std::fflush(stdout);
}
// More metadata than is read of a file, in sound segments in front of the picture.
QByteArray hugeDetails() {
    const QByteArray xmp = mf::xmpSegment(mf::rdf("<my:filler>" + QByteArray(60000, 'x') + "</my:filler>"));
    return mf::jpeg(mf::exifSegment(mf::tiff(mf::mainTags(), mf::exifTags())) + xmp.repeated(5));
}
QByteArray damagedDetails() {
    auto tags = mf::mainTags(); tags << mf::Entry{0x013B, 2, 70000, mf::le32(0xFFFFFFF0u)} << mf::longNumber(0x8769, 0xFFFFFF00u);
    return mf::jpeg(mf::exifSegment(mf::tiff(tags)) + mf::xmpSegment(mf::rdf("<my:a>1</my:a>").chopped(30)) + mf::iptcSegment(mf::dataset(2, 90, "Lisbon") + QByteArray("\x1C\x02\x19\xFF\xFF", 5)));
}
} // namespace

class MetadataInspectorUiTests final : public QObject {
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
        failOnMainThreadWarning(QRegularExpression("\\.qml:\\d+.*(TypeError|ReferenceError|Unable to assign)|(MetadataInspector|MetadataHud)\\.qml:.*[Bb]inding loop"));
    }

    void aLongListIsSortedAndSaysWhereItEnds() {
        App app({{"many.jpg", mf::manyTags(600)}}); QVERIFY(app.begin("many.jpg"));
        auto* list = app.details();
        const auto& record = app.h->viewer.metadataModel()->record();
        QCOMPARE(record.rawTagCounts[0], 600); QCOMPARE(record.rawTags.size(), glancelot::detail::kMaxRawTags); QVERIFY(record.items.size() <= glancelot::detail::kMaxMetadataItems);
        QCOMPARE(labels(list, "section"), (QStringList{"Photo", "More"})); QCOMPARE(labels(list, "block"), QStringList{"EXIF"});
        QVERIFY(labels(list, "value").contains("Camera"));
        QVERIFY(app.enter()); QTest::keyClick(app.h->window, Qt::Key_End); QCOMPARE(spoken(app.focus()), QString("EXIF, tags: 512 of 600, closed"));
        const int folded = list->count();
        QTest::keyClick(app.h->window, Qt::Key_Return); QCOMPARE(list->count(), folded + glancelot::detail::kMaxRawTags + 1); QCOMPARE(spoken(app.focus()), QString("EXIF, tags: 512 of 600, open"));
        shot(app, "long-list");
        for (int page = 0; page < 5; ++page) { QTest::keyClick(app.h->window, Qt::Key_PageDown); QVERIFY(app.onALine()); QVERIFY(inView(app.item("metadataDetails"), app.focus())); }
        QTest::keyClick(app.h->window, Qt::Key_End);
        QCOMPARE(spoken(app.focus()), QString("The list ends here. Tags that aren't shown: 88")); QVERIFY(inView(app.item("metadataDetails"), app.focus()));
        const auto made = namedAll(app.h->window, "metadataRow").size(); // only the lines around the view exist
        QVERIFY2(made > 3 && made < 150, qPrintable(QString::number(made)));
        shot(app, "long-list-end");
    }
    void theKeyboardReachesAndCopiesATag() {
        App app({{"full.jpg", mf::fullPhoto()}}); QVERIFY(app.begin("full.jpg"));
        QVERIFY(app.enter()); QCOMPARE(app.line(), QString("Photo"));
        QVERIFY(app.goTo("Shutter speed")); QCOMPARE(spoken(app.focus()), QString("Shutter speed: 1/250 s"));
        QTest::keySequence(app.h->window, QKeySequence::Copy); QCOMPARE(clipboard(), QString("1/250 s"));
        QCOMPARE(app.item("metadataHud")->property("copiedMessage").toString(), QString("Copied!"));
        QVERIFY(app.goTo("Author and rights")); QTest::keySequence(app.h->window, QKeySequence::Copy);
        QCOMPARE(clipboard(), QString("Author and rights\nAuthor: A. Author\nCopyright: (c) 2026 A. Author"));
        QVERIFY(app.goTo("EXIF")); auto* access = QAccessible::queryAccessibleInterface(app.focus()); QVERIFY(access); QCOMPARE(access->role(), QAccessible::Button);
        QCOMPARE(spoken(app.focus()), QString("EXIF, tags: 27, closed"));
        QTest::keyClick(app.h->window, Qt::Key_Space); QCOMPARE(spoken(app.focus()), QString("EXIF, tags: 27, open"));
        QVERIFY(app.goTo("0x829A Exif", Role::IdRole)); QCOMPARE(spoken(app.focus()), QString("ExposureTime, 0x829A Exif: 1/250")); QVERIFY(inView(app.item("metadataDetails"), app.focus()));
        QTest::keyClick(app.h->window, Qt::Key_Return); QCOMPARE(clipboard(), QString("1/250"));
        // Every line has a name, and the arrows stop at both ends.
        QTest::keyClick(app.h->window, Qt::Key_Home); QCOMPARE(app.line(), QString("Photo")); QTest::keyClick(app.h->window, Qt::Key_Up); QCOMPARE(app.line(), QString("Photo"));
        for (int i = 0; i < app.details()->count(); ++i) {
            QVERIFY(app.onALine()); QCOMPARE(app.focus()->property("index").toInt(), i); QVERIFY(!spoken(app.focus()).isEmpty()); QVERIFY(inView(app.item("metadataDetails"), app.focus()));
            QTest::keyClick(app.h->window, Qt::Key_Down);
        }
        QCOMPARE(app.line(), QString("XMP"));
        // One stop for the Tab key, in both directions.
        QTest::keyClick(app.h->window, Qt::Key_Tab); QVERIFY(!app.onALine());
        QTest::keyClick(app.h->window, Qt::Key_Backtab); QCOMPARE(app.line(), QString("XMP"));
        QTest::keyClick(app.h->window, Qt::Key_Backtab); QVERIFY(app.focus() == app.item("metadataAll"));
        QVERIFY(app.showing("full.jpg")); // none of the keys went to the photo
    }
    void thePointer() {
        App app({{"full.jpg", mf::fullPhoto()}}); QVERIFY(app.begin("full.jpg"));
        auto* const list = app.item("metadataDetails");
        const auto lineOf = [&](const QString& label) -> QQuickItem* {
            QQuickItem* found = nullptr;
            QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, rowOf(app.details(), label)), Q_ARG(int, 4)); // ListView.Contain
            QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, found), Q_ARG(int, rowOf(app.details(), label)));
            return found;
        };
        auto* xmp = lineOf("XMP"); QVERIFY(xmp);
        QTest::mouseClick(app.h->window, Qt::LeftButton, {}, sceneCenter(xmp));
        QTRY_VERIFY_WITH_TIMEOUT(rowOf(app.details(), "my:Rating") > 0, kWait); QVERIFY(app.focus() == lineOf("XMP"));
        auto* iso = lineOf("ISO"); QVERIFY(iso);
        QTest::mouseMove(app.h->window, sceneCenter(iso)); QTRY_VERIFY_WITH_TIMEOUT(app.shown("metadataCopy"), kWait);
        const qreal before = iso->height(); QVERIFY(app.press("metadataCopy")); QCOMPARE(clipboard(), QString("400")); QCOMPARE(iso->height(), before);
        QTest::mouseMove(app.h->window, sceneCenter(app.item("metadataOverview"))); QTRY_VERIFY_WITH_TIMEOUT(!app.shown("metadataCopy"), kWait);
    }
    // Space and Return on a button, with a photo open.
    void theSwitchBetweenTheViews() {
        App app({{"full.jpg", mf::fullPhoto()}}); QVERIFY(app.ready()); QVERIFY(activate(*app.h)); QVERIFY(app.showPanel());
        QVERIFY(!app.shown("metadataViews")); // no photo yet
        QVERIFY(app.open("full.jpg")); QTRY_VERIFY_WITH_TIMEOUT(app.shown("metadataViews"), kWait); QVERIFY(app.shown("metadataSearch")); QVERIFY(!app.shown("metadataDetails"));
        QCOMPARE(app.details()->count(), 0);
        auto* all = app.item("metadataAll"); auto* overview = app.item("metadataOverview"); QVERIFY(all && overview);
        const auto chosen = [](QQuickItem* button) { auto* access = QAccessible::queryAccessibleInterface(button); return access && access->role() == QAccessible::RadioButton && access->state().checked; };
        for (const auto key : {Qt::Key_Space, Qt::Key_Return}) {
            all->forceActiveFocus(Qt::TabFocusReason); QTest::keyClick(app.h->window, key);
            QTRY_VERIFY_WITH_TIMEOUT(app.shown("metadataDetails") && !app.shown("metadataSearch") && app.details()->count() > 20, kWait); QVERIFY(chosen(all) && !chosen(overview));
            QCOMPARE(spoken(app.item("metadataPage")), QString("All details")); // the pane that a screen reader names before the list
            overview->forceActiveFocus(Qt::TabFocusReason); QTest::keyClick(app.h->window, key);
            QTRY_VERIFY_WITH_TIMEOUT(!app.shown("metadataDetails") && app.shown("metadataSearch"), kWait);
            QCOMPARE(app.details()->count(), 0); QVERIFY(chosen(overview) && !chosen(all));
            QCOMPARE(spoken(app.item("metadataPage")), QString("Overview"));
        }
        QVERIFY(app.showing("full.jpg"));
        // The list goes with the panel and comes back with it.
        QVERIFY(app.press("metadataAll")); QTRY_VERIFY_WITH_TIMEOUT(app.details()->count() > 20, kWait);
        app.h->viewer.setMetadataVisible(false); QTRY_COMPARE_WITH_TIMEOUT(app.details()->count(), 0, kWait);
        QVERIFY(app.showPanel()); QTRY_VERIFY_WITH_TIMEOUT(app.details()->count() > 20 && app.shown("metadataDetails"), kWait);
    }

    // ---- the photo comes first

    void thePhotoDoesNotWaitForItsDetails_data() {
        QTest::addColumn<QByteArray>("photo"); QTest::addColumn<QString>("note"); QTest::addColumn<QString>("alsoThere");
        QTest::newRow("damaged") << damagedDetails() << "Some details of this photo are damaged and can't be read." << "City";
        QTest::newRow("more than 256 KiB") << hugeDetails() << "This photo has more details than are read here." << "Shutter speed";
    }
    void thePhotoDoesNotWaitForItsDetails() {
        QFETCH(QByteArray, photo); QFETCH(QString, note); QFETCH(QString, alsoThere);
        App app({{"photo.jpg", photo}}, {1280, 800}, true); QVERIFY(app.ready()); QVERIFY(activate(*app.h)); QVERIFY(app.showPanel()); app.item("metadataHud")->setProperty("showAll", true);
        QVERIFY(app.open("photo.jpg")); // the photo is there, and its details are still held
        QTRY_COMPARE_WITH_TIMEOUT(app.gate->seen(), QStringList{"photo.jpg"}, kWait);
        QVERIFY(app.h->viewer.metadataModel()->loading()); QCOMPARE(app.details()->count(), 0);
        QCOMPARE(app.h->canvas()->image().size(), QSize(320, 200)); const QColor seen = app.h->canvas()->image().pixelColor(5, 5);
        QVERIFY2(seen.red() < 12 && std::abs(seen.green() - 128) < 12 && std::abs(seen.blue() - 128) < 12, qPrintable(seen.name()));
        QTRY_VERIFY_WITH_TIMEOUT(app.shown("metadataDetailsState"), kWait); QCOMPARE(app.item("metadataDetailsState")->property("text").toString(), QString("Reading metadata..."));
        app.gate->set(false); QVERIFY(app.detailsOf("photo.jpg"));
        QCOMPARE(labels(app.details(), "note"), QStringList{note}); QVERIFY(labels(app.details(), "value").contains("Camera")); QVERIFY(labels(app.details(), "value").contains(alsoThere));
        QTRY_VERIFY_WITH_TIMEOUT(app.shown("metadataNote"), kWait); QCOMPARE(app.item("metadataNote")->property("text").toString(), note); QVERIFY(!app.shown("metadataDetailsState"));
        shot(app, QString("note-") + QTest::currentDataTag());
    }
    void photosThatAreOnlyPassedAreNotRead() {
        QList<std::pair<QString, QByteArray>> photos; for (const char* name : {"a.jpg", "b.jpg", "c.jpg", "d.jpg", "e.jpg"}) photos.append({name, mf::fullPhoto()});
        App app(photos, {1280, 800}, true); QVERIFY(app.ready()); QVERIFY(activate(*app.h)); QVERIFY(app.showPanel()); app.item("metadataHud")->setProperty("showAll", true);
        QVERIFY(app.open("a.jpg")); QTRY_COMPARE_WITH_TIMEOUT(app.gate->seen(), QStringList{"a.jpg"}, kWait);
        for (const char* name : {"b.jpg", "c.jpg", "d.jpg", "e.jpg"}) { app.h->viewer.next(); QTRY_VERIFY_WITH_TIMEOUT(app.showing(name), kWait); }
        QCOMPARE(app.gate->seen(), QStringList{"a.jpg"}); QCOMPARE(app.details()->count(), 0);
        const int stopped = glancelot::detail::stoppedMetadataReads;
        app.gate->set(false); QVERIFY(app.detailsOf("e.jpg")); QCOMPARE(app.gate->seen(), (QStringList{"a.jpg", "e.jpg"}));
        QCOMPARE(glancelot::detail::stoppedMetadataReads - stopped, 1); // the one of the first photo, which has been passed
    }
    void theSameLineInTheNextPhoto() {
        App app({{"a.jpg", mf::fullPhoto(250)}, {"b.jpg", mf::fullPhoto(60)}, {"c.jpg", mf::jpeg({})}}, {1000, 420}); // lower than the list
        QVERIFY(app.begin("a.jpg")); QVERIFY(app.enter());
        QVERIFY(app.goTo("EXIF")); QTest::keyClick(app.h->window, Qt::Key_Space); QVERIFY(app.goTo("0x829A Exif", Role::IdRole));
        const qreal place = app.focus()->mapToItem(app.item("metadataDetails"), QPointF()).y(); QVERIFY(app.item("metadataDetails")->property("contentY").toReal() > 0);
        QTest::keyClick(app.h->window, Qt::Key_Right); QTRY_VERIFY_WITH_TIMEOUT(app.showing("b.jpg"), kWait); QVERIFY(app.detailsOf("b.jpg"));
        QTRY_COMPARE_WITH_TIMEOUT(spoken(app.focus()), QString("ExposureTime, 0x829A Exif: 1/60"), kWait);
        const qreal now = app.focus()->mapToItem(app.item("metadataDetails"), QPointF()).y(); QVERIFY2(std::abs(now - place) < 1.5, qPrintable(QString("%1, before %2").arg(now).arg(place)));
        // A photo without details says so, and the line is found again behind it.
        QTest::keyClick(app.h->window, Qt::Key_Right); QTRY_VERIFY_WITH_TIMEOUT(app.showing("c.jpg"), kWait); QVERIFY(app.detailsOf("c.jpg"));
        QCOMPARE(labels(app.details(), "note"), QStringList{"This photo has no EXIF, IPTC or XMP."}); QTRY_VERIFY_WITH_TIMEOUT(app.onALine(), kWait);
        QTest::keyClick(app.h->window, Qt::Key_Left); QTRY_VERIFY_WITH_TIMEOUT(app.showing("b.jpg"), kWait); QVERIFY(app.detailsOf("b.jpg"));
        QTRY_COMPARE_WITH_TIMEOUT(spoken(app.focus()), QString("ExposureTime, 0x829A Exif: 1/60"), kWait); QTRY_VERIFY_WITH_TIMEOUT(inView(app.item("metadataDetails"), app.focus()), kWait);
    }
    // Moved with the wheel: no line was chosen.
    void theScrollPositionOutlastsAPhotoWithoutTheLine() {
        App app({{"a.jpg", mf::fullPhoto(250)}, {"b.jpg", mf::jpeg({})}, {"c.jpg", mf::fullPhoto(60)}}, {1000, 420});
        QVERIFY(app.begin("a.jpg")); auto* const list = app.item("metadataDetails"); auto* const rows = app.details(); QVERIFY(rows->toggle(rowOf(rows, "EXIF")));
        int speed = 0; while (speed < rows->rowCount() && rows->data(rows->index(speed), Role::IdRole).toString() != "0x829A Exif") ++speed;
        QVERIFY(speed < rows->rowCount()); QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, speed), Q_ARG(int, 0)); // ListView.Beginning
        list->setProperty("contentY", list->property("contentY").toReal() + 7);
        const auto above = [&] { // how much of that line has gone past the top; the line is the first one
            QQuickItem* line = nullptr; const qreal y = list->property("contentY").toReal();
            QMetaObject::invokeMethod(list, "itemAt", Q_RETURN_ARG(QQuickItem*, line), Q_ARG(qreal, 1.0), Q_ARG(qreal, y + 1));
            return line && rows->data(rows->index(line->property("index").toInt()), Role::IdRole).toString() == "0x829A Exif" ? y - line->y() : qreal(-1000);
        };
        QVERIFY2(std::abs(above() - 7) < 1.5, qPrintable(QString::number(above())));
        app.h->viewer.next(); QTRY_VERIFY_WITH_TIMEOUT(app.showing("b.jpg"), kWait); QVERIFY(app.detailsOf("b.jpg"));
        QCOMPARE(labels(rows, "note").size(), 1);
        app.h->viewer.next(); QTRY_VERIFY_WITH_TIMEOUT(app.showing("c.jpg"), kWait); QVERIFY(app.detailsOf("c.jpg"));
        QTRY_VERIFY2_WITH_TIMEOUT(std::abs(above() - 7) < 1.5, qPrintable(QString::number(above())), kWait);
    }

    // ---- what it looks like

    void textOfTheFileStaysText() {
        const QByteArray markup = "<b>Bold</b><img src=\"http://example.invalid/x.png\">";
        App app({{"text.jpg", mf::jpeg(mf::exifSegment(mf::tiff({mf::text(0x0110, markup), mf::text(0x013B, "a\xe2\x80\xae" "gpj.exe")})))}}); QVERIFY(app.begin("text.jpg"));
        QMetaObject::invokeMethod(app.details(), "toggle", Q_ARG(int, rowOf(app.details(), "EXIF")));
        QTRY_COMPARE_WITH_TIMEOUT(labels(app.details(), "tag").size(), 2, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(namedAll(app.h->window, "metadataValue").size() > 6, kWait);
        int literal = 0, marked = 0;
        for (auto* text : namedAll(app.h->window, "metadataValue")) {
            QCOMPARE(text->property("textFormat").toInt(), int(Qt::PlainText));
            const QString says = text->property("text").toString();
            literal += says == QString::fromUtf8(markup); marked += says == QString("a") + QChar(QChar::ReplacementCharacter) + "gpj.exe"; QVERIFY(!says.contains(QChar(0x202E)));
        }
        QCOMPARE(literal, 2); QCOMPARE(marked, 2);
    }
    void nothingIsCutOff_data() {
        QTest::addColumn<QSize>("size"); QTest::addColumn<qreal>("scale"); QTest::addColumn<QString>("mode"); QTest::addColumn<bool>("rtl"); QTest::addColumn<bool>("contrast");
        for (const QSize size : {QSize(1280, 800), QSize(540, 360)}) for (const qreal scale : {1.0, 2.0}) for (const char* mode : {"dark", "light"})
            QTest::addRow("%dx%d-%d-%s", size.width(), size.height(), int(scale * 100), mode) << size << scale << QString(mode) << false << false;
        QTest::newRow("1280x800-100-dark-contrast") << QSize(1280, 800) << 1.0 << QString("dark") << false << true;
        QTest::newRow("1280x800-100-light-rtl") << QSize(1280, 800) << 1.0 << QString("light") << true << false;
        QTest::newRow("540x360-200-dark-rtl") << QSize(540, 360) << 2.0 << QString("dark") << true << false;
    }
    void nothingIsCutOff() {
        QFETCH(QSize, size); QFETCH(qreal, scale); QFETCH(QString, mode); QFETCH(bool, rtl); QFETCH(bool, contrast);
        static std::unique_ptr<QTemporaryDir> kept; static std::unique_ptr<App> shared;
        const QString name = QString::fromLatin1(QTest::currentDataTag());
        const auto done = qScopeGuard([&] {
            QGuiApplication::setLayoutDirection(Qt::LeftToRight);
            if (name == "540x360-200-dark-rtl" || QTest::currentTestFailed()) { shared.reset(); kept.reset(); }
        });
        if (!shared) {
            kept = std::move(config);
            const QByteArray path(200, 'w'); // one word that is longer than a line
            shared = std::make_unique<App>(QList<std::pair<QString, QByteArray>>{{"full.jpg", mf::fullPhoto().insert(2, mf::xmpSegment(mf::rdf("<my:Folder>" + path + "</my:Folder>")))}});
            QVERIFY(shared->begin("full.jpg"));
            for (const char* block : {"EXIF", "IPTC", "XMP"}) QVERIFY(shared->details()->toggle(rowOf(shared->details(), block)));
        }
        App& app = *shared;
        QGuiApplication::setLayoutDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
        app.h->window->resize(size); app.h->theme.setMode(mode); app.h->viewer.setTextScale(scale); app.h->viewer.setHighContrast(contrast); QVERIFY(app.showPanel());
        QTRY_VERIFY_WITH_TIMEOUT(app.h->window->contentItem()->size() == QSizeF(size) && app.item("metadataHud")->y() + app.item("metadataHud")->height() <= size.height(), kWait);
        auto* const list = app.item("metadataDetails"); QVERIFY(list);
        QTRY_VERIFY2_WITH_TIMEOUT(cutOff(app.item("metadataViews")).isEmpty(), qPrintable(cutOff(app.item("metadataViews")).join('\n')), kWait);
        QTRY_VERIFY2_WITH_TIMEOUT(list->height() > 2 * 12 * scale, qPrintable(QString::number(list->height())), kWait);
        for (int row = 0; row < app.details()->count(); ++row) {
            QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, row), Q_ARG(int, 0)); // ListView.Beginning
            QQuickItem* line = nullptr; QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, line), Q_ARG(int, row)); QVERIFY(line);
            QTRY_VERIFY2_WITH_TIMEOUT(cutOff(line).isEmpty(), qPrintable(cutOff(line).join('\n')), kWait);
            QCOMPARE(line->width(), list->width());
        }
        // The pictures: the beginning, the tags, and a line that was chosen.
        QMetaObject::invokeMethod(list, "positionViewAtBeginning"); shot(app, "list-" + name);
        QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, rowOf(app.details(), "EXIF")), Q_ARG(int, 0)); shot(app, "tags-" + name);
        app.item("metadataAll")->forceActiveFocus(Qt::TabFocusReason); QVERIFY(app.enter()); QTest::keyClick(app.h->window, Qt::Key_Home); QVERIFY(app.goTo("Aperture")); QVERIFY(inView(list, app.focus())); shot(app, "chosen-" + name);
    }
    // A value that is higher than the view can be read to its end.
    void aHighLineIsReadToItsEnd() {
        QByteArray caption; for (int i = 0; i < 60; ++i) caption += "line " + QByteArray::number(i) + "\n";
        App app({{"caption.jpg", mf::jpeg(mf::iptcSegment(mf::dataset(2, 120, caption + "the end")))}}, {1000, 420}); QVERIFY(app.begin("caption.jpg")); QVERIFY(app.enter());
        QVERIFY(app.goTo("Caption")); auto* const list = app.item("metadataDetails"); auto* const line = app.focus(); QTRY_VERIFY_WITH_TIMEOUT(line->height() > list->height() * 2, kWait);
        QVERIFY(line->mapToItem(list, QPointF()).y() > -1);
        for (int i = 0; i < 50 && app.focus() == line; ++i) {
            const bool atItsEnd = line->mapToItem(list, QPointF(0, line->height())).y() <= list->height() + 1;
            QTest::keyClick(app.h->window, Qt::Key_Down);
            QCOMPARE(app.focus() != line, atItsEnd); // the next line only after the last one was in view
        }
        QVERIFY(app.onALine() && app.line() != "Caption");
        QTest::keyClick(app.h->window, Qt::Key_Up); QCOMPARE(app.line(), QString("Caption"));
        QVERIFY(std::abs(app.focus()->mapToItem(list, QPointF(0, app.focus()->height())).y() - list->height()) < 2); // upwards its end comes first
    }
};

QTEST_MAIN(MetadataInspectorUiTests)
#include "metadata_inspector_ui_tests.moc"
