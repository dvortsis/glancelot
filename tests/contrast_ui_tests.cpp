// CONTRAST-AFTER-E6: marks that colour alone has to carry, measured in the shipped Main.qml. The focus ring of a filled button, the
// changed-setting dot, and the ring or bar that tells a selected item from the one under the pointer.
// One window for the whole program. The trash is a fake, and every file and setting belongs to the test.
// GLANCELOT_CONTRAST_EVIDENCE=<folder> also saves pictures of the delete confirmation.
#include "ui_test_support.hpp"
#include "theme_contrast.hpp"
#include <QQmlComponent>
#include <QQmlContext>
#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
#include <memory>

using glancelot::theme::contrastRatio;
namespace {
constexpr int kWait = 10000;
constexpr double kMinimum = glancelot::theme::nonTextMinimum; // WCAG 2.2 SC 1.4.11
const char* const kFamilies[] = {"slate-ice", "olive", "amber"}; // the supplied branding, the weakest primary, the palest accent

struct FakeTrash final : glancelot::TrashBackend { // moves nothing
    glancelot::DeleteResult moveToTrash(const glancelot::MutationTarget& target) override { return {target.path, glancelot::DeleteOutcome::InUse, {}}; }
};
QRectF sceneRect(QQuickItem* item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); }
QList<QQuickItem*> within(QQuickItem* root) {
    QList<QQuickItem*> all, pending{root};
    while (!pending.isEmpty()) { auto* item = pending.takeFirst(); if (!item) continue; all << item; pending << item->childItems(); }
    return all;
}
QString text(const QRectF& r) { return QString("%1,%2 %3x%4").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height()); }
// A rectangle's outline. One without an outline says black and 1 px, so only those of 2 px or more count.
struct Outline { QQuickItem* item{}; qreal width = 0; QColor color; };
Outline outlineOf(QQuickItem* item) {
    auto* border = item->inherits("QQuickRectangle") ? item->property("border").value<QObject*>() : nullptr;
    return border ? Outline{item, border->property("width").toReal(), border->property("color").value<QColor>()} : Outline{};
}
} // namespace

class ContrastUiTests : public QObject {
    Q_OBJECT
    QTemporaryDir config, files;
    std::unique_ptr<Harness> h;
    QObject* tokens = nullptr;
    QQuickItem* samples = nullptr; // small icon buttons on the surface colour, as the title bar and the dialogs have them

