// DIALOG-FRAME: every dialog follows the rule of ui/UiDialog.qml, checked through the shipped Main.qml: placement, first focus and
// its ring, order of the buttons, Escape, what a screen reader hears, and buttons that stay in the smallest window with large text.
// One window for the whole program. The trash is a fake, and every file and setting belongs to the test.
// GLANCELOT_DIALOG_EVIDENCE=<folder> also saves pictures.
#include "ui_test_support.hpp"
#include "diagnostics_folder.hpp"
#include "selection_export_service.hpp"
#include "glancelot/copy_move_service.hpp"
#include "glancelot/settings_file.hpp"
#include <QAccessible>
#include <QPointer>
#include <QStyleHints>
#include <qpa/qwindowsysteminterface.h>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

using namespace glancelot;
namespace {
constexpr int kWait = 10000;
const QSize kLarge(1280, 800), kSmall(540, 360);
const QString kLongPart = QStringLiteral("a-long-folder-name-as-found-in-real-photo-archives/2026-12-24-winter-holiday-in-the-mountains-with-the-whole-family");

struct FakeTrash final : TrashBackend { // moves nothing
    std::shared_ptr<std::atomic<int>> calls;
    explicit FakeTrash(std::shared_ptr<std::atomic<int>> counter) : calls(std::move(counter)) {}
    DeleteResult moveToTrash(const MutationTarget& target) override { ++*calls; return {target.path, DeleteOutcome::InUse, {}}; }
};
QByteArray bytesOf(const QString& path) { QFile file(path); return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<missing>"); }
bool write(const QString& path, const QByteArray& bytes) { QFile file(path); return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(); }
QRectF sceneRect(QQuickItem* item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); }

// How to open one dialog, and what is what in it. Controls are found by what they say, so the table also runs on older sources.
struct Row {
    const char* name;
    QString title;       // empty: found by objectName `object`
    const char* object;
    std::function<void()> open;
    QString safe;        // the button that changes nothing
    QString action;      // empty: there is only one button
    bool destructive;
    const char* field;   // class of the first field, for a dialog that starts with typing; null: the safe button is first,
                         // "action": the action is, because it loses nothing (paste, which replaces no file)
    bool layoutOnly = false; // a state that is reached only during work, set up for the layout
};
} // namespace

class DialogFrameUiTests : public QObject {
    Q_OBJECT
    QTemporaryDir config, files;
    std::shared_ptr<std::atomic<int>> trashed = std::make_shared<std::atomic<int>>(0);
    std::unique_ptr<Harness> h;
    std::vector<Row> rows;
    QString photo, exported;

