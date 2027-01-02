// B9 (F057): the tabs that a crash left open, when the next start opens something else, through the real recovery engine and controller.
// A crash is a claim whose last checkpoint was never finished, as a killed process leaves it. Everything is in folders made here.
#include "glancelot/recovery_checkpoint.hpp"
#include "glancelot/settings_file.hpp"
#include "glancelot/viewer_controller.hpp"
#include "glancelot/window_slot.hpp"
#include "restore_offer.hpp"
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

using namespace glancelot::recovery;
using glancelot::RestoreOffer;

namespace {
constexpr int kWait = 15000;
bool same(const QString& a, const QString& b) { return QDir::cleanPath(a).compare(QDir::cleanPath(b), Qt::CaseInsensitive) == 0; }
QJsonObject readRoot(const QString& config) {
    QFile file(QDir(config).filePath("settings.json"));
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject{};
}
bool writeRoot(const QString& config, const QJsonObject& root) {
    QFile file(QDir(config).filePath("settings.json"));
    const auto bytes = QJsonDocument(root).toJson();
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
QJsonObject position(const QString& config) { return readRoot(config).value("windows").toObject().value("1").toObject(); }

// A folder for the settings, and folders with one photo each.
struct Place {
    QTemporaryDir config, media;
    Place() { qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8()); }
    QString folder(const QString& name) const { return QDir::cleanPath(media.filePath(name)); }
    QString photo(const QString& name) const { return folder(name) + "/a.png"; }
    TabLocation tab(const QString& name, bool withPhoto = true) const { // and makes it
        QDir().mkpath(folder(name));
        QImage image(48, 32, QImage::Format_RGB32); image.fill(Qt::darkCyan); image.save(photo(name));
        return {folder(name), withPhoto ? photo(name) : QString()};
    }
    bool ended(const QList<TabLocation>& tabs, int active, bool crashed = true) const {
        WindowSlot slot(config.path(), 0);
        if (beginWindow(slot.claimIdentity()).status.code != Code::Committed) return false;
        CheckpointInput input{tabs.at(active).folder, tabs.at(active).image, 1};
        if (tabs.size() > 1) { input.tabs = tabs; input.activeTab = active; }
        const auto saved = checkpoint(slot.claimIdentity(), input);
        return saved.status.code == Code::Committed && (crashed || finishWindow(slot.claimIdentity(), saved.checkpointRevision, 1).code == Code::Committed);
    }
};
// One start, as app/main.cpp does it.
struct Start {
    WindowSlot slot;
    ViewerController viewer;
    RestoreOffer* offer;
    explicit Start(const Place& place, bool safe = false) : slot(place.config.path(), 0), offer(qobject_cast<RestoreOffer*>(viewer.workspaceRestore())) {
        viewer.setSafeMode(safe);
        viewer.setWindowClaim(slot.claimIdentity());
    }
    bool idle() const { return !viewer.navigating() && !viewer.loading() && !viewer.directoryPending(); }
    bool shows(const QString& photo) const { return viewer.imageReady() && same(viewer.filePath(), photo) && idle(); }
    bool at(const QString& folder) const { return same(viewer.directory(), folder) && viewer.imageReady() && idle(); }
    QString folderOf(int tab) const { return QDir(viewer.tabs().value(tab).toMap().value("folder").toString()).dirName(); }
    QStringList folders() const { QStringList all; for (int i = 0; i < viewer.tabs().size(); ++i) all << folderOf(i); return all; }
    QVariant of(int tab, const char* what) const { return viewer.tabs().value(tab).toMap().value(what); }
};
}

