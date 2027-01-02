// C3: photos side by side (docs/contracts/COMPARE-PANES.md). Four layers: the session with a surface that only takes notes, the
// surface with real canvases, the viewer with a scripted worker, where every order of events is forced and not timed, and the
// viewer with the real decoder and four photos of 24 megapixels.
#include <QtTest>
#include <algorithm>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDirIterator>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QPointer>
#include <QProcess>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <memory>
#include <tuple>
#include "compare_controller.hpp"
#include "compare_messages.hpp"
#include "compare_surface.hpp"
#include "decode_ladder.hpp"
#include "fs_monitor.hpp"
#include "fs_source_token.hpp"
#include "glancelot/compare_panes.hpp"
#include "glancelot/copy_move_service.hpp"
#include "glancelot/io_scheduler.hpp"
#include "glancelot/pane_layout.hpp"
#include "glancelot/viewer_controller.hpp"
#include "glancelot/window_slot.hpp"
#include "image_canvas.hpp"
#include "io_job_lease.hpp"
#include "resource_ledger_setup.hpp"
#include "resource_limit_probe.hpp"

using namespace glancelot;
using glancelot::detail::CompareSurface;
using glancelot::detail::DecodeLadder;
using glancelot::resource::Ledger;
using glancelot::resource::ResourceLedger;

namespace {
constexpr int kDeadline = 20000;
constexpr qint64 kMiB = 1024 * 1024;

QImage picture(QColor colour = Qt::red, QSize size = QSize(640, 480)) {
    QImage image(size, QImage::Format_RGBA8888);
    image.fill(colour);
    return image;
}
bool write(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
// Every file below a folder with its contents and its time.
QMap<QString, QByteArray> contentsOf(const QString& folder) {
    QMap<QString, QByteArray> files;
    QDirIterator each(folder, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (each.hasNext()) {
        QFile file(each.next());
        if (!file.open(QIODevice::ReadOnly)) continue;
        files[file.fileName()] = QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256).toHex()
            + QByteArray::number(QFileInfo(file).lastModified().toMSecsSinceEpoch());
    }
    return files;
}
qint64 charged(Ledger ledger = Ledger::CpuPixels) { return ResourceLedger::instance().snapshot().ledgers[size_t(ledger)].charged; }
int held(Ledger ledger = Ledger::CpuPixels) { return ResourceLedger::instance().snapshot().ledgers[size_t(ledger)].live; }

// What is stored about a comparison: under a name of its own, or as the mode of the content. Paths are not looked at, because the
// folder of this test has the word in its name.
bool tellsOfAComparison(const QJsonValue& value) {
    if (value.isString()) return value.toString() == "compare2" || value.toString() == "compare4";
    if (value.isArray()) { const auto all = value.toArray(); return std::any_of(all.begin(), all.end(), [](const QJsonValue& one) { return tellsOfAComparison(one); }); }
    const auto object = value.toObject();
    for (auto one = object.begin(); one != object.end(); ++one)
        if ((one.key().contains("compare", Qt::CaseInsensitive) && !one.key().contains('/')) || tellsOfAComparison(one.value())) return true;
    return false;
}

// Takes notes of what the session asks of it.
struct Notes final : ICompareSurface {
    CompareLayout layout{CompareLayout::Off};
    std::array<QImage, kMaxComparePanes> images;
    int active{};
    bool linked{true};
    QStringList commands;
    void setLayout(CompareLayout value) override { layout = value; }
    void setPaneImage(int pane, const QImage& image, quint64) override { images[pane] = image; }
    void setActivePane(int pane) override { active = pane; }
    void setFitMode(const QString& mode) override { commands << "mode:" + mode; }
    QVariantMap viewportState() const override { return {{"linked", linked}, {"active", active}}; }
    void restoreViewport(const QVariantMap&) override {}
    void viewportCommand(const QString& command) override { commands << command; if (command == "linked") linked = !linked; }
    qint64 admittedTextureBytes() const override { return 0; }
};
// The session with its owner in the ledger, and what it asked for.
struct Table {
    struct Request { int pane; QString path; quint64 generation; bool active; };
    resource::OwnerId owner = ResourceLedger::instance().registerOwner("compare-test");
    Notes notes;
    quint64 viewerGeneration{7};
    std::unique_ptr<CompareSession> session = std::make_unique<CompareSession>([this] { return viewerGeneration; }, owner);
    QList<Request> requests;
    QList<std::pair<int, quint64>> cancelled;
    Table() {
        session->setSurface(&notes);
        QObject::connect(session.get(), &CompareSession::decodeRequested, session.get(), [this](int pane, const QString& path, quint64 generation, bool active) {
            requests << Request{pane, path, generation, active};
        });
        QObject::connect(session.get(), &CompareSession::cancelRequested, session.get(), [this](int pane, quint64 generation) { cancelled << std::pair{pane, generation}; });
    }
    ~Table() { session.reset(); ResourceLedger::instance().unregisterOwner(owner); }
    QString state(int pane) const { return session->candidates().value(pane).toMap().value("state").toString(); }
    QString text(int pane, const char* key) const { return session->candidates().value(pane).toMap().value(key).toString(); }
    void deliver(const Request& request, const QImage& image, const char* tier = "fit") { session->deliver(request.pane, request.generation, image, tier); }
};
}

class ComparePanesTests : public QObject {
    Q_OBJECT

    // A folder of photos, a scripted worker, the viewer and the canvases of the four panes.
    struct Desk {
        QTemporaryDir folder, control;
        fs_watch::ControllerTestHooks hooks;
        const fs_watch::ControllerTestHooks* previous{fs_watch::controllerTestHooks};
        std::array<std::unique_ptr<ImageCanvas>, kMaxComparePanes> canvases;
        std::unique_ptr<ViewerController> viewer;
        CompareController* compare{};
        QJsonObject config{{"width", 4096}, {"height", 3072}, {"scales", true}, {"sourceToken", "file"}}, files;
        QString root = folder.path();           // where the photos are
        QStringList decoded, looked;            // by the comparison: photos, and those of which it only asked the revision
        QStringList ahead;                      // by the viewer, before anybody asked for them
        // Nobody hears anything of such a worker, not even that it has ended, until answer().
        std::function<bool(const QString& purpose, const QString& name)> hangs;
        QList<QPointer<QProcess>> workers, hanging;   // the first: of the comparison
        std::shared_ptr<const fs_watch::Snapshot> listed;   // what the viewer's watcher saw last
        int overlaps{}, ends{};

        ~Desk() { viewer.reset(); fs_watch::controllerTestHooks = previous; }
        QString path(const QString& name) const { return root + '/' + name; }
        QStringList paths(const QStringList& names) const { QStringList all; for (const auto& name : names) all << path(name); return all; }
        QString marker(const QString& name) const { return control.filePath("go-" + name); }
        bool script() { auto all = config; all["files"] = files; return write(control.filePath("worker.json"), QJsonDocument(all).toJson(QJsonDocument::Compact)); }
        // The worker for this photo waits until release().
        void hold(const QString& name) { auto one = files[name].toObject(); one["holdMarker"] = marker(name); files[name] = one; }
        bool release(const QString& name) { return write(marker(name), "go"); }
        bool start(const QStringList& names, bool scripted = true) {
            for (const auto& name : names) if (!QFile::exists(path(name)) && !write(path(name), "generated " + name.toUtf8())) return false;
            IoScheduler::instance().setPathOverride(root, StorageDeviceType::Network);   // nothing is read ahead
            DecodeLadder::instance().viewEdge = 1024;
            DecodeLadder::instance().beside = false;
            DecodeLadder::instance().settleMs = 0;
            if (!DecodeLadder::instance().memoryLimit) DecodeLadder::instance().memoryLimit = 5 * quint64(detail::DecodeClient::kMaxPixelBytes);
            if (scripted) {
                if (!script()) return false;
                hooks.decoderProgram = QCoreApplication::applicationDirPath() + "/fs_watch_decoder_fixture"
#ifdef Q_OS_WIN
                    ".exe"
#endif
                    ;
                hooks.decoderArguments = {"--fixture-config", control.filePath("worker.json")};
            }
            if (!hooks.baselineDeadlineMs) hooks.baselineDeadlineMs = 5000;
            hooks.workerStarted = [this](QProcess* process, const QString& purpose, const QString& file) {
                if (purpose == "prefetch") ahead << QFileInfo(file).fileName();
                if (hangs && hangs(purpose, QFileInfo(file).fileName())) { process->blockSignals(true); hanging << process; }
                if (!purpose.startsWith("compare")) return;
                (purpose == "compare" ? decoded : looked) << QFileInfo(file).fileName();
                for (const auto& other : workers) overlaps += other && other->state() != QProcess::NotRunning;
                workers << process;
            };
            hooks.pending = [this](const fs_watch::Observation& seen) { listed = seen.after; };
            fs_watch::controllerTestHooks = &hooks;
            viewer = std::make_unique<ViewerController>();
            viewer->setBoundaryMode("stop");
            compare = qobject_cast<CompareController*>(viewer->compare());
            if (!compare) return false;
            compare->setProperty("paneEdge", 900);
            QObject::connect(compare, &CompareController::ended, compare, [this] { ++ends; });
            for (int pane = 0; pane < kMaxComparePanes; ++pane) {
                canvases[pane] = std::make_unique<ImageCanvas>();
                canvases[pane]->setSize(QSizeF(600, 400));
                compare->attach(pane, canvases[pane].get());
            }
            return true;
        }
        // The workers that hung have ended after all.
        void answer() {
            for (const auto& process : std::exchange(hanging, {})) if (process) { process->blockSignals(false); emit process->finished(9, QProcess::CrashExit); }
        }
        bool sees(const QString& name) const { return listed && listed->entries.contains(fs_watch::key(path(name))); }
        bool open(const QString& name, int count) {
            viewer->open(path(name));
            return QTest::qWaitFor([&] { return viewer->fileName() == name && viewer->imageReady() && viewer->imageFinal() && viewer->fileCount() == count
                && IoScheduler::instance().activeJobCount() == 0; }, kDeadline);
        }
        QVariantMap pane(int at) const { return compare->candidates().value(at).toMap(); }
        QString state(int at) const { return pane(at).value("state").toString(); }
        QString name(int at) const { return pane(at).value("name").toString(); }
        bool ready(int count) const { for (int at = 0; at < count; ++at) if (state(at) != "ready") return false; return compare->photoCount() == count; }
        bool settled() const { return !compare->decoding() && IoScheduler::instance().activeJobCount() == 0; }
        QString all() const {
            QStringList lines;
            for (const auto& row : compare->candidates()) { const auto one = row.toMap(); lines << QString("%1 %2 %3 %4").arg(one["name"].toString(), one["state"].toString(), one["tier"].toString(), one["message"].toString()); }
            return lines.join("; ") + " | decoded " + decoded.join(' ') + " | looked " + looked.join(' ');
        }
    };
    // A surface with four real canvases, without a viewer.
    struct Wall {
        QHash<quint64, PhotoImage> photos;
        CompareSurface surface{[this](quint64 generation, const QImage& image) {
            return photos.contains(generation) ? photos[generation] : PhotoImage(image, image.size(), generation, 1, DecodeTier::Full);
        }};
        std::array<ImageCanvas, kMaxComparePanes> canvases;
        explicit Wall(CompareLayout layout = CompareLayout::Four, bool attached = true) {
            for (auto& canvas : canvases) canvas.setSize(QSizeF(400, 300));
            if (attached) for (int pane = 0; pane < kMaxComparePanes; ++pane) surface.attach(pane, &canvases[pane]);
            surface.setLayout(layout);
        }
    };
    static QString difference(const ImageCanvas& a, const ImageCanvas& b) {
        const auto one = a.viewState(), two = b.viewState();
        for (const char* key : {"zoom", "centerX", "centerY", "rotation"})
            if (std::abs(one.value(key).toDouble() - two.value(key).toDouble()) > 0.01) return QString("%1: %2 and %3").arg(key).arg(one.value(key).toDouble()).arg(two.value(key).toDouble());
        return one.value("fit") == two.value("fit") ? QString{} : QString("fit: %1 and %2").arg(one.value("fit").toString(), two.value("fit").toString());
    }
    QTemporaryDir config;

public:
    // The other process of twoWindowsCompareTheSamePhotos: says what it has as soon as all are shown, and again for each line.
    static int secondWindow(const QString& root) {
        resource::configureProcessLedger();
        Desk desk;
        desk.root = root;
        const QStringList names{"a.jpg", "b.jpg", "c.jpg", "d.jpg"};
        if (!desk.start(names) || !desk.compare->start(desk.paths(names))) return 2;
        if (!QTest::qWaitFor([&] { return desk.ready(4) && desk.settled(); }, kDeadline)) { std::fprintf(stderr, "%s", qPrintable(desk.all())); return 3; }
        char line[64]{};
        do std::printf("%d photos, %d in the ledger\n", desk.compare->photoCount(), held());
        while (std::fflush(stdout) == 0 && std::fgets(line, sizeof line, stdin));
        desk.compare->end();
        return held() == 0 ? 0 : 4;
    }

private slots:
    void initTestCase() {
        QVERIFY(config.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        resource::configureProcessLedger();
    }
    void init() { DecodeLadder::instance() = {}; }
    void cleanup() {
        QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().activeJobCount(), 0, kDeadline);
        IoScheduler::instance().reset();
        DecodeLadder::instance() = {};
        ResourceLedger::instance().setLimitSources({});
        QTRY_COMPARE_WITH_TIMEOUT(ResourceLedger::instance().snapshot().pressure, resource::Pressure::Normal, kDeadline);   // or nothing is cached
    }

