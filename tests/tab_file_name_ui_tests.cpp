// TAB-FILE-NAME: while a photo is open the bars show its file name, once, with any number of folder tabs and in every kind of
// window, and what they name is what Delete takes; nothing is ever confirmed here. Everything runs through the shipped Main.qml with the real decoder; all media is generated here.
// Pictures go to GLANCELOT_TAB_FILE_NAME_EVIDENCE when it names a folder.
#include "b1_followup_test_folder.hpp"
#include <QAccessible>
#include <QFontMetricsF>
#include <QPointingDevice>
#include <QQmlExpression>
#include <QScopeGuard>

namespace {
constexpr int kWait = 15000;
// The labels in the two bars that show exactly `name`. It reads the window rather than named items, so a second copy is found too.
bool isLabel(QQuickItem* item) { return item->inherits("QQuickText"); }
bool shown(QQuickItem* item) { return item->isVisible() && item->width() > 0 && item->height() > 0; }
QRectF inScene(QQuickItem* item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); }
QRectF barRect(Harness& h, const char* id) {
    QVariant rect;
    QMetaObject::invokeMethod(h.window, "paneRect", Q_RETURN_ARG(QVariant, rect), Q_ARG(QVariant, QString(id)));
    const auto map = rect.toMap();
    return QRectF(map["x"].toReal(), map["y"].toReal(), map["width"].toReal(), map["height"].toReal());
}
QList<QQuickItem*> barLabels(Harness& h) {
    const QRectF bars[]{barRect(h, "topbar"), barRect(h, "statusbar")};
    QList<QQuickItem*> found, pending{h.window->contentItem()};
    while (!pending.isEmpty()) {
        auto* item = pending.takeFirst();
        if (!item->isVisible() || item->objectName() == "folderTree") continue; // its list draws rows clipped away behind a bar
        if (isLabel(item) && shown(item) && !item->property("text").toString().isEmpty())
            for (const auto& bar : bars) if (bar.contains(inScene(item).center())) { found << item; break; }
        pending << item->childItems();
    }
    return found;
}
QList<QQuickItem*> naming(Harness& h, const QString& name) {
    QList<QQuickItem*> found;
    for (auto* label : barLabels(h)) if (label->property("text").toString() == name) found << label;
    return found;
}
// What the label draws: Qt elides with the same function.
QString drawn(QQuickItem* label) {
    const QFontMetricsF metrics(label->property("font").value<QFont>());
    const auto text = label->property("text").toString();
    return label->property("truncated").toBool() ? metrics.elidedText(text, Qt::TextElideMode(label->property("elide").toInt()), label->width() - label->property("leftPadding").toReal() - label->property("rightPadding").toReal()) : text;
}
void wake(Harness& h) { QMetaObject::invokeMethod(h.window, "wakeHud"); }
bool sized(Harness& h, QSize size) {
    h.window->resize(size);
    return QTest::qWaitFor([&] { return h.window->size() == size && qAbs(h.window->contentItem()->width() - size.width()) < 0.5; }, kWait);
}
// Empty when exactly one label shows the name, inside the window, with its start and its extension.
QString problem(Harness& h, const QString& name) {
    QString found;
    const auto check = [&]() -> QString {
        wake(h); // the bars hide by themselves in photo view; this is about what they show
        const auto labels = naming(h, name);
        if (labels.size() != 1) {
            QStringList all; for (auto* label : barLabels(h)) all << label->property("text").toString();
            return QString("%1 labels show \"%2\"; the bars show: %3").arg(labels.size()).arg(name, all.join(" | "));
        }
        const QRectF rect = inScene(labels.first());
        if (rect.left() < 0 || rect.right() > h.window->width()) return QString("the name lies at %1..%2").arg(rect.left()).arg(rect.right());
        for (auto* parent = labels.first()->parentItem(); parent; parent = parent->parentItem())
            if (parent->clip() && !inScene(parent).adjusted(-0.5, -0.5, 0.5, 0.5).contains(rect)) return QString("the name is cut off: %1..%2 in %3..%4").arg(rect.left()).arg(rect.right()).arg(inScene(parent).left()).arg(inScene(parent).right());
        const QString visible = drawn(labels.first()), extension = name.mid(name.lastIndexOf('.'));
        if (!visible.endsWith(extension) || visible.left(1) != name.left(1)) return QString("only \"%1\" is drawn, %2 px wide").arg(visible).arg(rect.width());
        return {};
    };
    QTest::qWaitFor([&] { found = check(); return found.isEmpty(); }, 10000);
    return found;
}
void shot(Harness& h, const QString& name) {
    const QString folder = qEnvironmentVariable("GLANCELOT_TAB_FILE_NAME_EVIDENCE");
    if (!folder.isEmpty()) { wake(h); h.window->grabWindow().save(QDir(folder).filePath(name + ".png")); }
}
bool picture(const QString& path, int hue = 200) {
    QImage image(640, 400, QImage::Format_RGB32); image.fill(QColor::fromHsv(hue % 360, 110, 180));
    return image.save(path, "PNG");
}
QString folderWith(const QTemporaryDir& root, const QString& folder, const QStringList& names) {
    const QDir dir(root.filePath(folder));
    if (!dir.mkpath(".")) return {};
    int hue = 0;
    for (const auto& name : names) if (!picture(dir.filePath(name), hue += 70)) return {};
    return dir.path();
}
bool opens(Harness& h, const QString& path) {
    h.viewer.open(path);
    return QTest::qWaitFor([&] { return h.viewer.imageReady() && h.viewer.fileName() == QFileInfo(path).fileName(); }, kWait);
}
bool addTab(Harness& h, int count) {
    h.viewer.trigger("tab-new");
    return QTest::qWaitFor([&] { return h.viewer.tabs().size() == count; }, kWait);
}
// What Delete asks about, as file names: the confirmation opens and is closed again. {"refused"} when it isn't safe to ask.
QStringList taken(Harness& h) {
    if (!b1_followup::testFolder.allows(h)) return {"refused"};
    QObject* flow = h.object("deleteFlow");
    flow->setProperty("requestPaths", QStringList());
    h.viewer.trigger("delete-selection");
    if (!QTest::qWaitFor([&] { return flow->property("phase").toString() == "confirm" || flow->property("noticeText").toString().size(); }, kWait)) return {"no answer"};
    QStringList names;
    if (flow->property("phase").toString() == "confirm") for (const auto& path : flow->property("requestPaths").toStringList()) names << QFileInfo(path).fileName();
    flow->setProperty("noticeText", QString());
    QMetaObject::invokeMethod(flow, "closeConfirm");
    if (!QTest::qWaitFor([&] { return !flag(h, "modalOpen") && flow->property("phase").toString().isEmpty(); }, kWait)) return {"still open"};
    names.sort();
    return names;
}
// The tree has a folder's name as the disk writes it; the path here may differ in case.
bool sameFolder(const QString& one, const QString& other) { return !QDir::cleanPath(one).compare(QDir::cleanPath(other), Qt::CaseInsensitive); }
bool keysIn(Harness& h, const char* pane) {
    QMetaObject::invokeMethod(h.window, "focusPane", Q_ARG(QVariant, QString(pane)));
    return QTest::qWaitFor([&] { return flag(h, "gridScope") == !qstrcmp(pane, "grid"); }, kWait);
}
// The grid lists `count` items and has put its cursor where it wants it, so a pick isn't undone.
bool settled(Harness& h, int count) {
    return QTest::qWaitFor([&] { return h.fileGrid.count() == count && !h.fileGrid.loading() && h.fileGrid.cursorRow() >= 0 && !h.window->findChild<QQuickItem*>("photoGrid")->property("placeCursor").toBool(); }, kWait);
}
void pick(Harness& h, const QString& name, DirectoryEntryModel::SelectMode mode) { // as a click or a key does
    const int row = h.fileGrid.rowOf(QDir(h.fileGrid.directory()).filePath(name));
    QVERIFY2(row >= 0, qPrintable(name));
    QVERIFY(QMetaObject::invokeMethod(h.window->findChild<QQuickItem*>("photoGrid"), "select", Q_ARG(QVariant, row), Q_ARG(QVariant, int(mode))));
}
} // namespace