    QObject* object(const char* name) const { return h->object(name); }
    QObject* exportFlow() const { auto* loader = object("exportFlow"); return loader ? loader->property("item").value<QObject*>() : nullptr; }
    static bool isOpen(QObject* dialog) { return dialog && dialog->property("opened").toBool(); }
    QObject* dialogOf(const Row& row) const {
        for (auto* dialog : h->window->findChildren<QObject*>()) {
            if (!dialog->inherits("QQuickDialog")) continue;
            if (row.title.isEmpty() ? dialog->objectName() == row.object : dialog->property("title").toString() == row.title && isOpen(dialog)) return dialog;
        }
        return nullptr;
    }
    static QQuickItem* frameOf(QObject* dialog) {
        auto* content = dialog ? dialog->property("contentItem").value<QQuickItem*>() : nullptr;
        return content ? content->parentItem() : nullptr;
    }
    static QList<QQuickItem*> within(QQuickItem* root) {
        QList<QQuickItem*> all, pending{root};
        while (!pending.isEmpty()) { auto* item = pending.takeFirst(); if (!item) continue; all << item; pending << item->childItems(); }
        return all;
    }
    static QQuickItem* button(QQuickItem* root, const QString& text) {
        for (auto* item : within(root)) if (item->inherits("QQuickAbstractButton") && item->isVisible() && item->property("text").toString() == text && !item->property("iconOnly").toBool()) return item;
        return nullptr;
    }
    static QQuickItem* ofClass(QQuickItem* root, const char* type) {
        for (auto* item : within(root)) if (item->inherits(type) && item->isVisible()) return item;
        return nullptr;
    }
    QQuickItem* firstOf(const Row& row, QQuickItem* frame) const { return !row.field ? button(frame, row.safe) : qstrcmp(row.field, "action") ? ofClass(frame, row.field) : button(frame, row.action); }
    void invoke(QObject* target, const char* method, const QVariant& a = {}, const QVariant& b = {}, const QVariant& c = {}) {
        QVERIFY(target);
        const bool ok = !a.isValid() ? QMetaObject::invokeMethod(target, method)
                      : !b.isValid() ? QMetaObject::invokeMethod(target, method, Q_ARG(QVariant, a))
                      : !c.isValid() ? QMetaObject::invokeMethod(target, method, Q_ARG(QVariant, a), Q_ARG(QVariant, b))
                                     : QMetaObject::invokeMethod(target, method, Q_ARG(QVariant, a), Q_ARG(QVariant, b), Q_ARG(QVariant, c));
        QVERIFY2(ok, method);
    }
    QString focusNow() const {
        auto* item = h->window->activeFocusItem();
        return QString("; focus is on %1 '%2', window active %3").arg(item ? item->metaObject()->className() : "nothing", item ? item->objectName() : "").arg(h->window->isActive());
    }
    void press(QQuickItem* control) {
        QVERIFY(control);
        QCoreApplication::processEvents(); // a page that just opened gives the focus to its own first control
        control->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(h->window, Qt::Key_Space);
    }
    // A button on a page of Settings, whatever the punctuation at the end of its text.
    void pressReset(const QString& section, const QString& text) {
        invoke(object("settingsDialog"), "openSection", section, false);
        QTRY_VERIFY_WITH_TIMEOUT(isOpen(object("settingsDialog")), kWait);
        const auto find = [&]() -> QQuickItem* {
            for (auto* item : within(frameOf(object("settingsDialog"))))
                if (item->inherits("QQuickAbstractButton") && item->isVisible() && item->property("text").toString().startsWith(text)) return item;
            return nullptr;
        };
        QTRY_VERIFY2_WITH_TIMEOUT(find() && find()->isEnabled(), qPrintable(text), kWait);
        press(find());
    }
    void showTree() {
        h->viewer.setTreePinned(true);
        h->viewer.setTreeVisible(true);
        QTRY_VERIFY_WITH_TIMEOUT(h->window->activeFocusItem() && h->window->activeFocusItem()->objectName() == "folderRow", kWait); // which it takes when it appears
    }
    void openAlias(QQuickWindow* window) {
        if (!h->viewer.treeVisible()) showTree(); // a reset hides it
        auto* favorites = window->findChild<QQuickItem*>("favoritesList");
        if (!favorites) favorites = h->window->findChild<QQuickItem*>("favoritesList");
        QTRY_VERIFY_WITH_TIMEOUT(favorites && favorites->isVisible(), kWait);
        favorites->setProperty("currentIndex", 0);
        favorites->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(window, Qt::Key_Menu);
        QObject* menu = object("favoriteItemMenu");
        QTRY_VERIFY_WITH_TIMEOUT(menu && menu->property("opened").toBool(), kWait);
        for (int i = 0; i < menu->property("count").toInt(); ++i) {
            QQuickItem* item = nullptr;
            QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, i));
            if (item && item->property("text").toString().endsWith("alias…")) menu->setProperty("currentIndex", i);
        }
        QTest::keyClick(window, Qt::Key_Return); // as the keyboard does it, so that the menu closes after the choice
        QTRY_VERIFY_WITH_TIMEOUT(!menu->property("visible").toBool(), kWait);
    }
    void openExport() {
        h->viewer.trigger("export-selection");
        QTRY_VERIFY_WITH_TIMEOUT(exportFlow() && exportFlow()->property("phase").toString() == "ready", kWait);
        auto* field = exportFlow()->findChild<QQuickItem*>("exportDestination");
        QVERIFY(field);
        field->setProperty("text", exported);
    }
    void askToReplace() {
        openExport();
        press(button(frameOf(exportFlow()->findChild<QObject*>("exportDialog")), "Export"));
        QTRY_COMPARE_WITH_TIMEOUT(exportFlow()->property("phase").toString(), QString("replace"), kWait);
    }
    void openRow(const Row& row) {
        row.open();
        if (QTest::currentTestFailed()) return;
        QTRY_VERIFY2_WITH_TIMEOUT(isOpen(dialogOf(row)), qPrintable(row.name + focusNow()), kWait);
        QTRY_VERIFY2_WITH_TIMEOUT(firstOf(row, frameOf(dialogOf(row))), row.name, kWait);
        (void)h->window->grabWindow(); // runs the pending layout
    }
    bool nothingOpen() const {
        for (auto* dialog : h->window->findChildren<QObject*>()) if (dialog->inherits("QQuickDialog") && dialog->property("visible").toBool()) return false;
        return true;
    }
    void closeAll() {
        for (int round = 0; round < 3; ++round) {
            QList<QPointer<QObject>> open; // closing one may delete another
            for (auto* dialog : h->window->findChildren<QObject*>()) if (dialog->inherits("QQuickDialog") && dialog->property("visible").toBool()) open << dialog;
            for (const auto& dialog : open) if (dialog) QMetaObject::invokeMethod(dialog, "close");
        }
        QTRY_VERIFY_WITH_TIMEOUT(nothingOpen(), kWait);
    }
    void resize(QSize size) {
        h->window->resize(size);
        QTRY_COMPARE_WITH_TIMEOUT(h->window->size(), size, kWait);
        (void)h->window->grabWindow();
    }
    void scaleText(qreal scale, bool largeTargets = false) {
        QVERIFY(h->viewer.setProperty("textScale", scale) && h->viewer.setProperty("largeTargets", largeTargets));
        (void)h->window->grabWindow();
    }
    // The controls that Tab reaches in an open dialog, from the first one on.
    QList<QQuickItem*> tabOrder(QObject* dialog) {
        QQuickItem* frame = frameOf(dialog);
        QList<QQuickItem*> order;
        for (auto* item = frame->nextItemInFocusChain(true); item && !order.contains(item) && order.size() < 60; item = item->nextItemInFocusChain(true)) {
            if (!frame->isAncestorOf(item)) break;
            order << item;
        }
        return order;
    }
    // Everything a dialog's action could have changed.
    QByteArray state() const {
        QByteArray all = QByteArray::number(trashed->load()) + bytesOf(settingsFilePath()) + bytesOf(exported);
        for (const auto& entry : QDir(files.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden, QDir::Name)) all += entry.toUtf8() + '\n';
        const auto roles = h->favorites.roleNames();
        for (auto role = roles.cbegin(); role != roles.cend(); ++role) all += role.value() + '=' + h->favorites.data(h->favorites.index(0, 0), role.key()).toString().toUtf8() + ';';
        return all;
    }
    void capture(const QString& name) {
        const QString folder = qEnvironmentVariable("GLANCELOT_DIALOG_EVIDENCE");
        if (folder.isEmpty()) return;
        // No path of the machine in a picture, and the scroll bars have faded in.
        for (const char* path : {"exportDestination", "transferDestination"})
            for (auto* item : h->window->findChildren<QQuickItem*>(path)) item->setProperty("text", "To D:/Photos/2026/list.csv");
        for (auto* bar : within(h->window->contentItem())) if (bar->inherits("QQuickScrollBar") && bar->isVisible() && bar->property("policy").toInt() == 2)
            QTRY_VERIFY_WITH_TIMEOUT(bar->property("contentItem").value<QQuickItem*>()->opacity() >= 0.5, kWait);
        QVERIFY(QDir().mkpath(folder) && h->window->grabWindow().save(QDir(folder).filePath(name + ".png")));
    }
    void forEachRow() { QTest::addColumn<int>("at"); for (int i = 0; i < int(rows.size()); ++i) if (!rows[i].layoutOnly) QTest::newRow(rows[i].name) << i; }