    QColor token(const char* name) const { return tokens->property(name).value<QColor>(); }
    QQuickItem* item(const QString& name) const { return named(h->window, name); }
    QString photo(int number) const { return files.filePath(QString("p%1.png").arg(number)); }
    void setTheme(const QString& family, bool dark) {
        h->theme.setFamily(family);
        h->theme.setMode(dark ? "dark" : "light");
        QCoreApplication::processEvents();
        QCOMPARE(h->theme.family(), family);
        QCOMPARE(tokens->property("dark").toBool(), dark);
    }
    // Calls `check` with each of the 80 built-in palettes on screen.
    void inEveryPalette(const std::function<void(const QString&, bool)>& check) {
        int palettes = 0;
        for (const auto& entry : h->theme.families()) for (const bool dark : {false, true}) {
            const QString family = entry.toMap().value("id").toString();
            setTheme(family, dark);
            if (QTest::currentTestFailed()) return;
            check(family + (dark ? " dark" : " light"), dark);
            if (QTest::currentTestFailed()) return;
            ++palettes;
        }
        QCOMPARE(palettes, 80);
    }
    void showGrid() {
        QVERIFY(QMetaObject::invokeMethod(h->window, "invoke", Q_ARG(QVariant, QStringLiteral("view-grid"))));
        QTRY_VERIFY_WITH_TIMEOUT(!h->fileGrid.loading() && h->fileGrid.count() == 5, kWait); // four photos and a folder
        QTRY_COMPARE_WITH_TIMEOUT(h->fileGrid.selectedCount(), 1, kWait); // the grid selects the viewed photo a moment later
    }
    QQuickItem* cell(int number) const {
        for (auto* one : namedAll(h->window, "photoGridCell")) if (one->isVisible() && QFileInfo(one->property("path").toString()).fileName() == QString("p%1.png").arg(number)) return one;
        return nullptr;
    }
    // The button whose ring is measured, with the focus that the Tab key gives. A name that starts with "sample" is in `samples`.
    QQuickItem* focusButton(const QString& name) {
        if (name == "deleteConfirm") {
            QMetaObject::invokeMethod(h->object("deleteFlow"), "request", Q_ARG(QVariant, QStringList{photo(4)}), Q_ARG(QVariant, QStringLiteral("command")), Q_ARG(QVariant, QString()));
            const auto ready = [&] { return h->object("deleteConfirmation")->property("opened").toBool() && item(name)->isEnabled(); };
            if (!QTest::qWaitFor(ready, kWait)) return nullptr;
        }
        samples->setVisible(name.startsWith("sample"));
        QCoreApplication::processEvents(); // the dialog gives the focus to its safe button first
        (void)h->window->grabWindow();
        QQuickItem* button = item(name);
        if (!button || !button->isVisible() || !button->isEnabled()) return nullptr;
        if (name == "sampleCaptionClose") { // it has its fill only under the pointer
            QTest::mouseMove(h->window, sceneCenter(button));
            if (!QTest::qWaitFor([&] { return button->property("hovered").toBool(); }, kWait)) return nullptr;
        }
        button->forceActiveFocus(Qt::TabFocusReason);
        return button->property("visualFocus").toBool() ? button : nullptr;
    }
    // The button's fill: the largest part in this colour.
    QQuickItem* fillOf(QQuickItem* button, const QColor& color) const {
        QQuickItem* found = nullptr;
        for (auto* part : within(button))
            if (part->isVisible() && part->inherits("QQuickRectangle") && part->property("color").value<QColor>() == color && (!found || part->width() * part->height() > found->width() * found->height())) found = part;
        return found;
    }
    // Where the button's icon and text are.
    QList<QRectF> contentOf(QQuickItem* button) const {
        QList<QRectF> places;
        for (auto* part : within(button->property("contentItem").value<QQuickItem*>()))
            if (part->isVisible() && (part->inherits("QQuickText") || QByteArray(part->metaObject()->className()).startsWith("UiIcon"))) places << sceneRect(part);
        return places;
    }
    QList<Outline> ringsOf(QQuickItem* button) const {
        QList<Outline> rings;
        for (auto* part : within(button)) {
            const Outline outline = outlineOf(part);
            if (outline.width >= 2 && part->isVisible() && outline.color == token("focusRing")) rings << outline;
        }
        return rings;
    }
    // What marks an item as selected without its fill: bars in the primary colour, and outlines in it. Each as a point to look at.
    // A palette card shows samples of its colours, so there only the outline counts.
    QList<QPoint> primaryMarks(QQuickItem* item, bool bars) const {
        QList<QPoint> marks;
        const QColor primary = token("primary");
        for (auto* part : within(item)) {
            if (!part->isVisible() || !part->inherits("QQuickRectangle")) continue;
            const QRectF rect = sceneRect(part);
            const Outline outline = outlineOf(part);
            if (bars && part->property("color").value<QColor>() == primary && std::min(rect.width(), rect.height()) >= 2) marks << QPoint(int(rect.center().x()), int(rect.center().y()));
            if (outline.width >= 2 && outline.color == primary) marks << QPoint(int(rect.center().x()), int(rect.top()) + 1);
        }
        return marks;
    }
    // The rows of the two ring tests.
    void buttons() {
        QTest::addColumn<QString>("name"); QTest::addColumn<QByteArray>("fill"); // the colour's token; empty for a button without a fill of its own
        QTest::newRow("danger, in the delete confirmation") << "deleteConfirm" << QByteArray("danger");
        QTest::newRow("primary, in the status bar") << "gridOpenSelected" << QByteArray("primary"); // the tightest place: 2 px of room with large targets
        QTest::newRow("danger, icon only") << "sampleDanger" << QByteArray("danger");
        QTest::newRow("primary, icon only") << "samplePrimary" << QByteArray("primary");
        QTest::newRow("close of the title bar, under the pointer") << "sampleCaptionClose" << QByteArray("danger");
        QTest::newRow("quiet, icon only") << "sampleQuiet" << QByteArray();
        QTest::newRow("selected, icon only") << "sampleSelected" << QByteArray();
    }
    void capture(const QString& name) {
        const QString folder = qEnvironmentVariable("GLANCELOT_CONTRAST_EVIDENCE");
        if (folder.isEmpty()) return;
        QVERIFY(QDir().mkpath(folder) && h->window->grabWindow().save(QDir(folder).filePath(name + ".png")));
    }

private slots:
    void initTestCase() {
        QVERIFY(config.isValid() && files.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        QVERIFY(QDir(files.path()).mkdir("other"));
        for (int i = 1; i <= 4; ++i) {
            QImage image(320, 240, QImage::Format_RGB32);
            image.fill(QColor::fromHsv(i * 70, 110, 180));
            QVERIFY(image.save(photo(i)));
        }
        h = std::make_unique<Harness>(std::make_unique<FakeTrash>());
        QVERIFY(h->window);
        tokens = h->engine.singletonInstance<QObject*>("Glancelot", "Theme");
        QVERIFY(tokens);
        QQmlComponent component(&h->engine);
        component.setData(R"(
            import QtQuick
            import Glancelot
            Rectangle {
                visible: false; z: 1000; x: 20; y: 200; width: 360; height: 80; color: Theme.surface
                Row {
                    x: 16; y: 16; spacing: Theme.gapSm
                    UiButton { objectName: "sampleCaptionClose"; variant: "danger-quiet"; iconOnly: true; iconName: "close"; text: "Close" }
                    UiButton { objectName: "sampleDanger"; variant: "danger"; iconOnly: true; iconName: "trash"; text: "Delete" }
                    UiButton { objectName: "samplePrimary"; variant: "primary"; iconOnly: true; iconName: "check"; text: "Done" }
                    UiButton { objectName: "sampleQuiet"; iconOnly: true; iconName: "close"; text: "Close" }
                    UiButton { objectName: "sampleSelected"; iconOnly: true; selected: true; iconName: "grid"; text: "Grid" }
                }
            })", qmlContext(h->window)->baseUrl().resolved(QUrl("Samples.qml"))); // beside Main.qml, where UiButton is
        samples = qobject_cast<QQuickItem*>(component.create());
        QVERIFY2(samples, qPrintable(component.errorString()));
        samples->setParent(h->window);
        samples->setParentItem(h->window->contentItem());
        h->window->show();
        h->window->resize(1280, 800);
        QVERIFY(h->viewer.setProperty("reducedMotion", true)); // colours change at once
        h->viewer.setFilmstripVisible(false);
        h->viewer.open(photo(1));
        QTRY_VERIFY_WITH_TIMEOUT(h->viewer.imageReady(), kWait);
        QVERIFY(activate(*h));
        QVERIFY(h->favorites.addFavorite(files.path()) && h->favorites.addFavorite(files.filePath("other")));
        h->viewer.setTreePinned(true);
        h->viewer.setTreeVisible(true);
        showGrid();
    }
    void cleanup() {
        if (!h || !h->window || !samples) return;
        for (const char* name : {"deleteConfirmation", "settingsDialog"}) {
            QObject* dialog = h->object(name);
            QMetaObject::invokeMethod(dialog, "close");
            QTRY_VERIFY_WITH_TIMEOUT(!dialog->property("visible").toBool(), kWait);
        }
        QVERIFY(h->viewer.setProperty("highContrast", false) && h->viewer.setProperty("largeTargets", false));
        h->fileGrid.setKindFilter(QString());
        samples->setVisible(false);
        QTest::mouseMove(h->window, QPoint(1, 1));
        h->viewer.setFilmstripVisible(false);
        for (int i = 1; i <= 4; ++i) QVERIFY(QFileInfo::exists(photo(i)));
    }
    void cleanupTestCase() { h.reset(); }

    // On the fill, the ring has as little as 1.24:1 (dark) and 1.48:1 (light). With a gap, it stands on the page's own colour.
    // It stays inside the button, so nothing around it can cut it off, and the button and its text don't move.
    void theFocusRingLeavesAGapToTheFill_data() { buttons(); }
    void theFocusRingLeavesAGapToTheFill() {
        QFETCH(QString, name); QFETCH(QByteArray, fill);
        QQuickItem* button = focusButton(name);
        QVERIFY(button);
        for (const bool highContrast : {false, true}) for (const bool large : {false, true}) {
            QVERIFY(h->viewer.setProperty("highContrast", highContrast) && h->viewer.setProperty("largeTargets", large));
            item(name == "deleteConfirm" ? "deleteCancel" : "settingsButton")->forceActiveFocus(Qt::TabFocusReason);
            (void)h->window->grabWindow(); // runs the pending layout
            QVERIFY(!button->property("visualFocus").toBool());
            const QRectF edge = sceneRect(button);
            const auto content = contentOf(button);
            QVERIFY(!content.isEmpty());
            button->forceActiveFocus(Qt::TabFocusReason);
            (void)h->window->grabWindow();
            QCOMPARE(sceneRect(button), edge);
            QCOMPARE(contentOf(button), content);
            const auto rings = ringsOf(button);
            QCOMPARE(rings.size(), 1);
            const QRectF ring = sceneRect(rings.first().item);
            const qreal width = rings.first().width;
            QCOMPARE(width, tokens->property("focusWidth").toReal());
            QCOMPARE(ring, edge);
            QString where = QString("ring %1, high contrast %2, large targets %3").arg(text(ring)).arg(highContrast).arg(large);
            for (auto* around = button->parentItem(); around; around = around->parentItem())
                if (around->clip()) QVERIFY2(sceneRect(around).contains(ring), qPrintable(where + ", cut by " + text(sceneRect(around))));
            if (fill.isEmpty()) continue;
            QVERIFY(fillOf(button, token(fill.constData())));
            const QRectF filled = sceneRect(fillOf(button, token(fill.constData())));
            where += ", fill " + text(filled);
            for (const qreal room : {filled.left() - ring.left(), filled.top() - ring.top(), ring.right() - filled.right(), ring.bottom() - filled.bottom()})
                QVERIFY2(room >= width + 1, qPrintable(where)); // all of the line, and a gap
            for (const QRectF& part : content) QVERIFY2(filled.contains(part), qPrintable(where + ", icon or text " + text(part)));
        }
    }
    // What is drawn, in all palettes: the line against the first pixels on both sides of it.
    void theFocusRingIsSeenInEveryPalette_data() { buttons(); }
    void theFocusRingIsSeenInEveryPalette() {
        QFETCH(QString, name); QFETCH(QByteArray, fill);
        QQuickItem* button = focusButton(name);
        QVERIFY(button);
        (void)h->window->grabWindow();
        QCOMPARE(ringsOf(button).size(), 1);
        double weakest = 100, onFill = 100;
        inEveryPalette([&](const QString& palette, bool dark) {
            const QImage image = h->window->grabWindow();
            const Outline outline = ringsOf(button).value(0);
            QVERIFY(outline.item);
            const QRectF ring = sceneRect(outline.item);
            const int x = int(ring.center().x()), top = int(std::floor(ring.top()));
            QVERIFY2(top >= 2, qPrintable(text(ring)));
            const QColor line = image.pixelColor(x, top + 1), outside = image.pixelColor(x, top - 2), inside = image.pixelColor(x, int(std::ceil(ring.top() + outline.width)));
            const double ratio = std::min(contrastRatio(line, outside), contrastRatio(line, inside));
            weakest = std::min(weakest, ratio);
            if (!fill.isEmpty()) onFill = std::min(onFill, contrastRatio(token("focusRing"), token(fill.constData())));
            QVERIFY2(ratio >= kMinimum, qPrintable(QString("%1: %2:1, line %3, outside %4, inside %5").arg(palette).arg(ratio, 0, 'f', 2).arg(line.name(), outside.name(), inside.name())));
            if (name != "deleteConfirm" || std::find(std::begin(kFamilies), std::end(kFamilies), h->theme.family()) == std::end(kFamilies)) return;
            qInfo("%s: ring on the dialog %.2f:1, on the danger fill %.2f:1", qPrintable(palette), ratio, contrastRatio(token("focusRing"), token("danger")));
            capture(QString("delete-%1-%2").arg(h->theme.family()).arg(dark ? "dark" : "light"));
        });
        if (fill.isEmpty()) qInfo("%s: the ring has at least %.2f:1 in 80 palettes", qPrintable(name), weakest);
        else qInfo("%s: the ring has at least %.2f:1 in 80 palettes; on the fill it would have %.2f:1", qPrintable(name), weakest, onFill);
    }

    void theChangedDotIsSeenInEveryPalette_data() {
        QTest::addColumn<bool>("onSwitch");
        QTest::newRow("a row with a control") << false;
        QTest::newRow("a switch") << true;
    }
    void theChangedDotIsSeenInEveryPalette() {
        QFETCH(bool, onSwitch);
        h->viewer.setBoundaryMode("loop"); // not the default, and neither is the hidden filmstrip
        QObject* dialog = h->object("settingsDialog");
        QVERIFY(QMetaObject::invokeMethod(dialog, "openSection", Q_ARG(QVariant, QStringLiteral("browsing")), Q_ARG(QVariant, false)));
        QTRY_VERIFY_WITH_TIMEOUT(dialog->property("opened").toBool(), kWait);
        const auto inSwitch = [](QQuickItem* at) { for (; at; at = at->parentItem()) if (at->inherits("QQuickSwitch")) return true; return false; };
        QQuickItem* dot = nullptr;
        for (auto* part : within(dialog->property("contentItem").value<QQuickItem*>()))
            if (part->inherits("QQuickRectangle") && part->isVisible() && part->width() == 6 && part->height() == 6 && inSwitch(part) == onSwitch) dot = part;
        QVERIFY(dot);
        auto* background = dialog->property("background").value<QQuickItem*>();
        QVERIFY(background);
        double weakest[2] = {100, 100};
        QStringList below;
        inEveryPalette([&](const QString& palette, bool dark) {
            const double ratio = contrastRatio(dot->property("color").value<QColor>(), background->property("color").value<QColor>());
            weakest[dark] = std::min(weakest[dark], ratio);
            if (ratio < kMinimum) below << QString("%1 %2").arg(palette).arg(ratio, 0, 'f', 2);
        });
        QVERIFY2(below.isEmpty(), qPrintable(QString("%1 palettes below 3:1: %2").arg(below.size()).arg(below.join(", "))));
        qInfo("the dot has at least %.2f:1 in the light palettes and %.2f:1 in the dark ones", weakest[0], weakest[1]);
    }

    // The selection and hover fills are within 1.10:1 of each other, so a selected item needs a mark of its own.
    void everySelectedItemHasAPrimaryMark_data() {
        QTest::addColumn<QString>("kind");
        for (const char* kind : {"grid item", "folder", "favourite", "view button", "button that stays on", "type chip", "palette card", "filmstrip photo"}) // the last one leaves the grid
             QTest::newRow(kind) << kind;
    }
    void everySelectedItemHasAPrimaryMark() {
        QFETCH(QString, kind);
        item("settingsButton")->forceActiveFocus(Qt::TabFocusReason); // a focused item shows the focus ring instead
        h->fileGrid.select(h->fileGrid.rowOf(photo(2)));
        if (kind == "type chip") h->fileGrid.setKindFilter("image");
        if (kind == "favourite") h->favorites.setCurrentDirectory(files.path()); // as app/main.cpp does
        if (kind == "palette card") {
            QVERIFY(QMetaObject::invokeMethod(h->object("settingsDialog"), "openSection", Q_ARG(QVariant, QStringLiteral("appearance")), Q_ARG(QVariant, false)));
            QTRY_VERIFY_WITH_TIMEOUT(h->object("settingsDialog")->property("opened").toBool(), kWait);
        }
        if (kind == "filmstrip photo") {
            QVERIFY(QMetaObject::invokeMethod(h->window, "invoke", Q_ARG(QVariant, QStringLiteral("view-preview"))));
            h->viewer.setFilmstripVisible(true);
        }
        // The tree may still be reading the folders above, which moves the row.
        const auto bringIntoView = [&] {
            if (kind == "palette card" && item("paletteGrid")) QMetaObject::invokeMethod(item("paletteGrid")->parentItem(), "revealCurrent");
            if (kind == "folder" && h->folders.currentRow() >= 0)
                QMetaObject::invokeMethod(item("folderList"), "positionViewAtIndex", Q_ARG(int, h->folders.currentRow()), Q_ARG(int, 1 /* ListView.Center */));
            return true;
        };
        // One that is selected and one like it that isn't. The open photo is neither, because its "Viewing" tag is a mark too.
        const auto one = [&](bool selected) -> QQuickItem* {
            if (kind == "grid item") return cell(selected ? 2 : 3);
            if (kind == "button that stays on") return item(selected ? "foldersToggle" : "openButton");
            if (kind == "palette card" || kind == "filmstrip photo") {
                const bool card = kind == "palette card";
                for (auto* candidate : within(item(card ? "paletteGrid" : "filmstripList"))) {
                    const QVariant state = candidate->property(card ? "selected" : "isCurrent");
                    if (state.isValid() && candidate->isVisible() && state.toBool() == selected) return candidate;
                }
                return nullptr;
            }
            const QString name = kind == "folder" ? "folderRow" : kind == "favourite" ? "favoriteRow" : "";
            const char* state = name.isEmpty() ? "selected" : "isCurrent";
            for (auto* candidate : within(h->window->contentItem())) {
                const QString own = candidate->objectName();
                if (!name.isEmpty() ? own != name : !own.startsWith(kind == "type chip" ? "gridKind-" : "contentMode-")) continue;
                if (candidate->isVisible() && candidate->property(state).toBool() == selected) return candidate;
            }
            return nullptr;
        };
        const auto marksOf = [&](bool selected) { auto* at = one(selected); return at ? primaryMarks(at, kind != "palette card") : QList<QPoint>(); };
        QTRY_VERIFY_WITH_TIMEOUT(bringIntoView() && one(true) && one(false), kWait);
        if (kind == "grid item") QTRY_VERIFY_WITH_TIMEOUT(one(true)->property("isSelected").toBool() && !one(false)->property("isSelected").toBool(), kWait);
        if (kind == "button that stays on") QVERIFY(one(true)->property("checked").toBool());
        for (const char* family : kFamilies) for (const bool dark : {false, true}) {
            setTheme(family, dark);
            if (QTest::currentTestFailed()) return;
            const QString where = QString("%1, %2 %3").arg(kind).arg(family).arg(dark ? "dark" : "light");
            QVERIFY2(!marksOf(true).isEmpty(), qPrintable(where + ": no ring or bar"));
            QVERIFY2(one(false) && marksOf(false).isEmpty(), qPrintable(where + ": an item that isn't selected has a mark"));
            const auto drawn = [&] { // on screen, with nothing in front of it
                bringIntoView();
                const QImage image = h->window->grabWindow();
                const auto marks = marksOf(true);
                return std::any_of(marks.begin(), marks.end(), [&](QPoint at) { return image.rect().contains(at) && contrastRatio(image.pixelColor(at), token("primary")) < 1.2; });
            };
            QTRY_VERIFY2_WITH_TIMEOUT(drawn(), qPrintable(where + ": the mark isn't drawn"), kWait);
        }
    }
};

QTEST_MAIN(ContrastUiTests)
#include "contrast_ui_tests.moc"