    // ---- the mode of the window ----

    void theModeIsNeverStored() {
        QTemporaryDir settings;
        qputenv("GLANCELOT_CONFIG_DIR", settings.path().toUtf8());
        const auto restore = qScopeGuard([this] { qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8()); });
        PaneLayout layout;
        layout.setSlot(1);
        QVERIFY(layout.setContentMode("combined"));
        const auto before = contentsOf(settings.path());
        QVERIFY(!before.isEmpty());
        QVERIFY(layout.setContentMode("compare4"));
        QCOMPARE(layout.contentMode(), QString("compare4"));
        QCOMPARE(layout.baseContentMode(), QString("combined"));
        QCOMPARE(layout.snapshot().value("center").toMap().value("mode").toString(), QString("combined"));
        QCOMPARE(contentsOf(settings.path()), before);
        QVERIFY(!layout.setContentMode("compare3"));
        QVERIFY(layout.exitCompare());
        QCOMPARE(layout.contentMode(), QString("combined"));
        QCOMPARE(contentsOf(settings.path()), before);

        // What is stored meanwhile has the mode below it, and a restart or another window never sees the comparison.
        QVERIFY(layout.setContentMode("compare2"));
        QVERIFY(layout.savePreset("Mine"));
        QVERIFY(layout.resize("tree", 333));
        { PaneLayout again; again.setSlot(1); QCOMPARE(again.contentMode(), QString("combined")); QCOMPARE(again.pane("tree")["extent"].toInt(), 333); }
        for (const auto& name : contentsOf(settings.path()).keys()) { QFile file(name); QVERIFY(file.open(QIODevice::ReadOnly)); QVERIFY2(!file.readAll().contains("compare"), qPrintable(name)); }

