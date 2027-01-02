// CONTRAST-AFTER-E6: marks that colour alone has to carry, measured in the shipped Main.qml. The focus ring of a filled button, the
// changed-setting dot, and the ring or bar that tells a selected item from the one under the pointer. ACCENT-TEXT-CONTRAST: the texts
// and the icon that had the accent colour or the primary one.
// One window for the whole program. The trash is a fake, and every file and setting belongs to the test.
// GLANCELOT_CONTRAST_EVIDENCE=<folder> also saves pictures of the delete confirmation.
#include "ui_test_support.hpp"
#include "theme_contrast.hpp"
#include <QQmlComponent>
#include <QQmlContext>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <memory>

using glancelot::theme::contrastRatio;
namespace {
constexpr int kWait = 10000;
constexpr double kMinimum = glancelot::theme::nonTextMinimum; // WCAG 2.2 SC 1.4.11
const char* const kFamilies[] = {"slate-ice", "olive", "amber"}; // the supplied branding, the weakest primary, the palest accent

// The buttons whose ring is measured. A name that starts with "sample" is in `samples`. The fill is the colour's token, and empty for a
// button without a fill of its own.
struct Measured { const char* row; const char* name; const char* fill; };
const Measured kButtons[] = {
    {"danger, in the delete confirmation", "deleteConfirm", "danger"},
    {"primary, in the status bar", "gridOpenSelected", "primary"}, // the tightest place: 2 px of room with large targets
    {"danger, icon only", "sampleDanger", "danger"},
    {"primary, icon only", "samplePrimary", "primary"},
    {"close of the title bar, under the pointer", "sampleCaptionClose", "danger"},
    {"quiet, icon only", "sampleQuiet", ""},
    {"selected, icon only", "sampleSelected", ""},
};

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
    void showGrid() {
        QVERIFY(QMetaObject::invokeMethod(h->window, "invoke", Q_ARG(QVariant, QStringLiteral("view-grid"))));
        QTRY_VERIFY_WITH_TIMEOUT(!h->fileGrid.loading() && h->fileGrid.count() == 5, kWait); // four photos and a folder
        QTRY_COMPARE_WITH_TIMEOUT(h->fileGrid.selectedCount(), 1, kWait); // the grid selects the viewed photo a moment later
    }
    QQuickItem* cell(int number) const {
        for (auto* one : namedAll(h->window, "photoGridCell")) if (one->isVisible() && QFileInfo(one->property("path").toString()).fileName() == QString("p%1.png").arg(number)) return one;
        return nullptr;
    }
    // One of kButtons, with the focus that the Tab key gives.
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
    // The dots of changed settings: one in a row with a control, and one in a switch.
    QQuickItem* changedDot(QObject* dialog, bool onSwitch) const {
        const auto inSwitch = [](QQuickItem* at) { for (; at; at = at->parentItem()) if (at->inherits("QQuickSwitch")) return true; return false; };
        QQuickItem* dot = nullptr;
        for (auto* part : within(dialog->property("contentItem").value<QQuickItem*>()))
            if (part->inherits("QQuickRectangle") && part->isVisible() && part->width() == 6 && part->height() == 6 && inSwitch(part) == onSwitch) dot = part;
        return dot;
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
        for (const char* name : {"deleteConfirmation", "settingsDialog", "monitorSettings"}) {
            QObject* dialog = h->object(name);
            QMetaObject::invokeMethod(dialog, "close");
            QTRY_VERIFY_WITH_TIMEOUT(!dialog->property("visible").toBool(), kWait);
        }
        QVERIFY(h->viewer.setProperty("highContrast", false) && h->viewer.setProperty("largeTargets", false));
        QVERIFY(h->object("deleteConfirmation")->setProperty("modal", true));
        h->fileGrid.setKindFilter(QString());
        samples->setVisible(false);
        QTest::mouseMove(h->window, QPoint(1, 1));
        h->viewer.setFilmstripVisible(false);
        for (int i = 1; i <= 4; ++i) QVERIFY(QFileInfo::exists(photo(i)));
    }
    void cleanupTestCase() { h.reset(); }