#define NAMED(h, name, where) do { const auto wrong = problem(h, name); QVERIFY2(wrong.isEmpty(), qPrintable(QString("%1: %2").arg(where, wrong))); } while (false)

class TabFileNameUiTests : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config;
private slots:
    void initTestCase() {
        b1_followup::testFolder.use();
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    void init() { config = std::make_unique<QTemporaryDir>(); QVERIFY(config->isValid()); qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8()); }
    void cleanup() { config.reset(); }

    // One, then three tabs: framed, frameless and full screen, wide and at the smallest size, also with the largest text and targets.
    void theBarsNameThePhotoInEveryWindow() {
        QTemporaryDir root; QVERIFY(root.isValid());
        const QStringList names{"IMG_20260412_153000.png", "IMG_20260412_153001.png", "IMG_20260412_153002.png"};
        const auto first = folderWith(root, "Spring in the mountains", names), second = folderWith(root, "Harbour", names), third = folderWith(root, "Studio portraits", names);
        QVERIFY(!first.isEmpty() && !second.isEmpty() && !third.isEmpty());
        Harness h; QVERIFY(h.window); QVERIFY(sized(h, {1180, 780})); h.viewer.setBoundaryMode("loop");
        QVERIFY(opens(h, first + "/" + names[0])); QVERIFY(activate(h));
        QStringList failures;
        const auto everywhere = [&](const QString& tabs) {
            for (const bool large : {false, true}) {
                h.viewer.setTextScale(large ? 2 : 1); h.viewer.setLargeTargets(large);
                for (const char* kind : {"framed", "frameless", "full screen"}) {
                    h.window->setProperty("frameless", !qstrcmp(kind, "frameless"));
                    const bool fullScreen = !qstrcmp(kind, "full screen"); // which has the size of the screen
                    if (fullScreen) h.window->showFullScreen(); else h.window->showNormal();
                    for (const QSize size : fullScreen ? QList<QSize>{h.window->screen()->size()} : QList<QSize>{{1180, 780}, {760, 600}, {540, 360}}) {
                        if (failures.size() >= 4) return; // each takes its full wait
                        if (size.width() < h.window->minimumWidth()) continue; // the test screen, at a scale of 200 %
                        if (!sized(h, size)) { failures << QString("no size %1").arg(size.width()); continue; }
                        const QString where = QString("%1, %2, %3 px%4").arg(tabs, kind).arg(size.width()).arg(large ? ", large" : "");
                        // Stepping changes the name.
                        const auto was = h.viewer.fileName();
                        h.viewer.trigger("next");
                        if (!QTest::qWaitFor([&] { return h.viewer.imageReady() && h.viewer.fileName() != was; }, kWait)) { failures << where + ": no next photo"; continue; }
                        const auto wrong = problem(h, h.viewer.fileName());
                        if (!wrong.isEmpty()) failures << where + ": " + wrong;
                        if (!naming(h, was).isEmpty()) failures << where + ": the last photo's name is still there";
                        shot(h, QString(where).replace(", ", "-").replace(' ', '-'));
                    }
                }
            }
            h.window->showNormal(); h.window->setProperty("frameless", false); h.viewer.setTextScale(1); h.viewer.setLargeTargets(false); sized(h, {1180, 780});
        };
        everywhere("one tab");
        QVERIFY(addTab(h, 2)); QVERIFY(opens(h, second + "/" + names[1]));
        QVERIFY(addTab(h, 3)); QVERIFY(opens(h, third + "/" + names[2]));
        everywhere("three tabs");
        QVERIFY2(failures.isEmpty(), qPrintable("\n" + failures.join("\n")));
        h.viewer.activateTab(0); QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && h.viewer.activeTab() == 0, kWait);
        NAMED(h, h.viewer.fileName(), "another tab");
    }
    // Any name is shown as it is written: elided in its middle, on the side the bar starts, and never read as markup or a shortcut.
    void unusualNamesShowAsWritten() {
        QTemporaryDir root; QVERIFY(root.isValid());
        const QStringList names{"R&D && more.png", "&lt;b&gt;bold&lt;br&gt; &amp;.png", QString("a very long name ").repeated(6) + "final.png",
            QStringLiteral("\u05ea\u05de\u05d5\u05e0\u05d4 \u05de\u05d4\u05d7\u05d5\u05e3 \u05e9\u05dc \u05d4\u05e7\u05d9\u05e5.png"),
            QStringLiteral("\u0635\u0648\u0631\u0629 \u0645\u0646 \u0627\u0644\u0628\u062d\u0631.png"),
#ifndef Q_OS_WIN // Windows names cannot hold < or >
            "<b>bold<br>.png",
#endif
        };
        const auto folder = folderWith(root, "odd", names), other = folderWith(root, "other", {"x.png"}); QVERIFY(!folder.isEmpty() && !other.isEmpty());
        Harness h; QVERIFY(h.window); QVERIFY(sized(h, {1180, 780}));
        QVERIFY(opens(h, other + "/x.png")); QVERIFY(activate(h));
        for (const int tabs : {1, 2}) {
            if (tabs == 2) QVERIFY(addTab(h, 2));
            for (const QSize size : {QSize(1180, 780), QSize(540, 360)}) {
                QVERIFY(sized(h, size));
                for (int i = 0; i < names.size(); ++i) {
                    QVERIFY(opens(h, folder + "/" + names[i]));
                    const QString where = QString("%1 tabs, %2 px, name %3").arg(tabs).arg(size.width()).arg(i);
                    NAMED(h, names[i], where);
                    auto* label = naming(h, names[i]).first();
                    QCOMPARE(label->property("textFormat").toInt(), int(Qt::PlainText));
                    QCOMPARE(label->property("elide").toInt(), int(Qt::ElideMiddle));
                    if (label->objectName() == "topBarTitle") QCOMPARE(label->property("effectiveHorizontalAlignment").toInt(), int(Qt::AlignLeft));
                    shot(h, QString("name-%1-%2-tabs-%3").arg(i).arg(tabs).arg(size.width()));
                }
            }
        }
    }
    // In the Both view the name is that of the item the preview shows, also while the photo opened before is still the viewer's.
    void theBothViewNamesWhatThePreviewShows() {
        QTemporaryDir root; QVERIFY(root.isValid());
        const auto folder = folderWith(root, "both", {"b1.png", "b2.png", "b3.png"}), other = folderWith(root, "other", {"x.png"});
        QVERIFY(!folder.isEmpty() && !other.isEmpty()); QVERIFY(QDir(folder).mkpath("a folder"));
        Harness h; QVERIFY(h.window); QVERIFY(sized(h, {1180, 780}));
        QVERIFY(opens(h, other + "/x.png")); QVERIFY(activate(h));
        QVERIFY(addTab(h, 2)); QVERIFY(opens(h, folder + "/b1.png"));
        h.viewer.trigger("view-combined"); QTRY_VERIFY_WITH_TIMEOUT(flag(h, "combinedMode"), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(h.fileGrid.count(), 4, kWait);
        for (const QSize size : {QSize(1180, 780), QSize(700, 700)}) {
            QVERIFY(sized(h, size));
            QVERIFY(QMetaObject::invokeMethod(h.window, "focusPane", Q_ARG(QVariant, QString("grid"))));
            auto* view = h.window->findChild<QQuickItem*>("photoGridView"); QVERIFY(view); QTRY_VERIFY_WITH_TIMEOUT(view->hasActiveFocus() && !h.fileGrid.loading(), kWait);
            const QStringList rows{"a folder", "b1.png", "b2.png", "b3.png"};
            // The last row first, so that Home moves the cursor. The grid takes keys only once it has gone to the opened photo's row.
            QVERIFY(QTest::qWaitFor([&] { if (h.fileGrid.cursorRow() != 3) QTest::keyClick(h.window, Qt::Key_End); return h.fileGrid.cursorRow() == 3 && naming(h, rows.last()).size() == 1; }, kWait));
            QTest::keyClick(h.window, Qt::Key_Home);
            for (int row = 0; row < rows.size(); ++row) {
                if (row) QTest::keyClick(h.window, Qt::Key_Right);
                QTRY_COMPARE_WITH_TIMEOUT(h.window->property("previewSubject").toString().section('/', -1).section('\\', -1), rows[row], kWait);
                const QString where = QString("%1 px, cursor on %2").arg(size.width()).arg(rows[row]);
                QTRY_VERIFY2_WITH_TIMEOUT(naming(h, rows[row]).size() == 1, qPrintable(where), 10000);
                for (const auto& name : {"b1.png", "b2.png", "b3.png"}) if (rows[row] != name) QVERIFY2(naming(h, name).isEmpty(), qPrintable(where + ": also names " + name));
                shot(h, QString("both-%1-%2").arg(size.width()).arg(row));
            }
        }
    }
    // The Review layout hides the top bar, and a bar can stand at the side: the name is still there, once.
    void theNameStaysWhereverTheBarsAre() {
        QTemporaryDir root; QVERIFY(root.isValid());
        const auto folder = folderWith(root, "one", {"p1.png", "p2.png"}); QVERIFY(!folder.isEmpty());
        Harness h; QVERIFY(h.window); QVERIFY(sized(h, {1180, 780}));
        QVERIFY(opens(h, folder + "/p1.png")); QVERIFY(activate(h));
        for (const int tabs : {1, 3}) {
            for (int have = int(h.viewer.tabs().size()); have < tabs; have = int(h.viewer.tabs().size())) QVERIFY(addTab(h, have ? have + 1 : 2));
            for (const char* region : {"left", "right", "bottom", "top"}) {
                QVERIFY(h.layout.move("topbar", region, 0));
                NAMED(h, h.viewer.fileName(), QString("%1 tabs, top bar at the %2").arg(tabs).arg(region));
            }
            QVERIFY(h.layout.setVisible("topbar", false));
            for (const QSize size : {QSize(1180, 780), QSize(540, 360)}) {
                QVERIFY(sized(h, size));
                NAMED(h, h.viewer.fileName(), QString("%1 tabs, no top bar, %2 px").arg(tabs).arg(size.width()));
                shot(h, QString("no-top-bar-%1-tabs-%2").arg(tabs).arg(size.width()));
            }
            h.window->setProperty("frameless", true); // which brings the top bar back
            NAMED(h, h.viewer.fileName(), QString("%1 tabs, no top bar, frameless").arg(tabs));
            h.window->setProperty("frameless", false);
            QVERIFY(h.layout.setVisible("topbar", true)); QVERIFY(sized(h, {1180, 780}));
        }
    }
    // Stepping to a photo with a longer name moves no tab.
    void tabsKeepTheirPlaceWhileStepping() {
        QTemporaryDir root; QVERIFY(root.isValid());
        const auto folder = folderWith(root, "steps", {"a.png", "b with a name that is a good deal longer than the first one of them.png"}); QVERIFY(!folder.isEmpty());
        Harness h; QVERIFY(h.window); QVERIFY(sized(h, {1180, 780}));
        QVERIFY(opens(h, folder + "/a.png")); QVERIFY(activate(h));
        QVERIFY(addTab(h, 2)); QVERIFY(addTab(h, 3));
        const auto places = [&] {
            QStringList all;
            for (const char* name : {"tab-0", "tab-1", "tab-2", "tabClose-2", "tabNew", "settingsButton"}) { auto* item = named(h.window, name); const auto r = item ? inScene(item) : QRectF(); all << QString("%1 %2..%3").arg(name).arg(r.left()).arg(r.right()); }
            return all.join("; ");
        };
        for (const QSize size : {QSize(1180, 780), QSize(540, 360)}) {
            QVERIFY(sized(h, size)); QVERIFY(opens(h, folder + "/a.png")); NAMED(h, h.viewer.fileName(), "first");
            QString before; QTRY_VERIFY_WITH_TIMEOUT([&] { const auto now = places(); const bool still = now == before; before = now; return still; }(), kWait);
            h.viewer.trigger("next"); QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && h.viewer.fileName().startsWith("b "), kWait);
            NAMED(h, h.viewer.fileName(), "second");
            QTRY_COMPARE_WITH_TIMEOUT(places(), before, 10000);
        }
        // More tabs than the bar has room for: the strip stays where it is, with the active tab in view.
        QVERIFY(sized(h, {1180, 780})); for (int count = 4; count <= 8; ++count) QVERIFY(addTab(h, count));
        auto* strip = named(h.window, "tabStrip");
        for (const int active : {7, 5}) {
            h.viewer.activateTab(active); QTRY_VERIFY_WITH_TIMEOUT(h.viewer.activeTab() == active && h.viewer.imageReady(), kWait);
            const auto at = [&] { h.window->grabWindow(); const auto tab = inScene(named(h.window, QString("tab-%1").arg(active))); return QString("strip %1, tab %2..%3%4").arg(strip->property("contentX").toReal()).arg(tab.left()).arg(tab.right()).arg(inScene(strip).adjusted(-0.5, -0.5, 0.5, 0.5).contains(tab) ? "" : ", out of view"); };
            QString before; QTRY_VERIFY_WITH_TIMEOUT([&] { const auto now = at(); const bool still = now == before; before = now; return still; }(), kWait);
            QVERIFY2(strip->property("contentX").toReal() > 0 && !before.contains("out of"), qPrintable(before));
            for (int step = 0; step < 2; ++step) { // to the other photo and back
                const QString was = h.viewer.filePath(); h.viewer.trigger(h.viewer.fileName() == "a.png" ? "next" : "previous"); QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && h.viewer.filePath() != was, kWait);
                QTRY_COMPARE_WITH_TIMEOUT(at(), before, 10000);
            }
        }
    }
    // The name takes no tab away: two folders with long names both stay in view, each with its close button.
    void twoTabsStayInViewBesideTheName() {
        QTemporaryDir root; QVERIFY(root.isValid());
        const auto first = folderWith(root, "A walk in the mountains of the north", {"IMG_20260412_153000.png"}), second = folderWith(root, "Studio portraits of the whole family", {"IMG_20260412_153001.png"});
        QVERIFY(!first.isEmpty() && !second.isEmpty());
        Harness h; QVERIFY(h.window); QVERIFY(opens(h, first + "/IMG_20260412_153000.png")); QVERIFY(activate(h));
        QVERIFY(addTab(h, 2)); QVERIFY(opens(h, second + "/IMG_20260412_153001.png"));
        for (const bool frameless : {false, true}) for (const int width : frameless ? QList<int>{1400, 1250, 1180} : QList<int>{1180, 1000}) { // wide enough for two of the shortest tabs
            h.window->setProperty("frameless", frameless); QVERIFY(sized(h, {width, 700}));
            const QString where = QString("%1 px%2").arg(width).arg(frameless ? ", frameless" : "");
            NAMED(h, h.viewer.fileName(), where);
            const auto outside = [&] {
                QStringList all; const auto strip = inScene(named(h.window, "tabStrip")).adjusted(-0.5, -0.5, 0.5, 0.5);
                for (const char* name : {"tab-0", "tabClose-0", "tab-1", "tabClose-1"}) if (auto* item = named(h.window, name); !item || !strip.contains(inScene(item))) all << name;
                return all.join(", ");
            };
            const bool inView = QTest::qWaitFor([&] { return outside().isEmpty(); }, kWait);
            shot(h, QString("two-tabs-%1").arg(where).replace(", ", "-").replace(' ', '-'));
            QVERIFY2(inView, qPrintable(where + ": out of view: " + outside()));
        }
    }
    // In every view: one item by its name, several by their number, and the photo shown when Delete would take nothing.
    void theBarsNameWhatDeleteTakes() {
        QTemporaryDir root; QVERIFY(root.isValid());
        const QStringList photos{"g1.png", "g2.png", "g3.png", "g4.png"};
        const auto folder = folderWith(root, "grid", photos); QVERIFY(!folder.isEmpty()); QVERIFY(QDir(folder).mkpath("album"));
        QFile notes(folder + "/notes.txt"); QVERIFY(notes.open(QIODevice::WriteOnly) && notes.write("text") > 0); notes.close();
        Harness h; QVERIFY(h.window); QVERIFY(sized(h, {1180, 780}));
        QVERIFY(opens(h, folder + "/g2.png")); QVERIFY(activate(h));
        NAMED(h, "g2.png", "photo view"); QCOMPARE(taken(h), QStringList{"g2.png"});
        for (const int tabs : {1, 2}) {
            if (tabs == 2) { h.viewer.trigger("view-preview"); QVERIFY(addTab(h, 2)); QVERIFY(opens(h, folder + "/g2.png")); }
            for (const char* view : {"view-grid", "view-combined"}) {
                h.viewer.trigger(view); QTRY_COMPARE_WITH_TIMEOUT(h.layout.contentMode(), QString(view).section('-', 1), kWait);
                QVERIFY(settled(h, 6));
                if (!qstrcmp(view, "view-combined")) QVERIFY(keysIn(h, "grid"));
                const QString where = QString("%1, %2 tabs").arg(view).arg(tabs);
                for (const char* name : {"g4.png", "notes.txt", "album", "g1.png"}) {
                    pick(h, name, DirectoryEntryModel::Replace);
                    NAMED(h, name, where); QCOMPARE(taken(h), QStringList{name});
                }
                pick(h, "g3.png", DirectoryEntryModel::Toggle); pick(h, "g4.png", DirectoryEntryModel::Toggle);
                NAMED(h, "3 photos selected", where); QCOMPARE(taken(h), (QStringList{"g1.png", "g3.png", "g4.png"}));
                shot(h, QString("selected-%1-%2-tabs").arg(view).arg(tabs));
                pick(h, "album", DirectoryEntryModel::Toggle);
                NAMED(h, "4 items selected", where); QCOMPARE(taken(h), (QStringList{"album", "g1.png", "g3.png", "g4.png"}));
                // One ticked file away from the cursor: Rename takes it too, as Delete does.
                pick(h, "g1.png", DirectoryEntryModel::Replace); pick(h, "g3.png", DirectoryEntryModel::Toggle); pick(h, "g1.png", DirectoryEntryModel::Toggle);
                NAMED(h, "g3.png", where + ", one ticked"); QCOMPARE(taken(h), QStringList{"g3.png"});
                auto* rename = h.object("renameFlow"); h.viewer.trigger("rename"); QTRY_VERIFY_WITH_TIMEOUT(rename->property("modal").toBool(), kWait);
                QCOMPARE(QFileInfo(rename->property("renameTargetPath").toString()).fileName(), QString("g3.png"));
                QTRY_VERIFY_WITH_TIMEOUT(h.window->activeFocusItem() && h.window->activeFocusItem()->property("selectedText").isValid(), kWait);
                QTest::keyClick(h.window, Qt::Key_Escape); QTRY_VERIFY_WITH_TIMEOUT(!rename->property("modal").toBool() && !flag(h, "modalOpen"), kWait);
                pick(h, "g1.png", DirectoryEntryModel::Replace); pick(h, "g4.png", DirectoryEntryModel::Toggle);
                if (!qstrcmp(view, "view-combined")) { // the ticks stay, but the photo has the keys
                    pick(h, "g3.png", DirectoryEntryModel::Toggle); pick(h, "g3.png", DirectoryEntryModel::Toggle);
                    QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && h.viewer.fileName() == "g3.png", kWait);
                    QVERIFY(keysIn(h, "preview"));
                    NAMED(h, "g3.png", where + ", keys in the photo"); QCOMPARE(taken(h), QStringList{"g3.png"});
                    // The opened photo is filtered out of the grid: Delete there takes nothing.
                    QVERIFY(opens(h, folder + "/g2.png")); QVERIFY(keysIn(h, "grid"));
                    h.fileGrid.clearSelection(); h.fileGrid.setFilterPattern("g4"); QTRY_COMPARE_WITH_TIMEOUT(h.fileGrid.count(), 1, kWait);
                    QCOMPARE(taken(h), QStringList()); NAMED(h, "g2.png", where + ", nothing to take");
                    h.fileGrid.setFilterPattern(QString()); QTRY_COMPARE_WITH_TIMEOUT(h.fileGrid.count(), 6, kWait);
                }
            }
        }
    }
    // Beside the grid a slideshow takes the grid's cursor along, so the bar names the photo on screen; ticked files keep their number.
    void theSlideshowNamesThePhotoOnScreen() {
        QTemporaryDir root; QVERIFY(root.isValid());
        const auto folder = folderWith(root, "slides", {"s1.png", "s2.png", "s3.png", "s4.png"}); QVERIFY(!folder.isEmpty());
        Harness h; QVERIFY(h.window); QVERIFY(sized(h, {1180, 780})); h.viewer.setBoundaryMode("loop");
        QVERIFY(opens(h, folder + "/s1.png")); QVERIFY(activate(h));
        h.viewer.trigger("view-combined"); QTRY_VERIFY_WITH_TIMEOUT(flag(h, "combinedMode"), kWait); QVERIFY(settled(h, 4));
        QVERIFY(keysIn(h, "grid"));
        for (const bool several : {false, true}) {
            pick(h, "s3.png", DirectoryEntryModel::Replace);
            if (several) pick(h, "s1.png", DirectoryEntryModel::Toggle);
            QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && h.viewer.fileName() == (several ? "s1.png" : "s3.png"), kWait);
            QVERIFY(QMetaObject::invokeMethod(h.window, "startSlideshow")); QVERIFY(flag(h, "slideshowOn"));
            for (int step = 0; step < 3; ++step) {
                const auto was = h.viewer.fileName();
                QVERIFY(QMetaObject::invokeMethod(h.window, "slideshowStep")); // what its timer calls
                QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && h.viewer.fileName() != was && !h.viewer.navigating(), kWait);
                NAMED(h, several ? QString("2 photos selected") : h.viewer.fileName(), QString("step %1%2").arg(step).arg(several ? ", two ticked" : ""));
                QTRY_COMPARE_WITH_TIMEOUT(h.window->property("previewState").toString(), QString(), 10000);
            }
            QVERIFY(QMetaObject::invokeMethod(h.window, "stopSlideshow"));
            QCOMPARE(taken(h), several ? QStringList({"s1.png", "s3.png"}) : QStringList{h.viewer.fileName()});
        }
    }
    // Hundreds of ticked files are counted, not listed: the selection changes with every step of a held key.
    void aHugeSelectionIsOnlyCounted() {
        QTemporaryDir root; QVERIFY(root.isValid());
        const auto folder = folderWith(root, "many", {"p.png"}); QVERIFY(!folder.isEmpty());
        for (int i = 0; i < 520; ++i) { QFile file(QString("%1/n%2.txt").arg(folder).arg(i)); QVERIFY(file.open(QIODevice::WriteOnly) && file.write("n") == 1); }
        Harness h; QVERIFY(h.window); QVERIFY(sized(h, {1180, 780})); QVERIFY(opens(h, folder + "/p.png")); QVERIFY(activate(h));
        h.viewer.trigger("view-grid"); QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridMode"), kWait); QVERIFY(settled(h, 521));
        auto* title = named(h.window, "topBarTitle"); QVERIFY(title);
        QQmlExpression reads(qmlContext(title), title, "topPanel.targetReads.count");
        const auto lists = [&] { return reads.evaluate().toInt(); };
        const int none = lists(); QVERIFY(!reads.hasError());
        pick(h, "n1.txt", DirectoryEntryModel::Replace); NAMED(h, "n1.txt", "one"); const int one = lists(); QVERIFY(one > none); // the count works
        h.fileGrid.selectAll(); NAMED(h, "521 items selected", "all"); QCOMPARE(lists(), one);
        pick(h, "n2.txt", DirectoryEntryModel::Toggle); NAMED(h, "520 items selected", "all but one"); QCOMPARE(lists(), one);
    }
    // While the grid's folder loads, the name goes and comes back in its place, and the bar never says that no photo is open.
    void theBarKeepsStillWhileAFolderLoads() {
        QTemporaryDir root; QVERIFY(root.isValid());
        const auto north = folderWith(root, "north", {"n1.png"}), south = folderWith(root, "south", {"s1.png"}); QVERIFY(!north.isEmpty() && !south.isEmpty());
        Harness h; QVERIFY(h.window); QVERIFY(sized(h, {1180, 780})); QVERIFY(opens(h, north + "/n1.png")); QVERIFY(activate(h));
        h.viewer.trigger("view-combined"); QTRY_VERIFY_WITH_TIMEOUT(flag(h, "combinedMode"), kWait); QVERIFY(settled(h, 1)); QVERIFY(keysIn(h, "grid")); pick(h, "n1.png", DirectoryEntryModel::Replace); NAMED(h, "n1.png", "north");
        auto* title = named(h.window, "topBarTitle"); QVERIFY(title);
        const auto state = [&] { return h.window->property("previewState").toString(); };
        const qreal x = inScene(title).left();
        h.fileGrid.setDirectory(south); // the listing comes from a worker, so until the event loop runs the folder is loading
        QCOMPARE(state(), QString("loading-folder")); h.window->grabWindow();
        QCOMPARE(title->property("text").toString(), QString()); QVERIFY(title->isVisible()); QCOMPARE(inScene(title).left(), x);
        QTRY_VERIFY_WITH_TIMEOUT(state() != "loading-folder" && !title->property("text").toString().isEmpty(), kWait);
        QVERIFY(addTab(h, 2)); QVERIFY(opens(h, north + "/n1.png")); QVERIFY(sized(h, {700, 600})); // the active tab has the name here
        QVERIFY(settled(h, 1)); QVERIFY(keysIn(h, "grid")); pick(h, "n1.png", DirectoryEntryModel::Replace); NAMED(h, "n1.png", "north, two tabs");
        h.window->grabWindow(); auto* tab = named(h.window, "tab-1"); QVERIFY(tab); const QRectF place = inScene(tab);
        h.fileGrid.setDirectory(south); QCOMPARE(state(), QString("loading-folder")); h.window->grabWindow();
        QCOMPARE(inScene(tab), place); QVERIFY(naming(h, "n1.png").isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(state() != "loading-folder", kWait);
    }
    // Without the top bar the status bar names the file, before it shows its other parts.
    void theStatusBarKeepsRoomForTheName() {
        QTemporaryDir root; QVERIFY(root.isValid());
        const QString name = QString("A walk along the old harbour ").repeated(2) + "2026.png";
        const auto folder = folderWith(root, "one", {name, "z.png"}); QVERIFY(!folder.isEmpty());
        Harness h; QVERIFY(h.window); QVERIFY(sized(h, {1180, 780})); QVERIFY(opens(h, folder + "/" + name)); QVERIFY(activate(h));
        QVERIFY(h.layout.setVisible("topbar", false));
        QStringList failures;
        for (const char* view : {"view-preview", "view-combined", "view-grid"}) {
            h.viewer.trigger(view); QTRY_COMPARE_WITH_TIMEOUT(h.layout.contentMode(), QString(view).section('-', 1), kWait);
            if (qstrcmp(view, "view-preview")) { QVERIFY(settled(h, 2)); pick(h, name, DirectoryEntryModel::Replace); }
            for (const double scale : {1., 1.5, 2.}) for (const int width : {540, 680, 760, 900, 1180}) {
                h.viewer.setTextScale(scale); QVERIFY(sized(h, {width, 560}));
                const QString where = QString("%1, %2 px, text %3 %").arg(view).arg(width).arg(scale * 100);
                auto wrong = problem(h, name);
                if (wrong.isEmpty() && naming(h, name).first()->width() < 96 * scale - 0.5) wrong = QString("%1 px wide").arg(naming(h, name).first()->width());
                if (wrong.isEmpty()) { // and nothing is pushed out of the bar for it
                    for (auto* label : barLabels(h)) if (inScene(label).right() > width || inScene(label).left() < 0) wrong = "out of the bar: " + label->property("text").toString();
                }
                if (!wrong.isEmpty()) failures << where + ": " + wrong;
                QVERIFY2(failures.size() < 4, qPrintable("\n" + failures.join("\n"))); // each takes its full wait
                shot(h, QString("status-%1-%2-%3").arg(view).arg(width).arg(scale * 100));
                if (width == 1180 && scale == 1 && !qstrcmp(view, "view-preview")) for (const char* button : {"statusPrevious", "statusNext"}) if (auto* item = named(h.window, button); !item || !item->isVisible()) failures << where + ": no " + button;
            }
        }
        QVERIFY2(failures.isEmpty(), qPrintable("\n" + failures.join("\n")));
    }
    // The active tab names the file here. The wheel and the keyboard bring the other tabs beside it, never in its place. In the
    // smallest window with the largest text there is no room beside it: the tab with the keys shows, and the status bar has the name until they leave.
    void theNameStaysWhileTheTabsScroll() {
        QAccessible::setActive(true);
        QTemporaryDir root; QVERIFY(root.isValid());
        QStringList folders; for (const char* folder : {"Spring in the mountains", "Harbour at night", "Studio portraits"}) { folders << folderWith(root, folder, {"IMG_20260412_153000.png", "IMG_20260412_153001.png"}); QVERIFY(!folders.last().isEmpty()); }
        Harness h; QVERIFY(h.window); QVERIFY(sized(h, {700, 600}));
        QVERIFY(opens(h, folders[0] + "/IMG_20260412_153000.png")); QVERIFY(activate(h));
        for (int i = 1; i < 3; ++i) { QVERIFY(addTab(h, i + 1)); QVERIFY(opens(h, folders[i] + "/IMG_20260412_153000.png")); }
        const QString name = h.viewer.fileName();
        auto* strip = named(h.window, "tabStrip"); QVERIFY(strip);
        const auto inside = [&](const QString& tab) { auto* item = named(h.window, tab); return item && inScene(strip).adjusted(-0.5, -0.5, 0.5, 0.5).contains(inScene(item)); };
        const auto covered = [&](int tab) { return inScene(named(h.window, QString("tab-%1").arg(tab))).adjusted(1, 1, -1, -1).intersects(inScene(named(h.window, QString("tab-%1").arg(h.viewer.activeTab())))); };
        for (const int width : {700, 540, -540}) for (const int active : {2, 0, 1}) { // below 0: frameless with the largest text
            const bool room = width > 0; h.window->setProperty("frameless", !room); h.viewer.setTextScale(room ? 1. : 2.); QVERIFY(sized(h, {qAbs(width), 600})); h.viewer.activateTab(active); QTRY_VERIFY_WITH_TIMEOUT(h.viewer.activeTab() == active && h.viewer.imageReady(), kWait);
            const QString where = QString("%1 px, tab %2 active").arg(width).arg(active), tab = QString("tab-%1").arg(active);
            NAMED(h, name, where); QTRY_VERIFY2_WITH_TIMEOUT(inside(tab), qPrintable(where), 10000);
            auto* spoken = QAccessible::queryAccessibleInterface(named(h.window, tab)); QVERIFY(spoken); QCOMPARE(spoken->text(QAccessible::Description), name);
            for (const int turn : {120, -120}) for (int i = 0; i < 6; ++i) {
                sendWheel(h, sceneCenter(strip), {}, QPoint(0, turn), Qt::NoModifier); QCoreApplication::processEvents();
                const auto wrong = problem(h, name);
                QVERIFY2(wrong.isEmpty() && inside(tab), qPrintable(QString("%1, turn %2 of %3: %4").arg(where).arg(i).arg(turn).arg(wrong)));
            }
            shot(h, QString("wheel-%1-%2").arg(width).arg(active));
            QTest::mouseMove(h.window, sceneCenter(strip)); QTest::mouseMove(h.window, QPoint(270, 400)); // the pointer leaves
            NAMED(h, name, where + ", pointer away");
            for (int other = 0; other < 3; ++other) {
                if (other == active) continue;
                named(h.window, QString("tab-%1").arg(other))->forceActiveFocus(Qt::TabFocusReason);
                QTRY_VERIFY2_WITH_TIMEOUT(inside(QString("tab-%1").arg(other)) && (!room || !covered(other)), qPrintable(QString("%1, keys on tab %2").arg(where).arg(other)), 10000);
                NAMED(h, name, where + ", keys on another tab"); QCOMPARE(naming(h, name).first()->objectName() == "statusBarTitle", !room); QVERIFY(!room || inside(tab));
                h.window->grabWindow(); QCoreApplication::processEvents(); // the layout that follows from it
                QTRY_VERIFY2_WITH_TIMEOUT(inside(QString("tab-%1").arg(other)), qPrintable(QString("%1, keys stay on tab %2").arg(where).arg(other)), 10000);
                shot(h, QString("keys-%1-%2-%3").arg(width).arg(active).arg(other));
            }
            focusCanvas(h); NAMED(h, name, where + ", keys back"); QTRY_VERIFY2_WITH_TIMEOUT(inside(tab), qPrintable(where), 10000);
        }
    }
    // A step to another photo builds the tabs anew. The keys that were on one of them are forgotten, or the name would keep its short
    // place, or have none in a bar at rest. Nothing here wakes the bars.
    void theNameHasItsPlaceBackAfterTheKeysWereOnATab() {
        QTemporaryDir root; QVERIFY(root.isValid());
        QStringList folders; for (const char* folder : {"Spring in the mountains", "Harbour at night", "Studio portraits"}) { folders << folderWith(root, folder, {"IMG_20260412_153000.png", "IMG_20260412_153001.png"}); QVERIFY(!folders.last().isEmpty()); }
        Harness h; QVERIFY(h.window); QVERIFY(sized(h, {700, 600})); h.viewer.setBoundaryMode("loop");
        QVERIFY(opens(h, folders[0] + "/IMG_20260412_153000.png")); QVERIFY(activate(h));
        for (int i = 1; i < 3; ++i) { QVERIFY(addTab(h, i + 1)); QVERIFY(opens(h, folders[i] + "/IMG_20260412_153000.png")); }
        const auto now = [&] { // the active tab, and what names the photo
            h.window->grabWindow(); QStringList names;
            for (auto* label : naming(h, h.viewer.fileName())) names << (label->objectName().isEmpty() ? "tab" : label->objectName());
            return QString("%1 px, named by: %2").arg(inScene(named(h.window, QString("tab-%1").arg(h.viewer.activeTab()))).width()).arg(names.join(", "));
        };
        QStringList failures;
        for (const int width : {700, -540}) for (const char* way : {"right", "slideshow", "enter"}) { // below 0: frameless with the largest text
            h.window->setProperty("frameless", width < 0); h.viewer.setTextScale(width < 0 ? 2. : 1.); QVERIFY(sized(h, {qAbs(width), 600}));
            focusCanvas(h); h.viewer.activateTab(2); QTRY_VERIFY_WITH_TIMEOUT(h.viewer.activeTab() == 2 && h.viewer.imageReady(), kWait);
            const QString where = QString("%1 px, %2").arg(width).arg(way); NAMED(h, h.viewer.fileName(), where);
            const QString before = now(); QVERIFY2(before.endsWith("by: tab"), qPrintable(where + ": " + before));
            named(h.window, "tab-0")->forceActiveFocus(Qt::TabFocusReason); QTRY_VERIFY2_WITH_TIMEOUT(now() != before, qPrintable(where), 10000);
            const QString was = h.viewer.filePath();
            if (!qstrcmp(way, "right")) QTest::keyClick(h.window, Qt::Key_Right);
            else if (!qstrcmp(way, "enter")) { QTest::keyClick(h.window, Qt::Key_Return); QTRY_VERIFY_WITH_TIMEOUT(h.viewer.activeTab() == 0 && h.viewer.imageReady(), kWait); h.viewer.trigger("tab-next"); }
            else { QVERIFY(QMetaObject::invokeMethod(h.window, "startSlideshow")); QVERIFY(QMetaObject::invokeMethod(h.window, "slideshowStep")); QVERIFY(QMetaObject::invokeMethod(h.window, "stopSlideshow")); }
            QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && h.viewer.filePath() != was, kWait);
            focusCanvas(h);
            if (!QTest::qWaitFor([&] { return now() == before; }, 10000)) { failures << where + ": " + now() + "; before: " + before; named(h.window, "tab-0")->forceActiveFocus(Qt::TabFocusReason); focusCanvas(h); } // the next way starts clean
        }
        QVERIFY2(failures.isEmpty(), qPrintable("\n" + failures.join("\n")));
    }
    // A press on a tab moves nothing under the pointer, so the click lands; and without a status bar the name stays in its tab.
    void aClickOnATabLands() {
        QTemporaryDir root; QVERIFY(root.isValid());
        QStringList folders; for (const char* folder : {"Spring in the mountains", "Harbour at night", "Studio portraits"}) { folders << folderWith(root, folder, {"IMG_20260412_153000.png", "IMG_20260412_153001.png"}); QVERIFY(!folders.last().isEmpty()); }
        Harness h; QVERIFY(h.window); QVERIFY(sized(h, {700, 600}));
        QVERIFY(opens(h, folders[0] + "/IMG_20260412_153000.png")); QVERIFY(activate(h));
        for (int i = 1; i < 3; ++i) { QVERIFY(addTab(h, i + 1)); QVERIFY(opens(h, folders[i] + "/IMG_20260412_153000.png")); }
        const QString name = h.viewer.fileName();
        auto* strip = named(h.window, "tabStrip"); QVERIFY(strip);
        const auto tabRect = [&](int tab) { return inScene(named(h.window, QString("tab-%1").arg(tab))); };
        const auto settle = [&] { QRectF last; return QTest::qWaitFor([&] { h.window->grabWindow(); QRectF now = tabRect(0); now.setRight(tabRect(2).right()); const bool still = now == last; last = now; return still; }, 10000); };
        int clicks = 0;
        for (const int width : {700, 540, -540}) for (const int active : {2, 0, 1}) for (const int turn : {0, 120, -120}) for (int other = 0; other < 3; ++other) {
            if (other == active) continue;
            h.window->setProperty("frameless", width < 0); h.viewer.setTextScale(width < 0 ? 2. : 1.); QVERIFY(sized(h, {qAbs(width), 600}));
            focusCanvas(h); h.viewer.activateTab(active); QTRY_VERIFY_WITH_TIMEOUT(h.viewer.activeTab() == active && h.viewer.imageReady(), kWait);
            const QString where = QString("%1 px, tab %2 active, wheel %3, click on tab %4").arg(width).arg(active).arg(turn).arg(other);
            NAMED(h, name, where); QTest::mouseMove(h.window, sceneCenter(strip));
            for (int i = 0; turn && i < 4; ++i) sendWheel(h, sceneCenter(strip), {}, QPoint(0, turn), Qt::NoModifier);
            QVERIFY(settle());
            QRectF free = tabRect(other).intersected(inScene(strip)); // the part of it that shows
            const QRectF over = inScene(named(h.window, QString("tab-%1").arg(active))->parentItem()); // with its close button
            if (free.intersects(over)) { if (over.left() > free.left()) free.setRight(over.left()); else free.setLeft(over.right()); }
            if (free.width() < 12) continue;
            const QPoint at = free.center().toPoint();
            QTest::mouseMove(h.window, at); const QRectF before = tabRect(other); QTest::mousePress(h.window, Qt::LeftButton, {}, at); QVERIFY(settle()); QVERIFY2(tabRect(other) == before, qPrintable(where + ": the tab moves under the press")); QTest::mouseRelease(h.window, Qt::LeftButton, {}, at);
            QTRY_VERIFY2_WITH_TIMEOUT(h.viewer.activeTab() == other, qPrintable(where), 10000);
            ++clicks;
        }
        QVERIFY2(clicks >= 12, qPrintable(QString::number(clicks))); // the rest are out of view or behind the named tab
        // A finger drags the tabs along. They stay for a moment after it lifts, then the named tab has its width back.
        h.window->setProperty("frameless", false); h.viewer.setTextScale(1); QVERIFY(sized(h, {540, 600})); focusCanvas(h); h.viewer.activateTab(0); QTRY_VERIFY_WITH_TIMEOUT(h.viewer.activeTab() == 0 && h.viewer.imageReady(), kWait);
        QTest::mouseMove(h.window, QPoint(270, 400)); QVERIFY(settle()); const qreal wide = tabRect(0).width();
        std::unique_ptr<QPointingDevice> finger(QTest::createTouchDevice());
        const QPoint from = sceneCenter(strip) + QPoint(60, 0);
        // The three seconds that the tabs stay are lengthened where a slow machine could use them up.
        QObject* rest = nullptr; for (auto* child : strip->findChildren<QObject*>()) if (child->property("interval").toInt() == 3000) rest = child;
        QVERIFY(rest);
        struct Seen : QObject { QPointF at; bool eventFilter(QObject*, QEvent* e) override { if (e->type() == QEvent::TouchUpdate) at = static_cast<QTouchEvent*>(e)->points().first().scenePosition(); return false; } } seen; // the finger, as the strip knows it
        strip->installEventFilter(&seen); const auto unwatch = qScopeGuard([&] { strip->removeEventFilter(&seen); });
        const auto stay = [&](const QString& when) {
            const qreal x = strip->property("contentX").toReal(), left = tabRect(2).left(); QVERIFY2(x > 0, qPrintable(when));
            const auto check = [&](const char* what) {
                QVERIFY(settle());
                QVERIFY2(strip->property("scrolled").toBool() && qAbs(strip->property("contentX").toReal() - x) < 0.5 && qAbs(tabRect(2).left() - left) < 0.5, qPrintable(QString("%1, %2: the strip goes from %3 to %4, tab 2 from %5 to %6").arg(when, what).arg(x).arg(strip->property("contentX").toReal()).arg(left).arg(tabRect(2).left())));
            };
            emit h.viewer.stateChanged(); check("the viewer's state changes"); if (QTest::currentTestFailed()) return; // a neighbour is decoded, say: the tabs are the same
            for (const char* way : {"next", "previous"}) { // the tabs are built anew
                const QString was = h.viewer.filePath(); h.viewer.trigger(way); QTRY_VERIFY_WITH_TIMEOUT(h.viewer.filePath() != was && h.viewer.imageReady(), kWait);
                check(way); if (QTest::currentTestFailed()) return;
            }
        };
        const auto flick = [&](bool hard) {
            int moved = 0; const auto drag = [&](int by) { moved += by; QTest::touchEvent(h.window, finger.get()).move(0, from - QPoint(moved, 0), h.window); QCoreApplication::processEvents(); };
            QTest::touchEvent(h.window, finger.get()).press(0, from, h.window);
            // The window joins the moves of one frame into one, and the strip follows from the second on: with slow frames that takes more of them.
            QVERIFY(QTest::qWaitFor([&] { if (strip->property("scrolled").toBool()) return true; drag(moved < 120 ? 10 : moved == 120 ? 1 : -1); return false; }, 10000));
            for (int step = 0; step < (hard ? 12 : 6); ++step) drag(10);
            if (!hard) { // the finger stops and stays down
                QTRY_COMPARE_WITH_TIMEOUT(seen.at.toPoint(), from - QPoint(moved, 0), 10000); QTRY_VERIFY_WITH_TIMEOUT(tabRect(0).width() < wide, 10000); QVERIFY(settle());
                stay("under the finger"); if (QTest::currentTestFailed()) return;
            }
            QTest::touchEvent(h.window, finger.get()).release(0, from - QPoint(moved, 0), h.window);
            QTRY_VERIFY_WITH_TIMEOUT(!strip->property("moving").toBool(), 10000); QVERIFY(strip->property("scrolled").toBool()); QVERIFY(settle());
            stay("after the drag");
        };
        rest->setProperty("interval", 120000); flick(false); if (QTest::currentTestFailed()) return;
        rest->setProperty("interval", 3000); QTRY_VERIFY_WITH_TIMEOUT(!strip->property("scrolled").toBool() && qAbs(tabRect(0).width() - wide) < 0.5, 10000); NAMED(h, name, "after a drag");
        rest->setProperty("interval", 120000); flick(true); if (QTest::currentTestFailed()) return; // however hard, it ends with the last tab in view, and a tap opens that
        const QPoint last = sceneCenter(named(h.window, "tab-2")); QVERIFY2(inScene(strip).contains(tabRect(2)) && !tabRect(2).intersects(inScene(named(h.window, "tab-0")->parentItem())), qPrintable(QString("tab 2 at %1, tab 0 to %2, strip to %3").arg(tabRect(2).left()).arg(tabRect(0).right()).arg(inScene(strip).right())));
        QTest::touchEvent(h.window, finger.get()).press(0, last, h.window); QTest::touchEvent(h.window, finger.get()).release(0, last, h.window);
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.activeTab() == 2 && h.viewer.imageReady(), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!strip->property("scrolled").toBool(), 10000); // another tab ends it at once
        // After a wheel turn another photo ends it, with the pointer still there; without a pointer it ends by itself.
        h.viewer.activateTab(0); QTRY_VERIFY_WITH_TIMEOUT(h.viewer.activeTab() == 0 && h.viewer.imageReady(), kWait);
        QObject* hover = nullptr; for (auto* child : strip->findChildren<QObject*>()) if (child->inherits("QQuickHoverHandler")) hover = child;
        QVERIFY(hover); QTest::mouseMove(h.window, sceneCenter(strip)); QVERIFY(settle()); QTRY_VERIFY_WITH_TIMEOUT(hover->property("hovered").toBool(), 10000);
        sendWheel(h, sceneCenter(strip), {}, QPoint(0, -120), Qt::NoModifier); QVERIFY(QMetaObject::invokeMethod(rest, "stop")); // the pointer is there, also if the window lost sight of it for a frame
        QTRY_VERIFY_WITH_TIMEOUT(strip->property("scrolled").toBool() && tabRect(0).width() < wide, 10000);
        h.viewer.trigger("next"); QTRY_VERIFY_WITH_TIMEOUT(!strip->property("scrolled").toBool() && qAbs(tabRect(0).width() - wide) < 0.5, 10000);
        QTest::mouseMove(h.window, QPoint(270, 400)); rest->setProperty("interval", 3000);
        sendWheel(h, sceneCenter(strip), {}, QPoint(0, -120), Qt::NoModifier); QTRY_VERIFY_WITH_TIMEOUT(!strip->property("scrolled").toBool() && qAbs(tabRect(0).width() - wide) < 0.5, 10000);
        h.window->setProperty("frameless", true); h.viewer.setTextScale(2);
        QVERIFY(h.layout.setVisible("statusbar", false)); focusCanvas(h); h.viewer.activateTab(2); QTRY_VERIFY_WITH_TIMEOUT(h.viewer.activeTab() == 2 && h.viewer.imageReady(), kWait);
        for (int other = 0; other < 2; ++other) { named(h.window, QString("tab-%1").arg(other))->forceActiveFocus(Qt::TabFocusReason); QVERIFY(settle()); NAMED(h, name, QString("no status bar, keys on tab %1").arg(other)); }
    }
    // With the keys in the folder tree Delete takes the folder: the bar shows that folder, marked as one, and moves nothing for it.
    void theFolderTreeNamesItsFolder() {
        QAccessible::setActive(true);
        QTemporaryDir root; QVERIFY(root.isValid());
        const auto north = folderWith(root, "north", {"IMG_20260412_153000.png"}), south = folderWith(root, "south", {"IMG_20260412_153001.png"}); QVERIFY(!north.isEmpty() && !south.isEmpty());
        Harness h; QVERIFY(h.window); QVERIFY(sized(h, {1180, 780}));
        QVERIFY(opens(h, north + "/IMG_20260412_153000.png")); QVERIFY(activate(h));
        h.viewer.setTreeVisible(true); h.viewer.setTreePinned(true);
        h.folders.browseComputer(); h.folders.sync(h.viewer.snapshot());
        auto *tree = named(h.window, "folderTree"), *list = named(h.window, "folderList"); QVERIFY(tree && list);
        const auto rowOf = [&](const QString& path) { for (int row = 0; row < h.folders.rowCount(); ++row) if (sameFolder(h.folders.rowInfo(row)["path"].toString(), path)) return row; return -1; };
        QTRY_VERIFY_WITH_TIMEOUT(tree->isVisible() && rowOf(south) > 0, kWait);
        const auto icons = [&] { int count = 0; for (auto* icon : namedAll(h.window, "nameFolderIcon")) count += icon->isVisible(); return count; };
        const auto places = [&] {
            QStringList all;
            for (const char* name : {"tab-0", "tab-1", "tabClose-1", "tabNew", "topBarTitle", "sortButton", "settingsButton"}) if (auto* item = named(h.window, name); item && item->isVisible()) { const auto at = inScene(item); all << QString("%1 %2..%3").arg(name).arg(at.left()).arg(at.right()); }
            return all.join("; ");
        };
        const auto spoken = [&](const QString& name) { // what a screen reader gets for the name: the label's own, or the tab's description
            auto* label = naming(h, name).value(0); if (!label) return QString();
            for (auto* item = label; item; item = item->parentItem()) if (item->objectName().startsWith("tab-")) return QAccessible::queryAccessibleInterface(item)->text(QAccessible::Description);
            return QAccessible::queryAccessibleInterface(label)->text(QAccessible::Name);
        };
        const QString photo = "IMG_20260412_153000.png";
        const auto check = [&](const QString& where) {
            focusCanvas(h); NAMED(h, photo, where); QCOMPARE(icons(), 0); QCOMPARE(spoken(photo), photo);
            QString before; QTRY_VERIFY_WITH_TIMEOUT([&] { const auto now = places(); const bool still = now == before; before = now; return still; }(), kWait);
            QVERIFY(QMetaObject::invokeMethod(tree, "focusList")); QTRY_VERIFY_WITH_TIMEOUT(list->hasActiveFocus(), kWait);
            list->setProperty("currentIndex", rowOf(south));
            NAMED(h, "south", where + ", keys in the tree"); QCOMPARE(icons(), 1); QCOMPARE(spoken("south"), QString("Folder south"));
            QCOMPARE(places(), before);
            shot(h, "tree-" + QString(where).replace(", ", "-").replace(' ', '-'));
            QCOMPARE(taken(h), QStringList{"south"});
            QVERIFY(QMetaObject::invokeMethod(tree, "focusList")); QTRY_VERIFY_WITH_TIMEOUT(naming(h, "south").size() == 1, 10000);
            focusCanvas(h);
            QCOMPARE(naming(h, photo).size(), 1); QCOMPARE(icons(), 0); // at once, without a wait
            NAMED(h, photo, where + ", keys back"); QCOMPARE(places(), before);
        };
        check("1180 px, one tab"); if (QTest::currentTestFailed()) return;
        QVERIFY(addTab(h, 2)); QVERIFY(opens(h, north + "/" + photo)); QTRY_VERIFY_WITH_TIMEOUT(rowOf(south) > 0, kWait);
        check("1180 px, two tabs"); if (QTest::currentTestFailed()) return;
        QVERIFY(sized(h, {700, 600}));
        check("700 px, two tabs"); if (QTest::currentTestFailed()) return;
        QVERIFY(sized(h, {1180, 780})); QVERIFY(h.layout.setVisible("topbar", false));
        check("1180 px, no top bar"); if (QTest::currentTestFailed()) return;
        QVERIFY(h.layout.setVisible("topbar", true));
        // Other rows come under the tree's cursor: another root with as many of them. The bar follows, as Delete does.
        {
            Harness t; QVERIFY(t.window); QVERIFY(sized(t, {1180, 780})); QVERIFY(opens(t, north + "/" + photo)); QVERIFY(activate(t));
            const auto taking = [&] { QVariant value; QMetaObject::invokeMethod(t.window, "actionTarget", Q_RETURN_ARG(QVariant, value)); if (value.canConvert<QJSValue>()) value = value.value<QJSValue>().toVariant(); return QFileInfo(value.toMap()["current"].toString()).fileName(); };
            QVERIFY(QDir(root.path()).mkpath("first/apple")); QVERIFY(QDir(root.path()).mkpath("second/pear"));
            const auto rootAt = [&](const char* name) { auto at = t.viewer.snapshot(); at.root = at.directory = root.filePath(name).toStdWString(); at.current.clear(); t.folders.sync(at); };
            t.viewer.setTreeVisible(true); t.viewer.setTreePinned(true); rootAt("first");
            auto *pane = named(t.window, "folderTree"), *rows = named(t.window, "folderList"); QVERIFY(pane && rows);
            QTRY_VERIFY_WITH_TIMEOUT(pane->isVisible() && t.folders.rowCount() == 2, kWait);
            QVERIFY(QMetaObject::invokeMethod(pane, "focusList")); QTRY_VERIFY_WITH_TIMEOUT(rows->hasActiveFocus(), kWait);
            rows->setProperty("currentIndex", 1); QTRY_COMPARE_WITH_TIMEOUT(named(t.window, "topBarTitle")->property("text").toString(), QString("apple"), 10000); QCOMPARE(taking(), QString("apple"));
            const auto shows = [&] { return named(t.window, "topBarTitle")->property("text").toString(); };
            rootAt("second"); QCOMPARE(shows(), taking().isEmpty() ? photo : taking()); // at once: apple is gone
            QTRY_VERIFY_WITH_TIMEOUT(t.folders.rowCount() == 2 && t.folders.rowInfo(1)["path"].toString().endsWith("pear"), kWait);
            QCOMPARE(shows(), taking().isEmpty() ? photo : taking());
            t.window->grabWindow(); QCoreApplication::processEvents(); // the list takes the new rows
            const QString now = taking(); QCOMPARE(rows->property("currentIndex").toInt() == 1, now == "pear");
            QTRY_COMPARE_WITH_TIMEOUT(named(t.window, "topBarTitle")->property("text").toString(), now.isEmpty() ? photo : now, 10000);
            rows->setProperty("currentIndex", 1); QCOMPARE(taking(), QString("pear")); QTRY_COMPARE_WITH_TIMEOUT(named(t.window, "topBarTitle")->property("text").toString(), QString("pear"), 10000);
        }
        // A click opens the folder. The bar follows the keys: the folder while the tree has them, the photo once they have moved on.
        const auto spot = [&] { // the end of the row's name, away from the arrow that only expands it
            for (auto* row : namedAll(h.window, "folderRow")) if (sameFolder(row->property("path").toString(), south)) return row->mapToScene(QPointF(row->width() - 24, row->height() / 2)).toPoint();
            return QPoint(-1, -1);
        };
        QPoint last;
        QTRY_VERIFY_WITH_TIMEOUT([&] { // in view, and still
            QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, rowOf(south)), Q_ARG(int, 1 /* ListView.Center */));
            const auto now = spot(); const bool still = now == last && inScene(list).contains(now); last = now; return still;
        }(), kWait);
        QTest::mouseClick(h.window, Qt::LeftButton, {}, last);
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && h.viewer.fileName() == "IMG_20260412_153001.png", kWait);
        const QString after = h.window->property("focusRegion").toString() == "tree" ? "south" : "IMG_20260412_153001.png";
        QTRY_COMPARE_WITH_TIMEOUT(named(h.window, "topBarTitle")->property("text").toString(), after, 10000); // a tab has the folder's name too
        QCOMPARE(icons(), after == "south" ? 1 : 0); QCOMPARE(taken(h), QStringList{after});
        h.viewer.trigger("view-grid"); QTRY_VERIFY_WITH_TIMEOUT(flag(h, "gridMode") && h.fileGrid.count() == 1 && h.window->property("focusRegion").toString() == "grid", kWait);
        NAMED(h, "IMG_20260412_153001.png", "keys in the grid"); QCOMPARE(icons(), 0);
        focusCanvas(h);
    }
};

QTEST_MAIN(TabFileNameUiTests)
#include "tab_file_name_ui_tests.moc"
