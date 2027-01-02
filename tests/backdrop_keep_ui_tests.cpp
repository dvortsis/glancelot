#include "ui_test_support.hpp"
#include "file_lock.hpp"
#include "settings_policy.hpp"
#include "settings_retry.hpp"
#include <QJsonArray>
#include <QQmlPropertyMap>
#include <atomic>

// BACKGROUND-PRESET-KEEP (UX-07): the backdrop that the person picked is there again in the next window. What the canvas
// shows is read from its colour and its checkerboard, never from the setting.
namespace {
constexpr int kWait = 15000;
// The presets in the order of the command, from a fresh start. The checkerboard has white around the photo.
const QStringList kPresets{"#191919", "#000000", "#808080", "#ffffff", "#ffffff with the checkerboard"};
QString shown(Harness& h) { return h.canvas()->background().name(QColor::HexRgb) + (h.canvas()->checkerboard() ? " with the checkerboard" : ""); }
void step(Harness& h) { h.viewer.trigger("background"); }
QJsonObject stored() { QJsonObject settings; glancelot::readSettings(settings); return settings; }
bool saved(const QString& value) { return QTest::qWaitFor([&] { return stored().value("backdrop").toString() == value; }, kWait); }
} // namespace

class BackdropKeepUiTests final : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config;
    // A settings file as another copy of the app would export it, taken over by a window that is open.
    bool takeOver(Harness& h, const QJsonValue& backdrop) {
        QFile file(config->filePath("import.json"));
        const auto bytes = QJsonDocument(QJsonObject{{"schema", 1}, {"backdrop", backdrop}}).toJson();
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) return false;
        file.close();
        return h.viewer.importSettings(file.fileName());
    }