class RestoreOfferTests final : public QObject {
    Q_OBJECT
private slots:
    // What the start was asked to open wins, and keeps its tab. The offer comes when that is there, not before.
    void theTabsComeBesideWhatWasOpened() {
        Place place; const auto wanted = place.tab("wanted");
        QVERIFY(place.ended({place.tab("one"), place.tab("two"), place.tab("three")}, 1));
        Start start(place);
        QString early;
        connect(start.offer, &RestoreOffer::changed, this, [&] { if (start.offer->available() && !start.shows(wanted.image)) early = start.viewer.filePath() + " isn't there yet"; });
        start.viewer.open(wanted.image);
        QTRY_VERIFY_WITH_TIMEOUT(start.offer->available(), kWait);
        QVERIFY2(early.isEmpty(), qPrintable(early));
        QCOMPARE(start.offer->count(), 3); QCOMPARE(start.offer->name(), QString("two")); QVERIFY(!start.offer->noRoom());
        QVERIFY(start.viewer.tabs().isEmpty());

        start.offer->restore();
        QVERIFY(!start.offer->available());
        QCOMPARE(start.folders(), (QStringList{"wanted", "one", "two", "three"}));
        QCOMPARE(start.viewer.activeTab(), 2);
        QTRY_VERIFY_WITH_TIMEOUT(start.shows(place.photo("two")), kWait);
        QVERIFY(same(start.of(0, "image").toString(), wanted.image)); QVERIFY(same(start.of(1, "image").toString(), place.photo("one")));
        start.viewer.flushWindowPosition();
        QTRY_COMPARE_WITH_TIMEOUT(position(place.config.path()).value("tabs").toArray().size(), qsizetype(4), kWait);
        QCOMPARE(position(place.config.path()).value("activeTab").toInt(), 2);
        start.offer->restore();                                          // nothing is left, so nothing happens
        QCOMPARE(start.viewer.tabs().size(), qsizetype(4));
    }
    void thereIsNothingToOffer_data() {
        QTest::addColumn<QString>("before"); QTest::addColumn<bool>("safe"); QTest::addColumn<QString>("opens"); QTest::addColumn<int>("tabs");
        QTest::newRow("closed as usual") << "closed" << false << "wanted" << 0;
        QTest::newRow("the first start") << "never" << false << "wanted" << 0;
        QTest::newRow("they came back by themselves") << "crash" << false << "" << 2;
        QTest::newRow("the same photo was opened") << "crash, one tab" << false << "one" << 0;
        QTest::newRow("safe mode") << "crash" << true << "wanted" << 0;
    }
    void thereIsNothingToOffer() {
        QFETCH(QString, before); QFETCH(bool, safe); QFETCH(QString, opens); QFETCH(int, tabs);
        Place place; const auto one = place.tab("one"), two = place.tab("two"); place.tab("wanted");
        if (before != "never") QVERIFY(place.ended(before.endsWith("one tab") ? QList<TabLocation>{one} : QList<TabLocation>{one, two}, 0, before != "closed"));
        Start start(place, safe);
        bool offered = false;
        connect(start.offer, &RestoreOffer::changed, this, [&] { offered |= start.offer->available(); });
        if (opens.isEmpty()) start.viewer.restoreWindow(); else start.viewer.open(place.photo(opens));
        QTRY_VERIFY_WITH_TIMEOUT(start.offer->heard() && start.shows(place.photo(opens.isEmpty() ? "one" : opens)), kWait);
        QVERIFY(!offered && !start.offer->available()); QCOMPARE(start.offer->safeMode(), safe);
        start.offer->restore();
        QCOMPARE(start.viewer.tabs().size(), qsizetype(tabs)); QVERIFY(start.shows(place.photo(opens.isEmpty() ? "one" : opens)));
    }
    // A record that can't be trusted proves no crash. What is open stays.
    void aDamagedRecordIsNotOffered() {
        Place place; const auto wanted = place.tab("wanted"); QVERIFY(place.ended({place.tab("one")}, 0));
        auto root = readRoot(place.config.path()), recovery = root.value("recovery").toObject(), windows = recovery.value("windows").toObject(), row = windows.value("1").toObject();
        row.remove("sequence"); windows["1"] = row; recovery["windows"] = windows; root["recovery"] = recovery; QVERIFY(writeRoot(place.config.path(), root));
        Start start(place); QStringList said;
        connect(&start.viewer, &ViewerController::stateChanged, this, [&] { said << start.viewer.status(); });
        start.viewer.open(wanted.image);
        QTRY_VERIFY_WITH_TIMEOUT(said.join(' ').contains("Browsing recovery is unavailable") && start.shows(wanted.image), kWait);
        QVERIFY(!start.offer->heard() && !start.offer->available());
    }
    // One bad row, and the engine goes by the one place that it is sure of.
    void halfARecordOffersOnePlace() {
        Place place; const auto wanted = place.tab("wanted"); QVERIFY(place.ended({place.tab("one"), place.tab("two")}, 0));
        auto root = readRoot(place.config.path()), windows = root.value("windows").toObject(), entry = windows.value("1").toObject();
        auto rows = entry.value("tabs").toArray(); rows[1] = QJsonObject{{"folder", 7}}; entry["tabs"] = rows;
        windows["1"] = entry; root["windows"] = windows; QVERIFY(writeRoot(place.config.path(), root));
        Start start(place); start.viewer.open(wanted.image);
        QTRY_VERIFY_WITH_TIMEOUT(start.offer->available(), kWait);
        QCOMPARE(start.offer->count(), 1); QCOMPARE(start.offer->name(), QString("one"));
        start.offer->restore();
        QCOMPARE(start.folders(), (QStringList{"wanted", "one"}));
        QTRY_VERIFY_WITH_TIMEOUT(start.shows(place.photo("one")), kWait);
    }
    // A folder that is gone is a tab that says so, and takes nothing from the others.
    void aFolderThatIsGoneKeepsItsTab() {
        Place place; const auto wanted = place.tab("wanted"); QVERIFY(place.ended({place.tab("gone"), place.tab("two", false)}, 0));
        QVERIFY(QDir(place.folder("gone")).removeRecursively());
        Start start(place); start.viewer.open(wanted.image);
        QTRY_VERIFY_WITH_TIMEOUT(start.offer->available(), kWait);
        start.offer->restore();
        QTRY_VERIFY_WITH_TIMEOUT(start.of(1, "unavailable").toBool() && start.idle(), kWait);
        QCOMPARE(start.folders(), (QStringList{"wanted", "gone", "two"}));
        QVERIFY(start.viewer.activateTab(2)); QTRY_VERIFY_WITH_TIMEOUT(start.at(place.folder("two")), kWait);
        QVERIFY(start.viewer.activateTab(0)); QTRY_VERIFY_WITH_TIMEOUT(start.shows(wanted.image), kWait);
    }
    // Eight tabs are the most. The one that was active always comes, and what stays out is offered until there is room.
    void whatHasNoRoomIsKept() {
        Place place; const auto wanted = place.tab("wanted"); QList<TabLocation> eight;
        for (int i = 1; i <= MaxTabs; ++i) eight << place.tab(QString("t%1").arg(i));
        QVERIFY(place.ended(eight, MaxTabs - 1));
        Start start(place); start.viewer.open(wanted.image);
        QTRY_VERIFY_WITH_TIMEOUT(start.offer->available(), kWait); QCOMPARE(start.offer->count(), int(MaxTabs));
        start.offer->restore();
        QCOMPARE(start.folders(), (QStringList{"wanted", "t1", "t2", "t3", "t4", "t5", "t6", "t8"}));
        QTRY_VERIFY_WITH_TIMEOUT(start.shows(place.photo("t8")), kWait);
        QVERIFY(start.offer->available() && start.offer->noRoom()); QCOMPARE(start.offer->count(), 1); QCOMPARE(start.offer->name(), QString("t7"));
        start.offer->restore();                                          // still none
        QCOMPARE(start.viewer.tabs().size(), qsizetype(MaxTabs)); QVERIFY(start.offer->available()); QVERIFY(start.shows(place.photo("t8")));
        QVERIFY(start.viewer.closeTab(1));
        start.offer->restore();
        QVERIFY(!start.offer->available()); QCOMPARE(start.folderOf(7), QString("t7"));
        QTRY_VERIFY_WITH_TIMEOUT(start.shows(place.photo("t7")), kWait);
    }
    // What the start was asked for isn't there, so the window is empty. The tabs take it, without an empty one beside them.
    void anEmptyWindowTakesTheTabs() {
        Place place; QVERIFY(place.ended({place.tab("one"), place.tab("two")}, 1));
        Start start(place); start.viewer.navigateDirectory(place.folder("nowhere"));
        QTRY_VERIFY_WITH_TIMEOUT(start.offer->available(), kWait); QVERIFY(start.viewer.filePath().isEmpty());
        start.offer->restore();
        QCOMPARE(start.folders(), (QStringList{"one", "two"})); QCOMPARE(start.viewer.activeTab(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(start.shows(place.photo("two")), kWait);
    }
    // Somebody opens a photo while the tab is still on its way. That wins, and the others keep their places.
    void aPhotoThatIsOpenedMeanwhileWins() {
        Place place; const auto wanted = place.tab("wanted"), later = place.tab("later"); QVERIFY(place.ended({place.tab("one"), place.tab("two", false)}, 1));
        Start start(place); start.viewer.open(wanted.image);
        QTRY_VERIFY_WITH_TIMEOUT(start.offer->available(), kWait);
        start.offer->restore(); QVERIFY(!start.idle());
        start.viewer.open(later.image);
        QTRY_VERIFY_WITH_TIMEOUT(start.shows(later.image), kWait);
        QCOMPARE(start.folders(), (QStringList{"wanted", "one", "later"}));
        QVERIFY(same(start.of(0, "image").toString(), wanted.image));
    }
    void aResetNamesTheFile() {
        Place place; QVERIFY(place.ended({place.tab("one")}, 0));
        QString moved; QVERIFY(glancelot::resetSettings(&moved)); QVERIFY(!moved.isEmpty());
        Start start(place); start.offer->settingsReset(moved); start.viewer.restoreWindow();
        QCOMPARE(start.offer->resetFile(), QFileInfo(moved).fileName());
        QTRY_VERIFY_WITH_TIMEOUT(start.offer->heard() && start.idle(), kWait);
        QVERIFY(!start.offer->available()); QVERIFY(start.viewer.filePath().isEmpty());
    }
};

QTEST_MAIN(RestoreOfferTests)
#include "restore_offer_tests.moc"