    // On the fill, the ring has as little as 1.24:1 (dark) and 1.48:1 (light). With a gap, it stands on the page's own colour.
    // It stays inside the button, so nothing around it can cut it off, and the button and its text don't move.
    void theFocusRingLeavesAGapToTheFill_data() {
        QTest::addColumn<QString>("name"); QTest::addColumn<QByteArray>("fill");
        for (const Measured& one : kButtons) QTest::newRow(one.row) << one.name << QByteArray(one.fill);
    }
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
    // The same for the chosen page in "Displays and workspaces", whose tab has the primary fill. What is drawn counts: the line against
    // the pixels on both sides of it.
    void theRingOfAChosenTabIsSeenOnBothSides_data() {
        QTest::addColumn<QString>("family"); QTest::addColumn<bool>("dark");
        for (const char* family : kFamilies) for (const bool dark : {false, true}) QTest::addRow("%s %s", family, dark ? "dark" : "light") << family << dark;
    }
    void theRingOfAChosenTabIsSeenOnBothSides() {
        QFETCH(QString, family); QFETCH(bool, dark);
        setTheme(family, dark);
        QObject* dialog = h->object("monitorSettings");
        QVERIFY(dialog);
        QMetaObject::invokeMethod(dialog, "open");
        QTRY_VERIFY_WITH_TIMEOUT(dialog->property("opened").toBool(), kWait);
        QQuickItem* tab = nullptr;
        for (auto* part : within(dialog->property("contentItem").value<QQuickItem*>()))
            if (part->inherits("QQuickTabButton") && part->property("checked").toBool()) tab = part;
        QVERIFY(tab);
        (void)h->window->grabWindow();
        const auto covers = [&] { const auto* fill = fillOf(tab, token("primary")); return fill && fill->width() * fill->height() >= tab->width() * tab->height(); };
        item("monitorDisplayChoice")->forceActiveFocus(Qt::TabFocusReason);
        QVERIFY(covers()); // without the focus the fill is the whole tab
        tab->forceActiveFocus(Qt::TabFocusReason);
        QVERIFY(tab->property("visualFocus").toBool());
        const QImage image = h->window->grabWindow();
        const auto rings = ringsOf(tab);
        QCOMPARE(rings.size(), 1);
        QVERIFY(fillOf(tab, token("primary")));
        const QRectF ring = sceneRect(rings.first().item);
        const int x = int(ring.center().x()), top = int(std::floor(ring.top())), below = int(std::ceil(ring.top() + rings.first().width));
        QVERIFY2(top >= 2 && image.rect().contains(x, below), qPrintable(text(ring)));
        const QColor line = image.pixelColor(x, top + 1), outside = image.pixelColor(x, top - 2), inside = image.pixelColor(x, below);
        const QString seen = QString("line %1, outside %2, inside %3").arg(line.name(), outside.name(), inside.name());
        QCOMPARE(line, token("focusRing"));
        QVERIFY2(contrastRatio(line, outside) >= kMinimum && contrastRatio(line, inside) >= kMinimum, qPrintable(seen));
        QVERIFY2(inside != token("primary"), qPrintable(seen));
    }
    // The rings of all buttons, the dots, and the texts and the icon that had the accent or the primary colour, in one pass over the 80 built-in palettes, because a change of palette is what takes the
    // time. Of a ring it looks at what is drawn: the line against the first pixels on both sides of it. What can't be seen is
    // collected, so that one miss doesn't hide the others.
    void theRingsAndTheDotAreSeenInEveryPalette() {
        QMap<QString, QStringList> misses;
        // The dots exist, with their colours, also while the settings are closed.
        h->viewer.setBoundaryMode("loop"); // not the default, and neither is the hidden filmstrip
        QObject* settings = h->object("settingsDialog");
        QVERIFY(QMetaObject::invokeMethod(settings, "openSection", Q_ARG(QVariant, QStringLiteral("browsing")), Q_ARG(QVariant, false)));
        QTRY_VERIFY_WITH_TIMEOUT(settings->property("opened").toBool(), kWait);
        const QPointer<QQuickItem> dots[] = {changedDot(settings, false), changedDot(settings, true)};
        const char* const dotRows[] = {"the dot in a row with a control", "the dot of a switch"};
        QVERIFY(dots[0]);
        QVERIFY(dots[1]);
        const QPointer<QQuickItem> page = settings->property("background").value<QQuickItem*>();
        QVERIFY(page);
        // Likewise the answer to an import, an export or a reset, and three places in the details of a photo.
        struct Written { const char* row; QPointer<QQuickItem> part, page; double minimum, weakest = 100; };
        QQuickItem* details = item("metadataHud");
        QVERIFY(details);
        QVERIFY(settings->setProperty("settingsFeedback", "An answer"));
        const auto saying = [](QQuickItem* root, const char* property, const QString& value) -> QQuickItem* {
            for (auto* part : within(root)) if (part->property(property).toString() == value) return part;
            return nullptr;
        };
        Written written[] = {
            {"the answer in the settings", saying(settings->property("contentItem").value<QQuickItem*>(), "text", "An answer"), page, glancelot::theme::textMinimum},
            {"the exposure in the details", item("exposureSummary"), details, glancelot::theme::textMinimum},
            {"\"filtered\" in the details", saying(details, "text", "filtered"), details, glancelot::theme::textMinimum},
            {"the pin of a place in the details", saying(details, "name", "map-pin"), details, kMinimum},
        };
        for (const Written& one : written) QVERIFY2(one.part, one.row);
        QMetaObject::invokeMethod(settings, "close");
        QTRY_VERIFY_WITH_TIMEOUT(!settings->property("visible").toBool(), kWait);

        // All buttons on screen at once: a modal dialog would dim the others and keep the pointer from them.
        QVERIFY(h->object("deleteConfirmation")->setProperty("modal", false));
        QVERIFY(focusButton("deleteConfirm"));
        QVERIFY(focusButton("sampleCaptionClose")); // last, so the pointer stays on it
        QQuickItem* found[std::size(kButtons)];
        for (size_t i = 0; i < std::size(kButtons); ++i) {
            found[i] = item(kButtons[i].name);
            QVERIFY2(found[i] && found[i]->isVisible() && found[i]->isEnabled(), kButtons[i].name);
        }

        double weakest[std::size(kButtons)], onFill[std::size(kButtons)], weakestDot[2][2] = {{100, 100}, {100, 100}};
        std::fill(std::begin(weakest), std::end(weakest), 100.0);
        std::fill(std::begin(onFill), std::end(onFill), 100.0);
        int palettes = 0;
        QElapsedTimer clock;
        clock.start();
        for (const bool dark : {false, true}) for (const auto& entry : h->theme.families()) { // this order changes one thing at a time
            const QString family = entry.toMap().value("id").toString(), palette = family + (dark ? " dark" : " light");
            setTheme(family, dark);
            if (QTest::currentTestFailed()) return;
            ++palettes;
            for (const int i : {0, 1}) {
                QVERIFY(dots[i] && page);
                const double ratio = contrastRatio(dots[i]->property("color").value<QColor>(), page->property("color").value<QColor>());
                weakestDot[i][dark] = std::min(weakestDot[i][dark], ratio);
                if (ratio < kMinimum) misses[dotRows[i]] << QString("%1 %2:1").arg(palette).arg(ratio, 0, 'f', 2);
            }
            for (Written& one : written) {
                QVERIFY2(one.part && one.page, one.row);
                const double ratio = contrastRatio(one.part->property("color").value<QColor>(), one.page->property("color").value<QColor>());
                one.weakest = std::min(one.weakest, ratio);
                if (ratio < one.minimum) misses[one.row] << QString("%1 %2:1").arg(palette).arg(ratio, 0, 'f', 2);
            }
            for (size_t i = 0; i < std::size(kButtons); ++i) {
                const Measured& one = kButtons[i];
                found[i]->forceActiveFocus(Qt::TabFocusReason);
                const QImage image = h->window->grabWindow(); // after the first one it draws only what the focus changed
                const auto rings = ringsOf(found[i]);
                if (!found[i]->property("visualFocus").toBool() || rings.size() != 1) { misses[one.row] << QString("%1 has %2 rings").arg(palette).arg(rings.size()); continue; }
                if (*one.fill && !fillOf(found[i], token(one.fill))) misses[one.row] << palette + " has no fill";
                const QRectF ring = sceneRect(rings.first().item);
                const int x = int(ring.center().x()), top = int(std::floor(ring.top())), below = int(std::ceil(ring.top() + rings.first().width));
                QVERIFY2(top >= 2 && image.rect().contains(x, below), qPrintable(one.row + QString(": ") + text(ring)));
                const QColor line = image.pixelColor(x, top + 1), outside = image.pixelColor(x, top - 2), inside = image.pixelColor(x, below);
                const double ratio = std::min(contrastRatio(line, outside), contrastRatio(line, inside));
                weakest[i] = std::min(weakest[i], ratio);
                if (*one.fill) onFill[i] = std::min(onFill[i], contrastRatio(token("focusRing"), token(one.fill)));
                if (ratio < kMinimum) misses[one.row] << QString("%1 %2:1 (line %3, outside %4, inside %5)").arg(palette).arg(ratio, 0, 'f', 2).arg(line.name(), outside.name(), inside.name());
                if (i == 0 && std::find(std::begin(kFamilies), std::end(kFamilies), family) != std::end(kFamilies))
                    qInfo("%s: ring on the dialog %.2f:1, on the danger fill %.2f:1", qPrintable(palette), ratio, contrastRatio(token("focusRing"), token("danger")));
            }
        }
        qInfo("%d palettes in %.1f s", palettes, double(clock.elapsed()) / 1000);
        for (size_t i = 0; i < std::size(kButtons); ++i) {
            if (*kButtons[i].fill) qInfo("%s: the ring has at least %.2f:1; on the fill it would have %.2f:1", kButtons[i].row, weakest[i], onFill[i]);
            else qInfo("%s: the ring has at least %.2f:1", kButtons[i].row, weakest[i]);
        }
        for (const int i : {0, 1}) qInfo("%s has at least %.2f:1 in the light palettes and %.2f:1 in the dark ones", dotRows[i], weakestDot[i][0], weakestDot[i][1]);
        for (const Written& one : written) qInfo("%s has at least %.2f:1", one.row, one.weakest);
        QCOMPARE(palettes, 80);
        QString report;
        for (auto at = misses.cbegin(); at != misses.cend(); ++at) report += QString("\n%1, %2 misses: %3").arg(at.key()).arg(at->size()).arg(at->join("; "));
        QVERIFY2(misses.isEmpty(), qPrintable("can't be seen:" + report));
    }
    // The pictures for the handoff, of the dialog as the user gets it. Only with the evidence folder.
    void theDeleteConfirmationIsPictured() {
        if (qEnvironmentVariableIsEmpty("GLANCELOT_CONTRAST_EVIDENCE")) return;
        QVERIFY(focusButton("deleteConfirm"));
        for (const char* family : kFamilies) for (const bool dark : {false, true}) {
            setTheme(family, dark);
            capture(QString("delete-%1-%2").arg(family).arg(dark ? "dark" : "light"));
            if (QTest::currentTestFailed()) return;
        }
    }