        // A preset ends it, unless the layout is locked.
        layout.setLocked(true);
        QVERIFY(!layout.applyPreset("Mine"));
        QCOMPARE(layout.contentMode(), QString("compare2"));
        layout.setLocked(false);
        QVERIFY(layout.applyPreset("Browse"));
        QCOMPARE(layout.contentMode(), layout.baseContentMode());
        QVERIFY(layout.setContentMode("compare2"));
        QVERIFY(layout.restoreSnapshot(layout.snapshot()));
        QCOMPARE(layout.contentMode(), layout.baseContentMode());
    }
    void aHandMadeModeFallsBack() {
        QTemporaryDir settings;
        qputenv("GLANCELOT_CONFIG_DIR", settings.path().toUtf8());
        const auto restore = qScopeGuard([this] { qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8()); });
        { PaneLayout layout; layout.setSlot(1); QVERIFY(layout.setContentMode("combined")); }
        int changed = 0;
        for (const auto& name : contentsOf(settings.path()).keys()) {
            QFile file(name);
            QVERIFY(file.open(QIODevice::ReadOnly));
            auto bytes = file.readAll();
            file.close();
            if (!bytes.contains("\"combined\"")) continue;
            QVERIFY(write(name, bytes.replace("\"combined\"", "\"compare2\"")));
            ++changed;
        }
        QVERIFY(changed > 0);
        PaneLayout layout;
        layout.setSlot(1);
        QCOMPARE(layout.contentMode(), QString("preview"));
    }

    // ---- the session ----

    void theStateOfAPresentationConvertsBothWays() {
        const QVariantMap one{{"zoom", 2.0}, {"fit", ""}}, two{{"zoom", 1.0}, {"fit", "shrink"}};
        for (const bool second : {false, true}) for (const bool linked : {false, true}) {
            const QVariantMap presentation{{"primary", one}, {"secondary", two}, {"linked", linked}, {"activeSecondary", second}};
            const auto state = compareStateFromPresentation(presentation);
            QCOMPARE(state.value("panes").toList(), (QVariantList{one, two}));
            QCOMPARE(state.value("active").toInt(), second ? 1 : 0);
            QCOMPARE(presentationStateFromCompare(state), presentation);
        }
    }
    void wrongCountsChangeNothing() {
        Table table;
        QSignalSpy changes(table.session.get(), &CompareSession::changed);
        for (const auto& [panes, paths] : QList<std::pair<int, QStringList>>{{0, {"a"}}, {1, {"a"}}, {3, {"a", "b", "c"}}, {5, {"a"}}, {2, {}}, {2, {"a", "b", "c"}}, {2, {"a", ""}}})
            QVERIFY(!table.session->begin(panes, paths));
        QCOMPARE(changes.count(), 0);
        QCOMPARE(table.session->paneCount(), 0);
        QVERIFY(table.requests.isEmpty());
    }
    // The path may belong to whoever worked for the photo that leaves, and that one cleans up when it hears of it.
    void theNewPathIsCopiedFirst() {
        Table table;
        QVERIFY(table.session->begin(2, {"a", "b"}));
        QString owned = QStringLiteral("c");
        connect(table.session.get(), &CompareSession::cancelRequested, table.session.get(), [&owned] { owned = QStringLiteral("gone"); });
        QVERIFY(table.session->setCandidate(1, owned));
        QCOMPARE(owned, QString("gone"));
        QCOMPARE(table.requests.last().path, QString("c"));
        QCOMPARE(table.text(1, "path"), QString("c"));
    }
    void everyPaneIsInTheLedger() {
        Table table;
        const auto before = charged();
        const QList<QImage> images{picture(Qt::red), picture(Qt::green), picture(Qt::blue), picture(Qt::white)};
        const auto open = ResourceLedger::instance().tryReserve({Ledger::CpuPixels, resource::Priority::Foreground, table.owner, images[0].sizeInBytes(), quint64(images[0].cacheKey()), 0, "open"});
        QVERIFY(bool(open));
        QVERIFY(table.session->begin(4, {"/x/a.jpg", "/x/b.jpg", "/x/c.jpg", "/x/d.jpg"}));
        QCOMPARE(table.requests.size(), 4);
        QVERIFY(table.requests[0].active && !table.requests[1].active);
        for (int pane = 0; pane < 4; ++pane) { QCOMPARE(table.state(pane), QString("loading")); table.deliver(table.requests[pane], images[pane]); }
        for (int pane = 0; pane < 4; ++pane) { QCOMPARE(table.state(pane), QString("ready")); QCOMPARE(table.text(pane, "tier"), QString("fit")); QCOMPARE(table.notes.images[pane].cacheKey(), images[pane].cacheKey()); }
        QCOMPARE(table.text(1, "name"), QString("b.jpg"));
        // The photo that is open is there already, so its pane adds nothing.
        QCOMPARE(charged() - before, 4 * images[0].sizeInBytes());
        QCOMPARE(table.viewerGeneration, quint64(7));
        table.session->end();
        QCOMPARE(charged() - before, images[0].sizeInBytes());
        QCOMPARE(table.session->paneCount(), 0);
        QCOMPARE(table.notes.layout, CompareLayout::Off);
        for (const auto& image : table.notes.images) QVERIFY(image.isNull());
    }
    void aLateAnswerNeverReplacesANewerPhoto() {
        Table table;
        const int before = held();
        QVERIFY(table.session->begin(4, {"a", "b", "c", "d"}));
        const auto first = table.requests;
        table.deliver(first[0], picture());
        // replaced
        QVERIFY(table.session->setCandidate(1, "e"));
        QVERIFY(table.cancelled.contains(std::pair(1, first[1].generation)));
        table.deliver(first[1], picture(Qt::green));
        QCOMPARE(table.state(1), QString("loading"));
        QCOMPARE(held(), before + 1);
        table.deliver(table.requests.last(), picture(Qt::blue));
        QCOMPARE(table.text(1, "path"), QString("e"));
        QCOMPARE(table.notes.images[1].pixelColor(0, 0), QColor(Qt::blue));
        // swapped: the one on its way is asked for again under its new pane, the other just moves
        table.session->swap(1, 2);
        QCOMPARE(table.state(2), QString("ready"));
        QCOMPARE(table.state(1), QString("loading"));
        QCOMPARE(table.requests.last().pane, 1);
        QCOMPARE(table.requests.last().path, QString("c"));
        table.deliver(first[2], picture(Qt::green));
        QCOMPARE(table.state(1), QString("loading"));
        QCOMPARE(table.text(2, "path"), QString("e"));
        // ended
        const auto asked = table.requests;
        table.session->end();
        for (const auto& request : asked) { table.deliver(request, picture()); table.session->fail(request.pane, request.generation, PaneState::Failed, "late"); }
        QCOMPARE(held(), before);
        QCOMPARE(table.session->candidates().size(), 0);
    }
    void onlyABetterPictureOfThePhotoIsTaken() {
        Table table;
        const int before = held();
        QVERIFY(table.session->begin(2, {"a", "b"}));
        const auto request = table.requests[0];
        const auto fit = picture(Qt::red, {640, 480}), smaller = picture(Qt::green, {320, 240}), whole = picture(Qt::blue, {1280, 960});
        table.deliver(request, fit);
        table.deliver(request, smaller);
        QCOMPARE(table.notes.images[0].cacheKey(), fit.cacheKey());
        table.deliver(request, whole, "full");
        QCOMPARE(table.notes.images[0].cacheKey(), whole.cacheKey());
        QCOMPARE(table.text(0, "tier"), QString("full"));
        table.deliver(request, picture(Qt::white, {2000, 1500}), "fit");
        QCOMPARE(table.notes.images[0].cacheKey(), whole.cacheKey());
        table.session->fail(request.pane, request.generation, PaneState::Failed, "the better one failed");
        QCOMPARE(table.state(0), QString("ready"));
        QCOMPARE(held(), before + 1);
    }
    void thereIsNoRoomForTheLastOne() {
        Table table;
        const auto image = picture(Qt::red, {1000, 1000});
        const auto aggregate = ResourceLedger::instance().snapshot().aggregate;
        resource::LimitSources tight;
        tight.userCapBytes = aggregate + image.sizeInBytes() * 7 / 2;
        tight.safetyReserveBytes = 0;
        ResourceLedger::instance().setLimitSources(tight);
        QVERIFY(table.session->begin(4, {"a", "b", "c", "d"}));
        const auto requests = table.requests;
        for (const auto& request : requests) { auto own = image; own.setPixelColor(0, 0, Qt::blue); table.deliver(request, own); }
        for (int pane = 0; pane < 3; ++pane) QCOMPARE(table.state(pane), QString("ready"));
        QCOMPARE(table.state(3), QString("refused"));
        QCOMPARE(table.text(3, "message"), compare_messages::memory(4));
        QVERIFY(table.notes.images[3].isNull() && !table.notes.images[2].isNull());
        // A better picture that doesn't fit leaves the one that is there, and its memory stays counted.
        const auto now = charged();
        const auto shown = table.notes.images[0].cacheKey();
        table.deliver(requests[0], picture(Qt::green, {2000, 1500}), "full");
        QCOMPARE(table.notes.images[0].cacheKey(), shown);
        QCOMPARE(table.state(0), QString("ready"));
        QCOMPARE(charged(), now);
        // One photo less, and there is room.
        table.session->removeCandidate(1);
        QVERIFY(table.session->setCandidate(3, "d"));
        auto own = image;
        own.setPixelColor(0, 0, Qt::white);
        table.deliver(table.requests.last(), own);
        QCOMPARE(table.state(3), QString("ready"));
    }
    void removingAPhotoMovesTheActivePane() {
        Table table;
        QVERIFY(table.session->begin(4, {"a", "b", "c", "d"}));
        table.session->setActivePane(2);
        table.session->removeCandidate(2);
        QCOMPARE(table.session->activePane(), 3);
        QCOMPARE(table.notes.active, 3);
        table.session->removeCandidate(3);
        QCOMPARE(table.session->activePane(), 1);
        table.session->removeCandidate(0);
        QCOMPARE(table.session->activePane(), 1);
        table.session->removeCandidate(0);   // empty already
        table.session->removeCandidate(1);
        QCOMPARE(table.session->paneCount(), 4);   // its owner decides that the last one ends it
        QCOMPARE(table.cancelled.size(), 4);
        for (int pane = 0; pane < 4; ++pane) QCOMPARE(table.state(pane), QString("empty"));
    }
    void aSwapFollowsTheActivePhoto() {
        Table table;
        QVERIFY(table.session->begin(2, {"a", "b"}));
        table.deliver(table.requests[0], picture(Qt::red));
        table.deliver(table.requests[1], picture(Qt::blue));
        table.cancelled.clear();
        table.session->swap(0, 1);
        QCOMPARE(table.session->activePane(), 1);
        QCOMPARE(table.text(1, "path"), QString("a"));
        QCOMPARE(table.notes.images[0].pixelColor(0, 0), QColor(Qt::blue));
        QVERIFY(table.cancelled.isEmpty());
        QCOMPARE(table.requests.size(), 2);
    }

    // ---- the canvases ----

    void linkedPanesMoveTogether() {
        Wall wall;
        for (int pane = 0; pane < 4; ++pane) wall.surface.setPaneImage(pane, picture(Qt::red, {3000, 2000}), pane + 1);
        // whoever is moved, and by whatever
        wall.canvases[2].zoomAt(3, 120, 80);
        for (int pane : {0, 1, 3}) QCOMPARE(difference(wall.canvases[pane], wall.canvases[2]), QString());
        wall.canvases[0].panBy(-37, 21);
        for (int pane : {1, 2, 3}) QCOMPARE(difference(wall.canvases[pane], wall.canvases[0]), QString());
        for (const char* command : {"rotate", "zoom-in", "zoom-out", "pan:12,-9", "fit:fill", "actual", "fit:shrink"}) {
            const auto before = wall.canvases[0].viewState();
            wall.surface.viewportCommand(command);
            QVERIFY2(wall.canvases[0].viewState() != before, command);
            for (int pane : {1, 2, 3}) QVERIFY2(difference(wall.canvases[pane], wall.canvases[0]).isEmpty(), command);
        }
        // Alone, each keeps its own.
        wall.surface.setActivePane(1);
        wall.surface.viewportCommand("linked");
        wall.surface.viewportCommand("zoom-in");
        wall.canvases[3].zoomAt(5, 10, 10);
        QVERIFY(!difference(wall.canvases[1], wall.canvases[0]).isEmpty());
        QVERIFY(!difference(wall.canvases[3], wall.canvases[1]).isEmpty());
        QCOMPARE(difference(wall.canvases[2], wall.canvases[0]), QString());
        // What was there comes back.
        const auto state = wall.surface.viewportState();
        QCOMPARE(state.value("panes").toList().size(), 4);
        QCOMPARE(state.value("linked").toBool(), false);
        QCOMPARE(state.value("active").toInt(), 1);
        wall.surface.restoreViewport({});
        QVERIFY(wall.surface.viewportState() != state);
        wall.surface.restoreViewport(state);
        const auto back = wall.surface.viewportState();
        for (int pane = 0; pane < 4; ++pane) for (const char* key : {"zoom", "centerX", "centerY", "rotation"})
            QVERIFY(std::abs(back["panes"].toList()[pane].toMap()[key].toDouble() - state["panes"].toList()[pane].toMap()[key].toDouble()) < 0.01);
        QCOMPARE(back.value("active"), state.value("active"));
        QCOMPARE(back.value("linked"), state.value("linked"));
        // Linked again, all take the view of the active one.
        wall.surface.viewportCommand("linked");
        for (int pane : {0, 2, 3}) QCOMPARE(difference(wall.canvases[pane], wall.canvases[1]), QString());
    }
    void aPhotoThatComesLaterTakesTheLinkedView() {
        Wall wall;
        wall.surface.setPaneImage(0, picture(Qt::red, {3000, 2000}), 1);
        wall.canvases[0].zoomAt(4, 100, 100);
        wall.canvases[0].rotateClockwise();
        wall.surface.setPaneImage(1, picture(Qt::blue, {3000, 2000}), 2);
        QCOMPARE(difference(wall.canvases[1], wall.canvases[0]), QString());
        // and another photo in its place as well
        wall.surface.setPaneImage(1, {}, 0);
        wall.surface.setPaneImage(1, picture(Qt::green, {3000, 2000}), 3);
        QCOMPARE(difference(wall.canvases[1], wall.canvases[0]), QString());
    }
    void aBetterPictureKeepsTheView() {
        Wall wall(CompareLayout::Two);
        const QSize source(4000, 3000);
        int asked = 0;
        auto fit = PhotoImage(picture(Qt::red, {1000, 750}), source, 5, 1, DecodeTier::Fit);
        fit.moreDetail = [&asked] { ++asked; };
        wall.photos[5] = fit;
        wall.surface.setPaneImage(0, fit.pixels, 5);
        QCOMPARE(wall.canvases[0].viewState().value("sourceWidth").toInt(), 4000);
        QCOMPARE(asked, 0);
        wall.canvases[0].zoomTo(1);
        QVERIFY(asked > 0);
        wall.canvases[0].panBy(30, 40);
        const auto view = wall.canvases[0].viewState();
        const auto whole = PhotoImage(picture(Qt::red, source), source, 5, 1, DecodeTier::Full);
        wall.photos[5] = whole;
        wall.surface.setPaneImage(0, whole.pixels, 5);
        QCOMPARE(wall.canvases[0].image().size(), source);
        QCOMPARE(wall.canvases[0].viewState(), view);
        QCOMPARE(wall.surface.paneOf(5), 0);
    }
    void photosThatSwapKeepTheirViews() {
        Wall wall(CompareLayout::Two);
        const auto red = picture(Qt::red, {3000, 2000}), blue = picture(Qt::blue, {3000, 2000});
        wall.surface.setPaneImage(0, red, 1);
        wall.surface.setPaneImage(1, blue, 2);
        wall.surface.viewportCommand("linked");
        wall.canvases[0].zoomAt(4, 50, 50);
        wall.canvases[1].zoomAt(9, 200, 90);
        const auto first = wall.canvases[0].viewState(), second = wall.canvases[1].viewState();
        wall.surface.setPaneImage(0, blue, 2);
        wall.surface.setPaneImage(1, red, 1);
        for (const char* key : {"zoom", "centerX", "centerY"}) {
            QVERIFY(std::abs(wall.canvases[0].viewState()[key].toDouble() - second[key].toDouble()) < 0.01);
            QVERIFY(std::abs(wall.canvases[1].viewState()[key].toDouble() - first[key].toDouble()) < 0.01);
        }
    }
    void aCanvasThatComesLaterShowsWhatIsThere() {
        Wall wall(CompareLayout::Four, false);
        for (int pane = 0; pane < 4; ++pane) wall.surface.setPaneImage(pane, picture(Qt::red, {300, 200}), pane + 1);
        for (int pane = 0; pane < 4; ++pane) wall.surface.attach(pane, &wall.canvases[pane]);
        for (auto& canvas : wall.canvases) { QVERIFY(!canvas.image().isNull()); QCOMPARE(canvas.textureBudget(), 64 * kMiB); }
        wall.surface.setLayout(CompareLayout::Two);
        QCOMPARE(wall.canvases[0].textureBudget(), 128 * kMiB);
        wall.surface.attach(0, nullptr);
        wall.canvases[0].zoomAt(3, 1, 1);
        QCOMPARE(wall.canvases[1].fitMode(), QString("shrink"));
    }
    // The video memory of all panes is one budget. It is given back only while nobody can see the window.
    void hiddenPanesGiveTheirTexturesBack() {
        QQuickWindow window;
        window.resize(800, 600);
        CompareSurface surface([](quint64 generation, const QImage& image) { return PhotoImage(image, image.size(), generation, 1, DecodeTier::Full); });
        surface.setLayout(CompareLayout::Four);
        QList<ImageCanvas*> canvases;
        for (int pane = 0; pane < 4; ++pane) {
            auto* canvas = new ImageCanvas(window.contentItem());
            canvas->setSize(QSizeF(400, 300));
            canvas->setPosition(QPointF(pane % 2 * 400, pane / 2 * 300));
            canvases << canvas;
            surface.attach(pane, canvas);
        }
        qint64 bytes = 0;
        for (int pane = 0; pane < 4; ++pane) { const auto image = picture(Qt::red, {600, 400}); surface.setPaneImage(pane, image, pane + 1); bytes += image.sizeInBytes(); }
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window, kDeadline));
        QTRY_COMPARE_WITH_TIMEOUT(surface.admittedTextureBytes(), bytes, kDeadline);
        QCOMPARE(canvases[0]->rendererError(), QString());
        QCOMPARE(surface.releaseHiddenTextures(), qint64(0));   // it is on screen, with or without the keyboard
        QCOMPARE(surface.admittedTextureBytes(), bytes);
        window.hide();
        QTRY_VERIFY_WITH_TIMEOUT(!window.isExposed(), kDeadline);
        QCOMPARE(surface.releaseHiddenTextures(), bytes);
        QCOMPARE(surface.admittedTextureBytes(), qint64(0));
        QVERIFY(window.isPersistentSceneGraph());
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window, kDeadline));
        QTRY_COMPARE_WITH_TIMEOUT(surface.admittedTextureBytes(), bytes, kDeadline);   // from the pixels: nobody was asked for them
        for (int pane = 0; pane < 4; ++pane) surface.setPaneImage(pane, {}, 0);
        QTRY_COMPARE_WITH_TIMEOUT(surface.admittedTextureBytes(), qint64(0), kDeadline);
    }

    // ---- the viewer and a scripted worker ----

    void fourPhotosComeOneAfterTheOther() {
        Desk desk;
        QVERIFY(desk.start({"a.jpg", "b.jpg", "c.jpg", "d.jpg", "e.jpg"}));
        QVERIFY(desk.open("a.jpg", 5));
        const int before = held();
        const auto shown = desk.viewer->image().cacheKey();
        for (const auto& names : QList<QStringList>{{}, {"a.jpg"}, {"a.jpg", "a.jpg"}, {"a.jpg", "b.jpg", "c.jpg", "d.jpg", "e.jpg"}}) QVERIFY(!desk.compare->start(desk.paths(names)));
        QVERIFY(!desk.compare->isOpen());
        QVERIFY(desk.compare->start(desk.paths({"c.jpg", "a.jpg", "b.jpg", "d.jpg"})));
        QCOMPARE(desk.compare->paneCount(), 4);
        QCOMPARE(desk.name(0), QString("a.jpg"));   // the open one first
        QVERIFY(desk.compare->activePath().isEmpty());   // nothing is shown, so nothing is meant
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(4), qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.decoded, (QStringList{"c.jpg", "b.jpg", "d.jpg"}));   // the open one is taken from the viewer
        QCOMPARE(desk.overlaps, 0);
        QCOMPARE(desk.pane(0)["tier"].toString(), QString("full"));
        QCOMPARE(desk.pane(0)["scaled"].toBool(), false);
        for (int pane : {1, 2, 3}) { QCOMPARE(desk.pane(pane)["tier"].toString(), QString("fit")); QVERIFY(desk.pane(pane)["scaled"].toBool()); QCOMPARE(desk.canvases[pane]->image().width(), 1024); }
        QCOMPARE(desk.canvases[0]->image().cacheKey(), shown);
        QCOMPARE(desk.viewer->image().cacheKey(), shown);
        QCOMPARE(held(), before + 4);
        QVERIFY(QFileInfo(desk.compare->activePath()) == QFileInfo(desk.path("a.jpg")));
        desk.compare->setActivePane(2);
        QVERIFY(QFileInfo(desk.compare->activePath()) == QFileInfo(desk.path("b.jpg")));
        desk.compare->end();
        QCOMPARE(held(), before);
        QCOMPARE(desk.ends, 1);
        QVERIFY(desk.compare->activePath().isEmpty());
        for (const auto& canvas : desk.canvases) QVERIFY(canvas->image().isNull());
        QCOMPARE(desk.viewer->image().cacheKey(), shown);
        // Once more: what was decoded is still there, and only its revision is looked at.
        desk.decoded.clear();
        QVERIFY(desk.compare->start(desk.paths({"b.jpg", "c.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2), qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.decoded, QStringList());
        QCOMPARE(desk.looked, (QStringList{"b.jpg", "c.jpg"}));
    }
    void thePhotoThatIsOpeningIsLeftAlone() {
        Desk desk;
        desk.hold("a.jpg");
        QVERIFY(desk.start({"a.jpg", "b.jpg", "c.jpg"}));
        desk.viewer->open(desk.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(desk.viewer->fileName() == "a.jpg", kDeadline);
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg", "c.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.state(1) == "ready" && desk.state(2) == "ready", qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.state(0), QString("loading"));
        QVERIFY(desk.viewer->loading());
        QVERIFY(desk.release("a.jpg"));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(3), qPrintable(desk.all()), kDeadline);
        QVERIFY(desk.viewer->imageReady());
        QCOMPARE(desk.decoded, (QStringList{"b.jpg", "c.jpg"}));
    }
    void aReplacedPhotoIsGivenUp_data() {
        QTest::addColumn<QString>("act");
        for (const char* act : {"replace", "swap", "remove", "end"}) QTest::newRow(act) << act;
    }
    void aReplacedPhotoIsGivenUp() {
        QFETCH(QString, act);
        Desk desk;
        desk.hold("b.jpg");
        QVERIFY(desk.start({"a.jpg", "b.jpg", "c.jpg"}));
        QVERIFY(desk.open("a.jpg", 3));
        const int before = held();
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_COMPARE_WITH_TIMEOUT(desk.decoded, QStringList("b.jpg"), kDeadline);
        const QPointer<QProcess> first = desk.workers.last();
        if (act == "replace") QVERIFY(desk.compare->session()->setCandidate(1, desk.path("c.jpg")));
        else if (act == "swap") desk.compare->swap(0, 1);
        else if (act == "remove") desk.compare->remove(1);
        else desk.compare->end();
        QTRY_VERIFY_WITH_TIMEOUT(!first || first->state() == QProcess::NotRunning, kDeadline);
        QVERIFY(desk.release("b.jpg"));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.settled() && (act == "end" || desk.state(act == "swap" ? 1 : 0) == "ready") && (act != "swap" || desk.ready(2)) && (act != "replace" || desk.ready(2)), qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.overlaps, 0);
        if (act == "replace") { QCOMPARE(desk.name(1), QString("c.jpg")); QCOMPARE(desk.decoded, (QStringList{"b.jpg", "c.jpg"})); }
        if (act == "swap") { QCOMPARE(desk.name(0), QString("b.jpg")); QCOMPARE(desk.compare->activePane(), 1); QVERIFY(QFileInfo(desk.compare->activePath()) == QFileInfo(desk.path("a.jpg"))); }
        if (act == "remove") QCOMPARE(desk.compare->photoCount(), 1);
        desk.compare->end();
        QCOMPARE(held(), before);
    }
    void anotherPaneDoesNotStopAPhotoOnItsWay() {
        Desk desk;
        desk.hold("b.jpg");
        QVERIFY(desk.start({"a.jpg", "b.jpg", "c.jpg", "d.jpg", "e.jpg"}));
        QVERIFY(desk.open("a.jpg", 5));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg", "c.jpg", "d.jpg"})));
        QTRY_COMPARE_WITH_TIMEOUT(desk.decoded, QStringList("b.jpg"), kDeadline);
        QVERIFY(desk.compare->session()->setCandidate(3, desk.path("e.jpg")));
        desk.compare->remove(2);
        QVERIFY(desk.release("b.jpg"));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.compare->photoCount() == 3 && desk.state(1) == "ready" && desk.state(3) == "ready", qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.decoded, (QStringList{"b.jpg", "e.jpg"}));
    }
    void zoomingInBringsTheWholePhoto() {
        Desk desk;
        QVERIFY(desk.start({"a.jpg", "b.jpg", "c.jpg", "d.jpg"}));
        QVERIFY(desk.open("a.jpg", 4));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg", "c.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(3) && desk.settled(), qPrintable(desk.all()), kDeadline);
        desk.decoded.clear();
        desk.compare->setLinked(false);
        desk.canvases[1]->zoomTo(1);
        const auto view = desk.canvases[1]->viewState();
        QTRY_VERIFY2_WITH_TIMEOUT(!desk.pane(1)["scaled"].toBool(), qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.pane(1)["tier"].toString(), QString("full"));
        QCOMPARE(desk.canvases[1]->image().size(), QSize(4096, 3072));
        QCOMPARE(desk.canvases[1]->viewState(), view);
        QTRY_VERIFY_WITH_TIMEOUT(desk.settled(), kDeadline);
        QCOMPARE(desk.decoded, QStringList("b.jpg"));
        // A photo that arrives in a linked view that is zoomed in asks for its detail while its first worker is still there.
        desk.compare->setActivePane(1);
        desk.compare->setLinked(true);
        QVERIFY(desk.compare->session()->setCandidate(0, desk.path("d.jpg")));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(3) && !desk.pane(0)["scaled"].toBool() && !desk.pane(2)["scaled"].toBool(), qPrintable(desk.all()), kDeadline);
        QCOMPARE(difference(*desk.canvases[0], *desk.canvases[1]), QString());
        QCOMPARE(desk.overlaps, 0);
    }
    // Beside three others a photo of 24 megapixels never fits whole, so zooming in brings the largest step that does.
    void aLargePhotoStopsAtTheStepThatFits() {
        Desk desk;
        desk.config["width"] = 6000;
        desk.config["height"] = 4000;
        QVERIFY(desk.start({"a.jpg", "b.jpg", "c.jpg", "d.jpg"}));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg", "c.jpg", "d.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(4) && desk.settled(), qPrintable(desk.all()), kDeadline);
        desk.compare->setLinked(false);
        desk.canvases[0]->zoomTo(1);
        QTRY_COMPARE_WITH_TIMEOUT(desk.canvases[0]->image().width(), 4096, kDeadline);
        QVERIFY(desk.pane(0)["scaled"].toBool());
        QTRY_VERIFY_WITH_TIMEOUT(desk.settled(), kDeadline);
        const auto decodes = desk.decoded.size();
        desk.canvases[0]->zoomTo(2);
        desk.canvases[1]->zoomTo(1);
        QTRY_COMPARE_WITH_TIMEOUT(desk.canvases[1]->image().width(), 4096, kDeadline);
        QCOMPARE(desk.decoded.size(), decodes + 1);
    }
    void aPhotoThatIsTooLargeSaysSo_data() {
        QTest::addColumn<bool>("ladder");
        QTest::addColumn<QString>("state");
        QTest::newRow("only whole photos") << false << "tooLarge";
        QTest::newRow("with smaller steps") << true << "ready";
    }
    void aPhotoThatIsTooLargeSaysSo() {
        QFETCH(bool, ladder);
        QFETCH(QString, state);
        Desk desk;
        const auto keys = desk.control.filePath("keys");
        QVERIFY(QDir().mkpath(keys));
        desk.config["width"] = 9000;
        desk.config["height"] = 6700;
        desk.config["scales"] = false;
        desk.config["markerDir"] = keys;
        desk.files["a.jpg"] = QJsonObject{{"width", 640}, {"height", 480}};
        QVERIFY(desk.start({"a.jpg", "b.jpg", "c.jpg", "d.jpg"}));
        QVERIFY(desk.open("a.jpg", 4));
        const auto transfers = QDir(keys).entryList(QDir::Files).size();
        const auto shown = desk.viewer->image().cacheKey();
        DecodeLadder::instance().enabled = ladder;
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg", "c.jpg", "d.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.state(0) == "ready" && desk.state(1) == state && desk.state(2) == state && desk.state(3) == state, qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.pane(1)["message"].toString(), ladder ? QString{} : compare_messages::tooLarge(4));
        QTRY_VERIFY_WITH_TIMEOUT(desk.settled(), kDeadline);
        QCOMPARE(QDir(keys).entryList(QDir::Files).size() - transfers, ladder ? 3 : 0);   // refused before there is a buffer
        QCOMPARE(desk.viewer->image().cacheKey(), shown);
    }
    void noMemoryIsSaidAndCanBeTriedAgain() {
        Desk desk;
        DecodeLadder::instance().memoryLimit = 1024 * 768 * 4 * 4 - 1;
        QVERIFY(desk.start({"a.jpg", "b.jpg"}));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.state(0) == "refused" && desk.state(1) == "refused", qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.pane(0)["message"].toString(), compare_messages::memory(2));
        QVERIFY(desk.compare->activePath().isEmpty());
        DecodeLadder::instance().memoryLimit *= 4;
        desk.compare->retry(1);
        QTRY_COMPARE_WITH_TIMEOUT(desk.state(1), QString("ready"), kDeadline);
        QCOMPARE(desk.state(0), QString("refused"));
    }
    // Other reads have the memory for a moment. That isn't a reason to refuse a photo.
    void aPhotoWaitsForOtherReads() {
        Desk desk;
        QVERIFY(desk.start({"a.jpg", "b.jpg"}));
        auto other = detail::admitIoJob(JobPriority::Foreground, IoScheduler::instance().memoryLimit() - 1, "another");
        QVERIFY(other != nullptr);
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_VERIFY_WITH_TIMEOUT(desk.decoded.size() == 1 && !desk.compare->decoding(), kDeadline);
        QCOMPARE(desk.state(0), QString("loading"));
        other.reset();
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2), qPrintable(desk.all()), kDeadline);
    }
    // The read that is in the way ends at the very moment in which the photo is refused.
    void aRefusalThatIsOverIsNotKept() {
        auto other = detail::admitIoJob(JobPriority::Foreground, IoScheduler::instance().memoryLimit() - 1, "another");
        QVERIFY(other != nullptr);
        int refusals = 0;
        Desk desk;
        QVERIFY(desk.start({"a.jpg", "b.jpg"}));
        connect(&IoScheduler::instance(), &IoScheduler::admissionThrottled, desk.compare, [&] { ++refusals; other.reset(); }, Qt::DirectConnection);
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2), qPrintable(desk.all()), kDeadline);
        QCOMPARE(refusals, 1);
    }
    // The ledger has no room for the whole photo now. Later it has.
    void detailComesWhenThereIsMemory() {
        Desk desk;
        QVERIFY(desk.start({"a.jpg", "b.jpg"}));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2) && desk.settled(), qPrintable(desk.all()), kDeadline);
        resource::LimitSources tight;
        tight.userCapBytes = ResourceLedger::instance().snapshot().aggregate + 20 * kMiB;   // the whole photo has 48 MiB
        tight.safetyReserveBytes = 0;
        ResourceLedger::instance().setLimitSources(tight);
        desk.decoded.clear();
        desk.compare->setLinked(false);
        desk.canvases[1]->zoomTo(1);
        QTRY_VERIFY2_WITH_TIMEOUT(desk.decoded.contains("b.jpg") && desk.settled(), qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.state(1), QString("ready"));
        QVERIFY(desk.pane(1)["scaled"].toBool());
        ResourceLedger::instance().setLimitSources({});
        QTRY_VERIFY2_WITH_TIMEOUT(!desk.pane(1)["scaled"].toBool(), qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.canvases[1]->image().size(), QSize(4096, 3072));
    }
    // A container ends a program that takes more than it has. Only the one photo that somebody opens may ignore that.
    void aContainersLimitCountsForEveryPane() {
        const auto restore = qScopeGuard([] { resource::containerBytes = resource::kUnknown; });
        Desk desk;
        QVERIFY(desk.start({"a.jpg", "b.jpg"}));
        DecodeLadder::instance().memoryLimit = 0;   // as the system says
        resource::containerBytes = 8 * kMiB;        // a first picture takes 12
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.state(0) == "refused" && desk.state(1) == "refused", qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.pane(1)["message"].toString(), compare_messages::memory(2));
    }
    // The open photo is read again while a pane has the memory that all reads share. The pane waits, not the photo.
    void theOpenPhotoGoesFirst() {
        Desk desk;
        QVERIFY(desk.start({"a.jpg", "b.jpg"}));
        QVERIFY(desk.open("a.jpg", 2));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2) && desk.settled(), qPrintable(desk.all()), kDeadline);
        const QString other = "r1:" + QString(64, 'b');
        desk.files["a.jpg"] = QJsonObject{{"sourceToken", other}, {"held", 40 * kMiB}};   // more than is left beside a large one
        desk.files["b.jpg"] = QJsonObject{{"held", 200 * kMiB}};
        desk.hold("b.jpg");
        QVERIFY(desk.script());
        desk.decoded.clear();
        desk.compare->setLinked(false);
        desk.canvases[1]->zoomTo(1);
        QTRY_VERIFY2_WITH_TIMEOUT(desk.decoded == QStringList("b.jpg") && IoScheduler::instance().admittedBytes() > 200 * kMiB, qPrintable(desk.all()), kDeadline);
        const QPointer<QProcess> worker = desk.workers.last();
        const auto shown = desk.viewer->image().cacheKey();
        desk.viewer->open(desk.path("a.jpg"));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.viewer->image().cacheKey() != shown && desk.viewer->imageReady() && !desk.viewer->loading(),
                                  qPrintable(desk.viewer->status()), kDeadline);
        QVERIFY(!worker || worker->state() == QProcess::NotRunning);   // it was never let go
        QVERIFY(desk.compare->isOpen());
        QVERIFY(desk.release("b.jpg"));
        QTRY_VERIFY2_WITH_TIMEOUT(!desk.pane(1)["scaled"].toBool(), qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.overlaps, 0);
    }
    void readingAheadGoesOnAfterwards() {
        Desk desk;
        desk.hold("b.jpg");
        desk.hooks.discover = [file = std::filesystem::path(desk.path("more/x.jpg").toStdU16String())](int, std::stop_token) { return std::optional(file); };
        QVERIFY(QDir(desk.folder.path()).mkpath("more"));
        QVERIFY(write(desk.path("more/x.jpg"), "generated x"));
        QVERIFY(desk.start({"a.jpg", "b.jpg"}));
        QVERIFY(desk.open("a.jpg", 2));
        IoScheduler::instance().setPathOverride(desk.root, StorageDeviceType::Ssd);
        desk.viewer->setBoundaryMode("continue");
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_COMPARE_WITH_TIMEOUT(desk.decoded, QStringList("b.jpg"), kDeadline);
        QCOMPARE(desk.ahead, QStringList());
        QVERIFY(desk.release("b.jpg"));
        QTRY_COMPARE_WITH_TIMEOUT(desk.ahead, QStringList("x.jpg"), kDeadline);
        QVERIFY(desk.ready(2));
    }
    void aWorkerThatHangsCostsOnlyItsPane_data() {
        QTest::addColumn<bool>("ends");
        QTest::newRow("it can be ended") << true;
        QTest::newRow("it can't be ended") << false;   // on a drive that doesn't answer
    }
    void aWorkerThatHangsCostsOnlyItsPane() {
        QFETCH(bool, ends);
        Desk desk;
        const auto after = qScopeGuard([&] { desk.answer(); });
        desk.hold("b.jpg");
        if (!ends) desk.hangs = [](const QString&, const QString& name) { return name == "b.jpg"; };
        desk.hooks.foregroundDeadlineMs = 10000;
        QVERIFY(desk.start({"a.jpg", "b.jpg", "c.jpg"}));
        const int before = held();
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg", "c.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.state(1) == "failed", qPrintable(desk.all()), kDeadline);
        QVERIFY2(desk.pane(1)["message"].toString().contains("took too long"), qPrintable(desk.all()));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.state(0) == "ready" && desk.state(2) == "ready", qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.decoded, (QStringList{"a.jpg", "b.jpg", "c.jpg"}));
        QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().activeJobCount(), 0, kDeadline);   // nobody waits for what it had booked
        desk.compare->end();
        QCOMPARE(held(), before);
    }
    // Each one that hangs is a process that stays. There are never more than two, and then the panes say what they wait for.
    void aDriveThatNeverAnswers() {
        Desk desk;
        const auto after = qScopeGuard([&] { desk.answer(); });
        desk.hangs = [](const QString&, const QString& name) { return name == "a.jpg" || name == "b.jpg"; };
        desk.hooks.foregroundDeadlineMs = 5000;
        QVERIFY(desk.start({"a.jpg", "b.jpg", "c.jpg", "d.jpg"}));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg", "c.jpg", "d.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.state(2) == "failed" && desk.state(3) == "failed", qPrintable(desk.all()), 2 * kDeadline);
        QCOMPARE(desk.decoded, (QStringList{"a.jpg", "b.jpg"}));
        for (const int pane : {2, 3}) QCOMPARE(desk.pane(pane)["message"].toString(), compare_messages::noAnswer());
        QCOMPARE(IoScheduler::instance().activeJobCount(), 0);
        desk.answer();   // the drive is back
        const auto again = [&] { if (desk.state(2) == "failed") desk.compare->retry(2); return desk.state(2) == "ready"; };
        QTRY_VERIFY2_WITH_TIMEOUT(again(), qPrintable(desk.all()), kDeadline);
    }
    // A pane that gave way goes on when the open photo is given up, although the worker for it never says that it has ended.
    void theOpenPhotoHangs() {
        Desk desk;
        const auto after = qScopeGuard([&] { desk.answer(); });
        desk.hooks.foregroundDeadlineMs = 10000;
        QVERIFY(desk.start({"a.jpg", "b.jpg"}));
        QVERIFY(desk.open("a.jpg", 2));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2) && desk.settled(), qPrintable(desk.all()), kDeadline);
        desk.files["a.jpg"] = QJsonObject{{"sourceToken", "r1:" + QString(64, 'b')}, {"held", 40 * kMiB}};
        desk.files["b.jpg"] = QJsonObject{{"held", 200 * kMiB}};
        desk.hold("b.jpg");
        QVERIFY(desk.script());
        desk.decoded.clear();
        desk.compare->setLinked(false);
        desk.canvases[1]->zoomTo(1);
        QTRY_VERIFY2_WITH_TIMEOUT(desk.decoded == QStringList("b.jpg") && IoScheduler::instance().admittedBytes() > 200 * kMiB, qPrintable(desk.all()), kDeadline);
        const QPointer<QProcess> worker = desk.workers.last();
        // The first decode of the open photo finds no room. The next one, once the pane has given way, hangs.
        desk.hangs = [&desk, worker](const QString& purpose, const QString& name) {
            return purpose == "decode" && name == "a.jpg" && desk.hanging.isEmpty() && (!worker || worker->state() == QProcess::NotRunning);
        };
        desk.viewer->open(desk.path("a.jpg"));
        QTRY_COMPARE_WITH_TIMEOUT(desk.hanging.size(), qsizetype(1), kDeadline);
        QTRY_VERIFY2_WITH_TIMEOUT(desk.decoded.count("b.jpg") > 1, qPrintable(desk.all()), 2 * kDeadline);
        QVERIFY(desk.compare->isOpen());
    }
    void withoutItsWorkerItSaysSo() {
        Desk desk;
        desk.hooks.decoderProgram = desk.control.filePath("no-such-program");
        QVERIFY(desk.start({"a.jpg", "b.jpg"}, false));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.state(0) == "failed" && desk.state(1) == "failed", qPrintable(desk.all()), kDeadline);
        QVERIFY2(desk.pane(1)["message"].toString().contains("part of Glancelot is missing"), qPrintable(desk.all()));
        QTRY_VERIFY_WITH_TIMEOUT(desk.settled(), kDeadline);
    }
    void aPhotoThatCannotBeOpenedSaysWhy_data() {
        QTest::addColumn<QJsonObject>("settings");
        QTest::addColumn<QString>("state");
        QTest::addColumn<QString>("words");
        const auto error = [](const char* text) { return QJsonObject{{"error", text}}; };
        QTest::newRow("gone") << error("Cannot read this file") << "failed" << "no longer available";
        QTest::newRow("changed") << error("File changed while decoding") << "failed" << "changed while it was opening";
        QTest::newRow("damaged") << error("Image decode failed") << "failed" << "damaged";
        QTest::newRow("cut short") << error("Image decode failed: the file ends before the picture does.") << "failed" << "ends too early";
        QTest::newRow("no size") << error("Image decode failed: it has no valid size.") << "failed" << "size can't be read";
        QTest::newRow("no preview") << error("RAW preview extraction failed: none") << "failed" << "RAW file";
        QTest::newRow("beyond the decoder") << error("Image is larger than 256 MiB") << "tooLarge" << "67 megapixels";
        QTest::newRow("something else") << error("?") << "failed" << "went wrong";
        QTest::newRow("ended") << QJsonObject{{"dieAt", "attached"}} << "failed" << "went wrong";
        QTest::newRow("only whole") << QJsonObject{{"tiers", QJsonObject{{"fit", QJsonObject{{"decodedFinal", true}}}}}} << "ready" << "";
    }
    void aPhotoThatCannotBeOpenedSaysWhy() {
        QFETCH(QJsonObject, settings);
        QFETCH(QString, state);
        QFETCH(QString, words);
        Desk desk;
        desk.files["b.jpg"] = settings;
        QVERIFY(desk.start({"a.jpg", "b.jpg", "c.jpg"}));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg", "c.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.state(0) == "ready" && desk.state(1) == state && desk.state(2) == "ready", qPrintable(desk.all()), kDeadline);
        const auto message = desk.pane(1)["message"].toString();
        QVERIFY2(message.contains(words), qPrintable(message));
        QCOMPARE(message.isEmpty(), words.isEmpty());
        // Nothing may be done to a photo that isn't shown.
        desk.compare->setActivePane(1);
        QCOMPARE(desk.compare->activePath().isEmpty(), state != "ready");
    }
    void goingElsewhereEndsIt_data() {
        QTest::addColumn<QString>("where");
        for (const char* where : {"step", "folder", "new tab", "other tab", "close tab"}) QTest::newRow(where) << where;
    }
    void goingElsewhereEndsIt() {
        QFETCH(QString, where);
        Desk desk;
        QVERIFY(desk.start({"a.jpg", "b.jpg", "c.jpg"}));
        QVERIFY(QDir(desk.folder.path()).mkpath("more"));
        QVERIFY(write(desk.path("more/x.jpg"), "generated x"));
        QVERIFY(desk.open("a.jpg", 3));
        if (where.endsWith("tab") && where != "new tab") {
            QVERIFY(desk.viewer->newTab());
            QTRY_VERIFY_WITH_TIMEOUT(desk.viewer->fileName() == "a.jpg" && desk.viewer->imageReady() && desk.viewer->imageFinal(), kDeadline);
        }
        const int before = held();
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg", "c.jpg"})));
        QTRY_COMPARE_WITH_TIMEOUT(desk.state(0), QString("ready"), kDeadline);
        QCOMPARE(desk.ends, 0);
        if (where == "step") desk.viewer->next();
        else if (where == "folder") desk.viewer->openFolder(desk.path("more"));
        else if (where == "new tab") QVERIFY(desk.viewer->newTab());
        else if (where == "other tab") QVERIFY(desk.viewer->activateTab(0));
        else QVERIFY(desk.viewer->closeTab(1));
        QTRY_COMPARE_WITH_TIMEOUT(desk.ends, 1, kDeadline);
        QVERIFY(!desk.compare->isOpen());
        QTRY_VERIFY_WITH_TIMEOUT(desk.settled(), kDeadline);
        QCOMPARE(held(), before);
    }
    void aPhotoKeepsItsPaneUnderANewName() {
        Desk desk;
        QVERIFY(desk.start({"a.jpg", "b.jpg", "c.jpg"}));
        QVERIFY(desk.open("a.jpg", 3));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2) && desk.settled(), qPrintable(desk.all()), kDeadline);
        for (const auto& [from, to, pane] : {std::tuple("b.jpg", "y.jpg", 1), std::tuple("a.jpg", "z.jpg", 0)}) {
            QVERIFY(QFile::rename(desk.path(from), desk.path(to)));
            desk.viewer->reconcileRenamedPath(desk.path(from), desk.path(to));
            QCOMPARE(desk.name(pane), QString(to));
            desk.compare->setActivePane(pane);
            QCOMPARE(QFileInfo(desk.compare->activePath()).fileName(), QString(to));
            QTRY_VERIFY_WITH_TIMEOUT(desk.viewer->imageReady() && desk.viewer->imageFinal() && !desk.viewer->loading(), kDeadline);
            QVERIFY(desk.compare->isOpen());
        }
        QCOMPARE(desk.viewer->fileName(), QString("z.jpg"));
        if (fs_watch::probe(fs_watch::native(desk.path("y.jpg"))).identity().isEmpty()) return;   // nothing says that it is the same file
        QTRY_VERIFY_WITH_TIMEOUT(desk.sees("y.jpg") && desk.sees("z.jpg") && !desk.sees("a.jpg") && desk.settled(), kDeadline);
        // Its detail is read under the new name, without a fresh start.
        desk.decoded.clear();
        desk.compare->setLinked(false);
        const auto generation = desk.canvases[1]->photo().identity;
        desk.canvases[1]->zoomTo(1);
        QTRY_VERIFY2_WITH_TIMEOUT(!desk.pane(1)["scaled"].toBool(), qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.decoded, QStringList("y.jpg"));
        QCOMPARE(desk.canvases[1]->photo().identity, generation);
    }
    // A photo that is still on its way changes its place, and the session only knows its first name.
    void aNewNameSurvivesASwap() {
        Desk desk;
        desk.hold("b.jpg");
        QVERIFY(desk.start({"a.jpg", "b.jpg"}));
        QVERIFY(desk.open("a.jpg", 2));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_COMPARE_WITH_TIMEOUT(desk.decoded, QStringList("b.jpg"), kDeadline);
        QVERIFY(QFile::rename(desk.path("b.jpg"), desk.path("y.jpg")));
        desk.viewer->reconcileRenamedPath(desk.path("b.jpg"), desk.path("y.jpg"));
        desk.compare->swap(0, 1);
        QCOMPARE(desk.name(0), QString("y.jpg"));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2), qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.decoded, (QStringList{"b.jpg", "y.jpg"}));
        QCOMPARE(desk.name(0), QString("y.jpg"));
        QCOMPARE(desk.name(1), QString("a.jpg"));
    }
    // Another program saves the photo between its first picture and its detail. Two versions of it are never mixed.
    void aPhotoThatChangedBeginsAgain_data() {
        QTest::addColumn<bool>("renamed");
        QTest::newRow("saved") << false;
        QTest::newRow("saved and renamed") << true;
    }
    void aPhotoThatChangedBeginsAgain() {
        QFETCH(bool, renamed);
        Desk desk;
        QVERIFY(desk.start({"a.jpg", "b.jpg"}));
        QVERIFY(desk.open("a.jpg", 2));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2) && desk.settled(), qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.canvases[1]->image().pixelColor(5, 5), QColor(Qt::red));
        const QJsonObject saved{{"sourceToken", "r1:" + QString(64, 'b')}, {"color", "blue"}};
        desk.files["b.jpg"] = saved;
        desk.files["y.jpg"] = saved;
        desk.hold("b.jpg");
        QVERIFY(desk.script());
        desk.decoded.clear();
        desk.compare->setLinked(false);
        desk.canvases[1]->zoomTo(1);
        QTRY_COMPARE_WITH_TIMEOUT(desk.decoded, QStringList("b.jpg"), kDeadline);
        if (renamed) {
            QVERIFY(QFile::rename(desk.path("b.jpg"), desk.path("y.jpg")));
            desk.viewer->reconcileRenamedPath(desk.path("b.jpg"), desk.path("y.jpg"));
        }
        QVERIFY(desk.release("b.jpg"));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2) && desk.canvases[1]->image().pixelColor(5, 5) == QColor(Qt::blue), qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.name(1), QString(renamed ? "y.jpg" : "b.jpg"));
        desk.compare->setActivePane(1);
        QCOMPARE(QFileInfo(desk.compare->activePath()).fileName(), QString(renamed ? "y.jpg" : "b.jpg"));
        QCOMPARE(desk.state(0), QString("ready"));
    }
    // Nobody tells the app. Its watcher of the folder sees it, for every photo that is compared.
    void aPhotoThatVanishesSaysSo_data() {
        QTest::addColumn<QString>("file");
        QTest::addColumn<int>("pane");
        QTest::newRow("the open one") << "a.jpg" << 0;
        QTest::newRow("another one") << "b.jpg" << 1;
    }
    void aPhotoThatVanishesSaysSo() {
        QFETCH(QString, file);
        QFETCH(int, pane);
        Desk desk;
        QVERIFY(desk.start({"a.jpg", "b.jpg", "c.jpg", "d.jpg"}));
        QVERIFY(desk.open("a.jpg", 4));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg", "c.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(3) && desk.settled(), qPrintable(desk.all()), kDeadline);
        desk.compare->setActivePane(pane);
        QVERIFY(QFile::remove(desk.path(file)));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.state(pane) == "failed", qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.pane(pane)["message"].toString(), compare_messages::gone());
        QVERIFY(desk.compare->activePath().isEmpty());   // so nothing is done to it
        QCOMPARE(desk.compare->photoCount(), 3);
        QCOMPARE(desk.state(2), QString("ready"));
        QVERIFY(write(desk.path(file), "generated again"));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(3), qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.ends, 0);
    }
    void aPhotoThatAnotherProgramRenamesKeepsItsPane() {
        Desk desk;
        QVERIFY(desk.start({"a.jpg", "b.jpg", "c.jpg"}));
        QVERIFY(desk.open("a.jpg", 3));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2) && desk.settled(), qPrintable(desk.all()), kDeadline);
        desk.compare->setActivePane(1);
        const auto shown = desk.canvases[1]->image().cacheKey();
        // Some file systems don't say which file is which. There a new name looks like a photo that is gone.
        const bool known = !fs_watch::probe(fs_watch::native(desk.path("b.jpg"))).identity().isEmpty();
        QVERIFY(QFile::rename(desk.path("b.jpg"), desk.path("y.jpg")));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.name(1) == (known ? "y.jpg" : "b.jpg") && desk.state(1) == (known ? "ready" : "failed"), qPrintable(desk.all()), kDeadline);
        if (!known) return;
        QCOMPARE(QFileInfo(desk.compare->activePath()).fileName(), QString("y.jpg"));
        QCOMPARE(desk.canvases[1]->image().cacheKey(), shown);
    }
    // The watcher looks only at the open folder, and its reports say nothing about a photo from somewhere else.
    void aPhotoOfAnotherFolderStays() {
        QStringList seen;                        // how it was each time it wasn't ready
        Desk desk;
        QVERIFY(QDir(desk.root).mkdir("other") && write(desk.path("other/far.jpg"), "generated far"));
        QVERIFY(desk.start({"a.jpg", "b.jpg"}));
        QVERIFY(desk.open("a.jpg", 2));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "other/far.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2) && desk.settled(), qPrintable(desk.all()), kDeadline);
        desk.compare->setActivePane(1);
        // It may not go even for a moment.
        connect(desk.compare, &CompareController::changed, desk.compare, [&] { if (desk.state(1) != "ready") seen << desk.state(1); });
        for (const char* note : {"1.txt", "2.txt", "3.txt"}) {   // each one has the folder looked at again
            QVERIFY(write(desk.path(note), "a note"));
            QTRY_VERIFY_WITH_TIMEOUT(desk.sees(note), kDeadline);
            QTRY_VERIFY2_WITH_TIMEOUT(desk.settled(), qPrintable(desk.all()), kDeadline);
            QVERIFY2(seen.isEmpty() && desk.ready(2), qPrintable(seen.join(' ') + " | " + desk.all()));
            QCOMPARE(QFileInfo(desk.compare->activePath()).fileName(), QString("far.jpg"));   // what a command would take
        }
        QCOMPARE(desk.decoded.count("far.jpg"), qsizetype(1));
    }
    // A drive that gives its files other numbers at each look. The viewer is told of a look so that nothing seems to change, and only
    // the numbers as they were tell that two photos, alike in all else, have changed places.
    void theNumbersAsTheyWereTellOfAnExchange() {
        glancelot::detail::numbersForTesting = [](const std::filesystem::path&) { return glancelot::detail::Numbers::Unsure; };
        const auto asUsual = qScopeGuard([] { glancelot::detail::numbersForTesting = nullptr; });
        enum { Not, Now, Done };
        const auto exchange = std::make_shared<std::atomic_int>(Not);
        Desk desk;
        desk.config["sourceToken"] = "";   // the worker can't prove what it read. An answer without the key would be a broken one
        desk.hooks.options.read = [exchange, folder = desk.root, looks = std::make_shared<std::atomic<quint64>>(0)](const QString& path, std::stop_token stop) {
            auto found = fs_watch::snapshot(path, stop);
            if (path != folder) return found;
            const bool now = exchange->load() == Now;
            const quint64 look = now ? looks->load() : ++*looks;
            const auto a = found.entries.find(fs_watch::key(folder + "/a.jpg")), b = found.entries.find(fs_watch::key(folder + "/b.jpg"));
            for (auto entry = found.entries.begin(); entry != found.entries.end(); ++entry) entry->revision.object += look << 40;
            if (a == found.entries.end() || b == found.entries.end()) return found;
            for (auto* revision : {&a->revision, &b->revision}) revision->born = revision->changed = revision->modified = revision->size = 1000;
            if (now) { std::swap(a->revision.object, b->revision.object); *exchange = Done; }
            return found;
        };
        QVERIFY(desk.start({"a.jpg", "b.jpg", "open.jpg"}));
        QVERIFY2(desk.open("open.jpg", 3), qPrintable(desk.viewer->status()));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2) && desk.settled(), qPrintable(desk.all()), kDeadline);
        for (const char* note : {"1.txt", "2.txt", "3.txt"}) {   // each one has the folder looked at again
            QVERIFY(write(desk.path(note), "a note"));
            QTRY_VERIFY_WITH_TIMEOUT(desk.sees(note), kDeadline);
        }
        QCOMPARE(desk.name(0), QString("a.jpg"));
        QCOMPARE(desk.decoded.count("a.jpg"), qsizetype(1));
        *exchange = Now;
        QVERIFY(write(desk.path("4.txt"), "a note"));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.name(0) == "b.jpg" && desk.name(1) == "a.jpg" && desk.ready(2), qPrintable(desk.all()), kDeadline);
    }
    // Another program gives the photos new numbers, so that the new name of one is the old name of another, or puts another photo in
    // the place of one. Whatever a pane is called then, its picture is the one of that file. tests/compare_follow_tests.cpp has all
    // the cases; these are the ones with real files.
    void namesAndPicturesStayTogether_data() {
        QTest::addColumn<QStringList>("compared");   // the first one is open, except where the row says otherwise
        QTest::addColumn<QString>("open");
        QTest::addColumn<QStringList>("steps");      // from>to, or name=colour: another photo in its place
        QTest::addColumn<QStringList>("names");      // afterwards; ! is a photo that is gone
        QTest::newRow("numbers move up, one is open") << QStringList{"b", "a"} << "b" << QStringList{"b>d", "a>b"} << QStringList{"d", "b"};
        QTest::newRow("two change their names") << QStringList{"a", "b", "c"} << "a" << QStringList{"b>t", "c>b", "t>c"} << QStringList{"a", "c", "b"};
        QTest::newRow("two change their names, one is open") << QStringList{"a", "b"} << "a" << QStringList{"a>t", "b>a", "t>b"} << QStringList{"b", "a"};
        QTest::newRow("another photo in the place of the open one") << QStringList{"a", "b"} << "a" << QStringList{"a=gold"} << QStringList{"a", "b"};
        QTest::newRow("one takes the place of one that is gone") << QStringList{"a", "b", "c"} << "a" << QStringList{"b-", "c>b"} << QStringList{"a", "!b", "b"};
    }
    void namesAndPicturesStayTogether() {
        QFETCH(QStringList, compared);
        QFETCH(QString, open);
        QFETCH(QStringList, steps);
        QFETCH(QStringList, names);
        Desk desk;
        desk.config["color"] = "file";
        const QMap<QString, QByteArray> colours{{"a", "teal"}, {"b", "blue"}, {"c", "lime"}, {"e", "cyan"}};
        // All of the same length and time, so that only their identity tells them apart. Windows gives a file the creation time of the
        // one whose name it takes, and that shows only if they differ.
        auto put = [time = QDateTime::currentDateTime().addDays(-1), born = 0](const QString& path, const QByteArray& colour) mutable {
            QFile file(path);
            if (!file.open(QIODevice::WriteOnly) || file.write(colour) != 4 || !file.flush()) return false;
            ++born;
#ifdef Q_OS_WIN
            if (!file.setFileTime(time.addSecs(-3600 * born), QFileDevice::FileBirthTime)) return false;
#endif
            return file.setFileTime(time, QFileDevice::FileModificationTime);
        };
        for (auto one = colours.begin(); one != colours.end(); ++one) QVERIFY(put(desk.path(one.key() + ".jpg"), one.value()));
        QVERIFY(desk.start({}));
        QVERIFY(desk.open(open + ".jpg", 4));
        QStringList files;
        for (const auto& name : compared) files << name + ".jpg";
        QVERIFY(desk.compare->start(desk.paths(files)));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(int(files.size())) && desk.settled(), qPrintable(desk.all()), kDeadline);
        QHash<QRgb, qint64> shown;
        const auto colour = [&desk](int pane) { return desk.canvases[pane]->image().pixelColor(5, 5); };
        for (int pane = 0; pane < files.size(); ++pane) shown[colour(pane).rgb()] = desk.canvases[pane]->image().cacheKey();
        QCOMPARE(shown.size(), files.size());
        const bool known = !fs_watch::probe(fs_watch::native(desk.path("a.jpg"))).identity().isEmpty();
        for (const auto& step : steps) {
            if (step.endsWith('-')) QVERIFY(QFile::remove(desk.path(step.chopped(1) + ".jpg")));
            else if (step.contains('>')) QVERIFY(QFile::rename(desk.path(step.section('>', 0, 0) + ".jpg"), desk.path(step.section('>', 1) + ".jpg")));
            else {
                const auto target = desk.path(step.section('=', 0, 0) + ".jpg");
                QVERIFY(put(desk.path("new.tmp"), step.section('=', 1).toUtf8()) && QFile::remove(target) && QFile::rename(desk.path("new.tmp"), target));
            }
        }
        // The colour that the file with the pane's name has now.
        const auto right = [&](int pane) {
            QFile file(desk.path(desk.name(pane)));
            return file.open(QIODevice::ReadOnly) && QColor(QString::fromUtf8(file.readAll())) == colour(pane);
        };
        const auto now = [&] {
            QStringList all;
            for (int pane = 0; pane < files.size(); ++pane) all << (desk.state(pane) == "ready" ? "" : desk.state(pane) == "failed" ? "!" : "?") + QFileInfo(desk.name(pane)).baseName();
            return all;
        };
        const auto done = [&] {
            if (known && now() != names) return false;
            for (int pane = 0; pane < files.size(); ++pane) if (desk.state(pane) == "loading" || (desk.state(pane) == "ready" && !right(pane))) return false;
            return desk.settled();
        };
        QTRY_VERIFY2_WITH_TIMEOUT(done(), qPrintable(now().join(' ') + " | " + desk.all()), kDeadline);
        QCOMPARE(desk.ends, 0);
        for (int pane = 0; pane < files.size(); ++pane) {
            desk.compare->setActivePane(pane);
            const auto file = desk.compare->activePath();
            QCOMPARE(file.isEmpty(), desk.state(pane) != "ready");
            if (!file.isEmpty()) QCOMPARE(QFileInfo(file).fileName(), desk.name(pane));
            // A photo that only has another name isn't read again.
            if (known && desk.state(pane) == "ready" && shown.contains(colour(pane).rgb())) QCOMPARE(desk.canvases[pane]->image().cacheKey(), shown[colour(pane).rgb()]);
        }
        if (!known || !names.contains("!b")) return;
        // The app renames the one that is there. The other pane had the same name, and goes on saying that its photo is gone.
        QVERIFY(QFile::rename(desk.path("b.jpg"), desk.path("z.jpg")));
        desk.viewer->reconcileRenamedPath(desk.path("b.jpg"), desk.path("z.jpg"));
        QCOMPARE(now(), (QStringList{"a", "!b", "z"}));
    }
    // The app's own rename is told after the watcher has seen it, and another photo has the old name by then. The pane may be named
    // wrongly for a moment, but a listing always has the last word.
    void aRenameThatIsToldLateDoesNotLast() {
        Desk desk;
        QVERIFY(desk.start({"a.jpg", "b.jpg", "c.jpg"}));
        QVERIFY(desk.open("a.jpg", 3));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2) && desk.settled(), qPrintable(desk.all()), kDeadline);
        if (fs_watch::probe(fs_watch::native(desk.path("b.jpg"))).identity().isEmpty()) return;
        QVERIFY(QFile::rename(desk.path("c.jpg"), desk.path("d.jpg")) && QFile::rename(desk.path("b.jpg"), desk.path("c.jpg")));
        QTRY_COMPARE_WITH_TIMEOUT(desk.name(1), QString("c.jpg"), kDeadline);
        desk.viewer->reconcileRenamedPath(desk.path("c.jpg"), desk.path("d.jpg"));
        QCOMPARE(desk.name(1), QString("d.jpg"));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.name(1) == "c.jpg" && desk.state(1) == "ready", qPrintable(desk.all()), kDeadline);
    }
    // The comparison begins while the folder is still being listed for the first time, and another program is faster.
    void aPhotoReplacedBeforeTheFirstListingIsReadAgain() {
        const auto listed = std::make_shared<std::atomic_bool>(false);
        Desk desk;
        const auto after = qScopeGuard([&listed] { *listed = true; });
        desk.config["color"] = "file";
        desk.hooks.baselineDeadlineMs = 100;
        desk.hooks.options.read = [listed, folder = desk.root](const QString& path, std::stop_token stop) {
            while (path == folder && !*listed && !stop.stop_requested()) QThread::msleep(2);   // sleep-ok: a gate that the test opens
            return fs_watch::snapshot(path, stop);
        };
        QVERIFY(write(desk.path("a.jpg"), "red") && write(desk.path("b.jpg"), "blue"));
        QVERIFY(desk.start({}));
        QVERIFY(desk.open("a.jpg", 2));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2) && desk.settled(), qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.canvases[1]->image().pixelColor(5, 5), QColor("blue"));
        QVERIFY(write(desk.path("new.tmp"), "yellow") && QFile::remove(desk.path("b.jpg")) && QFile::rename(desk.path("new.tmp"), desk.path("b.jpg")));
        if (fs_watch::probeSourceToken(desk.path("b.jpg")).isEmpty()) return;   // here the worker can't prove what it read
        QVERIFY(!desk.listed);
        *listed = true;
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2) && desk.canvases[1]->image().pixelColor(5, 5) == QColor("yellow") && desk.settled(), qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.decoded.count("b.jpg"), qsizetype(2));
    }
    // The viewer takes no report while it is busy with a step. The panes don't wait for that, and don't take its old picture.
    void aBusyViewerHoldsNothingBack() {
        bool busy = false;
        Desk desk;
        desk.hooks.deferReconciliation = [&busy] { return busy; };
        desk.config["color"] = "file";
        QVERIFY(write(desk.path("a.jpg"), "red") && write(desk.path("b.jpg"), "blue"));
        QVERIFY(desk.start({}));
        QVERIFY(desk.open("a.jpg", 2));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2) && desk.settled(), qPrintable(desk.all()), kDeadline);
        busy = true;
        QVERIFY(write(desk.path("new.tmp"), "yellow") && QFile::remove(desk.path("a.jpg")) && QFile::rename(desk.path("new.tmp"), desk.path("a.jpg")));
        QVERIFY(QFile::rename(desk.path("b.jpg"), desk.path("y.jpg")));
        const bool known = !fs_watch::probe(fs_watch::native(desk.path("y.jpg"))).identity().isEmpty();
        QTRY_VERIFY2_WITH_TIMEOUT(desk.state(0) == "ready" && desk.canvases[0]->image().pixelColor(5, 5) == QColor("yellow") && (!known || desk.name(1) == "y.jpg"),
                                  qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.viewer->image().pixelColor(5, 5), QColor("red"));
        busy = false;
        QTRY_VERIFY_WITH_TIMEOUT(desk.viewer->imageReady() && desk.viewer->image().pixelColor(5, 5) == QColor("yellow"), kDeadline);
        QCOMPARE(desk.ends, 0);
        QCOMPARE(desk.state(0), QString("ready"));
    }
    // The app moves a photo to another folder, and its watcher sees first that it is gone.
    void aPhotoThatTheAppMovesKeepsItsPane() {
        Desk desk;
        QVERIFY(QDir(desk.folder.path()).mkpath("more"));
        QVERIFY(desk.start({"a.jpg", "b.jpg"}));
        QVERIFY(desk.open("a.jpg", 2));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2) && desk.settled(), qPrintable(desk.all()), kDeadline);
        QVERIFY(QFile::rename(desk.path("b.jpg"), desk.path("more/b.jpg")));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.state(1) == "failed", qPrintable(desk.all()), kDeadline);
        emit desk.viewer->copyMoveService()->pathsMutated(desk.paths({"b.jpg"}), desk.paths({"more/b.jpg"}), true);
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2), qPrintable(desk.all()), kDeadline);
        desk.compare->setActivePane(1);
        QVERIFY(QFileInfo(desk.compare->activePath()) == QFileInfo(desk.path("more/b.jpg")));
    }
    // Another program is still writing it.
    void aHalfWrittenPhotoIsTriedAgain() {
        Desk desk;
        desk.config["color"] = "file";
        QVERIFY(write(desk.path("a.jpg"), "red") && write(desk.path("b.jpg"), ""));
        QVERIFY(desk.start({}));
        QVERIFY(desk.open("a.jpg", 2));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.state(0) == "ready" && desk.state(1) == "failed" && desk.settled(), qPrintable(desk.all()), kDeadline);
        const auto tries = desk.decoded.size();
        QVERIFY(write(desk.path("b.jpg"), "blue"));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2) && desk.canvases[1]->image().pixelColor(5, 5) == QColor("blue"), qPrintable(desk.all()), kDeadline);
        QVERIFY(desk.decoded.size() > tries);
    }
    void aDeletedPhotoLeavesItsPane() {
        Desk desk;
        QVERIFY(desk.start({"a.jpg", "b.jpg", "c.jpg", "d.jpg"}));
        QVERIFY(desk.open("a.jpg", 4));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg", "c.jpg"})));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(3) && desk.settled(), qPrintable(desk.all()), kDeadline);
        desk.compare->setActivePane(1);
        for (const char* name : {"b.jpg", "a.jpg"}) {   // the second is the one that the viewer has open
            QVERIFY(QFile::remove(desk.path(name)));
            desk.viewer->reconcileRemovedPaths({desk.path(name)});
        }
        QCOMPARE(desk.compare->photoCount(), 1);
        QCOMPARE(QFileInfo(desk.compare->activePath()).fileName(), QString("c.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(desk.viewer->fileName() != "a.jpg" && desk.viewer->imageReady(), kDeadline);
        QVERIFY(desk.compare->isOpen());
        QVERIFY(QFile::remove(desk.path("c.jpg")));
        desk.viewer->reconcileRemovedPaths({desk.path("c.jpg")});
        QVERIFY(!desk.compare->isOpen());
        QCOMPARE(desk.ends, 1);
    }
    void steppingSkipsWhatIsShown() {
        Desk desk;
        QVERIFY(desk.start({"a.jpg", "b.jpg", "c.jpg", "d.jpg"}));
        QVERIFY(desk.open("a.jpg", 4));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QVERIFY(desk.compare->step(1));          // from a: b is there already
        QCOMPARE(desk.name(0), QString("c.jpg"));
        QVERIFY(desk.compare->step(1));
        QCOMPARE(desk.name(0), QString("d.jpg"));
        QVERIFY(!desk.compare->step(1));
        QCOMPARE(desk.name(0), QString("d.jpg"));
        desk.viewer->setFilter("a");             // only what the folder shows; c isn't shown now
        QVERIFY(desk.compare->step(-1));
        QCOMPARE(desk.name(0), QString("a.jpg"));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2) && desk.settled(), qPrintable(desk.all()), kDeadline);
        QCOMPARE(desk.viewer->fileName(), QString("a.jpg"));
    }
    void comparingChangesNoFile() {
        Desk desk;
        QVERIFY(desk.start({"a.jpg", "b.jpg", "c.jpg", "d.jpg"}));
        QVERIFY(desk.open("a.jpg", 4));
        const auto photos = contentsOf(desk.folder.path()), settings = contentsOf(config.path());
        QCOMPARE(photos.size(), 4);
        for (const int count : {2, 4}) {
            QVERIFY(desk.compare->start(desk.paths(QStringList{"a.jpg", "b.jpg", "c.jpg", "d.jpg"}.first(count))));
            QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(count) && desk.settled(), qPrintable(desk.all()), kDeadline);
            desk.compare->setLinked(false);
            desk.compare->swap(0, 1);
            for (int pane = 0; pane < count; ++pane) desk.compare->remove(pane);
            QVERIFY(!desk.compare->isOpen());   // the last one ends it
        }
        QCOMPARE(desk.ends, 2);
        QCOMPARE(contentsOf(desk.folder.path()), photos);
        QCOMPARE(contentsOf(config.path()), settings);
    }
    // What a restart reads is written while two photos are side by side, and has only the open one.
    void theRecoveryRecordKnowsNothingOfIt() {
        QTemporaryDir settings;
        QVERIFY(settings.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", settings.path().toUtf8());
        const auto restore = qScopeGuard([this] { qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8()); });
        const auto stored = [&settings] {
            QFile file(settings.filePath("settings.json"));
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
        };
        const auto window = [&stored] { return QJsonDocument::fromJson(stored()).object().value("windows").toObject().value("1").toObject(); };
        WindowSlot slot(settings.path(), 0);
        QCOMPARE(slot.number(), 1);
        {
            Desk desk;
            QVERIFY(desk.start({"a.jpg", "b.jpg"}));
            desk.viewer->setWindowClaim(slot.claimIdentity());
            QVERIFY(desk.open("a.jpg", 2));
            QVERIFY(desk.viewer->newTab());
            QTRY_VERIFY_WITH_TIMEOUT(desk.viewer->fileName() == "a.jpg" && desk.viewer->imageReady() && desk.viewer->imageFinal(), kDeadline);
            QTRY_COMPARE_WITH_TIMEOUT(window().value("tabs").toArray().size(), qsizetype(2), kDeadline);
            QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
            QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(2), qPrintable(desk.all()), kDeadline);
            desk.compare->setActivePane(1);
            QVERIFY(desk.viewer->closeTab(0));   // another tab, so the comparison goes on
            QVERIFY(desk.compare->isOpen());
            QTRY_VERIFY2_WITH_TIMEOUT(!window().contains("tabs"), stored().constData(), kDeadline);
            QVERIFY(desk.compare->isOpen());
            QVERIFY(window().value("image").toString().endsWith("a.jpg"));
            QVERIFY2(!stored().contains("b.jpg") && !tellsOfAComparison(QJsonDocument::fromJson(stored()).object()), stored().constData());
        }
        QVERIFY(window().value("image").toString().endsWith("a.jpg"));
        QVERIFY2(!stored().contains("b.jpg") && !tellsOfAComparison(QJsonDocument::fromJson(stored()).object()), stored().constData());
    }
    // Two windows are two processes, and each counts its own memory. The second one is this program once more.
    void twoWindowsCompareTheSamePhotos() {
        Desk desk;
        QVERIFY(desk.start({"a.jpg", "b.jpg", "c.jpg", "d.jpg"}));
        const auto photos = contentsOf(desk.root);
        const int before = held();
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg", "c.jpg", "d.jpg"})));
        QProcess other;
        const auto ended = qScopeGuard([&other] { other.kill(); other.waitForFinished(5000); });
        other.start(QCoreApplication::applicationFilePath(), {"--second-window", desk.root});
        QTRY_VERIFY2_WITH_TIMEOUT(other.canReadLine(), qPrintable(other.errorString() + QString::fromUtf8(other.readAllStandardError())), 60000);
        QCOMPARE(other.readLine().trimmed(), QByteArray("4 photos, 4 in the ledger"));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(4) && desk.settled(), qPrintable(desk.all()), kDeadline);
        QCOMPARE(held(), before + 4);
        desk.compare->end();   // the other one keeps what it has
        QCOMPARE(held(), before);
        QVERIFY(other.write("how many\n") > 0);
        QTRY_VERIFY_WITH_TIMEOUT(other.canReadLine(), kDeadline);
        QCOMPARE(other.readLine().trimmed(), QByteArray("4 photos, 4 in the ledger"));
        other.closeWriteChannel();
        QTRY_COMPARE_WITH_TIMEOUT(other.state(), QProcess::NotRunning, kDeadline);
        QCOMPARE(other.exitStatus(), QProcess::NormalExit);
        QCOMPARE(other.exitCode(), 0);
        QCOMPARE(contentsOf(desk.root), photos);
    }
    void theWindowClosesInTheMiddleOfIt() {
        Desk desk;
        desk.hold("b.jpg");
        QVERIFY(desk.start({"a.jpg", "b.jpg"}));
        QVERIFY(desk.open("a.jpg", 2));
        QVERIFY(desk.compare->start(desk.paths({"a.jpg", "b.jpg"})));
        QTRY_COMPARE_WITH_TIMEOUT(desk.decoded, QStringList("b.jpg"), kDeadline);
        const QPointer<QProcess> worker = desk.workers.last();
        desk.viewer.reset();
        QTRY_VERIFY_WITH_TIMEOUT(!worker || worker->state() == QProcess::NotRunning, kDeadline);
        QTRY_COMPARE_WITH_TIMEOUT(IoScheduler::instance().activeJobCount(), 0, kDeadline);
        QCOMPARE(held(), 0);
    }

    // ---- the real decoder ----

    // The acceptance of C3: what a camera makes today, four at a time.
    void fourPhotosOf24Megapixels() {
        Desk desk;
        QImage photo(6000, 4000, QImage::Format_RGB32);
        const QStringList names{"a.jpg", "b.jpg", "c.jpg", "d.jpg"};
        for (int i = 0; i < names.size(); ++i) { photo.fill(QColor::fromHsv(i * 90, 200, 200)); QVERIFY(photo.save(desk.path(names[i]), "JPEG", 90)); }
        QVERIFY(desk.start(names, false));
        desk.viewer->open(desk.path("a.jpg"));
        QTRY_VERIFY_WITH_TIMEOUT(desk.viewer->imageReady() && desk.viewer->imageFinal() && desk.viewer->fileCount() == 4, 60000);
        QVERIFY(desk.compare->start(desk.paths(names)));
        QTRY_VERIFY2_WITH_TIMEOUT(desk.ready(4), qPrintable(desk.all()), 60000);
        for (int pane = 0; pane < 4; ++pane) {
            const auto row = desk.pane(pane);
            QCOMPARE(row["tier"].toString(), QString("fit"));
            QVERIFY(row["scaled"].toBool());
            QCOMPARE(row["message"].toString(), QString());
            QCOMPARE(desk.canvases[pane]->photo().size(), QSize(6000, 4000));
            QCOMPARE(desk.canvases[pane]->image().width(), 1024);
            const auto colour = desk.canvases[pane]->image().pixelColor(500, 300), wanted = QColor::fromHsv(pane * 90, 200, 200);
            QVERIFY2(std::abs(colour.red() - wanted.red()) < 12 && std::abs(colour.green() - wanted.green()) < 12 && std::abs(colour.blue() - wanted.blue()) < 12, qPrintable(colour.name()));
        }
        QVERIFY(ResourceLedger::instance().snapshot().ledgers[size_t(Ledger::CpuPixels)].live >= 4);
    }
};

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QSG_RHI_DISABLE_DISK_CACHE", "1");
    qputenv("QSG_RENDER_LOOP", "threaded");   // the one that can take a scene graph down while its window is hidden
    QQuickWindow::setSceneGraphBackend("rhi");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Null);
    QGuiApplication app(argc, argv);
    if (const auto words = app.arguments(); words.value(1) == "--second-window") return ComparePanesTests::secondWindow(words.value(2));
    ComparePanesTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "compare_panes_tests.moc"