private slots:
    void initTestCase() {
        QVERIFY(config.isValid() && files.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        photo = files.filePath("photo.jpg");
        exported = files.filePath("list.csv");
        QImage image(320, 240, QImage::Format_RGB32); image.fill(Qt::darkCyan);
        QVERIFY(image.save(photo) && write(exported, "an earlier list") && QDir(files.path()).mkdir("other") && QFile::copy(photo, files.filePath("other/photo.jpg")));
        h = std::make_unique<Harness>(std::make_unique<FakeTrash>(trashed));
        QVERIFY(h->window);
        h->window->show();
        resize(kLarge);
        h->viewer.setFilmstripVisible(false);
        h->viewer.open(photo);
        QTRY_VERIFY_WITH_TIMEOUT(h->viewer.imageReady(), kWait);
        QVERIFY(activate(*h));
        h->favorites.addFavorite(files.path());
        QCOMPARE(h->favorites.rowCount(), 1);
        showTree();

        const auto reset = [this](const char* section, const char* text) { return [=, this] { pressReset(section, text); }; };
        rows = {
            {"delete", "Move this file to the " + trashName() + "?", nullptr, [this] { invoke(object("deleteFlow"), "request", QStringList{photo}, "command", "");
                QTRY_COMPARE_WITH_TIMEOUT(object("deleteFlow")->property("phase").toString(), QString("confirm"), kWait); }, "Cancel", "Move to " + trashName(), true, nullptr},
            {"rename", "Rename File", nullptr, [this] { invoke(object("renameFlow"), "openRename", photo); }, "Cancel", "Rename", false, "QQuickTextField"},
            {"new folder", "Create New Folder", nullptr, [this] { invoke(object("renameFlow"), "openNewFolder", files.path()); }, "Cancel", "Create", false, "QQuickTextField"},
            {"export", "", "exportDialog", [this] { openExport(); }, "Cancel", "Export", false, "QQuickTextField"},
            {"replace an export", "", "exportDialog", [this] { askToReplace(); }, "Keep the file", "Replace", true, nullptr},
            {"reset everything", "Reset all settings", nullptr, reset("about", "Reset all settings"), "Cancel", "Reset everything", true, nullptr},
            {"reset monitors", "Reset monitor preferences?", nullptr, [this] {
                invoke(object("monitorSettings"), "openPage", 3, "");
                QTRY_VERIFY_WITH_TIMEOUT(isOpen(object("monitorSettings")), kWait);
                press(button(frameOf(object("monitorSettings")), "Reset monitor preferences…")); }, "Cancel", "Reset preferences", true, nullptr},
            {"favourite alias", "", "favoriteAliasDialog", [this] { openAlias(h->window); }, "Cancel", "Save", false, "QQuickTextField"},
            {"reset appearance", "Reset appearance?", nullptr, reset("appearance", "Reset appearance"), "Cancel", "Reset appearance", true, nullptr},
            {"reset viewing", "Reset viewing?", nullptr, reset("viewing", "Reset viewing"), "Cancel", "Reset viewing", true, nullptr},
            {"reset browsing", "Reset browsing?", nullptr, reset("browsing", "Reset browsing"), "Cancel", "Reset browsing", true, nullptr},
            {"reset layout", "Reset the workspace layout?", nullptr, reset("browsing", "Reset workspace layout"), "Cancel", "Reset layout", true, nullptr},
            {"restore shortcuts", "Restore the default shortcuts?", nullptr, reset("controls", "Restore default shortcuts"), "Cancel", "Restore defaults", true, nullptr},
            {"diagnostics message", "Diagnostics folder", nullptr, [this] { invoke(object("shortcutCheatSheet"), "showFolderMessage",
                "Glancelot couldn't open the folder with the log and crash files. You can open it yourself:", "C:/Users/someone/" + kLongPart); }, "Done", "", false, nullptr},
            {"delete results", "", "deleteResults", [this] {
                QVariantList failed;
                for (int i = 0; i < 12; ++i) failed << QVariantMap{{"name", QString("photo%1.jpg").arg(i)}, {"path", "C:/Users/someone/" + kLongPart}, {"outcome", "trashUnavailable"}, {"message", ""}};
                QVERIFY(object("deleteFlow")->setProperty("failures", failed) && object("deleteFlow")->setProperty("movedCount", 3));
                invoke(object("deleteResults"), "open"); }, "Close", "", false, nullptr},
            {"paste", "Copy this item here?", nullptr, [this] {
                invoke(object("transferFlow"), "markCopy", QStringList{photo});
                invoke(object("transferFlow"), "paste", files.filePath("other")); }, "Cancel", "Copy here", false, "action"},
            {"stop and close", "", "closeWhileWorking", [this] { invoke(object("closeWhileWorking"), "open"); }, "Keep running", "Stop and close", false, nullptr},
            {"close anyway", "", "closeWhileWorking", [this] {
                QVERIFY(object("transferFlow")->setProperty("closePhase", "stopping") && object("transferFlow")->setProperty("stopIsSlow", true));
                invoke(object("closeWhileWorking"), "open"); }, "Close anyway", "", false, nullptr, true},
            {"transfer results", "", "transferResults", [this] {
                QVariantList failed;
                for (int i = 0; i < 12; ++i) failed << QVariantMap{{"name", QString("photo%1.jpg").arg(i)}, {"path", photo}, {"destination", "C:/Users/someone/" + kLongPart}, {"error", "Permission denied"}, {"warning", false}, {"incomplete", false}};
                QVERIFY(object("transferFlow")->setProperty("failures", failed) && object("transferFlow")->setProperty("batchTotal", 12));
                invoke(object("transferResults"), "open"); }, "Close", "", false, nullptr},
        };
    }
    void cleanup() { if (h && h->window) { closeAll(); scaleText(1); } }
    void cleanupTestCase() { h.reset(); }

    void placedAndFocused_data() { forEachRow(); }
    void placedAndFocused() {
        QFETCH(int, at);
        const Row& row = rows[at];
        for (const QSize size : {kLarge, kSmall}) {
            resize(size);
            for (int opening = 1; opening <= 2; ++opening) {
                const QByteArray where = QString("%1x%2, opening %3").arg(size.width()).arg(size.height()).arg(opening).toUtf8();
                openRow(row);
                if (QTest::currentTestFailed()) return;
                QObject* dialog = dialogOf(row);
                QQuickItem* frame = frameOf(dialog);
                QTRY_VERIFY2_WITH_TIMEOUT(qAbs(sceneRect(frame).center().x() - size.width() / 2.0) <= 1 && qAbs(sceneRect(frame).center().y() - size.height() / 2.0) <= 1,
                    qPrintable(where + QString(": centre %1, %2").arg(sceneRect(frame).center().x()).arg(sceneRect(frame).center().y())), kWait);
                QQuickItem* first = firstOf(row, frame);
                QTRY_VERIFY2_WITH_TIMEOUT(first->hasActiveFocus(), qPrintable(where + focusNow()), kWait);
                if (!row.field || !qstrcmp(row.field, "action")) QVERIFY2(first->property("visualFocus").toBool(), qPrintable(where + ": no ring"));
                const auto order = tabOrder(dialog);
                QQuickItem* safe = button(frame, row.safe);
                QVERIFY2(order.contains(safe), where.constData());
                if (!row.action.isEmpty()) {
                    QQuickItem* action = button(frame, row.action);
                    QVERIFY2(action, where.constData());
                    if (row.destructive) QCOMPARE(action->property("variant").toString(), QString("danger"));
                    QVERIFY2(sceneRect(safe).right() <= sceneRect(action).left() && qAbs(sceneRect(safe).center().y() - sceneRect(action).center().y()) < 1, qPrintable(where + ": order of the buttons"));
                    QTRY_VERIFY2_WITH_TIMEOUT(action->isEnabled() || !row.destructive, where.constData(), kWait);
                    if (action->isEnabled()) QVERIFY2(tabOrder(dialog).indexOf(action) > tabOrder(dialog).indexOf(safe), qPrintable(where + ": tab order"));
                }
                if (opening == 2) capture(QString("%1-%2x%3").arg(QString(row.name).replace(' ', '-')).arg(size.width()).arg(size.height()));
                closeAll();
            }
        }
    }

    void escapeCancelsFromEveryControl_data() { forEachRow(); }
    void escapeCancelsFromEveryControl() {
        QFETCH(int, at);
        const Row& row = rows[at];
        resize(kLarge);
        const bool replacing = !qstrcmp(row.name, "replace an export"); // there it goes back to the form
        openRow(row);
        if (QTest::currentTestFailed()) return;
        const auto before = state();
        const int controls = int(tabOrder(dialogOf(row)).size());
        QVERIFY(controls >= 2); // the header's Close button is one
        for (int i = 0; i < controls; ++i) {
            if (i > 0) openRow(row);
            if (QTest::currentTestFailed()) return;
            QObject* dialog = dialogOf(row);
            QTRY_COMPARE_WITH_TIMEOUT(int(tabOrder(dialog).size()), controls, kWait);
            QQuickItem* control = tabOrder(dialog).at(i);
            const QByteArray which = control->metaObject()->className() + QByteArray(" ") + control->property("text").toString().toUtf8();
            control->forceActiveFocus(Qt::TabFocusReason);
            QTest::keyClick(h->window, Qt::Key_Escape);
            if (replacing) QTRY_COMPARE_WITH_TIMEOUT(exportFlow()->property("phase").toString(), QString("ready"), kWait);
            else QTRY_VERIFY2_WITH_TIMEOUT(!isOpen(dialog), which.constData(), kWait);
            QVERIFY2(state() == before, which.constData());
            closeAll();
        }
    }

    // The buttons and the whole dialog stay in the smallest window with the largest text, and what is above them can be read.
    void buttonsStayInTheSmallestWindow_data() {
        QTest::addColumn<int>("at"); QTest::addColumn<bool>("largeTargets");
        for (int i = 0; i < int(rows.size()); ++i) for (const bool large : {false, true}) QTest::addRow("%s%s", rows[i].name, large ? ", large targets" : "") << i << large;
    }
    void buttonsStayInTheSmallestWindow() {
        QFETCH(int, at); QFETCH(bool, largeTargets);
        const Row& row = rows[at];
        resize(kSmall);
        scaleText(2, largeTargets);
        openRow(row);
        if (QTest::currentTestFailed()) return;
        QQuickItem* frame = frameOf(dialogOf(row));
        const QRectF window(0, 0, kSmall.width(), kSmall.height());
        const auto text = [](const QRectF& r) { return QString("%1,%2 %3x%4").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height()); };
        QTRY_VERIFY2_WITH_TIMEOUT(window.contains(sceneRect(frame)), qPrintable(text(sceneRect(frame))), kWait);
        for (const QString& name : {row.safe, row.action}) {
            if (name.isEmpty()) continue;
            QQuickItem* control = button(frame, name);
            QVERIFY(control);
            QTRY_VERIFY2_WITH_TIMEOUT(sceneRect(frame).contains(sceneRect(control)), qPrintable(name + " " + text(sceneRect(control)) + " in " + text(sceneRect(frame))), kWait);
            for (auto* label : within(control)) if (label->inherits("QQuickText")) QVERIFY2(!label->property("truncated").toBool(), qPrintable(name));
        }
        // The field that has the focus is in sight, with its whole ring.
        if (row.field && qstrcmp(row.field, "action")) {
            QQuickItem *field = firstOf(row, frame), *view = field;
            while (view && !view->inherits("QQuickFlickable")) view = view->parentItem();
            QVERIFY(view);
            QTRY_VERIFY2_WITH_TIMEOUT(sceneRect(field).top() >= sceneRect(view).top() && sceneRect(field).bottom() <= sceneRect(view).bottom() + 0.5, qPrintable(text(sceneRect(field)) + " in " + text(sceneRect(view))), kWait);
        }
        // No text ends below the point to which the content scrolls, and none lies under the buttons.
        QQuickItem* safe = button(frame, row.safe);
        for (auto* item : within(dialogOf(row)->property("contentItem").value<QQuickItem*>())) {
            if (!item->inherits("QQuickText") || !item->isVisible() || item->property("text").toString().isEmpty()) continue;
            QQuickItem* flick = item;
            while (flick && !flick->inherits("QQuickFlickable")) flick = flick->parentItem();
            if (flick && (!row.field || !qstrcmp(row.field, "action")) && qstrcmp(row.name, "replace an export")) QVERIFY2(qAbs(flick->property("contentY").toReal() - flick->property("originY").toReal()) < 1, "it opens scrolled");
            if (flick) QVERIFY2(sceneRect(flick).bottom() <= sceneRect(safe).top() && flick->height() >= 24
                                && item->mapRectToItem(flick->property("contentItem").value<QQuickItem*>(), item->boundingRect()).bottom() <= flick->property("contentHeight").toReal() + 1, qPrintable(item->property("text").toString()));
            else QVERIFY2(sceneRect(item).bottom() <= sceneRect(safe).top(), qPrintable(item->property("text").toString()));
        }
        capture(QString("%1-540x360-200%2").arg(QString(row.name).replace(' ', '-'), largeTargets ? "-large-targets" : ""));
    }
    void theKeysScrollALongText() {
        resize(kSmall);
        scaleText(2);
        for (auto& row : rows) {
            if (qstrcmp(row.name, "diagnostics message")) continue;
            openRow(row);
            if (QTest::currentTestFailed()) return;
            QQuickItem* flick = ofClass(frameOf(dialogOf(row)), "QQuickFlickable");
            QVERIFY(flick);
            QTRY_VERIFY_WITH_TIMEOUT(flick->property("contentHeight").toReal() > flick->height() + 1, kWait);
            QTRY_VERIFY_WITH_TIMEOUT(firstOf(row, frameOf(dialogOf(row)))->hasActiveFocus(), kWait);
            const qreal end = flick->property("contentHeight").toReal() - flick->height();
            QTest::keyClick(h->window, Qt::Key_Down);
            QVERIFY(flick->property("contentY").toReal() > 0);
            for (int i = 0; i < 20; ++i) QTest::keyClick(h->window, Qt::Key_PageDown);
            QCOMPARE(flick->property("contentY").toReal(), end);
            for (int i = 0; i < 20; ++i) QTest::keyClick(h->window, Qt::Key_Up);
            for (int i = 0; i < 20; ++i) QTest::keyClick(h->window, Qt::Key_PageUp);
            QCOMPARE(flick->property("contentY").toReal(), 0.0);
        }
    }
    void aControlThatGetsTheFocusIsScrolledIntoView() {
        resize(kSmall);
        scaleText(2);
        openExport();
        QObject* dialog = exportFlow()->findChild<QObject*>("exportDialog");
        QTRY_VERIFY_WITH_TIMEOUT(isOpen(dialog), kWait);
        (void)h->window->grabWindow();
        int inBody = 0;
        for (auto* control : tabOrder(dialog)) {
            QQuickItem* flick = control;
            while (flick && !flick->inherits("QQuickFlickable")) flick = flick->parentItem();
            if (!flick || !frameOf(dialog)->isAncestorOf(flick)) continue;
            ++inBody;
            control->forceActiveFocus(Qt::TabFocusReason);
            const QRectF seen = sceneRect(flick), rect = sceneRect(control);
            QVERIFY2(rect.top() >= seen.top() - 1 && rect.top() + qMin(rect.height(), seen.height()) <= seen.bottom() + 1, qPrintable(QString("%1 %2..%3 in %4..%5").arg(control->objectName()).arg(rect.top()).arg(rect.bottom()).arg(seen.top()).arg(seen.bottom())));
        }
        QVERIFY(inBody >= 4);
    }

    void aScreenReaderHearsTheTitle_data() { forEachRow(); }
    void aScreenReaderHearsTheTitle() {
        QFETCH(int, at);
        const Row& row = rows[at];
        resize(kLarge);
        openRow(row);
        if (QTest::currentTestFailed()) return;
        QObject* dialog = dialogOf(row);
        QAccessibleInterface* spoken = QAccessible::queryAccessibleInterface(frameOf(dialog));
        QVERIFY(spoken);
        QCOMPARE(spoken->role(), QAccessible::Dialog);
        QCOMPARE(spoken->text(QAccessible::Name), dialog->property("title").toString());
        QVERIFY(!spoken->text(QAccessible::Name).isEmpty());
        if (row.destructive && qstrcmp(row.name, "replace an export")) QVERIFY(spoken->text(QAccessible::Description).size() > 20);
        if (!qstrcmp(row.name, "diagnostics message")) QVERIFY(spoken->text(QAccessible::Description).contains(kLongPart));
    }

    // The five page resets change nothing until the question is answered, and then do what they say.
    void aPageResetAsksFirst_data() {
        QTest::addColumn<int>("at");
        for (int i = 0; i < int(rows.size()); ++i) if (QString(rows[i].name).startsWith("reset ") || QString(rows[i].name).startsWith("restore")) if (QString(rows[i].name) != "reset everything" && QString(rows[i].name) != "reset monitors") QTest::newRow(rows[i].name) << i;
    }
    void aPageResetAsksFirst() {
        QFETCH(int, at);
        const Row& row = rows[at];
        resize(kLarge);
        h->viewer.setProperty("reducedMotion", true);
        h->viewer.setProperty("wheelMode", "zoom");
        h->viewer.setProperty("sortKey", "size");
        QVERIFY(h->viewer.setBinding("rotate", "Ctrl+Alt+F11"));
        QVERIFY(h->layout.resize("tree", 333));
        const auto changed = [&] {
            const QString name = row.name;
            return name == "reset appearance" ? h->viewer.property("reducedMotion").toBool() : name == "reset viewing" ? h->viewer.property("wheelMode").toString() == "zoom"
                 : name == "reset browsing" ? h->viewer.property("sortKey").toString() == "size" : name == "reset layout" ? h->layout.pane("tree")["extent"].toInt() == 333
                 : h->viewer.bindingFor("rotate") == "Ctrl+Alt+F11";
        };
        QVERIFY(changed());
        openRow(row); // changes the settings file itself on the first visit, so the comparison starts with the question
        if (QTest::currentTestFailed()) return;
        const auto before = bytesOf(settingsFilePath());
        QVERIFY(before.contains("Ctrl+Alt+F11"));
        press(button(frameOf(dialogOf(row)), row.safe));
        QTRY_VERIFY_WITH_TIMEOUT(!dialogOf(row), kWait);
        QVERIFY(changed());
        QCOMPARE(bytesOf(settingsFilePath()), before);
        QVERIFY(isOpen(object("settingsDialog"))); // back on the page
        openRow(row);
        if (QTest::currentTestFailed()) return;
        press(button(frameOf(dialogOf(row)), row.action));
        QTRY_VERIFY_WITH_TIMEOUT(!dialogOf(row) && !changed(), kWait);
    }

    void renameRefusesAnExtensionAlone_data() {
        QTest::addColumn<QString>("item"); QTest::addColumn<QString>("typed"); QTest::addColumn<bool>("allowed");
        QTest::newRow("only the extension") << "photo.jpg" << ".jpg" << false;
        QTest::newRow("another extension") << "photo.jpg" << ".png" << false;
        QTest::newRow("a space before it") << "photo.jpg" << " .jpg" << false;
        QTest::newRow("a name") << "photo.jpg" << "p.jpg" << true;
        QTest::newRow("a hidden photo") << "photo.jpg" << ".photo.jpg" << true;
        QTest::newRow("a dot file") << ".settings" << ".options" << true;
        QTest::newRow("a folder") << "an.album" << ".album" << true;
    }
    void renameRefusesAnExtensionAlone() {
        QFETCH(QString, item); QFETCH(QString, typed); QFETCH(bool, allowed);
        const QString path = files.filePath(item);
        if (item == ".settings") QVERIFY(write(path, "x"));
        if (item == "an.album") QVERIFY(QDir().mkpath(path));
        invoke(object("renameFlow"), "openRename", path);
        QTRY_VERIFY_WITH_TIMEOUT(object("renameFlow")->property("modal").toBool(), kWait);
        auto* error = h->window->findChild<QQuickItem*>("renameError");
        auto* confirm = h->window->findChild<QQuickItem*>("renameConfirm");
        QQuickItem* field = ofClass(confirm->window()->contentItem(), "QQuickTextField");
        for (auto* dialog : h->window->findChildren<QObject*>()) if (dialog->inherits("QQuickDialog") && isOpen(dialog)) field = ofClass(frameOf(dialog), "QQuickTextField");
        QTRY_VERIFY_WITH_TIMEOUT(field->hasActiveFocus(), kWait);
        QCoreApplication::processEvents(); // the case before closed a dialog in this very turn; no key of a user comes that fast
        QTRY_VERIFY_WITH_TIMEOUT(field->hasActiveFocus(), kWait);
        QMetaObject::invokeMethod(field, "selectAll");
        for (const QChar c : typed) QTest::keyClick(h->window, c.toLatin1());
        QCOMPARE(field->property("text").toString(), typed);
        QCOMPARE(confirm->isEnabled(), allowed);
        QCOMPARE(error->isVisible(), !allowed);
        if (allowed) return;
        QVERIFY(error->property("text").toString().size() > 10);
        QTest::keyClick(h->window, Qt::Key_Return);
        QVERIFY(QFileInfo::exists(path) && !QFileInfo::exists(files.filePath(typed)));
        QVERIFY(object("renameFlow")->property("modal").toBool());
    }

    void typingAfterSetAliasNamesTheFavourite() {
        resize(kLarge);
        openAlias(h->window);
        QTRY_VERIFY_WITH_TIMEOUT(isOpen(object("favoriteAliasDialog")), kWait);
        for (const char c : std::string("Alps")) QTest::keyClick(h->window, c);
        QCOMPARE(h->window->findChild<QQuickItem*>("favoriteAliasField")->property("text").toString(), QString("Alps"));
        QTest::keyClick(h->window, Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen(object("favoriteAliasDialog")), kWait);
        QVERIFY(state().contains("Alps"));
        QTRY_VERIFY_WITH_TIMEOUT(h->window->findChild<QQuickItem*>("favoritesList")->hasActiveFocus(), kWait);
        h->favorites.setAlias(files.path(), "");
    }
    void aDetachedTreeShowsTheAliasDialogInItsOwnWindow() {
        const auto display = h->viewer.displayManager()->displays().first().id;
        QVERIFY(h->monitor.detachPane("tree", display));
        const auto host = [&]() -> QQuickWindow* {
            for (auto* window : QGuiApplication::topLevelWindows()) if (window->objectName() == "detached-tree" && window->isVisible()) return qobject_cast<QQuickWindow*>(window);
            return nullptr;
        };
        const auto back = qScopeGuard([&] { h->monitor.redockPane("tree"); });
        QTRY_VERIFY_WITH_TIMEOUT(host(), kWait);
        host()->requestActivate();
        QTRY_VERIFY_WITH_TIMEOUT(host()->isActive(), kWait);
        openAlias(host());
        QObject* dialog = object("favoriteAliasDialog");
        QTRY_VERIFY_WITH_TIMEOUT(isOpen(dialog), kWait);
        QCOMPARE(frameOf(dialog)->window(), host());
        QTRY_VERIFY_WITH_TIMEOUT(qAbs(sceneRect(frameOf(dialog)).center().x() - host()->width() / 2.0) <= 1, kWait);
        QMetaObject::invokeMethod(dialog, "close");
        QTRY_VERIFY_WITH_TIMEOUT(!dialog->property("visible").toBool(), kWait);
    }

    // Replace appears where Export was. Whatever belongs to the press that started the export must not answer the question:
    // the events carry their own times here, as they do from a real mouse, touch screen or keyboard.
    void whatStartedTheExportNeverReplaces_data() {
        QTest::addColumn<QString>("with");
        for (const char* with : {"double-click", "triple click", "touch double tap", "held Enter on Export", "held Enter in the field", "Enter twice on Export", "Enter twice in the field"}) QTest::newRow(with) << with;
    }
    void whatStartedTheExportNeverReplaces() {
        QFETCH(QString, with);
        static QPointingDevice* screen = QTest::createTouchDevice();
        static ulong now = 10'000'000;
        now += 60'000;
        const auto tap = [&](QPoint at) {
            const QPointF global = h->window->mapToGlobal(at);
            if (with.startsWith("touch")) {
                QWindowSystemInterface::TouchPoint point;
                point.id = 1; point.pressure = 1; point.area = QRectF(global - QPointF(4, 4), QSizeF(8, 8));
                point.state = QEventPoint::Pressed;
                QWindowSystemInterface::handleTouchEvent<QWindowSystemInterface::SynchronousDelivery>(h->window, now, screen, {point});
                point.state = QEventPoint::Released;
                QWindowSystemInterface::handleTouchEvent<QWindowSystemInterface::SynchronousDelivery>(h->window, now + 40, screen, {point});
            } else {
                QWindowSystemInterface::handleMouseEvent<QWindowSystemInterface::SynchronousDelivery>(h->window, now, at, global, Qt::LeftButton, Qt::LeftButton, QEvent::MouseButtonPress);
                QWindowSystemInterface::handleMouseEvent<QWindowSystemInterface::SynchronousDelivery>(h->window, now + 40, at, global, Qt::NoButton, Qt::LeftButton, QEvent::MouseButtonRelease);
            }
        };
        const auto phase = [&] { return exportFlow()->property("phase").toString(); };
        resize(kSmall); // where the question doesn't make the dialog taller, so its buttons don't move away from the pointer
        openExport();
        if (QTest::currentTestFailed()) return;
        QQuickItem* frame = frameOf(exportFlow()->findChild<QObject*>("exportDialog"));
        (void)h->window->grabWindow();
        const QPoint where = sceneCenter(button(frame, "Export"));
        const bool keys = with.contains("Enter"), twice = with.contains("twice");
        if (!keys) tap(where);
        else {
            (with.endsWith("field") ? ofClass(frame, "QQuickTextField") : button(frame, "Export"))->forceActiveFocus(Qt::TabFocusReason);
            sendKey(h->window, Qt::Key_Return, false);
        }
        QTRY_COMPARE_WITH_TIMEOUT(phase(), QString("replace"), kWait);
        (void)h->window->grabWindow();
        QVERIFY(sceneRect(button(frame, "Replace")).contains(where)); // or the taps below show nothing
        if (twice) { // a press of its own is an answer, and the button that has the focus is the safe one
            sendKey(h->window, Qt::Key_Return, false);
            QTRY_COMPARE_WITH_TIMEOUT(phase(), QString("ready"), kWait);
            QCOMPARE(bytesOf(exported), QByteArray("an earlier list"));
            return;
        }
        if (keys) for (int i = 0; i < 10; ++i) sendKey(h->window, Qt::Key_Return, true);
        else {
            now += 150; tap(where); // begun after the question was shown, and still the second half of a double-click
            if (with == "triple click") { now += 350; tap(where); }
        }
        QCOMPARE(phase(), QString("replace"));
        QTRY_VERIFY_WITH_TIMEOUT(button(frame, "Keep the file")->hasActiveFocus() || !keys, kWait);
        QCOMPARE(bytesOf(exported), QByteArray("an earlier list"));
        // A press of its own is an answer.
        if (keys) { button(frame, "Replace")->forceActiveFocus(Qt::TabFocusReason); QTest::keyClick(h->window, Qt::Key_Return); }
        else { now += 5'000; tap(where); }
        QTRY_COMPARE_WITH_TIMEOUT(phase(), QString("done"), kWait);
        QVERIFY(bytesOf(exported).contains("photo.jpg"));
        QVERIFY(write(exported, "an earlier list"));
    }
};

QTEST_MAIN(DialogFrameUiTests)
#include "dialog_frame_ui_tests.moc"