private slots:
    void initTestCase() {
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    void init() { config = std::make_unique<QTemporaryDir>(); QVERIFY(config->isValid()); qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8()); }
    void cleanup() { qunsetenv("GLANCELOT_CONFIG_DIR"); config.reset(); }

    // Each window finds the preset of the one before it, steps once and closes. It closes at once, or after the choice was
    // written: both must keep it. The last window checks that the way back to dark gray is kept too.
    void everyPresetIsThereAfterARestart() {
        QStringList problems;
        for (int i = 0; i <= kPresets.size(); ++i) {
            Harness h; QVERIFY(h.window);
            const QString expected = kPresets[i % kPresets.size()], now = shown(h);
            if (now != expected) problems << QString("window %1 shows %2 instead of %3").arg(i + 1).arg(now, expected);
            if (i == kPresets.size()) break;
            for (int n = 0; n < kPresets.size() && shown(h) != expected; ++n) step(h); // so that every preset gets its own answer
            step(h);
            const QString next = kPresets[(i + 1) % kPresets.size()];
            QCOMPARE(shown(h), next);
            if (i % 2 && !saved(next.contains(' ') ? "checker" : next)) problems << QString("%1 is not in the file while the window is open").arg(next);
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join("; ")));
    }
    // One choice for the app. A window that nobody asked for a backdrop writes none, whatever else it saves.
    void aWindowWithoutAChoiceKeepsTheOtherOnes() {
        {
            Harness first; QVERIFY(first.window); QCOMPARE(shown(first), kPresets[0]);
            {
                Harness second; QVERIFY(second.window);
                step(second); step(second); QCOMPARE(shown(second), kPresets[2]);
            }
            QCOMPARE(shown(first), kPresets[0]); // it changes only what it was asked to
            first.viewer.setWheelMode("zoom");
        }
        QCOMPARE(stored().value("wheel").toString(), QString("zoom"));
        Harness next; QVERIFY(next.window); QCOMPARE(shown(next), kPresets[2]);
    }
    // Another window holds the file, so the first choice waits. The second one is made just before closing.
    void theLastChoiceWinsOverOneThatStillWaits() {
        {
            Harness h; QVERIFY(h.window);
            auto* kept = h.viewer.findChild<QQmlPropertyMap*>(); QVERIFY(kept);
            FileLock other(config->filePath("settings.json.lock")); QVERIFY(other.acquire(kWait));
            step(h); QTRY_VERIFY_WITH_TIMEOUT(glancelot::settings_detail::hasPendingSettings(kept, "backdrop"), kWait);
            step(h); other.release();
        }
        Harness next; QVERIFY(next.window); QCOMPARE(shown(next), kPresets[2]);
    }
    // A write that fails while the window is open is made up for when it closes. A folder in the lock file's place stops it.
    void aChoiceWhoseWriteFailedIsSavedOnClosing() {
        static std::atomic_int refused; static QtMessageHandler previous;
        refused = 0;
        previous = qInstallMessageHandler([](QtMsgType type, const QMessageLogContext& context, const QString& text) {
            if (text.contains("the canvas backdrop could not be saved")) ++refused;
            if (previous) previous(type, context, text);
        });
        const auto restore = qScopeGuard([] { qInstallMessageHandler(previous); });
        const QString lock = config->filePath("settings.json.lock");
        {
            Harness h; QVERIFY(h.window);
            QVERIFY(!QFile::exists(lock) || QFile::remove(lock)); QVERIFY(QDir().mkdir(lock));
            step(h); QTRY_VERIFY_WITH_TIMEOUT(refused.load() > 0, kWait);
            QVERIFY(QDir().rmdir(lock)); QVERIFY(!stored().contains("backdrop"));
        }
        Harness next; QVERIFY(next.window); QCOMPARE(shown(next), kPresets[1]);
    }
    // All tabs of a window share it.
    void tabsShareIt() {
        { Harness h; QVERIFY(h.window); step(h); QCOMPARE(shown(h), kPresets[1]); }
        Harness h; QVERIFY(h.window); QCOMPARE(shown(h), kPresets[1]);
        QVERIFY(h.viewer.newTab()); QCOMPARE(h.viewer.activeTab(), 1); QCOMPARE(shown(h), kPresets[1]);
        step(h); QCOMPARE(shown(h), kPresets[2]);
        QVERIFY(h.viewer.activateTab(0)); QCOMPARE(shown(h), kPresets[2]);
    }
    // The settings dialog says that a reset takes the backdrop back. An import brings its own. Both show at once.
    void aResetAndAnImportShowAtOnce() {
        {
            Harness h; QVERIFY(h.window);
            step(h); QVERIFY(saved(kPresets[1]));
            QVERIFY(h.viewer.resetSection("viewing")); QCOMPARE(shown(h), kPresets[0]); QVERIFY(!stored().contains("backdrop"));
            QVERIFY(takeOver(h, "checker")); QCOMPARE(shown(h), kPresets[4]);
            step(h); QCOMPARE(shown(h), kPresets[0]);
            step(h); QCOMPARE(shown(h), kPresets[1]); // not written yet when the reset comes
            QVERIFY(h.viewer.resetAllSettings()); QCOMPARE(shown(h), kPresets[0]);
        }
        QVERIFY2(!stored().contains("backdrop"), qPrintable("after the reset the file has " + stored().value("backdrop").toString()));
    }
    // The dot in the settings dialog, which says that a reset would change something.
    void theSettingsRowSaysThatItIsNotTheDefault() {
        Harness h; QVERIFY(h.window);
        auto* dialog = h.object("settingsDialog"); QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog, "openSection", Q_ARG(QVariant, QString("viewing")), Q_ARG(QVariant, false)));
        QTRY_VERIFY_WITH_TIMEOUT(dialog->property("opened").toBool(), kWait);
        QQuickItem* row = nullptr;
        QList<QQuickItem*> pending{h.window->contentItem()};
        while (!row && !pending.isEmpty()) {
            auto* item = pending.takeFirst(); pending << item->childItems();
            if (item->property("modified").isValid() && item->property("label").toString() == "Canvas backdrop") row = item;
        }
        QVERIFY(row); QCOMPARE(row->property("modified").toBool(), false);
        QVERIFY(takeOver(h, "checker")); QCOMPARE(row->property("modified").toBool(), true);
        QVERIFY(h.viewer.resetSection("viewing")); QCOMPARE(row->property("modified").toBool(), false);
    }
    // A value from a damaged or a newer file never leaves the canvas without a backdrop, and the command goes on from there.
    void anUnknownValueIsDarkGray() {
        Harness h; QVERIFY(h.window);
        struct Row { QJsonValue value; QString shown, next; };
        const QList<Row> rows{{"#000000", kPresets[1], kPresets[2]}, {"blue", kPresets[0], kPresets[1]}, {"#FFFFFF", kPresets[3], kPresets[4]},
            {7, kPresets[0], kPresets[1]}, {"#12345g", kPresets[0], kPresets[1]}, {QJsonArray{"checker"}, kPresets[0], kPresets[1]},
            {"", kPresets[0], kPresets[1]}, {"#204060", "#204060", kPresets[0]}}; // the last one: a colour of the person's own, from 1.1
        QStringList problems;
        for (const auto& row : rows) {
            const QString name = QString::fromUtf8(QJsonDocument(QJsonArray{row.value}).toJson(QJsonDocument::Compact));
            // Straight into the file: an import leaves out a value that isn't text. One without a backdrop makes the window read the file again.
            QVERIFY2(glancelot::updateSettings([&](QJsonObject& settings) { settings["backdrop"] = row.value; }).ok(), qPrintable(name));
            QVERIFY2(takeOver(h, QJsonValue(QJsonValue::Undefined)), qPrintable(name));
            if (shown(h) != row.shown) problems << QString("%1 shows %2").arg(name, shown(h));
            step(h);
            if (shown(h) != row.next) problems << QString("after %1 comes %2").arg(name, shown(h));
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join("; ")));
    }
    // Restoring "Viewing" from a saved copy takes the backdrop along, and a copy with a broken one is refused.
    void aRestoredCopyBringsTheBackdrop() {
        using namespace glancelot::recovery;
        policy::Selection viewing; viewing.global = GlobalSection::Viewing;
        const QJsonObject current{{"schema", 1}, {"backdrop", "#808080"}, {"textScale", 1.5}};
        const auto merge = [&](const QJsonObject& copy) { return policy::merge(current, copy, viewing); };
        const auto taken = merge({{"schema", 1}, {"backdrop", "checker"}});
        QVERIFY(taken.replacement); QCOMPARE(taken.replacement->value("backdrop"), QJsonValue("checker")); QCOMPARE(taken.replacement->value("textScale"), QJsonValue(1.5));
        const auto without = merge({{"schema", 1}});
        QVERIFY(without.replacement); QVERIFY(!without.replacement->contains("backdrop"));
        const auto broken = merge({{"schema", 1}, {"backdrop", "blue"}});
        QCOMPARE(broken.status.code, Code::Corrupt); QCOMPARE(broken.invalidPath, QStringList{"backdrop"});
    }
};
QTEST_MAIN(BackdropKeepUiTests)
#include "backdrop_keep_ui_tests.moc"
