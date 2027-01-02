// F6: this version reads what an earlier one wrote. tests/fixtures/persisted holds the settings, the window slots, a recovery checkpoint
// and a journal folder, with made-up names. Each value differs from the default, so a key that is renamed or read no more fails here.
// The rule for a new key is in docs/RELEASING.md, "Files that a later version reads".
#include "canvas_backdrop.hpp"
#include "file_opening.hpp"
#include "map_link.hpp"
#include "glancelot/favorites_model.hpp"
#include "glancelot/monitor_customization.hpp"
#include "glancelot/pane_layout.hpp"
#include "glancelot/recovery_checkpoint.hpp"
#include "glancelot/settings_file.hpp"
#include "glancelot/theme_manager.hpp"
#include "glancelot/viewer_controller.hpp"
#include "glancelot/window_slot.hpp"
#include "monitor_customization_state.hpp"
#include "operation_journal_internal.hpp"
#include "settings_keys.hpp"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

using namespace glancelot;
namespace jd = glancelot::journal::detail;

namespace {
const QString kFixtures = QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/tests/fixtures/persisted/1.0/");
#ifdef Q_OS_WIN
const QString kJournal = QStringLiteral("journal-windows"), kRoot = QStringLiteral("C:/made-up");
#else
const QString kJournal = QStringLiteral("journal-posix"), kRoot = QStringLiteral("/made-up");
#endif
constexpr quint64 kMove = 0x198a1b2c3d4, kSidecar = 0x198a1b2c3d5;

QByteArray bytesOf(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
bool write(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
QJsonObject read(const QString& path) { return QJsonDocument::fromJson(bytesOf(path)).object(); }
QJsonObject under(const QJsonObject& root, std::initializer_list<const char*> names) {
    QJsonObject at = root;
    for (const char* name : names) at = at.value(QLatin1String(name)).toObject();
    return at;
}
// A settings folder with copies of the files. Their paths are made absolute for this system, and slot 3 belongs to this process.
struct Config {
    QTemporaryDir dir;
    QString file{dir.filePath("settings.json")}, sessions{dir.filePath("sessions.json")};
    Config() {
        QByteArray settings = bytesOf(kFixtures + "settings.json"), slots_ = bytesOf(kFixtures + "sessions.json");
        settings.replace("\"/made-up", "\"" + kRoot.toUtf8());
        slots_.replace("4242", QByteArray::number(QCoreApplication::applicationPid()));
        ready = !settings.isEmpty() && !slots_.isEmpty() && write(file, settings) && write(sessions, slots_);
        qputenv("GLANCELOT_CONFIG_DIR", dir.path().toUtf8());
    }
    bool ready{};
};
}

class PersistedFormatTests final : public QObject {
    Q_OBJECT
private slots:
    void everySettingIsInTheFile() {
        QStringList known{"schema"};
        for (const auto& key : settings_keys::kKeys) known << key.name;
        known.sort();
        const QJsonObject settings = read(kFixtures + "settings.json");
        QCOMPARE(settings.keys(), known);
        for (const auto& key : settings_keys::kKeys) if (key.preference) QVERIFY2(settings.value(QLatin1String(key.name)).type() == key.type, key.name);
    }
    void thePreferencesAreRead() {
        const Config config; QVERIFY(config.ready);
        QJsonObject settings;
        QVERIFY(readSettings(settings).ok());
        ViewerController viewer;
        QCOMPARE(viewer.textScale(), 1.25);
        QVERIFY(viewer.reducedMotion());
        QVERIFY(viewer.highContrast());
        QVERIFY(viewer.largeTargets());
        QVERIFY(viewer.exactPixels());
        QCOMPARE(viewer.boundaryMode(), "loop");
        QCOMPARE(viewer.wheelMode(), "pan");
        QCOMPARE(viewer.wheelModifiers(), (QVariantMap{{"none", "pan"}, {"ctrl", "navigate"}, {"shift", "zoom"}, {"alt", "pan-horizontal"}}));
        QVERIFY(!viewer.filmstripVisible());
        QVERIFY(viewer.treeVisible());
        QVERIFY(viewer.treePinned());
        QVERIFY(viewer.hiddenItemsShown());
        QCOMPARE(viewer.sortKey(), "size");
        QVERIFY(viewer.sortDescending());
        QCOMPARE(viewer.sortSeed(), quint64(7));
        QCOMPARE(viewer.storageProfile(), "hdd");
        QVERIFY(viewer.culling()->property("advance").toBool());
        QVERIFY(FileOpening::newWindowWanted());
        QVERIFY(!MapLink::asksNow());
        QCOMPARE(CanvasBackdrop(viewer).value("choice").toString(), "#123456");
        QString binding;
        for (const auto& row : viewer.commands()) if (row.toMap().value("id") == "fullscreen") binding = row.toMap().value("binding").toString();
        QCOMPARE(binding, "Ctrl+Alt+K");
        const ThemeManager theme;
        QCOMPARE(theme.family(), "graphite");
        QCOMPARE(theme.mode(), "dark");
        const FavoritesModel favorites;
        QCOMPARE(favorites.count(), 1);
        QCOMPARE(favorites.aliasForPath(kRoot + "/Trip"), "Holiday");
    }
    void aResetTakesNearestAway() {
        const Config config; QVERIFY(config.ready);
        QVERIFY(read(config.file).contains("nearest"));
        QVERIFY(read(config.file).contains("mapWithoutAsking"));
        QVERIFY(resetSection("viewing"));
        QVERIFY(!read(config.file).contains("nearest"));
        QVERIFY(!read(config.file).contains("mapWithoutAsking"));
    }
    void theLayoutsAreRead() {
        const Config config; QVERIFY(config.ready);
        PaneLayout layout;
        layout.setSlot(4);
        QVERIFY2(layout.feedback().isEmpty(), qPrintable(layout.feedback()));
        QVERIFY(layout.locked());
        QCOMPARE(layout.pane("filmstrip"), (QVariantMap{{"region", "bottom"}, {"order", 2}, {"extent", 200}, {"visible", false}, {"frozen", true}}));
        QCOMPARE(layout.centerSplit().value("orientation").toString(), "vertical");
        QCOMPARE(layout.centerSplit().value("ratio").toDouble(), 0.25);
        QCOMPARE(layout.contentMode(), "grid");
        PaneLayout other;
        other.setSlot(5);
        QVERIFY(other.presetNames().contains("Made-up preset"));
        QVERIFY2(other.applyPreset("Made-up preset"), qPrintable(other.feedback()));
        QCOMPARE(other.pane("tree"), (QVariantMap{{"region", "right"}, {"order", 3}, {"extent", 333}, {"visible", false}, {"frozen", false}}));
        QCOMPARE(other.centerSplit().value("orientation").toString(), "vertical");
        QCOMPARE(other.centerSplit().value("ratio").toDouble(), 0.75);
        QCOMPARE(other.contentMode(), "combined");
    }
    void theDisplaySettingsAreRead() {
        const Config config; QVERIFY(config.ready);
        const QJsonObject feature = read(config.file).value("monitorCustomization").toObject();
        QVERIFY(monitor_state::feature(feature));
        const QVariantMap saved = under(feature, {"slots", "4"}).toVariantMap();
        QCOMPARE(monitor_state::known(saved).keys(), saved.keys());
        const QVariantMap output = saved.value("output").toMap();
        QCOMPARE(output.keys(), monitor_state::options().keys());
        ViewerController viewer;
        PaneLayout layout;
        MonitorCustomization monitor(viewer.displayManager(), &layout);
        monitor.setSlot(4);
        QVERIFY2(monitor.feedback().isEmpty(), qPrintable(monitor.feedback()));
        QCOMPARE(monitor.outputOptions(), output);
        const QVariantMap tree = monitor.paneRoutes().value("tree").toMap(), stored = saved.value("panes").toMap().value("tree").toMap();
        for (const QString& key : stored.keys()) QVERIFY2(tree.value(key) == stored.value(key), qPrintable(key));
        QCOMPARE(monitor.presets(), saved.value("presets").toList());
    }
    // The app doesn't show these two, so a change in the app has to arrive under the same name.
    void theOptionsOfEachDisplayAreKept() {
        const Config config; QVERIFY(config.ready);
        ViewerController viewer;
        PaneLayout layout;
        MonitorCustomization monitor(viewer.displayManager(), &layout);
        monitor.setSlot(4);
        const auto stored = [&] { return under(read(config.file), {"monitorCustomization", "slots", "4", "outputsByDisplay", "made-up-display"}); };
        QJsonObject expected = stored();
        QCOMPARE(expected.value("guides"), QJsonValue(true));
        QVERIFY2(monitor.setOutputOptions({{"viewportLink", "independent"}, {"guides", false}}), qPrintable(monitor.feedback()));
        QTRY_VERIFY_WITH_TIMEOUT(!monitor.saving(), 10000);
        expected["viewportLink"] = "independent";
        expected["guides"] = false;
        QCOMPARE(stored(), expected);
    }
    void theChosenPresetIsKept() {
        const Config config; QVERIFY(config.ready);
        ViewerController viewer;
        PaneLayout layout;
        MonitorCustomization monitor(viewer.displayManager(), &layout);
        monitor.setSlot(4);
        const auto slot = [&] { return under(read(config.file), {"monitorCustomization", "slots", "4"}); };
        QCOMPARE(slot().value("selectedPreset").toString(), "made-up-id");
        QVERIFY2(monitor.deletePreset("made-up-id"), qPrintable(monitor.feedback())); // a deleted preset isn't the chosen one
        QTRY_VERIFY_WITH_TIMEOUT(!monitor.saving(), 10000);
        QVERIFY(!slot().contains("selectedPreset"));
    }
    void theWindowSlotAndItsPlaceAreRead() {
        const Config config; QVERIFY(config.ready);
        const QJsonObject before = read(config.file), slotsBefore = read(config.sessions);
        const WindowSlot slot(config.dir.path());
        QCOMPARE(slot.number(), 4); // after slot 3, whose window is open
        const QJsonObject slotsNow = read(config.sessions);
        QCOMPARE(slotsNow.keys(), slotsBefore.keys());
        QCOMPARE(slotsNow.value("live").toArray().size(), 2);
        QCOMPARE(slotsNow.value("live").toArray().at(1).toObject().keys(), slotsBefore.value("live").toArray().at(0).toObject().keys());

        const auto begun = recovery::beginWindow(slot.claimIdentity());
        QCOMPARE(int(begun.status.code), int(recovery::Code::Committed));
        QVERIFY(begun.previous.priorDirty);
        QCOMPARE(begun.previous.checkpointRevision, "66666666-7777-4888-9999-aaaaaaaaaaaa");
        const recovery::TabLocation garden{kRoot + "/Garden", {}}, trip{kRoot + "/Trip", kRoot + "/Trip/harbour.jpg"};
        QCOMPARE(begun.previous.folder, trip.folder);
        QCOMPARE(begun.previous.image, trip.image);
        QCOMPARE(begun.previous.tabs, (QList{garden, trip}));
        QCOMPARE(begun.previous.activeTab, 1);

        // What is written now has the same names.
        QCOMPARE(int(recovery::checkpoint(slot.claimIdentity(), {trip.folder, trip.image, 1, {garden, trip}, 1}).status.code), int(recovery::Code::Committed));
        const QJsonObject now = read(config.file);
        QCOMPARE(under(now, {"windows", "4"}).keys(), under(before, {"windows", "4"}).keys());
        QCOMPARE(under(now, {"recovery"}).keys(), under(before, {"recovery"}).keys());
        QCOMPARE(under(now, {"recovery", "windows", "4"}).keys(), under(before, {"recovery", "windows", "4"}).keys());
    }
    void theJournalIsRead() {
        QTemporaryDir dir; QVERIFY(dir.isValid());
        const QDir from(kFixtures + kJournal);
        QCOMPARE(from.entryList(QDir::Files).size(), 3);
        for (const QString& name : from.entryList(QDir::Files)) QVERIFY(write(dir.filePath(name), bytesOf(from.filePath(name))));
        journal::Status status;
        const auto journal = journal::OperationJournal::open(dir.path(), &status);
        QVERIFY2(journal, qPrintable(status.detail));
        const auto all = journal->list();
        QCOMPARE(int(all.size()), 2);
        QCOMPARE(all[0].id.value, kSidecar);
        QCOMPARE(all[1].id.value, kMove);
        const auto& sidecar = all[0]; const auto& move = all[1];

        QVERIFY(!move.damaged);
        QCOMPARE(move.header.kind, journal::Kind::Move);
        QCOMPARE(move.header.origin, "grid");
        QCOMPARE(move.header.scope, "asset");
        QCOMPARE(move.header.destination, kRoot + "/Trip");
        QCOMPARE(move.header.totalPathBytes, quint64(512));
        QVERIFY(move.header.permanentReplaceConsented);
        QVERIFY(move.header.undoOf && move.header.undoOf->value == 0x77);
        QCOMPARE(move.state, journal::State::Completed);
        QCOMPARE(move.createdMs, qint64(1780000000000));
        QCOMPARE(move.updatedMs, qint64(1780000000007));
        QCOMPARE(move.done, 1u);
        QCOMPARE(move.failed, 1u);
        const auto items = journal->items(move.id, 0, 10, &status);
        QCOMPARE(int(items.size()), 2);
        const auto& intent = items[0].intent;
        QCOMPARE(intent.source.bytes, qint64(123456));
        QCOMPARE(intent.source.modified, qint64(1779999991000));
        QVERIFY(intent.source.link);
        QCOMPARE(intent.source.identity.volume, quint64(0xab));
        QCOMPARE(intent.source.identity.file, quint64(0x1001));
        QCOMPARE(intent.target, kRoot + QStringLiteral("/Trip/Gr\u00fc\u00dfe.jpg"));
        QVERIFY(intent.overwritten && intent.overwritten->path == intent.target);
        QVERIFY(!intent.partialPath.isEmpty() && !intent.backupPath.isEmpty() && !intent.replacedPath.isEmpty() && !intent.requestedBy.isEmpty());
        QVERIFY(items[0].outcome && items[1].outcome);
        QCOMPARE(items[0].outcome->undo, 5u);
        QCOMPARE(items[0].outcome->resultIdentity.file, quint64(0x3003));
        QCOMPARE(items[0].outcome->trashToken, "made-up token");
        QCOMPARE(items[0].outcome->overwrittenTrashToken, "made-up replaced token");
        QCOMPARE(items[1].outcome->outcome, journal::Outcome::Collision);
        QCOMPARE(items[1].outcome->message, "a made-up message");

        QVERIFY(!sidecar.damaged);
        QCOMPARE(sidecar.header.kind, journal::Kind::SidecarWrite);
        QCOMPARE(sidecar.state, journal::State::Interrupted);
        QVERIFY(sidecar.reconciled);
        QCOMPARE(sidecar.unknown, 1u);
        QCOMPARE(sidecar.heldBackups, 1u);
        const auto copies = journal->keptCopies(sidecar.id);
        QCOMPARE(int(copies.size()), 1);
        QCOMPARE(copies[0].original, kRoot + "/Trip/harbour.xmp");
    }
    // Each line, read and written again, is the same to the byte: no name, number or checksum has changed. For the records of both systems.
    void theJournalIsWrittenTheSameWay() {
        int lines = 0;
        for (const char* folder : {"journal-windows", "journal-posix"}) for (const quint64 id : {kMove, kSidecar}) {
            journal::OperationHeader header;
            for (QByteArray line : bytesOf(kFixtures + folder + "/op-" + jd::hex(id) + ".gjl").split('\n')) {
                if (line.isEmpty()) continue;
                ++lines;
                QJsonObject o;
                QVERIFY2(jd::openLine(line, &o), line.constData());
                const QString type = o.value("type").toString();
                const qint64 t = o.value("t").toInteger();
                QByteArray again;
                if (type == "header") {
                    QVERIFY(jd::readHeader(o, &header));
                    again = jd::headerLine(id, header, t);
                } else if (type == "intent") {
                    journal::ItemIntent intent;
                    jd::Where where;
                    QVERIFY(jd::readIntent(o, &intent, &where));
                    again = jd::intentLine(intent, where);
                } else if (type == "preimage") {
                    again = jd::preimageLine(quint32(o.value("i").toInteger()), o.value("sha256").toString().toLatin1(), o.value("bytes").toInteger(), o.value("result").toString().toLatin1());
                } else if (type == "outcome") {
                    journal::ItemOutcome outcome;
                    std::optional<journal::BackupState> held;
                    QVERIFY(jd::readOutcome(o, &outcome, &held));
                    again = jd::outcomeLine(outcome, held, t, o.value("final").toBool());
                } else if (o.contains("reserve")) {
                    again = jd::reserveLine(o.value("reserve").toInteger(), t);
                } else {
                    std::optional<journal::State> state;
                    std::optional<QString> waiting;
                    if (o.contains("state")) state = journal::State(o.value("state").toInt());
                    if (o.contains("waiting")) waiting = o.value("waiting").toString();
                    again = jd::stateLine(state, o.value("reconciled").toBool(), t, waiting);
                }
                QCOMPARE(again, line + '\n');
            }
        }
        QCOMPARE(lines, 28);
    }
};

QTEST_MAIN(PersistedFormatTests)
#include "persisted_format_tests.moc"
