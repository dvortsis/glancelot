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
#include <QDeadlineTimer>
#include <QPointer>
#include <QSignalSpy>
#include <QStyleHints>
#include <qpa/qwindowsysteminterface.h>
#include <algorithm>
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
        // A window of its own counts as active as soon as the main one is. It takes keys only when it is the one with the focus.
        QTRY_VERIFY_WITH_TIMEOUT([&] { if (QGuiApplication::focusWindow() != window) window->requestActivate(); favorites->forceActiveFocus(Qt::TabFocusReason); return QGuiApplication::focusWindow() == window && favorites->hasActiveFocus(); }(), kWait);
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
    // What comes after an export takes no press in its first moment (export_question_ui_tests.cpp). The tests here are about later.
    bool justEnded() const { return exportFlow()->findChild<QObject*>("exportDialog")->property("justEnded").toBool(); }
    void askToReplace() {
        openExport();
        press(button(frameOf(exportFlow()->findChild<QObject*>("exportDialog")), "Export"));
        QTRY_COMPARE_WITH_TIMEOUT(exportFlow()->property("phase").toString(), QString("replace"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!justEnded(), kWait);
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
    // A press and its release with a time stamp of their own, as a real mouse or touch screen sends them.
    ulong now = 10'000'000;
    void tap(QPoint at, bool touch = false) {
        static QPointingDevice* screen = QTest::createTouchDevice();
        const QPointF global = h->window->mapToGlobal(at);
        if (touch) {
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
    }
    const Row& named(const char* name) const { return *std::find_if(rows.begin(), rows.end(), [&](const Row& row) { return !qstrcmp(row.name, name); }); }
    // The buttons in the footer, in their order.
    static QList<QQuickItem*> footerButtons(QObject* dialog) {
        QList<QQuickItem*> all;
        for (auto* item : within(frameOf(dialog))) if (item->objectName() == "dialogActions")
            for (auto* child : item->childItems()) if (child->inherits("QQuickAbstractButton") && child->isVisible()) all << child;
        return all;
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
            {"reset everything", "Reset all settings?", nullptr, reset("about", "Reset all settings"), "Cancel", "Reset everything", true, nullptr},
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

    // These two come first, because no dialog has been open yet.
    void everyDialogHasAWindowFromTheStart() {
        QStringList without; int dialogs = 0;
        for (auto* dialog : h->window->findChildren<QObject*>()) {
            if (!dialog->inherits("QQuickDialog")) continue;
            ++dialogs;
            const auto* parent = dialog->property("parent").value<QQuickItem*>();
            if (!parent || parent->window() != h->window) without << dialog->objectName() + " '" + dialog->property("title").toString() + "'";
        }
        QVERIFY2(dialogs >= 10, qPrintable(QString::number(dialogs)));
        // One without a window doesn't open when a command asks for it, and opens by itself when it gets a window later.
        QVERIFY2(without.isEmpty(), qPrintable(without.join(", ")));
    }
    void theLayoutCommandAsksFirst() {
        resize(kLarge);
        QVERIFY(h->layout.resize("tree", 333));
        const auto size = [&] { return h->layout.pane("tree")["extent"].toInt(); };
        const Row& row = named("reset layout");
        const auto back = qScopeGuard([&] { h->viewer.resetBindings(); });
        QVERIFY(h->viewer.setBinding("layout-reset", "Ctrl+Alt+F9"));
        for (const bool confirm : {false, true}) {
            QMetaObject::invokeMethod(h->window, "focusContent");
            QTest::keyClick(h->window, Qt::Key_F9, Qt::ControlModifier | Qt::AltModifier);
            QTRY_VERIFY_WITH_TIMEOUT(isOpen(dialogOf(row)), kWait);
            QVERIFY(!isOpen(object("settingsDialog")));
            QCOMPARE(size(), 333);
            QVERIFY(h->window->property("modalOpen").toBool());
            QTRY_VERIFY_WITH_TIMEOUT(button(frameOf(dialogOf(row)), row.safe)->hasActiveFocus(), kWait);
            press(button(frameOf(dialogOf(row)), confirm ? row.action : row.safe));
            QTRY_VERIFY_WITH_TIMEOUT(!h->window->property("modalOpen").toBool(), kWait);
            QTRY_VERIFY_WITH_TIMEOUT((size() != 333) == confirm, kWait);
        }
        // An answered question doesn't come back when Settings opens for the first time.
        invoke(object("settingsDialog"), "openSection", "browsing", false);
        QTRY_VERIFY_WITH_TIMEOUT(isOpen(object("settingsDialog")), kWait);
        QCoreApplication::processEvents();
        QVERIFY(!object("resetConfirmation")->property("visible").toBool());
    }
    void anImportSaysWhatItLeftOut() {
        resize(kLarge);
        QTemporaryDir folder;
        const QString file = folder.filePath("settings from another computer.json");
        const QByteArray earlier = "{\"schema\": 1, \"windows\": {}, \"favorites\": []}";
        QVERIFY(folder.isValid() && write(file, earlier));
        invoke(object("settingsDialog"), "openSection", "about", false);
        QTRY_VERIFY_WITH_TIMEOUT(isOpen(object("settingsDialog")), kWait);
        QVERIFY(object("importSettings") && object("importSettings")->setProperty("selectedFile", QUrl::fromLocalFile(file)));
        QVERIFY(QMetaObject::invokeMethod(object("importSettings"), "accepted")); // as if the file had been chosen
        const QString said = "Settings imported. 2 entries in the file aren't preferences, so they were left out. Favorites, open tabs and display settings stay as they are on this computer.";
        QCOMPARE(object("settingsDialog")->property("settingsFeedback").toString(), said);
        const auto shown = [&] {
            for (auto* item : within(frameOf(object("settingsDialog")))) if (item->isVisible() && item->property("text").toString() == said) return true;
            return false;
        };
        QTRY_VERIFY_WITH_TIMEOUT(shown(), kWait);
        QCOMPARE(h->favorites.rowCount(), 1);
    }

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
                if (!qstrcmp(row.name, "export")) QTRY_COMPARE_WITH_TIMEOUT(ofClass(frame, "QQuickFlickable")->property("contentY").toReal(), 0.0, kWait); // the field is in sight from the top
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

    // A click gives the focus with its press. The text must not scroll then, or the release misses the control.
    void aClickInAScrolledDialogHitsItsControl_data() { QTest::addColumn<bool>("fromTheFooter"); QTest::newRow("the focus is on a button") << true; QTest::newRow("the focus is in the text") << false; }
    void aClickInAScrolledDialogHitsItsControl() {
        QFETCH(bool, fromTheFooter);
        resize(kSmall);
        scaleText(2);
        openRow(named("export"));
        if (QTest::currentTestFailed()) return;
        QObject* dialog = dialogOf(named("export"));
        QQuickItem *frame = frameOf(dialog), *flick = ofClass(frame, "QQuickFlickable"), *box = dialog->findChild<QQuickItem*>("exportFormat"), *field = ofClass(frame, "QQuickTextField");
        QVERIFY(flick && box);
        QTRY_VERIFY_WITH_TIMEOUT(field->hasActiveFocus(), kWait);
        if (fromTheFooter) button(frame, "Cancel")->forceActiveFocus(Qt::TabFocusReason);
        (void)h->window->grabWindow();
        const qreal scrolled = qRound(box->height());
        QVERIFY(flick->property("contentHeight").toReal() - flick->height() >= scrolled);
        flick->setProperty("contentY", scrolled);
        (void)h->window->grabWindow();
        QVERIFY(sceneRect(flick).contains(sceneRect(box)));
        QVERIFY(sceneRect(box).bottom() + scrolled <= sceneRect(flick).bottom()); // it is in sight from the top as well, which is no reason to go there
        now += 5'000;
        tap(sceneCenter(box));
        QObject* list = box->property("popup").value<QObject*>();
        QTRY_VERIFY_WITH_TIMEOUT(list && list->property("opened").toBool(), kWait);
        QCOMPARE(flick->property("contentY").toReal(), scrolled);
        QMetaObject::invokeMethod(list, "close");
        QTRY_VERIFY_WITH_TIMEOUT(!list->property("visible").toBool(), kWait);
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
        QTRY_COMPARE_WITH_TIMEOUT(QGuiApplication::focusWindow(), host(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(h->window->property("paneMigrationStates").toMap().isEmpty(), kWait); // the focus that the tree had is back
        openAlias(host());
        if (QTest::currentTestFailed()) return;
        QObject* dialog = object("favoriteAliasDialog");
        QTRY_VERIFY_WITH_TIMEOUT(isOpen(dialog), kWait);
        QCOMPARE(frameOf(dialog)->window(), host());
        QVERIFY(h->window->property("modalOpen").toBool());
        for (int i = 0; i < 3; ++i) QCoreApplication::processEvents(); // a window that asks to be in front gets there in a later turn
        QCOMPARE(QGuiApplication::focusWindow(), host()); // the main window doesn't come in front of the question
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
        now += 60'000;
        const auto tap = [&](QPoint at) { this->tap(at, with.startsWith("touch")); };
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
        QTRY_VERIFY_WITH_TIMEOUT(!justEnded(), kWait);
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
            if (with == "triple click") { now += 150; tap(where); }
        }
        QCOMPARE(phase(), QString("replace"));
        QTRY_VERIFY_WITH_TIMEOUT(button(frame, "Keep the file")->hasActiveFocus() || !keys, kWait);
        QCOMPARE(bytesOf(exported), QByteArray("an earlier list"));
        // A press of its own is an answer.
        if (keys) { button(frame, "Replace")->forceActiveFocus(Qt::TabFocusReason); QTest::keyClick(h->window, Qt::Key_Return); }
        else { now += 5'000; tap(where); }
        const auto error = [&] { return exportFlow()->property("errorText").toString(); };
        const auto ended = [&] { return phase() == "done" || phase() == "ready"; };
        QTRY_VERIFY_WITH_TIMEOUT(ended(), kWait);
        // A virus scanner can hold the file that this test has just written. The form then says so and asks to try again.
        const auto press = [&](const char* name) { button(frame, name)->forceActiveFocus(Qt::TabFocusReason); QTest::keyClick(h->window, Qt::Key_Return); };
        for (QDeadlineTimer until(3 * kWait); phase() == "ready" && error().contains("couldn't be replaced") && !until.hasExpired();) {
            QTRY_VERIFY_WITH_TIMEOUT(!justEnded(), kWait);
            press("Export");
            QTRY_COMPARE_WITH_TIMEOUT(phase(), QString("replace"), kWait);
            QTRY_VERIFY_WITH_TIMEOUT(!justEnded(), kWait);
            press("Replace");
            QTRY_VERIFY_WITH_TIMEOUT(ended(), kWait);
        }
        QVERIFY2(phase() == "done", qPrintable(phase() + ": " + error()));
        QVERIFY(bytesOf(exported).contains("photo.jpg"));
        QVERIFY(write(exported, "an earlier list"));
    }

    // The question can open under the pointer. The second press of a double-click must not confirm it, whatever took the first one.
    void aDoubleClickNeverConfirms_data() {
        QTest::addColumn<QString>("name"); QTest::addColumn<QString>("opener"); QTest::addColumn<QSize>("size"); QTest::addColumn<qreal>("scale");
        QTest::addColumn<QString>("with");
        const auto row = [](const char* name, const char* opener, QSize size, qreal scale, const char* with = "double-click") {
            QTest::addRow("%s, %s", name, with) << name << opener << size << scale << with; };
        row("reset everything", "reset-all", kLarge, 1.5);
        row("reset everything", "reset-all", kLarge, 1.5, "triple click");
        row("reset everything", "reset-all", kLarge, 1.5, "touch double tap");
        row("reset layout", "layoutReset", {800, 600}, 2);
        row("reset viewing", "reset-viewing", kSmall, 2);
        row("reset monitors", "monitorReset", kSmall, 1.5);
        row("reset appearance", "reset-appearance", kLarge, 1);
        row("reset browsing", "reset-browsing", kLarge, 1);
        row("restore shortcuts", "reset-shortcuts", kLarge, 1);
        row("delete", "", kLarge, 1); // from the context menu, which is no button of ours
        row("delete", "", kLarge, 1, "touch double tap");
    }
    void aDoubleClickNeverConfirms() {
        QFETCH(QString, name); QFETCH(QString, opener); QFETCH(QSize, size); QFETCH(qreal, scale); QFETCH(QString, with);
        const Row& row = named(name.toUtf8());
        const bool touch = with.startsWith("touch");
        now += 60'000;
        resize(size);
        scaleText(scale);
        openRow(row); // to learn where its button is
        if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(button(frameOf(dialogOf(row)), row.action)->isEnabled(), kWait);
        const QRectF danger = sceneRect(button(frameOf(dialogOf(row)), row.action));
        QPoint first, second = danger.center().toPoint();
        QObject* page = nullptr;
        if (opener.isEmpty()) {
            closeAll();
            QVERIFY(QMetaObject::invokeMethod(h->window, "openCanvasMenu", Q_ARG(QVariant, 200), Q_ARG(QVariant, 40)));
            QObject* menu = object("canvasContextMenu");
            QTRY_VERIFY_WITH_TIMEOUT(menu && menu->property("opened").toBool(), kWait);
            (void)h->window->grabWindow();
            for (int i = 0; i < menu->property("count").toInt(); ++i) {
                QQuickItem* item = nullptr;
                QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, i));
                if (item && item->property("commandId").toString() == "delete-current-file") first = sceneCenter(item);
            }
            QVERIFY(!first.isNull());
        } else {
            QMetaObject::invokeMethod(dialogOf(row), "close"); // Settings stays open behind it
            QTRY_VERIFY_WITH_TIMEOUT(!dialogOf(row), kWait);
            page = object(name == "reset monitors" ? "monitorSettings" : "settingsDialog");
            QVERIFY(isOpen(page));
            QQuickItem* control = nullptr;
            for (auto* item : within(frameOf(page))) if (item->objectName() == opener) control = item;
            QVERIFY(control);
            QQuickItem* flick = control;
            while (flick && !flick->inherits("QQuickFlickable")) flick = flick->parentItem();
            QVERIFY(flick);
            const qreal most = qMax<qreal>(0, flick->property("contentHeight").toReal() - flick->height());
            // Where the two buttons can meet, both presses go to one point. Whether they can depends on the fonts of the system.
            // Where they can't, the second press goes to the danger button all the same: the rule is about time, not place.
            qreal best = 0, height = 0;
            for (qreal y = 0; y <= most + 9; y += 10) {
                flick->setProperty("contentY", qMin(y, most));
                const QRectF seen = sceneRect(control) & sceneRect(flick), common = seen & danger;
                if (common.width() >= 8 && common.height() >= 8) { first = second = common.center().toPoint(); best = qMin(y, most); break; }
                if (seen.height() > height) { height = seen.height(); best = qMin(y, most); first = seen.center().toPoint(); }
            }
            flick->setProperty("contentY", best);
            QVERIFY(!first.isNull());
        }
        const auto before = state();
        now += 5'000;
        tap(first, touch);
        QTRY_VERIFY_WITH_TIMEOUT(isOpen(dialogOf(row)), kWait);
        (void)h->window->grabWindow();
        QTRY_VERIFY_WITH_TIMEOUT(button(frameOf(dialogOf(row)), row.action)->isEnabled(), kWait);
        QVERIFY(sceneRect(button(frameOf(dialogOf(row)), row.action)).contains(second));
        now += 150; tap(second, touch);
        if (with == "triple click") { now += 150; tap(second, touch); }
        QCoreApplication::processEvents();
        QVERIFY2(isOpen(dialogOf(row)), "the second press confirmed the question");
        QCOMPARE(state(), before);
        now += 5'000; tap(second, touch); // a press of its own is an answer
        QTRY_VERIFY_WITH_TIMEOUT(!dialogOf(row), kWait);
        if (opener.isEmpty()) { QTRY_VERIFY_WITH_TIMEOUT(isOpen(object("deleteResults")), kWait); QVERIFY(state() != before); }
        if (name == "reset everything") QVERIFY(page->property("settingsFeedback").toString().startsWith("All settings"));
    }

    // An ignored press doesn't start the wait again: with a long double-click time, steady clicking still gets through.
    void steadyClickingGetsThrough() {
        QStyleHints* hints = QGuiApplication::styleHints();
        const auto back = qScopeGuard([hints, usual = hints->mouseDoubleClickInterval()] { hints->setMouseDoubleClickInterval(usual); });
        hints->setMouseDoubleClickInterval(900);
        resize(kLarge);
        now += 60'000;
        tap({kLarge.width() / 2, kLarge.height() / 2}); // the press after which the question opens
        const Row& row = named("reset appearance");
        openRow(row);
        if (QTest::currentTestFailed()) return;
        (void)h->window->grabWindow();
        const QPoint where = sceneCenter(button(frameOf(dialogOf(row)), row.action));
        now += 500; tap(where);
        QCoreApplication::processEvents();
        QVERIFY(isOpen(dialogOf(row)));
        now += 500; tap(where);
        QTRY_VERIFY_WITH_TIMEOUT(!dialogOf(row), kWait);
    }

    // A key that is still held from whatever opened the dialog answers nothing, and neither does letting go of it.
    void aHeldKeyAnswersNothing_data() {
        QTest::addColumn<int>("at"); QTest::addColumn<int>("key");
        for (int i = 0; i < int(rows.size()); ++i) if (!rows[i].layoutOnly) for (const auto& [key, name] : {std::pair{Qt::Key_Return, "Enter"}, std::pair{Qt::Key_Space, "Space"}})
            if (key == Qt::Key_Return || !rows[i].field || !qstrcmp(rows[i].field, "action")) QTest::addRow("%s, %s", rows[i].name, name) << i << int(key);
    }
    void aHeldKeyAnswersNothing() {
        QFETCH(int, at); QFETCH(int, key);
        const Row& row = rows[at];
        resize(kLarge);
        openRow(row);
        if (QTest::currentTestFailed()) return;
        QTRY_VERIFY2_WITH_TIMEOUT(firstOf(row, frameOf(dialogOf(row)))->hasActiveFocus(), qPrintable(focusNow()), kWait);
        const auto before = state();
        const QVariant phase = exportFlow() ? exportFlow()->property("phase") : QVariant();
        for (int i = 0; i < 5; ++i) sendKey(h->window, key, true);
        QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
        QGuiApplication::sendEvent(h->window, &release);
        QCoreApplication::processEvents();
        QVERIFY(isOpen(dialogOf(row)));
        QCOMPARE(state(), before);
        if (exportFlow()) QCOMPARE(exportFlow()->property("phase"), phase);
    }
    // The same where the work itself brings up the next button: the result of an export stays until it is answered.
    void aHeldEnterLeavesTheResultOpen() {
        resize(kLarge);
        openExport();
        if (QTest::currentTestFailed()) return;
        const QString fresh = files.filePath("fresh.csv");
        const auto tidy = qScopeGuard([&] { QFile::remove(fresh); });
        exportFlow()->findChild<QQuickItem*>("exportDestination")->setProperty("text", fresh);
        QObject* dialog = exportFlow()->findChild<QObject*>("exportDialog");
        button(frameOf(dialog), "Export")->forceActiveFocus(Qt::TabFocusReason);
        sendKey(h->window, Qt::Key_Return, false);
        QCOMPARE(exportFlow()->property("phase").toString(), QString("running"));
        for (int i = 0; i < 5; ++i) sendKey(h->window, Qt::Key_Return, true); // on "Cancel export"
        QTRY_COMPARE_WITH_TIMEOUT(exportFlow()->property("phase").toString(), QString("done"), kWait);
        QVERIFY(bytesOf(fresh).contains("photo.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(button(frameOf(dialog), "Done")->hasActiveFocus(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!justEnded(), kWait);
        for (int i = 0; i < 5; ++i) sendKey(h->window, Qt::Key_Return, true);
        QVERIFY(isOpen(dialog));
        sendKey(h->window, Qt::Key_Return, false);
        QTRY_VERIFY_WITH_TIMEOUT(!isOpen(dialog), kWait);
    }

    void aViewerKeyDoesNothingBehindTheAliasDialog() {
        resize(kLarge);
        QSignalSpy commands(&h->viewer, &ViewerController::viewCommand);
        const auto fits = [&] { int n = 0; for (const auto& call : commands) n += call.at(0).toString() == "fit"; return n; };
        QMetaObject::invokeMethod(h->window, "focusContent");
        QCOMPARE(h->viewer.bindingFor("fit"), QString("F"));
        QTest::keyClick(h->window, Qt::Key_F);
        QTRY_COMPARE_WITH_TIMEOUT(fits(), 1, kWait); // the key works without the dialog
        openAlias(h->window);
        QObject* dialog = object("favoriteAliasDialog");
        QTRY_VERIFY_WITH_TIMEOUT(isOpen(dialog), kWait);
        QVERIFY(h->window->property("modalOpen").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(ofClass(frameOf(dialog), "QQuickTextField")->hasActiveFocus(), kWait);
        button(frameOf(dialog), "Cancel")->forceActiveFocus(Qt::TabFocusReason); // a field keeps the keys to itself anyway
        QTest::keyClick(h->window, Qt::Key_F);
        QCoreApplication::processEvents();
        QCOMPARE(fits(), 1);
        QVERIFY(isOpen(dialog));
        closeAll();
        QTRY_VERIFY_WITH_TIMEOUT(!h->window->property("modalOpen").toBool(), kWait);
    }

    // Another language needs more room: buttons that don't fit side by side stand one below the other. This is the last test,
    // because the buttons keep the text that it gives them.
    void longerButtonsStayInTheSmallestWindow() {
        resize(kSmall);
        scaleText(2);
        int stacked = 0;
        for (const Row& row : rows) {
            if (row.action.isEmpty()) continue;
            row.open();
            if (QTest::currentTestFailed()) return;
            QTRY_VERIFY2_WITH_TIMEOUT(isOpen(dialogOf(row)), row.name, kWait);
            QObject* dialog = dialogOf(row);
            QTRY_COMPARE_WITH_TIMEOUT(int(footerButtons(dialog).size()), 2, kWait);
            const auto buttons = footerButtons(dialog);
            QStringList texts;
            for (auto* control : buttons) { const QString text = control->property("text").toString(); texts << text; control->setProperty("text", text + QString((text.size() * 2 + 4) / 5, 'n')); }
            (void)h->window->grabWindow();
            const auto rect = [&](int i) { return sceneRect(buttons.at(i)); };
            const auto where = [&] { return QString("%1: %2..%3 and %4..%5").arg(row.name).arg(rect(0).left()).arg(rect(0).right()).arg(rect(1).left()).arg(rect(1).right()).toUtf8(); };
            const QRectF frame = sceneRect(frameOf(dialog));
            QVERIFY2(QRectF(QPointF(0, 0), QSizeF(kSmall)).contains(frame), row.name);
            for (int i : {0, 1}) QTRY_VERIFY2_WITH_TIMEOUT(sceneRect(frameOf(dialog)).contains(rect(i)), where().constData(), kWait);
            const bool below = rect(1).top() >= rect(0).bottom();
            stacked += below;
            QVERIFY2(below ? qAbs(rect(0).right() - rect(1).right()) < 1 : rect(0).right() <= rect(1).left(), where().constData());
            if (buttons.at(1)->isEnabled()) QVERIFY2(tabOrder(dialog).indexOf(buttons.at(1)) > tabOrder(dialog).indexOf(buttons.at(0)), row.name);
            QQuickItem* flick = ofClass(frameOf(dialog), "QQuickFlickable");
            QVERIFY2(flick && flick->height() >= 24 && sceneRect(flick).bottom() <= rect(0).top(), row.name); // the text can still be read
            capture(QString("%1-540x360-200-longer").arg(QString(row.name).replace(' ', '-')));
            for (int i : {0, 1}) buttons.at(i)->setProperty("text", texts.at(i));
            closeAll();
        }
        QVERIFY(stacked >= 4);
    }
};

QTEST_MAIN(DialogFrameUiTests)
#include "dialog_frame_ui_tests.moc"
