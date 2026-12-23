// TAB-FILE-NAME: while a photo is open the bars show its file name, once, with any number of folder tabs and in every kind of
// window. Everything runs through the shipped Main.qml with the real decoder; all media is generated here.
// Pictures go to GLANCELOT_TAB_FILE_NAME_EVIDENCE when it names a folder.
#include "ui_test_support.hpp"
#include <QFontMetricsF>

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
        if (!item->isVisible()) continue;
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
    return label->property("truncated").toBool() ? metrics.elidedText(text, Qt::TextElideMode(label->property("elide").toInt()), label->width()) : text;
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
} // namespace

#define NAMED(h, name, where) do { const auto wrong = problem(h, name); QVERIFY2(wrong.isEmpty(), qPrintable(QString("%1: %2").arg(where, wrong))); } while (false)

class TabFileNameUiTests : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config;
private slots:
    void initTestCase() {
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
        const QStringList names{"R&D && more.png", "&lt;b&gt;bold&lt;br&gt; &amp;.png", QString("a very long name ").repeated(9) + "final.png",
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
    }
    // The name takes no tab away: two folders with long names both stay in view, each with its close button.
    void twoTabsStayInViewBesideTheName() {
        QTemporaryDir root; QVERIFY(root.isValid());
        const auto first = folderWith(root, "A walk in the mountains of the north", {"IMG_20260412_153000.png"}), second = folderWith(root, "Studio portraits of the whole family", {"IMG_20260412_153001.png"});
        QVERIFY(!first.isEmpty() && !second.isEmpty());
        Harness h; QVERIFY(h.window); QVERIFY(opens(h, first + "/IMG_20260412_153000.png")); QVERIFY(activate(h));
        QVERIFY(addTab(h, 2)); QVERIFY(opens(h, second + "/IMG_20260412_153001.png"));
        for (const bool frameless : {false, true}) for (const int width : frameless ? QList<int>{1400, 1250} : QList<int>{1180, 1000}) { // wide enough for two of the shortest tabs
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
};

QTEST_MAIN(TabFileNameUiTests)
#include "tab_file_name_ui_tests.moc"
