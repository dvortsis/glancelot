#include "glancelot/settings_file.hpp"
#include "glancelot/theme_manager.hpp"
#include "glancelot/viewer_controller.hpp"
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <algorithm>
#include <memory>

namespace {
// The shipped sheet in a plain window. A row is found by the label text and the caps by their geometry, not by the names this
// packet added, so the same checks also read the sheet as it was before.
struct Sheet {
    ViewerController viewer;
    ThemeManager theme;
    QQmlApplicationEngine engine;
    std::unique_ptr<QQuickWindow> window;
    QObject* dialog{};
    explicit Sheet(QSize size = QSize(1180, 1400)) {
        auto imports = engine.importPathList(); imports.removeAll(QCoreApplication::applicationDirPath()); engine.setImportPathList(imports);
        engine.rootContext()->setContextProperty("viewer", &viewer);
        engine.rootContext()->setContextProperty("theme", &theme);
        QQmlComponent component(&engine);
        component.setData(R"(
import QtQuick
import QtQuick.Window
import Glancelot
Window {
    id: host
    visible: true
    color: Theme.background
    ShortcutCheatSheet { host: host; anchors.centerIn: parent }
})", QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/CheatSheetHarness.qml")));
        window.reset(qobject_cast<QQuickWindow*>(component.create()));
        if (!window) { qWarning().noquote() << component.errorString(); return; }
        window->resize(size);
        dialog = window->findChild<QObject*>("shortcutCheatSheet");
    }
    bool open() {
        return dialog && QMetaObject::invokeMethod(dialog, "open")
            && QTest::qWaitFor([&] { return dialog->property("opened").toBool() && !rows().isEmpty(); }, 10000);
    }
    struct Row { QString id; QQuickItem* item; QQuickItem* label; };
    // Every row's model entry carries its command id.
    QList<Row> rows() const {
        QList<Row> found;
        QList<QQuickItem*> pending{window->contentItem()};
        while (!pending.isEmpty()) {
            QQuickItem* item = pending.takeFirst();
            pending << item->childItems();
            const QVariant data = item->property("modelData");
            const QVariantMap entry = data.canConvert<QJSValue>() ? data.value<QJSValue>().toVariant().toMap() : data.toMap();
            if (!item->isVisible() || !entry.contains("id") || item->childItems().isEmpty()) continue;
            found << Row{entry.value("id").toString(), item, item->childItems().first()};
        }
        return found;
    }
    QQuickItem* row(const QString& id) const { for (const Row& r : rows()) if (r.id == id) return r.item; return nullptr; }
    // The texts of the key caps in a row, left to right: a cap is a bordered rectangle around a label.
    QStringList caps(const QString& id) const {
        QList<QPair<qreal, QString>> found;
        QList<QQuickItem*> pending;
        if (auto* item = row(id)) pending << item;
        while (!pending.isEmpty()) {
            QQuickItem* item = pending.takeFirst();
            pending << item->childItems();
            auto* border = item->property("border").value<QObject*>();
            if (item->isVisible() && border && border->property("width").toReal() > 0 && !item->childItems().isEmpty())
                found << qMakePair(item->mapToScene({}).x(), item->childItems().first()->property("text").toString());
        }
        std::sort(found.begin(), found.end());
        QStringList texts; for (const auto& cap : found) texts << cap.second;
        return texts;
    }
    QStringList texts(const QString& id) const { // everything the row says
        QStringList found; QList<QQuickItem*> pending;
        if (auto* item = row(id)) pending << item;
        while (!pending.isEmpty()) {
            QQuickItem* item = pending.takeFirst();
            pending << item->childItems();
            if (item->isVisible() && item->property("text").isValid()) found << item->property("text").toString();
        }
        return found;
    }
    void shot(const QString& name) const {
        const QString folder = qEnvironmentVariable("GLANCELOT_CHEATSHEET_EVIDENCE");
        if (folder.isEmpty()) return;
        QDir().mkpath(folder);
        QVERIFY(window->grabWindow().save(QDir(folder).filePath(name + ".png")));
    }
};
QMap<QString, QString> registryLabels(const ViewerController& viewer) {
    QMap<QString, QString> labels;
    for (const auto& item : viewer.commands()) labels[item.toMap().value("id").toString()] = item.toMap().value("label").toString();
    return labels;
}
}