    // The selection and hover fills are within 1.10:1 of each other, so a selected item needs a mark of its own.
    // The kinds that are on screen together share the changes of palette, and every miss is reported.
    void everySelectedItemHasAPrimaryMark_data() {
        QTest::addColumn<QStringList>("kinds");
        QTest::newRow("in the grid") << QStringList{"grid item", "folder", "favourite", "view button", "button that stays on", "type chip"};
        QTest::newRow("in the filter's line") << QStringList{"filter pin"};
        QTest::newRow("in the settings") << QStringList{"palette card"};
        QTest::newRow("beside the photo") << QStringList{"filmstrip photo"}; // the last one, because it leaves the grid
    }
    void everySelectedItemHasAPrimaryMark() {
        QFETCH(QStringList, kinds);
        item("settingsButton")->forceActiveFocus(Qt::TabFocusReason); // a focused item shows the focus ring instead
        if (kinds.contains("type chip")) h->fileGrid.setKindFilter("image");
        if (kinds.contains("filter pin")) { h->fileGrid.setFilter("p", true); QTRY_VERIFY_WITH_TIMEOUT(item("gridFilterBar")->isVisible(), kWait); }
        const auto unfiltered = qScopeGuard([&] { if (kinds.contains("filter pin")) { h->fileGrid.setFilterPersistent(false); h->fileGrid.clearFilter(); } });
        h->fileGrid.select(h->fileGrid.rowOf(photo(2)));
        if (kinds.contains("favourite")) h->favorites.setCurrentDirectory(files.path()); // as app/main.cpp does
        if (kinds.contains("palette card")) {
            QVERIFY(QMetaObject::invokeMethod(h->object("settingsDialog"), "openSection", Q_ARG(QVariant, QStringLiteral("appearance")), Q_ARG(QVariant, false)));
            QTRY_VERIFY_WITH_TIMEOUT(h->object("settingsDialog")->property("opened").toBool(), kWait);
        }
        if (kinds.contains("filmstrip photo")) {
            QVERIFY(QMetaObject::invokeMethod(h->window, "invoke", Q_ARG(QVariant, QStringLiteral("view-preview"))));
            h->viewer.setFilmstripVisible(true);
        }
        // The tree may still be reading the folders above, which moves the row.
        const auto bringIntoView = [&] {
            if (kinds.contains("palette card") && item("paletteGrid")) QMetaObject::invokeMethod(item("paletteGrid")->parentItem(), "revealCurrent");
            if (kinds.contains("folder") && h->folders.currentRow() >= 0)
                QMetaObject::invokeMethod(item("folderList"), "positionViewAtIndex", Q_ARG(int, h->folders.currentRow()), Q_ARG(int, 1 /* ListView.Center */));
        };
        // One that is selected and one like it that isn't. The open photo is neither, because its "Viewing" tag is a mark too.
        const auto one = [&](const QString& kind, bool selected) -> QQuickItem* {
            if (kind == "grid item") return cell(selected ? 2 : 3);
            if (kind == "button that stays on") return item(selected ? "foldersToggle" : "openButton");
            if (kind == "filter pin") return item(selected ? "gridFilterPersistenceButton" : "gridFilterClearButton");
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
        const auto marksOf = [&](const QString& kind, bool selected) { auto* at = one(kind, selected); return at ? primaryMarks(at, kind != "palette card") : QList<QPoint>(); };
        for (const QString& kind : kinds) QTRY_VERIFY2_WITH_TIMEOUT((bringIntoView(), one(kind, true) && one(kind, false)), qPrintable(kind), kWait);
        if (kinds.contains("grid item")) QTRY_VERIFY_WITH_TIMEOUT(one("grid item", true)->property("isSelected").toBool() && !one("grid item", false)->property("isSelected").toBool(), kWait);
        if (kinds.contains("button that stays on")) QVERIFY(one("button that stays on", true)->property("checked").toBool());
        QStringList misses;
        bool patient = true; // after one that isn't drawn in time, the other palettes are looked at once
        for (const char* family : kFamilies) for (const bool dark : {false, true}) {
            setTheme(family, dark);
            if (QTest::currentTestFailed()) return;
            const QString where = QString(", %1 %2").arg(family).arg(dark ? "dark" : "light");
            QStringList marked;
            for (const QString& kind : kinds) {
                if (marksOf(kind, true).isEmpty()) misses << kind + where + ": no ring or bar"; else marked << kind;
                if (!one(kind, false) || !marksOf(kind, false).isEmpty()) misses << kind + where + ": an item that isn't selected has a mark, or there is none to compare with";
            }
            const auto undrawn = [&] { // the marks that aren't on screen, or have something in front of them
                bringIntoView();
                const QImage image = h->window->grabWindow();
                QStringList left;
                for (const QString& kind : marked) {
                    const auto marks = marksOf(kind, true);
                    if (std::none_of(marks.begin(), marks.end(), [&](QPoint at) { return image.rect().contains(at) && contrastRatio(image.pixelColor(at), token("primary")) < 1.2; })) left << kind;
                }
                return left;
            };
            QStringList left = undrawn();
            if (patient && !left.isEmpty()) patient = QTest::qWaitFor([&] { left = undrawn(); return left.isEmpty(); }, kWait);
            for (const QString& kind : left) misses << kind + where + ": the mark isn't drawn";
        }
        QVERIFY2(misses.isEmpty(), qPrintable(QString("%1 misses:\n").arg(misses.size()) + misses.join("\n")));
    }
    // MENU-ROW-CONTRAST: the fill of the row that a key has chosen is faint in every palette. The focus ring around it isn't.
    void theMenuRowChosenByKeyStandsOut_data() {
        QTest::addColumn<QString>("menu");
        for (const char* menu : {"markFilterMenu", "gridContextMenu", "folderRowMenu", "favoriteItemMenu", "fileOrder"}) QTest::newRow(menu) << QString(menu);
    }
    void theMenuRowChosenByKeyStandsOut() {
        QFETCH(QString, menu);
        const bool list = menu == "fileOrder"; // a UiComboBox in the settings
        if (list) {
            QVERIFY(QMetaObject::invokeMethod(h->object("settingsDialog"), "openSection", Q_ARG(QVariant, QStringLiteral("browsing")), Q_ARG(QVariant, false)));
            QTRY_VERIFY_WITH_TIMEOUT(h->object("settingsDialog")->property("opened").toBool() && item(menu), kWait);
            // The dialog gives the focus to the button of the section a moment later.
            QTRY_VERIFY_WITH_TIMEOUT(h->window->activeFocusItem() && h->window->activeFocusItem()->property("text").toString() == "Browsing", kWait);
            item(menu)->forceActiveFocus(Qt::TabFocusReason);
            QVERIFY(item(menu)->hasActiveFocus());
            QTest::keyClick(h->window, Qt::Key_Space);
        } else if (menu == "folderRowMenu") h->object("folderRowMenu")->setProperty("path", files.path()); // its rows need a folder
        if (menu == "gridContextMenu") { // its rows are on only while the grid has the keys, and the test before left it
            showGrid(); if (QTest::currentTestFailed()) return;
            QMetaObject::invokeMethod(item("photoGrid"), "focusGrid");
            QTRY_COMPARE_WITH_TIMEOUT(h->window->property("focusRegion").toString(), QString("grid"), kWait);
        }
        if (!list) QVERIFY(QMetaObject::invokeMethod(h->object(menu.toUtf8().constData()), "open"));
        QObject* popup = list ? item(menu)->property("popup").value<QObject*>() : h->object(menu.toUtf8().constData());
        QVERIFY(popup);
        const auto closed = qScopeGuard([&] {
            QMetaObject::invokeMethod(popup, "close"); (void)QTest::qWaitFor([&] { return !popup->property("visible").toBool(); }, kWait);
            if (menu == "gridContextMenu") QMetaObject::invokeMethod(h->window, "invoke", Q_ARG(QVariant, QStringLiteral("view-preview"))); // where each row begins
        });
        QTRY_VERIFY_WITH_TIMEOUT(popup->property("opened").toBool(), kWait);
        const auto ringed = [&] {
            QList<QQuickItem*> rows;
            for (auto* back : namedAll(h->window, "menuRowBack")) if (back->isVisible() && back->height() > 0 && outlineOf(back).width >= 2) rows << back;
            return rows;
        };
        if (!list) QCOMPARE(ringed().size(), 0); // no key yet
        for (int i = 0; i < 12 && (i == 0 || ringed().isEmpty()); ++i) { QTest::keyClick(h->window, Qt::Key_Down); QCoreApplication::processEvents(); }
        QCOMPARE(ringed().size(), 1);
        QQuickItem* row = ringed().first();
        double weakest = 100;
        QStringList misses;
        const auto look = [&](const QString& palette) {
            const QImage image = h->window->grabWindow();
            const QRectF box = sceneRect(row);
            const int y = int(box.center().y()), left = int(std::ceil(box.left()));
            if (left < 3 || !image.rect().contains(left, y)) { misses << palette + ": outside the window"; return; }
            const QColor line = image.pixelColor(left + 1, y), around = image.pixelColor(left - 2, y);
            weakest = std::min(weakest, contrastRatio(line, around));
            if (line != token("focusRing") || contrastRatio(line, around) < kMinimum) misses << QString("%1 %2 on %3").arg(palette, line.name(), around.name());
        };
        for (const bool dark : {false, true}) for (const auto& entry : h->theme.families()) {
            const QString family = entry.toMap().value("id").toString();
            if (menu != "markFilterMenu" && std::find(std::begin(kFamilies), std::end(kFamilies), family) == std::end(kFamilies)) continue; // all draw the same item
            setTheme(family, dark);
            if (QTest::currentTestFailed()) return;
            look(family + (dark ? " dark" : " light"));
        }
        QVERIFY(h->viewer.setProperty("highContrast", true)); QCoreApplication::processEvents();
        look("high contrast");
        qInfo("%s: the ring has at least %.2f:1", qPrintable(menu), weakest);
        QVERIFY2(misses.isEmpty(), qPrintable(misses.join("; ")));
    }
};

QTEST_MAIN(ContrastUiTests)
#include "contrast_ui_tests.moc"