class ShortcutsHelpTests : public QObject {
    Q_OBJECT

private:
    QByteArray originalConfig;
    bool hadConfig{false};

private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    void init() {
        originalConfig = qgetenv("GLANCELOT_CONFIG_DIR");
        hadConfig = qEnvironmentVariableIsSet("GLANCELOT_CONFIG_DIR");
    }

    void cleanup() {
        if (hadConfig) qputenv("GLANCELOT_CONFIG_DIR", originalConfig);
        else qunsetenv("GLANCELOT_CONFIG_DIR");
    }

    void commandIsRegisteredAndDefaultIsF1() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", tempDir.path().toUtf8());

        ViewerController viewer;
        const auto commands = viewer.commands();
        bool found = false;
        for (const auto& item : commands) {
            const auto map = item.toMap();
            if (map.value("id").toString() == "shortcuts-help") {
                found = true;
                QCOMPARE(map.value("binding").toString(), QString("F1"));
                QCOMPARE(map.value("label").toString(), QString("Keyboard shortcuts cheat sheet"));
                break;
            }
        }
        QVERIFY(found);
    }

    void bindingLookupAndDynamicReflection() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", tempDir.path().toUtf8());

        ViewerController viewer;
        QCOMPARE(viewer.bindingFor("shortcuts-help"), QString("F1"));

        QSignalSpy bindingsSpy(&viewer, &ViewerController::bindingsChanged);

        // Remap to an available key sequence
        QVERIFY(viewer.setBinding("shortcuts-help", "Ctrl+Shift+H"));
        QCOMPARE(viewer.bindingFor("shortcuts-help"), QString("Ctrl+Shift+H"));
        QCOMPARE(bindingsSpy.count(), 1);

        // Verify reloaded controller reads persisted binding
        {
            ViewerController reloaded;
            QCOMPARE(reloaded.bindingFor("shortcuts-help"), QString("Ctrl+Shift+H"));
        }

        // Reset to default
        viewer.resetBindings();
        QCOMPARE(viewer.bindingFor("shortcuts-help"), QString("F1"));
    }

    void categoryCoverageOfCoreCommands() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", tempDir.path().toUtf8());

        ViewerController viewer;

        // Navigation
        QVERIFY(!viewer.bindingFor("next").isEmpty());
        QVERIFY(!viewer.bindingFor("previous").isEmpty());
        QVERIFY(!viewer.bindingFor("navigate-back").isEmpty());
        QVERIFY(!viewer.bindingFor("navigate-forward").isEmpty());

        // Viewing & Canvas
        QVERIFY(!viewer.bindingFor("fit").isEmpty());
        QVERIFY(!viewer.bindingFor("actual").isEmpty());
        QVERIFY(!viewer.bindingFor("zoom-in").isEmpty());
        QVERIFY(!viewer.bindingFor("zoom-out").isEmpty());
        QVERIFY(!viewer.bindingFor("rotate").isEmpty());
        QVERIFY(!viewer.bindingFor("background").isEmpty());
        QVERIFY(!viewer.bindingFor("fullscreen").isEmpty());

        // Panes
        QVERIFY(!viewer.bindingFor("grid").isEmpty());
        QVERIFY(!viewer.bindingFor("filmstrip").isEmpty());
        QVERIFY(!viewer.bindingFor("tree").isEmpty());

        // Selection & Files
        QVERIFY(!viewer.bindingFor("delete-selection").isEmpty());
        QVERIFY(!viewer.bindingFor("delete-current-file").isEmpty());
        QVERIFY(!viewer.bindingFor("delete-current-folder").isEmpty());
        QVERIFY(!viewer.bindingFor("copy-path").isEmpty());
        QVERIFY(!viewer.bindingFor("reveal-in-file-manager").isEmpty());
        QVERIFY(!viewer.bindingFor("open-terminal").isEmpty());
    }

    void shortcutConflictDetectionPreservesF1() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", tempDir.path().toUtf8());

        ViewerController viewer;

        // Cannot assign F1 to another command without conflict
        QVERIFY(!viewer.setBinding("open", "F1"));
        QVERIFY(!viewer.status().isEmpty());

        // Original bindings stay intact
        QCOMPARE(viewer.bindingFor("shortcuts-help"), QString("F1"));
        QCOMPARE(viewer.bindingFor("open"), QString("Ctrl+O"));
    }

    // CHEATSHEET-LABELS: "+" was drawn as two empty caps.
    void aPlusBetweenKeysSeparatesAndThePlusKeyIsOneCap() {
        QTemporaryDir tempDir; QVERIFY(tempDir.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", tempDir.path().toUtf8());
        Sheet sheet; QVERIFY(sheet.open());
        QCOMPARE(sheet.caps("zoom-in"), QStringList{"+"});
        QCOMPARE(sheet.caps("zoom-out"), QStringList{"-"});
        QCOMPARE(sheet.caps("settings"), (QStringList{"Ctrl", ","}));
        QCOMPARE(sheet.caps("grid-zoom-out"), (QStringList{"Ctrl", "-"}));
        QCOMPARE(sheet.caps("delete-current-folder"), (QStringList{"Ctrl", "Shift", "Delete"}));
        // The plus key with modifiers, and a chord: two presses, not one key called "K, Ctrl". The open sheet follows.
        QVERIFY(sheet.viewer.setBinding("zoom-in", "Ctrl++"));
        QTRY_COMPARE_WITH_TIMEOUT(sheet.caps("zoom-in"), (QStringList{"Ctrl", "+"}), 10000);
        QVERIFY(sheet.viewer.setBinding("rotate", "Ctrl+K, Ctrl++"));
        QTRY_COMPARE_WITH_TIMEOUT(sheet.caps("rotate"), (QStringList{"Ctrl", "K", "Ctrl", "+"}), 10000);
        QVERIFY(sheet.viewer.setBinding("rotate", "Alt+,, Alt+K")); // a comma key before the comma that separates presses
        QTRY_COMPARE_WITH_TIMEOUT(sheet.caps("rotate"), (QStringList{"Alt", ",", "Alt", "K"}), 10000);
    }

    // A cleared shortcut showed its default key, which does nothing any more.
    void aClearedShortcutShowsAsUnassigned() {
        QTemporaryDir tempDir; QVERIFY(tempDir.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", tempDir.path().toUtf8());
        Sheet sheet; QVERIFY(sheet.open());
        QCOMPARE(sheet.caps("rotate"), QStringList{"R"});
        QVERIFY(sheet.viewer.setBinding("rotate", ""));
        QTRY_COMPARE_WITH_TIMEOUT(sheet.caps("rotate"), QStringList{}, 10000);
        QVERIFY2(sheet.texts("rotate").contains("Unassigned"), qPrintable(sheet.texts("rotate").join(", ")));
        QCOMPARE(sheet.caps("select-all"), (QStringList{"Ctrl", "A"})); // the grid's own key, which can't be cleared
        sheet.viewer.resetBindings();
        QTRY_COMPARE_WITH_TIMEOUT(sheet.caps("rotate"), QStringList{"R"}, 10000);
    }

    // One name per command, everywhere. The sheet had its own list, which called moving to the Recycle Bin "Delete".
    void everyLabelIsTheRegistrysOwn() {
        QTemporaryDir tempDir; QVERIFY(tempDir.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", tempDir.path().toUtf8());
        Sheet sheet; QVERIFY(sheet.open());
        const auto labels = registryLabels(sheet.viewer);
        const auto rows = sheet.rows();
        QCOMPARE(rows.size(), 73);
        QVERIFY(std::any_of(rows.begin(), rows.end(), [](const auto& row) { return row.id == "kept-files"; })); // how to find that window again
        QStringList problems; int bin = 0;
        for (const auto& row : rows) {
            const QString shown = row.label->property("text").toString();
            if (!labels.contains(row.id)) problems << row.id + " is no command";
            else if (shown != labels.value(row.id)) problems << QString("%1 is called \"%2\", not \"%3\"").arg(row.id, shown, labels.value(row.id));
            if (!labels.value(row.id).contains(QRegularExpression("Recycle Bin|Trash"))) continue;
            ++bin;
            if (shown.contains("Delete")) problems << QString("%1 says \"%2\"").arg(row.id, shown);
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
        QCOMPARE(bin, 4);
    }

    // A long name is read to its end, in two columns and in one, and at 200 % text.
    void longLabelsAreNotCutOff() {
        QTemporaryDir tempDir; QVERIFY(tempDir.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", tempDir.path().toUtf8());
        Sheet sheet; QVERIFY(sheet.open());
        QStringList problems;
        auto* content = sheet.dialog->property("contentItem").value<QQuickItem*>(); QVERIFY(content);
        for (const QSize size : {QSize(1180, 780), QSize(540, 360)}) for (const qreal scale : {1.0, 2.0}) {
            sheet.window->resize(size); sheet.viewer.setTextScale(scale);
            const QString where = QString("%1x%2 at %3%").arg(size.width()).arg(size.height()).arg(int(scale * 100));
            const auto right = [](QQuickItem* item) { return item->mapToScene(QPointF(item->width(), 0)).x(); };
            const auto fits = [&] {
                if (sheet.dialog->property("width").toReal() > size.width() || right(content) > size.width()) return QString("the sheet leaves the window");
                for (const char* name : {"customizeShortcuts", "doneButton"})
                    if (auto* button = sheet.dialog->findChild<QQuickItem*>(name)) if (right(button) > right(content) + 0.5) return QString(name) + " leaves the sheet";
                for (const auto& row : sheet.rows()) {
                    if (row.label->property("truncated").toBool()) return row.id + " is cut off";
                    if (row.label->height() + 0.5 < row.label->implicitHeight()) return row.id + " is taller than its row";
                    if (row.item->mapRectToItem(row.item->parentItem(), QRectF(0, 0, row.item->width(), 1)).right() > row.item->parentItem()->width() + 0.5) return row.id + " leaves its card";
                    for (auto* child : row.item->childItems()) if (right(child) > qMin(right(row.item), right(content)) + 0.5) return row.id + ": the keys are cut off";
                }
                return QString();
            };
            if (!QTest::qWaitFor([&] { return fits().isEmpty(); }, 10000)) problems << where + ": " + fits();
            sheet.shot(QString("sheet-%1-%2").arg(size.width()).arg(int(scale * 100)));
            // The longest name of the sheet with the most keys.
            sheet.dialog->setProperty("filterText", "ctrl+shift+delete");
            if (!QTest::qWaitFor([&] { return sheet.rows().size() == 1 && fits().isEmpty(); }, 10000)) problems << where + ", filtered: " + fits();
            sheet.shot(QString("long-%1-%2").arg(size.width()).arg(int(scale * 100)));
            sheet.dialog->setProperty("filterText", "");
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    // People look for "delete" and for "recycle"; both find the four commands that do it. (C2B: the rejected photos are one of them.)
    void theSearchFindsTheNameTheIdAndTheKey() {
        QTemporaryDir tempDir; QVERIFY(tempDir.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", tempDir.path().toUtf8());
        Sheet sheet; QVERIFY(sheet.open());
        const QString bin = registryLabels(sheet.viewer).value("delete-selection").contains("Trash") ? "trash" : "recycle";
        const auto found = [&](const QString& text) {
            sheet.dialog->setProperty("filterText", text);
            QStringList ids; for (const auto& row : sheet.rows()) ids << row.id;
            return ids;
        };
        const auto sorted = [](QStringList ids) { ids.sort(); return ids; };
        const QStringList four{"delete-current-file", "delete-current-folder", "delete-rejected", "delete-selection"};
        QStringList others;
        for (const QString& id : found("delete")) if (!four.contains(id)) others << id;
        QCOMPARE(others, QStringList{"compare-remove-pane"}); // found by its key alone, which does something else there
        QCOMPARE(sheet.caps("compare-remove-pane"), QStringList{"Delete"});
        QVERIFY(registryLabels(sheet.viewer).value("compare-remove-pane").contains("the file stays"));
        QCOMPARE(sorted(found("delete")), sorted(four + others));
        QCOMPARE(sorted(found(bin)), four);
        QCOMPARE(found("ctrl+shift+delete"), QStringList{"delete-current-folder"});
        QCOMPARE(found("f11"), (QStringList{"fullscreen", "frameless"}));
    }
};

QTEST_MAIN(ShortcutsHelpTests)
#include "shortcuts_help_tests.moc"

