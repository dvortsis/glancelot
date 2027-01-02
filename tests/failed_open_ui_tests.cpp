// FAILED-OPEN-CLEAR: a photo that cannot be opened never leaves the previous photo on screen, and a failed re-read of the
// photo that is on screen never takes it away. Everything runs through the shipped Main.qml with the real decoder and the
// real folder watcher, except the late failure, which the FS-WATCH-01 decoder fixture delays. All media is generated here.
// Most cases share a window, because starting one takes over two seconds: Shared resets it, and proves that nothing is left.
// Screenshots go to GLANCELOT_FAILED_OPEN_EVIDENCE when it names a directory.
#include "ui_test_support.hpp"
#include "decode_client.hpp"
#include "drive_look.hpp"
#include "fs_monitor.hpp"
#include "glancelot/display_manager.hpp"
#include "glancelot/io_scheduler.hpp"
#include <QAccessible>
#include <QBuffer>
#include <QDropEvent>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJSValue>
#include <QMimeData>
#include <QPointer>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QThread>
#include <atomic>
#include <memory>
#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace {
constexpr int kWait = 15000;
#ifdef Q_OS_WIN
const QString kOddName = QStringLiteral("p2 &lt;b&gt; \u00fcn\u00ef \u65e5\u672c.jpg"); // Windows names cannot hold < or >
#else
const QString kOddName = QStringLiteral("p2 <b>\u00fcn\u00ef<br> \u65e5\u672c.jpg");
#endif

bool write(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
QImage noise(QSize size, quint32 seed) { // does not compress, so half of the file is about half of the picture
    QImage image(size, QImage::Format_RGB32);
    QRandomGenerator random(seed);
    for (int y = 0; y < size.height(); ++y) for (int x = 0; x < size.width(); ++x) image.setPixel(x, y, random.generate() | 0xff000000u);
    return image;
}
QByteArray encoded(const QImage& image, const char* format) {
    QByteArray bytes; QBuffer buffer(&bytes); buffer.open(QIODevice::WriteOnly); image.save(&buffer, format);
    return bytes;
}
QImage plain(QSize size, Qt::GlobalColor color) { QImage image(size, QImage::Format_RGB32); image.fill(color); return image; }
QByteArray jpegSized(int width, int height) { // a real JPEG whose frame header claims another size
    QByteArray bytes = encoded(plain({64, 48}, Qt::green), "JPG");
    const auto at = bytes.indexOf(QByteArray::fromHex("ffc0"));
    if (at < 0) return {};
    bytes[at + 5] = char(height >> 8); bytes[at + 6] = char(height & 255); bytes[at + 7] = char(width >> 8); bytes[at + 8] = char(width & 255);
    return bytes;
}
struct Folder { // p1.png and p3.png open; p2 is what a case makes of it
    QTemporaryDir dir;
    QString bad;
    Folder(const QString& name, const QByteArray& bytes) : bad(path(name)) {
        plain({640, 480}, Qt::red).save(path("p1.png")); write(bad, bytes); plain({800, 600}, Qt::blue).save(path("p3.png"));
    }
    QString path(const QString& name) const { return dir.filePath(name); }
    QString good(int n) const { return path(QString("p%1.png").arg(n)); }
};
QString text(Harness& h, const char* name) { auto* item = named(h.window, name); return item ? item->property("text").toString() : QString(); }
bool shown(Harness& h, const char* name) { auto* item = named(h.window, name); return item && item->isVisible(); }
QList<QQuickItem*> items(QQuickWindow* window) {
    QList<QQuickItem*> all{window->contentItem()};
    for (qsizetype i = 0; i < all.size(); ++i) all << all.at(i)->childItems();
    return all;
}
QQuickItem* button(Harness& h, const QString& label) {
    for (auto* item : items(h.window)) if (item->property("variant").isValid() && item->property("text").toString() == label) return item;
    return nullptr;
}
QString sizeLabel(Harness& h) {
    static const QRegularExpression size("^\\d+ \u00d7 \\d+$");
    for (auto* item : items(h.window)) if (item->isVisible() && size.match(item->property("text").toString()).hasMatch()) return item->property("text").toString();
    return {};
}
bool ready(Harness& h, const QString& path) {
    return QTest::qWaitFor([&] { return h.viewer.isCurrentImage(path) && !h.viewer.loading() && !h.viewer.navigating(); }, kWait);
}
bool failed(Harness& h, const QString& path) {
    return QTest::qWaitFor([&] { return QFileInfo(h.viewer.filePath()) == QFileInfo(path) && !h.viewer.loading() && !h.viewer.imageReady() && !h.viewer.navigating(); }, kWait);
}
// Empty when the canvas shows the error for `path` with `reason`; otherwise what is wrong.
QString errorProblem(Harness& h, const QString& path, const QString& reason) {
    const QString name = QFileInfo(path).fileName(), detail = text(h, "previewStateDetail");
    if (!h.viewer.image().isNull() || !h.canvas()->image().isNull()) return "the previous picture is still there";
    if (!shown(h, "previewState")) return "no error state on the canvas; status: " + h.viewer.status();
    if (text(h, "previewStateTitle") != name) return "the error names " + text(h, "previewStateTitle");
    if (named(h.window, "previewStateTitle")->property("textFormat").toInt() != 0 || named(h.window, "previewStateDetail")->property("textFormat").toInt() != 0) return "not literal text";
    if (!detail.contains(reason)) return "the reason is: " + detail;
    if (detail.contains("alpha", Qt::CaseInsensitive)) return "the reason mentions the alpha: " + detail;
    if (!sizeLabel(h).isEmpty()) return "the size label shows " + sizeLabel(h);
    for (const auto* label : {"Fit", "Rotate"}) if (!button(h, label) || button(h, label)->isEnabled()) return QString("%1 is enabled").arg(label);
    for (const auto* id : {"fit", "actual", "zoom-in", "zoom-out", "rotate", "zoom-50", "zoom-200", "zoom-400", "hold-actual", "pan-left"}) {
        if (allowed(h, id)) return QString("the %1 key is allowed").arg(id);
        QVariant runnable, why; // the command search
        QMetaObject::invokeMethod(h.window, "routeAllows", Q_RETURN_ARG(QVariant, runnable), Q_ARG(QVariant, QString(id)));
        QMetaObject::invokeMethod(h.window, "routeBlockedReason", Q_RETURN_ARG(QVariant, why), Q_ARG(QVariant, QString(id)));
        if (runnable.toBool() || why.toString() != "No photo is shown") return QString("the command search offers %1: %2").arg(id, why.toString());
    }
    if (shown(h, "emptyState")) return "the welcome screen shows";
    return {};
}
#define VERIFY_ERROR(h, path, reason) do { QVERIFY2(failed(h, path), qPrintable(h.viewer.filePath() + " / " + h.viewer.status())); \
    QTRY_VERIFY2_WITH_TIMEOUT(errorProblem(h, path, reason).isEmpty(), qPrintable(errorProblem(h, path, reason)), 10000); } while (false)

struct Scope { // hides or refuses one file for as long as it lives
    QString path; bool active{};
#ifdef Q_OS_WIN
    HANDLE handle{INVALID_HANDLE_VALUE};
    explicit Scope(const QString& file) : path(file) {
        handle = CreateFileW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(path).utf16()), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        active = handle != INVALID_HANDLE_VALUE;
    }
    ~Scope() { if (active) CloseHandle(handle); }
#else
    explicit Scope(const QString& file) : path(file) { active = geteuid() != 0 && QFile::setPermissions(path, {}); }
    ~Scope() { if (active) QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner); }
#endif
};
// The decoder fixture, told per file what to do. Every start of it for a decode is recorded.
struct Worker {
    QTemporaryDir control;
    fs_watch::ControllerTestHooks hooks;
    struct Start { QString file; qint64 at; QPointer<QProcess> process; };
    QList<Start> starts;
    QElapsedTimer clock;
    Worker() {
        clock.start(); set("{}");
        hooks.baselineDeadlineMs = 60000; // decode after the watcher's first look, so a change made once the photo shows is seen as one
        hooks.decoderProgram = QCoreApplication::applicationDirPath() + "/fs_watch_decoder_fixture";
#ifdef Q_OS_WIN
        hooks.decoderProgram += ".exe";
#endif
        hooks.decoderArguments = {"--fixture-config", control.filePath("worker.json")};
        hooks.discover = [](int, std::stop_token) -> std::optional<std::filesystem::path> { return std::nullopt; };
        hooks.beforeNavigation = [held = held, entered = entered] {
            while (*held) { *entered = true; QThread::msleep(2); } // sleep-ok: test gate on the thread of the steps
        };
        hooks.workerStarted = [this](QProcess* process, const QString& purpose, const QString& file) {
            if (purpose == "decode") starts << Start{QFileInfo(file).fileName(), clock.elapsed(), process};
        };
    }
    std::shared_ptr<std::atomic_bool> held = std::make_shared<std::atomic_bool>(false), entered = std::make_shared<std::atomic_bool>(false); // hangs the folder work
    bool set(const QByteArray& files) { return write(control.filePath("worker.json"), "{\"files\":" + files + "}"); }
    QList<Start> of(const QString& name) const { QList<Start> found; for (const auto& start : starts) if (start.file == name) found << start; return found; }
};
struct HookScope {
    explicit HookScope(const fs_watch::ControllerTestHooks& hooks) { fs_watch::controllerTestHooks = &hooks; }
    ~HookScope() { fs_watch::controllerTestHooks = nullptr; }
};
using glancelot::detail::DecodeClient;
constexpr quint64 kMiB = 1024 * 1024, kGiB = 1024 * kMiB;
constexpr DecodeClient::MemoryFigures kBusyPc{16 * kGiB, 512 * kMiB, 8 * kGiB}; // little is free now, but Windows can make room
constexpr DecodeClient::MemoryFigures kFullPc{16 * kGiB, 256 * kMiB, 256 * kMiB}; // and here it can't
struct MemoryScope { // the figures the viewer sees instead of this PC's; declared after the window, whose first use clears them
    explicit MemoryScope(DecodeClient::MemoryFigures figures) { DecodeClient::testMemory = figures; }
    ~MemoryScope() { DecodeClient::testMemory.reset(); }
};
struct FiredTimers : QObject { // the one-shot timers that went off after 2 s, the first step of the retry pace
    QList<QPointer<QTimer>> found;
    FiredTimers() { qApp->installEventFilter(this); }
    bool eventFilter(QObject* object, QEvent* event) override {
        if (event->type() != QEvent::Timer) return false;
        if (auto* timer = qobject_cast<QTimer*>(object); timer && timer->isSingleShot() && timer->interval() == 2000 && !found.contains(timer)) found << timer;
        return false;
    }
    QTimer* waiting(int ms) const { // the only one that now waits this long
        QTimer* one = nullptr;
        for (const auto& timer : found) if (timer && timer->isActive() && timer->interval() == ms) { if (one) return nullptr; one = timer; }
        return one;
    }
};
// Everything a case can leave behind that a later one could see: the values of the window and of what it is made of.
using State = QMap<QString, QString>;
State stateOf(Harness& h) {
    static const QSet<QString> passing{ // paths, texts, the pointer, counters and measurements: they differ from one photo or moment to the next
        "window.pointerX", "window.pointerY", "window.activeFocusControl", "window.previewLoadingShown", "window.hudVisible", "window.monitorGeneration", "window.viewportSyncQueued", "window.x", "window.y",
        "viewer.status", "viewer.decodedCacheBytes", "viewer.decodedCacheCount", "viewer.isLastDecodeCacheHit", "viewer.activeIoJobs", "viewer.admittedIoBytes", "fileGrid.epoch",
        "canvas.zoom"}; // without a photo it means nothing, and each photo sets its own; the lock that would keep it is compared
    State state;
    const auto read = [&](const QString& of, QObject* object) {
        if (!object) { state[of] = "(none)"; return; }
        for (int i = object->metaObject()->propertyOffset() * (of != "window" && of != "message" && of != "deletes"); i < object->metaObject()->propertyCount(); ++i) {
            const auto property = object->metaObject()->property(i); const QString name = of + "." + property.name();
            QVariant value = property.read(object);
            if (value.metaType() == QMetaType::fromType<QJSValue>()) value = value.value<QJSValue>().toVariant();
            if (passing.contains(name) || value.metaType().flags().testFlag(QMetaType::PointerToQObject) || value.metaType() == QMetaType::fromType<QImage>()) continue;
            const auto json = QJsonDocument(QJsonArray{QJsonValue::fromVariant(value)}).toJson(QJsonDocument::Compact);
            state[name] = value.canConvert<QString>() ? value.toString() : QString::fromUtf8(json);
        }
    };
    read("window", h.window); read("viewer", &h.viewer); read("theme", &h.theme); read("layout", &h.layout); read("fileGrid", &h.fileGrid);
    read("canvas", h.canvas()); read("message", named(h.window, "changedPhotoNotice")); read("deletes", h.object("deleteFlow"));
    auto* focus = h.window->activeFocusItem(); state["focus"] = focus ? focus->objectName() : QString();
    state["scroll"] = named(h.window, "changedPhotoScroller")->property("contentY").toString();
    return state;
}
QString difference(const State& expected, const State& found) {
    QStringList changed;
    for (auto it = expected.begin(); it != expected.end(); ++it) if (found.value(it.key()) != it.value()) changed << QString("%1: %2, was %3").arg(it.key(), found.value(it.key()).left(80), it.value().left(80));
    return changed.join("; ");
}
// One window for many cases, with the real decoder or with the fixture. It rests on an empty folder between them.
struct Shared {
    QTemporaryDir config, rest;
    Worker worker;
    fs_watch::ControllerTestHooks hooks; // the real decoder
    bool deferred{}; // the listing stays as it was
    std::unique_ptr<Harness> h;
    State fresh;
    QString mode; // the theme mode it starts with
    QString left; // what the last reset did not put back; empty when the window is as new
    explicit Shared(bool fixture) {
        qputenv("GLANCELOT_CONFIG_DIR", config.path().toUtf8());
        auto& used = fixture ? worker.hooks : hooks; used.deferReconciliation = [this] { return deferred; };
        HookScope scope(used); glancelot::drive_look::testStuckMs = fixture ? 60000 : 0; h = std::make_unique<Harness>(); // folder work that hangs isn't passed
        if (!h->window) { left = "no window"; return; }
        mode = h->theme.property("mode").toString(); activate(*h);
        left = reset() ? QString() : "the new window does not come to rest"; fresh = stateOf(*h);
    }
    ~Shared() { *worker.held = false; }
    void plainView() { // everything about the view, whatever the photo
        h->window->showNormal(); h->window->resize(1180, 780);
        h->viewer.trigger("view-preview"); h->viewer.setTextScale(1); h->viewer.setHighContrast(false); h->viewer.setFilmstripVisible(true); h->theme.setMode(mode);
        for (const auto* name : {"failurePath", "failureStatus"}) h->window->setProperty(name, QString());
        h->window->setProperty("previewSource", "opened"); h->window->setProperty("keptZoom", 0.0); h->window->setProperty("wheelRemainder", 0.0); h->window->setProperty("focusedPane", "grid");
        focusCanvas(*h); QMetaObject::invokeMethod(h->window, "wakeHud");
    }
    bool reset() { // back to the state of a new window
        activate(*h); deferred = false; *worker.held = false; *worker.entered = false; DecodeClient::testMemory.reset(); worker.set("{}");
        auto& scheduler = glancelot::IoScheduler::instance(); scheduler.setMemoryLimit(DecodeClient::kMaxPixelBytes);
        h->viewer.setBoundaryMode("stop"); h->canvas()->setZoomLock(false); h->fileGrid.clearFilter();
        h->object("deleteFlow")->setProperty("noticeText", QString()); h->object("deleteFlow")->setProperty("noticeKind", "info");
        h->viewer.navigateDirectory(rest.path());
        const bool resting = QTest::qWaitFor([&] { return h->viewer.filePath().isEmpty() && !h->viewer.navigating() && !h->viewer.loading() && QFileInfo(h->viewer.directory()) == QFileInfo(rest.path())
            && QFileInfo(h->fileGrid.directory()) == QFileInfo(rest.path()) && !h->fileGrid.loading(); }, kWait);
        plainView(); for (const auto* name : {"changedPath", "changedStatus"}) h->window->setProperty(name, QString());
        worker.starts.clear();
        return resting;
    }
    void leave() {
        if (!reset()) { left = "the window does not come to rest"; return; }
        const auto problem = [&] { return difference(fresh, stateOf(*h)); };
        QTest::qWaitFor([&] { return problem().isEmpty(); }, 10000);
        left = problem();
    }
};
std::unique_ptr<Shared>& sharedWindow(bool fixture) { static std::unique_ptr<Shared> windows[2]; return windows[fixture]; }
std::unique_ptr<QObject> here; // the context of a case's connections
struct Use { // of a shared window by one case; declared after its media, so the photo is left before they go
    Shared* shared; QString problem; QByteArray before = qgetenv("GLANCELOT_CONFIG_DIR");
    explicit Use(bool fixture) {
        auto& window = sharedWindow(fixture); if (!window) window = std::make_unique<Shared>(fixture);
        shared = window.get(); qputenv("GLANCELOT_CONFIG_DIR", shared->config.path().toUtf8());
        problem = shared->left; if (!problem.isEmpty() && shared->h->window) shared->leave(); // told once, not by every later case
        if (shared->h->window) shared->h->window->show(); // hidden by a case that needs no other window on the screen
        if (problem.isEmpty() && !activate(*shared->h)) problem = "the window is not active";
    }
    ~Use() {
        here.reset(); // first: what the connections capture is gone already
        if (shared->h->window) shared->leave();
        qputenv("GLANCELOT_CONFIG_DIR", before);
    }
};
#define WINDOW(h, fixture) Use use(fixture); QVERIFY2(use.problem.isEmpty(), qPrintable("left by an earlier case: " + use.problem)); Harness& h = *use.shared->h
#define PHOTO_WINDOW(h) WINDOW(h, false)
#define FIXTURE_WINDOW(h) WINDOW(h, true); Worker& worker = use.shared->worker
} // namespace

class FailedOpenUiTests : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> config;
    struct Standing { // the changed photo with its message, for all rows of one table: raising it takes over three seconds
        Folder folder{"p2.png", encoded(plain({640, 400}, Qt::green), "PNG")}; Use use{true}; State rested;
    };
    std::unique_ptr<Standing> standing;
    static bool start(Harness& h, const Folder& folder, int fileCount = 3) {
        h.viewer.setBoundaryMode("stop");
        h.viewer.open(folder.good(1));
        return ready(h, folder.good(1)) && QTest::qWaitFor([&] { return h.viewer.fileCount() == fileCount; }, kWait) && activate(h);
    }
    static bool barsHidden(Harness& h, bool soon = false) { // the bars stay while the pointer is over them
        QList<QObject*> timers; // `soon` shortens the 2.4 s, for cases that are not about them
        if (soon) for (auto* object : h.window->findChildren<QObject*>()) if (object->property("interval").toInt() == 2400) { timers << object; object->setProperty("interval", 50); }
        const auto restore = qScopeGuard([&] { for (auto* timer : timers) timer->setProperty("interval", 2400); });
        const QPoint middle(h.window->width() / 2, h.window->height() / 2);
        QTest::mouseMove(h.window, middle + QPoint(9, 9)); QTest::mouseMove(h.window, middle); // a new window ignores an unmoved pointer
        return QTest::qWaitFor([&] { return !flag(h, "hudVisible"); }, kWait); }
    // Shows p2.png with the fixture, then changes the file so that its re-read gets `config`.
    static bool changeShown(Harness& h, const Folder& folder, Worker& worker, const QByteArray& config) {
        h.viewer.open(folder.bad);
        static int change = 0;
        return ready(h, folder.bad) && worker.set(config) && write(folder.bad, "changed on disk " + QByteArray(++change, '.'));
    }
    static bool refused(Harness& h) { return QTest::qWaitFor([&] { return !h.viewer.loading() && !h.viewer.imageReady(); }, kWait); }
    static QObject* fileDialog(Harness& h) {
        for (auto* object : h.window->findChildren<QObject*>()) if (QByteArray(object->metaObject()->className()).contains("FileDialog")) return object;
        return nullptr;
    }
    static bool shot(Harness& h, const QString& name) {
        const QString folder = qEnvironmentVariable("GLANCELOT_FAILED_OPEN_EVIDENCE");
        return folder.isEmpty() || h.window->grabWindow().save(QDir(folder).filePath(name + ".png"));
    }
private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Basic");
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
    }
    void init() { config = std::make_unique<QTemporaryDir>(); qputenv("GLANCELOT_CONFIG_DIR", config->path().toUtf8());
        if (qstrcmp(QTest::currentTestFunction(), "theChangedMessageFits")) standing.reset(); // before the next line, as it ends connections
        here = std::make_unique<QObject>(); }
    void cleanup() { here.reset(); config.reset(); }
    void cleanupTestCase() { standing.reset(); sharedWindow(false).reset(); sharedWindow(true).reset(); }

    void stepOntoABadFile_data() {
        QTest::addColumn<QString>("name"); QTest::addColumn<QByteArray>("bytes"); QTest::addColumn<QString>("reason");
        const QByteArray png = encoded(noise({200, 150}, 1), "PNG"), jpeg = encoded(noise({200, 150}, 2), "JPG");
        QTest::newRow("empty") << "p2.png" << QByteArray() << "This file is empty";
        QTest::newRow("png cut short") << "p2.png" << png.left(png.size() / 2) << "its file ends too early";
        QTest::newRow("jpeg cut in its header") << "p2.jpg" << jpeg.left(24) << "its size can't be read";
        QTest::newRow("jpeg too wide") << "p2.jpg" << jpegSized(60000, 40000) << "32,768 pixels";
        QTest::newRow("jpeg too many pixels") << "p2.jpg" << jpegSized(20000, 20000) << "too large";
        QTest::newRow("renamed text file") << "p2.png" << QByteArray("just some notes, not a picture") << "wrong extension";
        QTest::newRow("odd name") << kOddName << QByteArray() << "This file is empty";
    }
    void stepOntoABadFile() {
        QFETCH(QString, name); QFETCH(QByteArray, bytes); QFETCH(QString, reason);
        Folder folder(name, bytes);
        PHOTO_WINDOW(h); QVERIFY(start(h, folder)); focusCanvas(h);
        QVERIFY(!sizeLabel(h).isEmpty()); QVERIFY(button(h, "Fit")->isEnabled()); QVERIFY(allowed(h, "hold-actual"));
        QSignalSpy pictures(&h.viewer, &ViewerController::imageChanged);
        QTest::keyClick(h.window, Qt::Key_Right);
        VERIFY_ERROR(h, folder.bad, reason);
        QVERIFY(flag(h, "hudVisible"));
        QVERIFY2(!shown(h, "statusToast"), "the pill repeats the error");
        QVERIFY(barsHidden(h, true)); // the error does not hide with the bars
        QCOMPARE(errorProblem(h, folder.bad, reason), QString());
        QVERIFY(shot(h, QString("photo-") + QTest::currentDataTag()));
        // Recovery, and the red photo never comes back on the way.
        bool flashed = false;
        const auto watch = connect(h.canvas(), &ImageCanvas::imageChanged, this, [&] { flashed |= !h.canvas()->image().isNull() && h.canvas()->image().size() == QSize(640, 480); });
        QTest::keyClick(h.window, Qt::Key_Right);
        QVERIFY(ready(h, folder.good(3))); disconnect(watch);
        QVERIFY(!flashed); QVERIFY(!shown(h, "previewState")); QCOMPARE(h.canvas()->image().size(), QSize(800, 600));
        QCOMPARE(sizeLabel(h), QString("800 \u00d7 600")); QVERIFY(button(h, "Fit")->isEnabled()); QVERIFY(allowed(h, "rotate"));
    }
    void aJpegCutInItsPixelsNeverShowsThePreviousPhoto() { // Qt's reader may still return the part that arrived
        const QByteArray jpeg = encoded(noise({200, 150}, 4), "JPG");
        Folder folder("p2.jpg", jpeg.left(jpeg.size() / 2));
        PHOTO_WINDOW(h); QVERIFY(start(h, folder)); h.viewer.next();
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(h.viewer.filePath()) == QFileInfo(folder.bad) && !h.viewer.loading() && !h.viewer.navigating(), kWait);
        qInfo("half a JPEG: %s", h.viewer.imageReady() ? "opens with the part that arrived" : "refused");
        if (h.viewer.imageReady()) QCOMPARE(h.canvas()->image().size(), QSize(200, 150));
        else VERIFY_ERROR(h, folder.bad, "damaged or incomplete");
    }
    void failsWhileTheBarsAreHidden() {
        Folder folder("p2.png", {});
        PHOTO_WINDOW(h); QVERIFY(start(h, folder)); QVERIFY(barsHidden(h));
        h.viewer.next(); // the controller's own step, so nothing wakes the bars
        VERIFY_ERROR(h, folder.bad, "This file is empty");
        QVERIFY(!flag(h, "hudVisible"));
    }
    void aLaterNoteDoesNotReplaceTheReason() {
        Folder folder("p2.png", {});
        PHOTO_WINDOW(h); QVERIFY(start(h, folder)); h.viewer.next();
        VERIFY_ERROR(h, folder.bad, "This file is empty");
        QVERIFY(h.viewer.copyFilePath()); QMetaObject::invokeMethod(h.window, "wakeHud");
        QCOMPARE(h.viewer.status(), QString("Copied path to clipboard."));
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "statusToast"), 10000); // the note still has the pill
        QCOMPARE(errorProblem(h, folder.bad, "This file is empty"), QString());
        QVERIFY(!h.viewer.copyImageBitmap()); // and never the previous photo
    }
    void deletedAfterTheListing() {
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        PHOTO_WINDOW(h); use.shared->deferred = true; QVERIFY(start(h, folder));
        QVERIFY(QFile::remove(folder.bad));
        h.viewer.open(folder.bad);
        VERIFY_ERROR(h, folder.bad, "no longer there");
        QVERIFY(shot(h, "photo-gone"));
    }
    void notAllowedToRead() {
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        PHOTO_WINDOW(h); QVERIFY(start(h, folder));
        {
            Scope locked(folder.bad); if (!locked.active) QSKIP("this account can read every file");
            h.viewer.next();
            VERIFY_ERROR(h, folder.bad, "Check that");
        }
        h.viewer.open(folder.bad); QVERIFY(ready(h, folder.bad)); QVERIFY(!shown(h, "previewState")); // opening it again works
    }
    void theLargestPhotoOpensBesideAThumbnail() { // both count against the 256 MiB of reads that may run at once
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        FIXTURE_WINDOW(h); const MemoryScope memory(kBusyPc); // enough for the photo itself
        QVERIFY(start(h, folder)); QVERIFY(worker.set(R"({"p2.png":{"width":8192,"height":8192}})"));
        auto& scheduler = glancelot::IoScheduler::instance(); QCOMPARE(scheduler.memoryLimit(), qint64(DecodeClient::kMaxPixelBytes));
        QTRY_COMPARE_WITH_TIMEOUT(scheduler.activeJobCount(), 0, 10000);
        QStringList told; connect(&h.viewer, &ViewerController::viewCommand, here.get(), [&](const QString& id) { if (id.endsWith("-failed")) told << id + ": " + h.viewer.status(); });
        const auto thumbnail = glancelot::allocateIoJobId(); const auto restore = qScopeGuard([&] { scheduler.release(thumbnail); });
        QVERIFY(scheduler.tryAdmit(thumbnail, glancelot::JobPriority::Thumbnail, 256 * 256 * 4, folder.good(1)));
        h.viewer.next();
        QTRY_VERIFY2_WITH_TIMEOUT((h.viewer.isCurrentImage(folder.bad) && h.viewer.imageReady()) || !told.isEmpty(), qPrintable(h.viewer.status()), kWait);
        QCOMPARE(told, QStringList()); QVERIFY(!shown(h, "previewState"));
        QCOMPARE(h.canvas()->image().size(), QSize(8192, 8192));
    }
    void largePhotosOpenReloadAndFollowEachOther_data() {
        QTest::addColumn<QSize>("size");
        QTest::newRow("48 MP") << QSize(8000, 6000); QTest::newRow("60 MP") << QSize(10000, 6000);
        QTest::newRow("67 MP, the largest") << QSize(8192, 8192);
    }
    void largePhotosOpenReloadAndFollowEachOther() { // the real decoder, on a PC with little memory free at this moment
        QFETCH(QSize, size);
        const auto photo = [&](int colour) { QImage image(size, QImage::Format_Mono); image.setColorTable({qRgb(255, 0, 0), qRgb(0, 0, 255)}); image.fill(colour); return encoded(image, "PNG"); };
        Folder folder("p2.png", photo(0)); QVERIFY(write(folder.good(3), photo(1)));
        PHOTO_WINDOW(h); const MemoryScope memory(kBusyPc); QVERIFY(start(h, folder));
        QStringList refusals; connect(&h.viewer, &ViewerController::viewCommand, here.get(), [&](const QString& id) { if (id.endsWith("-failed")) refusals << id + ": " + h.viewer.status(); });
        const auto shows = [&](const QColor& colour) { return h.viewer.imageReady() && h.canvas()->image().size() == size && h.canvas()->image().pixelColor(5, 5) == colour; };
        h.viewer.next(); QTRY_VERIFY2_WITH_TIMEOUT(shows(Qt::red), qPrintable(h.viewer.status()), 30000);
        QVERIFY(write(folder.bad, photo(1))); // saved again, with the old version still on screen
        QTRY_VERIFY2_WITH_TIMEOUT(shows(Qt::blue), qPrintable(h.viewer.status()), 30000);
        QVERIFY(write(folder.good(3), photo(0)));
        h.viewer.next(); QTRY_VERIFY2_WITH_TIMEOUT(shows(Qt::red) && h.viewer.isCurrentImage(folder.good(3)), qPrintable(h.viewer.status()), 30000);
        QCOMPARE(refusals.join(" | "), QString()); // so that a failure tells which message it was
    }
    void aPhotoWaitsForTheDecoderBeforeIt_data() {
        QTest::addColumn<QString>("then");
        for (const char* then : {"it ends", "it hangs", "another photo"}) QTest::newRow(then) << then;
    }
    // The photo is opened again while its decoder still runs, as when the watcher's first look comes late. The stopped process
    // seems alive until the test says so. Both together need more than the 256 MiB of reads that may run at once.
    void aPhotoWaitsForTheDecoderBeforeIt() {
        QFETCH(QString, then);
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        FIXTURE_WINDOW(h); const MemoryScope memory(kBusyPc); QVERIFY(start(h, folder));
        QVERIFY(worker.set(R"({"p2.png":{"width":8000,"height":6000}})"));
        auto& scheduler = glancelot::IoScheduler::instance(); QTRY_COMPARE_WITH_TIMEOUT(scheduler.activeJobCount(), 0, 10000);
        QStringList refusals; connect(&h.viewer, &ViewerController::viewCommand, here.get(), [&](const QString& id) { if (id.endsWith("-failed")) refusals << id + ": " + h.viewer.status(); });
        QPointer<QProcess> first; bool again = false;
        const auto end = [&] { if (!first || !first->signalsBlocked()) return; first->blockSignals(false); emit first->finished(9, QProcess::CrashExit); };
        const auto restore = qScopeGuard(end);
        connect(&h.viewer, &ViewerController::imageChanged, here.get(), [&] {
            if (again || !h.viewer.imageReady() || worker.of("p2.png").isEmpty()) return;
            again = true; first = worker.of("p2.png").last().process; first->blockSignals(true);
            h.viewer.open(folder.bad);
        });
        QSignalSpy refused(&scheduler, &glancelot::IoScheduler::admissionThrottled);
        h.viewer.open(folder.bad);
        QTRY_VERIFY_WITH_TIMEOUT(first && worker.of("p2.png").size() == 2 && refused.count() > 0, kWait);
        QCOMPARE(refusals.join(" | "), QString()); QVERIFY(h.viewer.loading());
        auto* limit = h.viewer.findChild<QTimer*>("endingWait"); QVERIFY(limit && limit->isActive());
        const auto second = worker.of("p2.png").last().process; // the one that was refused is stopped
        QTRY_VERIFY_WITH_TIMEOUT(!second || second->state() == QProcess::NotRunning, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!first || first->state() == QProcess::NotRunning, 10000); QVERIFY(first);
        if (then == "it hangs") { VERIFY_ERROR(h, folder.bad, "enough free memory"); QCOMPARE(refusals.size(), 1); } // told after a while
        if (then == "another photo") {
            h.viewer.open(folder.good(3)); QVERIFY(!limit->isActive()); // its time is not the next photo's
            QVERIFY(ready(h, folder.good(3))); QVERIFY(h.viewer.imageReady());
            end(); QTRY_COMPARE_WITH_TIMEOUT(scheduler.activeJobCount(), 0, 10000);
            QVERIFY(h.viewer.isCurrentImage(folder.good(3))); QCOMPARE(worker.of("p2.png").size(), 2); // nobody waits any more
        } else {
            end();
            QTRY_VERIFY2_WITH_TIMEOUT(h.viewer.imageReady() && h.canvas()->image().size() == QSize(8000, 6000), qPrintable(h.viewer.status()), kWait); // by itself
        }
        QCOMPARE(refusals.size(), then == "it hangs" ? 1 : 0); QVERIFY(!shown(h, "previewState"));
        QVERIFY(!limit->isActive()); // or it would report an error over the photo that has opened
        QTRY_COMPARE_WITH_TIMEOUT(scheduler.admittedBytes(), qint64(0), 10000); // no share is left behind
    }
    void aSmallDecoderThatHangsHoldsNothingUp_data() {
        QTest::addColumn<bool>("room");
        QTest::newRow("room when the large one ends") << true; QTest::newRow("no room, because of another large job") << false;
    }
    // p3's decoder hangs, but its few bytes are not what p2 waits for. The 5 s must not run out in either case.
    void aSmallDecoderThatHangsHoldsNothingUp() {
        QFETCH(bool, room);
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        FIXTURE_WINDOW(h); const MemoryScope memory(kBusyPc); QVERIFY(start(h, folder));
        const QString large = room ? R"("width":8000,"height":6000)" : R"("width":8192,"height":8192)";
        QVERIFY(worker.set(QString(R"({"p3.png":{"decodeDelayMs":60000},"p2.png":{%1}})").arg(large).toUtf8()));
        auto& scheduler = glancelot::IoScheduler::instance(); QTRY_COMPARE_WITH_TIMEOUT(scheduler.activeJobCount(), 0, 10000);
        QStringList told; connect(&h.viewer, &ViewerController::viewCommand, here.get(), [&](const QString& id) { if (id.endsWith("-failed")) told << id; });
        QList<QPointer<QProcess>> hung;
        const auto end = [](const QPointer<QProcess>& process) { if (process && process->signalsBlocked()) { process->blockSignals(false); emit process->finished(9, QProcess::CrashExit); } };
        const auto restore = qScopeGuard([&] { for (const auto& process : hung) end(process); });
        const auto hang = [&](const QString& name) { hung << worker.of(name).last().process; hung.last()->blockSignals(true); };
        const auto starts = worker.of("p3.png").size();
        h.viewer.open(folder.good(3));
        QTRY_VERIFY2_WITH_TIMEOUT(worker.of("p3.png").size() > starts && scheduler.admittedBytes() > 0, qPrintable(QString("%1 of p3's decoders, %2 bytes, %3").arg(worker.of("p3.png").size() - starts).arg(scheduler.admittedBytes()).arg(h.viewer.status())), kWait);
        hang("p3.png");
        auto* limit = h.viewer.findChild<QTimer*>("endingWait"); QVERIFY(limit); QSignalSpy ranOut(limit, &QTimer::timeout);
        const auto thumbnail = glancelot::allocateIoJobId(); const auto release = qScopeGuard([&] { scheduler.release(thumbnail); });
        if (!room) {
            QVERIFY(scheduler.tryAdmit(thumbnail, glancelot::JobPriority::Thumbnail, 64 << 20, folder.good(1)));
            h.viewer.open(folder.bad);
            QTRY_VERIFY_WITH_TIMEOUT(limit->isActive(), kWait);
            scheduler.release(thumbnail); // p3's share doesn't matter
            QTRY_VERIFY2_WITH_TIMEOUT(h.viewer.isCurrentImage(folder.bad) && h.viewer.imageReady() && !h.viewer.loading(), qPrintable(h.viewer.status()), kWait);
            QCOMPARE(ranOut.count(), 0); QCOMPARE(told, QStringList()); return;
        }
        QSignalSpy refused(&scheduler, &glancelot::IoScheduler::admissionThrottled); bool again = false;
        connect(&h.viewer, &ViewerController::imageChanged, here.get(), [&] {
            if (again || !h.viewer.imageReady() || worker.of("p2.png").isEmpty()) return;
            again = true; hang("p2.png"); h.viewer.open(folder.bad);
        });
        h.viewer.open(folder.bad);
        QTRY_VERIFY_WITH_TIMEOUT(refused.count() > 0 && limit->isActive(), kWait);
        end(hung.last());
        QTRY_VERIFY2_WITH_TIMEOUT(h.viewer.isCurrentImage(folder.bad) && h.viewer.imageReady() && !h.viewer.loading(), qPrintable(h.viewer.status()), kWait);
        QVERIFY(hung.first() && hung.first()->signalsBlocked()); // which still hangs
        QCOMPARE(ranOut.count(), 0); QCOMPARE(told, QStringList()); QVERIFY(!limit->isActive()); QCOMPARE(worker.of("p2.png").size(), 3);
    }
    void aPhotoWaitsForTheNeighbourThatWasStopped() { // the controller alone; the neighbour is in the next folder
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        QVERIFY(QDir(folder.dir.path()).mkdir("next")); const QString next = folder.path("next/z.png"); QVERIFY(plain({64, 48}, Qt::blue).save(next));
        Worker worker; QVERIFY(worker.set(R"({"z.png":{"width":8000,"height":6000,"decodeDelayMs":60000},"p2.png":{"width":8000,"height":6000}})"));
        worker.hooks.discover = [next](int, std::stop_token) { return std::optional<std::filesystem::path>(next.toStdU16String()); };
        QPointer<QProcess> neighbour; const auto record = worker.hooks.workerStarted;
        worker.hooks.workerStarted = [&](QProcess* process, const QString& purpose, const QString& file) { if (purpose == "prefetch" && !neighbour) neighbour = process; record(process, purpose, file); };
        const MemoryScope memory({64 * kGiB, 48 * kGiB, 48 * kGiB});
        HookScope scope(worker.hooks); ViewerController viewer; viewer.setBoundaryMode("continue");
        QStringList told; connect(&viewer, &ViewerController::viewCommand, &viewer, [&](const QString& id) { if (id.endsWith("-failed")) told << id + ": " + viewer.status(); });
        auto& scheduler = glancelot::IoScheduler::instance();
        viewer.open(folder.good(1));
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady() && neighbour && scheduler.admittedBytes() >= qint64(8000) * 6000 * 4, kWait);
        neighbour->blockSignals(true);
        const auto end = [&] { if (neighbour && neighbour->signalsBlocked()) { neighbour->blockSignals(false); emit neighbour->finished(9, QProcess::CrashExit); } };
        const auto restore = qScopeGuard(end);
        QSignalSpy refused(&scheduler, &glancelot::IoScheduler::admissionThrottled);
        viewer.open(folder.bad);
        QTRY_VERIFY_WITH_TIMEOUT(refused.count() > 0, kWait);
        QCOMPARE(told, QStringList()); QVERIFY(viewer.loading());
        end();
        QTRY_VERIFY2_WITH_TIMEOUT(viewer.isCurrentImage(folder.bad) && viewer.imageReady() && !viewer.loading(), qPrintable(viewer.status()), kWait);
        QCOMPARE(told, QStringList()); QCOMPARE(viewer.image().size(), QSize(8000, 6000));
    }
    void theLargestPhotoNeedsExactlyTheWholeAllowance() { // after another one of that size: 5 x 256 MiB
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        constexpr quint64 whole = 1280 * kMiB;
        static_assert(DecodeClient::kOpenAllowance == whole);
        FIXTURE_WINDOW(h); const MemoryScope memory({4 * whole - 4, 0, 64 * kGiB}); // a quarter of it is one byte short
        QVERIFY(start(h, folder));
        QVERIFY(worker.set(R"({"p2.png":{"width":8192,"height":8192},"p3.png":{"width":8192,"height":8192}})"));
        h.viewer.next(); QTRY_VERIFY2_WITH_TIMEOUT(h.viewer.imageReady() && h.canvas()->image().size() == QSize(8192, 8192), qPrintable(h.viewer.status()), 30000);
        h.viewer.next(); QVERIFY(failed(h, folder.good(3))); QVERIFY2(h.viewer.status().contains("enough free memory"), qPrintable(h.viewer.status()));
        DecodeClient::testMemory = DecodeClient::MemoryFigures{4 * whole, 0, 64 * kGiB};
        h.viewer.open(folder.bad); QTRY_VERIFY2_WITH_TIMEOUT(h.viewer.isCurrentImage(folder.bad) && h.viewer.imageReady(), qPrintable(h.viewer.status()), 30000);
        h.viewer.next(); QTRY_VERIFY2_WITH_TIMEOUT(!h.viewer.loading() && !h.viewer.navigating() && h.viewer.isCurrentImage(folder.good(3)) && h.viewer.imageReady(), qPrintable(h.viewer.status()), 30000);
    }
    void aRealShortageIsToldAndEndsByItself_data() {
        QTest::addColumn<bool>("reload");
        QTest::newRow("open") << false; QTest::newRow("reload") << true;
    }
    void aRealShortageIsToldAndEndsByItself() {
        QFETCH(bool, reload);
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        const QByteArray large = R"({"p2.png":{"width":8000,"height":6000,"color":"blue"}})";
        FIXTURE_WINDOW(h); const MemoryScope memory(kBusyPc); QVERIFY(start(h, folder));
        if (reload) { h.viewer.open(folder.bad); QVERIFY(ready(h, folder.bad)); QVERIFY(h.viewer.imageReady()); }
        QStringList told; int blinks = 0;
        connect(&h.viewer, &ViewerController::viewCommand, here.get(), [&](const QString& id) { if (id.endsWith("-failed")) told << id; });
        DecodeClient::testMemory = kFullPc; QVERIFY(worker.set(large));
        if (reload) { QVERIFY(write(folder.bad, "changed on disk")); QTRY_VERIFY_WITH_TIMEOUT(shown(h, "changedPhotoNotice"), kWait); }
        else { h.viewer.open(folder.bad); VERIFY_ERROR(h, folder.bad, "enough free memory"); }
        auto* message = named(h.window, reload ? "changedPhotoNotice" : "previewState");
        QVERIFY2(text(h, reload ? "changedPhotoText" : "previewStateDetail").contains("Close other programs, and it will open by itself."), "the message doesn't say what happens next");
        connect(message, &QQuickItem::visibleChanged, here.get(), [&] { if (!h.viewer.imageReady()) ++blinks; });
        const auto before = worker.of("p2.png").size();
        QTRY_VERIFY_WITH_TIMEOUT(worker.of("p2.png").size() >= before + 1 && !h.viewer.imageReady(), 20000); // it is tried again while there is no room
        const QPointer<QProcess> second = worker.of("p2.png").last().process; QTRY_VERIFY_WITH_TIMEOUT(!second || second->state() == QProcess::NotRunning, 10000); // and refused again
        QTRY_COMPARE_WITH_TIMEOUT(told, QStringList{reload ? "reload-failed" : "open-failed"}, 1000 * 10); QVERIFY(message->isVisible());
        DecodeClient::testMemory = kBusyPc;
        QTRY_COMPARE_WITH_TIMEOUT(h.canvas()->image().size(), QSize(8000, 6000), 30000);
        QVERIFY(h.viewer.imageReady()); QVERIFY(!message->isVisible()); QCOMPARE(told.size(), 1); QCOMPARE(blinks, 0);
    }
    void eachRefusedPhotoStartsItsOwnRetries() { // the retry timer is read and set off by hand, so only the first 2 s are real
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        FIXTURE_WINDOW(h); if (auto& other = sharedWindow(false); other && other->h->window) other->h->window->hide(); // no other window may count as seen
        const MemoryScope memory(kFullPc); QVERIFY(start(h, folder));
        QVERIFY(worker.set(R"({"p2.png":{"width":8000,"height":6000},"p3.png":{"width":8000,"height":6000}})"));
        const FiredTimers fired; QTimer* retry = nullptr;
        h.viewer.open(folder.bad); VERIFY_ERROR(h, folder.bad, "enough free memory");
        QTRY_VERIFY_WITH_TIMEOUT((retry = fired.waiting(5000)), 20000); // refused again after 2 s: the next step of the pace
        int first = -1; // the delay at the moment the next photo's refusal is told
        connect(&h.viewer, &ViewerController::viewCommand, here.get(), [&](const QString& id) { if (id == "open-failed") first = retry->isActive() ? retry->interval() : -2; });
        h.viewer.open(folder.good(3)); VERIFY_ERROR(h, folder.good(3), "enough free memory");
        QCOMPARE(first, 2000);
        DecodeClient::testMemory = kBusyPc; // from here on a read would succeed
        for (const bool minimised : {false, true}) {
            if (minimised) { h.window->showMinimized(); QVERIFY(h.window->isVisible()); } else h.window->hide();
            QTRY_VERIFY_WITH_TIMEOUT(retry->isActive(), 10000); // a read that had begun is over
            const auto before = worker.of("p3.png").size();
            retry->start(0);
            QTRY_VERIFY_WITH_TIMEOUT(worker.of("p3.png").size() > before || (retry->isActive() && retry->interval() == 2000), 10000);
            QVERIFY2(worker.of("p3.png").size() == before && !h.viewer.imageReady(), minimised ? "read while minimised" : "read while hidden");
        }
        h.window->showNormal(); retry->start(0);
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.isCurrentImage(folder.good(3)) && h.viewer.imageReady(), kWait);
    }
    void prefetchingKeepsTheSmallerAllowance_data() {
        QTest::addColumn<bool>("ample");
        QTest::newRow("little free memory") << false; QTest::newRow("ample memory") << true;
    }
    void prefetchingKeepsTheSmallerAllowance() { // the controller alone; the neighbour is in the next folder
        QFETCH(bool, ample);
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        QVERIFY(QDir(folder.dir.path()).mkdir("next")); const QString next = folder.path("next/z.png"); QVERIFY(plain({64, 48}, Qt::blue).save(next));
        Worker worker; QVERIFY(worker.set(R"({"z.png":{"width":4000,"height":3000}})"));
        worker.hooks.discover = [next](int, std::stop_token) { return std::optional<std::filesystem::path>(next.toStdU16String()); };
        bool begun = false; QPointer<QProcess> prefetch;
        worker.hooks.workerStarted = [&](QProcess* process, const QString& purpose, const QString&) { if (purpose == "prefetch") { begun = true; prefetch = process; } };
        const MemoryScope memory({16 * kGiB, ample ? 8 * kGiB : 200 * kMiB, 8 * kGiB}); // an opened photo of this size has room in both
        HookScope scope(worker.hooks); ViewerController viewer; viewer.setBoundaryMode("continue"); viewer.open(folder.good(1));
        QTRY_VERIFY_WITH_TIMEOUT(viewer.imageReady() && !viewer.loading(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(begun && (!prefetch || prefetch->state() == QProcess::NotRunning), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(glancelot::IoScheduler::instance().activeJobCount(), 0, 10000);
        QCOMPARE(viewer.decodedCacheCount(), ample ? 2 : 1);
    }
    void unlistedExtensionAsTheFirstOpen() {
        QTemporaryDir dir; const QString file = dir.filePath("notes.txt"); QVERIFY(write(file, "just some notes"));
        Harness h; QVERIFY(h.window); QVERIFY(activate(h));
        h.viewer.open(file); // the command line's route
        VERIFY_ERROR(h, file, "can't open this type of file");
        QCOMPARE(h.viewer.fileCount(), 0);
    }
    void openedByDialogAndDrop() {
        Folder folder("p2.png", {});
        PHOTO_WINDOW(h); QVERIFY(start(h, folder));
        auto* dialog = fileDialog(h); QVERIFY(dialog);
        QVERIFY(dialog->setProperty("selectedFile", QUrl::fromLocalFile(folder.bad)));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accepted"));
        VERIFY_ERROR(h, folder.bad, "This file is empty");
        h.viewer.open(folder.good(3)); QVERIFY(ready(h, folder.good(3)));
        QMimeData mime; mime.setUrls({QUrl::fromLocalFile(folder.bad)});
        const QPoint at(h.window->width() / 2, h.window->height() / 2);
        QDragEnterEvent enter(at, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier); QCoreApplication::sendEvent(h.window, &enter);
        QDropEvent drop(QPointF(at), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier); QCoreApplication::sendEvent(h.window, &drop);
        VERIFY_ERROR(h, folder.bad, "This file is empty");
    }
    void failedBeforeTheWindowLoaded() {
        Folder folder("p2.png", {});
        fs_watch::ControllerTestHooks hooks; hooks.deferReconciliation = [] { return true; };
        hooks.baselineDeadlineMs = 60000; // the decode waits for the first look at the file, so nothing announces the failure again
        HookScope scope(hooks);
        Harness h; QVERIFY(h.window); QVERIFY(start(h, folder)); h.viewer.next(); QVERIFY(failed(h, folder.bad));
        h.engine.load(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Main.qml")));
        auto* second = qobject_cast<QQuickWindow*>(h.engine.rootObjects().last()); QVERIFY(second && second != h.window);
        QTRY_VERIFY_WITH_TIMEOUT(named(second, "previewState")->isVisible(), 10000);
        const auto detail = [&] { return named(second, "previewStateDetail")->property("text").toString(); };
        QTRY_VERIFY2_WITH_TIMEOUT(detail().contains("This file is empty"), qPrintable(detail()), 10000);
    }
    void moveOnByWheelAndFilmstrip() {
        Folder folder("p2.png", {});
        PHOTO_WINDOW(h); h.viewer.setFilmstripVisible(true); QVERIFY(start(h, folder)); h.viewer.next();
        VERIFY_ERROR(h, folder.bad, "This file is empty");
        sendWheel(h, QPoint(h.window->width() / 2, h.window->height() / 2), {}, {0, -120}, Qt::NoModifier);
        QVERIFY(ready(h, folder.good(3)));
        h.viewer.previous(); QVERIFY(failed(h, folder.bad));
        QMetaObject::invokeMethod(h.window, "wakeHud");
        auto* strip = named(h.window, "filmstripList"); QVERIFY(strip);
        QQuickItem* cell = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((QMetaObject::invokeMethod(strip, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, cell), Q_ARG(int, 0)), cell && cell->isVisible() && cell->width() > 0), 10000);
        QTest::mouseClick(h.window, Qt::LeftButton, Qt::NoModifier, sceneCenter(cell));
        QVERIFY(ready(h, folder.good(1)));
        QVERIFY(QMetaObject::invokeMethod(strip, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, cell), Q_ARG(int, 1)) && cell);
        QTest::mouseClick(h.window, Qt::LeftButton, Qt::NoModifier, sceneCenter(cell));
        VERIFY_ERROR(h, folder.bad, "This file is empty"); // opened from the filmstrip
        h.viewer.previous(); QVERIFY(ready(h, folder.good(1)));
        // Two quick keys go through the bad file without waiting for it.
        focusCanvas(h); QTest::keyClick(h.window, Qt::Key_Right); QTest::keyClick(h.window, Qt::Key_Right);
        QVERIFY(ready(h, folder.good(3))); QVERIFY(!shown(h, "previewState"));
    }
    void aLateFailureNeverReplacesANewerPhoto() {
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG")); 
        FIXTURE_WINDOW(h); QVERIFY(start(h, folder)); QVERIFY(worker.set(R"({"p2.png":{"decodeDelayMs":1500,"omitSourceToken":true}})"));
        h.viewer.open(folder.bad); QTRY_VERIFY_WITH_TIMEOUT(!worker.of("p2.png").isEmpty(), 10000);
        const QPointer<QProcess> slow = worker.of("p2.png").last().process;
        h.viewer.open(folder.good(3)); QVERIFY(ready(h, folder.good(3)));
        QTRY_VERIFY_WITH_TIMEOUT(!slow || slow->state() == QProcess::NotRunning, 10000);
        QVERIFY(h.viewer.isCurrentImage(folder.good(3))); QVERIFY(!shown(h, "previewState")); QVERIFY(!h.canvas()->image().isNull());
        h.viewer.open(folder.bad); QVERIFY(failed(h, folder.bad)); // the same file does fail when it is waited for
        QCOMPARE(errorProblem(h, folder.bad, "Something went wrong"), QString());
    }
    void savedInTwoHalvesNeverShowsTheError() {
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        const QByteArray next = encoded(noise({500, 400}, 3), "PNG");
        PHOTO_WINDOW(h); QVERIFY(start(h, folder)); h.viewer.next(); QVERIFY(ready(h, folder.bad));
        bool error = false, cleared = false, reread = false;
        connect(&h.viewer, &ViewerController::stateChanged, here.get(), [&] {
            error |= shown(h, "previewState") || flag(h, "openFailed"); cleared |= h.canvas()->image().isNull();
            reread |= !h.viewer.loading() && !h.viewer.imageReady();
        });
        connect(h.canvas(), &ImageCanvas::imageChanged, here.get(), [&] { cleared |= h.canvas()->image().isNull(); });
        QVERIFY(write(folder.bad, next.left(next.size() / 2)));
        QTRY_VERIFY_WITH_TIMEOUT(reread, kWait); // the half was read and refused
        QCOMPARE(h.canvas()->image().size(), QSize(64, 48)); QVERIFY(button(h, "Fit")->isEnabled()); QVERIFY(allowed(h, "rotate"));
        QVERIFY(write(folder.bad, next));
        QTRY_COMPARE_WITH_TIMEOUT(h.canvas()->image().size(), QSize(500, 400), kWait);
        QVERIFY(ready(h, folder.bad)); QVERIFY(!error); QVERIFY(!cleared); QVERIFY(!shown(h, "changedPhotoNotice"));
    }
    void aChangeThatStaysUnreadableKeepsThePicture() {
        Folder folder("p2.png", encoded(plain({640, 400}, Qt::green), "PNG"));
        PHOTO_WINDOW(h); QVERIFY(start(h, folder)); h.viewer.next(); QVERIFY(ready(h, folder.bad));
        QElapsedTimer since; // the last time an automatic re-read ended without a photo
        bool idle = true;
        connect(&h.viewer, &ViewerController::stateChanged, here.get(), [&] {
            const bool now = !h.viewer.loading() && !h.viewer.imageReady();
            if (now && !idle) since.start();
            idle = now;
        });
        idle = false;
        QVERIFY(write(folder.bad, "not a picture any more"));
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "changedPhotoNotice"), kWait);
        // 3 s in the app. Its timer is a coarse one, which Qt may end 5 % (150 ms) early, and `since` starts after the app's own handlers.
        QVERIFY2(since.isValid() && since.elapsed() >= 2500, qPrintable(QString("told after %1 ms").arg(since.isValid() ? since.elapsed() : -1)));
        const QString message = text(h, "changedPhotoText");
        QVERIFY2(message.contains("changed on disk") && message.contains("wrong extension"), qPrintable(message));
        QVERIFY(barsHidden(h)); QVERIFY(shown(h, "changedPhotoNotice")); QVERIFY(shot(h, "photo-changed"));
        QVERIFY(!shown(h, "previewState")); QCOMPARE(h.canvas()->image().size(), QSize(640, 400));
        for (const auto* id : {"fit", "zoom-in", "rotate"}) QVERIFY2(allowed(h, id), id);
        QVERIFY(button(h, "Rotate")->isEnabled());
        h.viewer.trigger("refresh"); // F5 is an open the user asked for
        VERIFY_ERROR(h, folder.bad, "wrong extension"); QVERIFY(!shown(h, "changedPhotoNotice"));
        QVERIFY(plain({320, 200}, Qt::yellow).save(folder.bad)); // and a good save brings the photo back by itself
        QTRY_COMPARE_WITH_TIMEOUT(h.canvas()->image().size(), QSize(320, 200), kWait); QVERIFY(!shown(h, "previewState"));
    }
    void aFileHeldByAnotherProgramHealsByItself_data() {
        QTest::addColumn<bool>("told");
        QTest::newRow("released before the message") << false;
        QTest::newRow("released under the message") << true;
    }
    void aFileHeldByAnotherProgramHealsByItself() {
        QFETCH(bool, told);
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        const QByteArray next = encoded(noise({500, 400}, 5), "PNG");
        PHOTO_WINDOW(h); QVERIFY(start(h, folder)); h.viewer.next(); QVERIFY(ready(h, folder.bad));
        bool cleared = false, seen = false, error = false;
        auto* notice = named(h.window, "changedPhotoNotice"); QVERIFY(notice);
        connect(notice, &QQuickItem::visibleChanged, here.get(), [&] { seen |= notice->isVisible(); });
        connect(h.canvas(), &ImageCanvas::imageChanged, here.get(), [&] { cleared |= h.canvas()->image().isNull(); });
        connect(&h.viewer, &ViewerController::stateChanged, here.get(), [&] { error |= flag(h, "openFailed"); });
        QVERIFY(write(folder.bad, next));
        auto held = std::make_unique<Scope>(folder.bad); if (!held->active) QSKIP("this account can read every file");
        QVERIFY(refused(h));
        if (told) {
            QTRY_VERIFY_WITH_TIMEOUT(notice->isVisible(), kWait);
            QVERIFY2(text(h, "changedPhotoText").contains("Check that"), qPrintable(text(h, "changedPhotoText")));
        }
        held.reset(); // and the file itself does not change
        QTRY_COMPARE_WITH_TIMEOUT(h.canvas()->image().size(), QSize(500, 400), 25000);
        QVERIFY(h.viewer.imageReady()); QVERIFY(!notice->isVisible()); QCOMPARE(seen, told); QVERIFY(!cleared); QVERIFY(!error);
        if (!told) return;
        QVERIFY(write(folder.bad, next.left(next.size() / 2))); QVERIFY(refused(h));
        QVERIFY(!notice->isVisible()); // a new failure has its own settling time: the old message does not come back
    }
    void retriesSlowDownAndOnlyRunForAVisibleWindow() { // its own window, for the decoder's short time limit; most of its time is the real pace
        for (const bool fixture : {false, true}) if (auto& other = sharedWindow(fixture); other && other->h->window) other->h->window->hide();
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG")); Worker worker; worker.hooks.foregroundDeadlineMs = 800;
        HookScope scope(worker.hooks);
        Harness h; QVERIFY(h.window); QVERIFY(start(h, folder));
        QVERIFY(changeShown(h, folder, worker, R"({"p2.png":{"decodeDelayMs":60000}})"));
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "changedPhotoNotice"), kWait);
        QVERIFY2(text(h, "changedPhotoText").contains("timed out"), qPrintable(text(h, "changedPhotoText")));
        const auto before = worker.of("p2.png").size();
        int told = 0; connect(&h.viewer, &ViewerController::viewCommand, here.get(), [&](const QString& id) { told += id == "reload-failed"; });
        h.window->hide();
        QTest::qWait(4000); // sleep-ok: asserts that a hidden window starts no read, past the first retry's 2 s
        QVERIFY2(worker.of("p2.png").size() == before, "read while hidden");
        h.window->showMinimized(); QVERIFY(h.window->isVisible());
        QTest::qWait(3000); // sleep-ok: the same for a minimised window; a retry that waits looks again every 2 s
        QVERIFY2(worker.of("p2.png").size() == before, "read while minimised");
        h.window->showNormal();
        QTRY_VERIFY_WITH_TIMEOUT(worker.of("p2.png").size() >= before + 3, 30000);
        QCOMPARE(told, 0); // the same reason is not announced again
        const auto reads = worker.of("p2.png"); // each gap holds the 800 ms the read itself took
        const qint64 first = reads.at(before + 1).at - reads.at(before).at, second = reads.at(before + 2).at - reads.at(before + 1).at;
        QVERIFY2(first >= 5500 && first < 12000 && second >= 15500, qPrintable(QString("%1 ms, then %2 ms").arg(first).arg(second)));
        QVERIFY(shown(h, "changedPhotoNotice")); QVERIFY(!h.canvas()->image().isNull());
    }
    void aCauseThatStaysIsNotRetried() {
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        FIXTURE_WINDOW(h); QVERIFY(start(h, folder));
        QVERIFY(changeShown(h, folder, worker, R"({"p2.png":{"omitSourceToken":true}})"));
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "changedPhotoNotice"), kWait);
        const auto before = worker.of("p2.png").size();
        QTest::qWait(4000); // sleep-ok: asserts that nothing reads the file again, past the first retry's 2 s
        QCOMPARE(worker.of("p2.png").size(), before);
    }
    void aRetryWaitsForAPendingStep() { // the folder work of a step hangs, as it can on a slow drive
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        FIXTURE_WINDOW(h); QVERIFY(start(h, folder)); h.viewer.setBoundaryMode("continue");
        QVERIFY(changeShown(h, folder, worker, R"({"p2.png":{"omitSourceToken":true}})"));
        QVERIFY(refused(h)); *worker.held = true;
        h.viewer.next(); QVERIFY(h.viewer.navigating()); QTRY_VERIFY_WITH_TIMEOUT(worker.entered->load(), kWait);
        const auto before = worker.of("p2.png").size();
        QTest::qWait(5000); // sleep-ok: asserts that nothing reads the old file while the step is pending, past the 3 s of the settling time
        QCOMPARE(worker.of("p2.png").size(), before); QVERIFY(h.viewer.navigating());
        *worker.held = false; QVERIFY(ready(h, folder.good(3))); QCOMPARE(worker.of("p2.png").size(), before);
    }
    void aDecoderThatStopsInTheSecondReadIsTold() {
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        FIXTURE_WINDOW(h); QVERIFY(start(h, folder));
        QVERIFY(changeShown(h, folder, worker, R"({"p2.png":{"omitSourceToken":true}})")); QVERIFY(refused(h));
        QVERIFY(worker.set(R"({"p2.png":{"dieAt":"attached"}})"));
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "changedPhotoNotice"), 10000); // not after the decoder's 15 s limit
        QVERIFY2(text(h, "changedPhotoText").contains("the decoder stopped"), qPrintable(text(h, "changedPhotoText")));
    }
    void aFolderWithoutPhotosEndsTheRetries() {
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        QVERIFY(QDir(folder.dir.path()).mkdir("empty"));
        FIXTURE_WINDOW(h); QVERIFY(start(h, folder));
        QVERIFY(changeShown(h, folder, worker, R"({"p2.png":{"omitSourceToken":true}})")); QVERIFY(refused(h));
        h.viewer.navigateDirectory(folder.path("empty"));
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.filePath().isEmpty() && !h.viewer.navigating(), 10000);
        const auto before = worker.starts.size(); const QString status = h.viewer.status();
        QTest::qWait(4000); // sleep-ok: asserts that the settling time of the photo that was left reads nothing
        QCOMPARE(worker.starts.size(), before); QCOMPARE(h.viewer.status(), status);
    }
    void theChangedMessageBelongsToItsPhoto() {
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        QVERIFY(QDir(folder.dir.path()).mkdir("a-folder")); QVERIFY(write(folder.path("notes.txt"), "just some notes"));
        FIXTURE_WINDOW(h); QVERIFY(start(h, folder)); h.viewer.trigger("view-combined");
        QVERIFY(changeShown(h, folder, worker, R"({"p2.png":{"omitSourceToken":true}})"));
        auto* notice = named(h.window, "changedPhotoNotice"); QTRY_VERIFY_WITH_TIMEOUT(notice->isVisible(), kWait);
        const auto pointAt = [&](const QString& name) { // as a key or a click does
            QVERIFY(QMetaObject::invokeMethod(h.window->findChild<QQuickItem*>("photoGrid"), "select", Q_ARG(QVariant, h.fileGrid.rowOf(folder.path(name))), Q_ARG(QVariant, QVariant()))); };
        const auto state = [&] { return h.window->property("previewState").toString(); };
        QTRY_VERIFY_WITH_TIMEOUT(h.fileGrid.rowOf(folder.path("notes.txt")) >= 0 && h.fileGrid.rowOf(folder.path("a-folder")) >= 0, 10000);
        QVERIFY(QMetaObject::invokeMethod(h.window, "focusPane", Q_ARG(QVariant, QString("grid"))));
        bool opened = false; const auto watch = connect(&h.viewer, &ViewerController::stateChanged, here.get(), [&] { opened |= h.viewer.loading(); });
        for (const auto& [name, kind] : {std::pair{"a-folder", "folder"}, std::pair{"notes.txt", "unsupported"}}) {
            pointAt(name); QTRY_COMPARE_WITH_TIMEOUT(state(), QString(kind), 10000);
            QTRY_VERIFY2_WITH_TIMEOUT(h.window->property("previewItem").toString().endsWith(name), name, 10000); // the window has seen the move
            QVERIFY2(!notice->isVisible(), name); QCOMPARE(h.viewer.filePath(), QFileInfo(folder.bad).absoluteFilePath());
            pointAt("p2.png"); QTRY_VERIFY2_WITH_TIMEOUT(notice->isVisible(), name, 10000);
            QTest::qWait(400); // sleep-ok: asserts that coming back does not open the photo again, past the preview's 120 ms delay
            QVERIFY2(!opened, name); QVERIFY(notice->isVisible()); QCOMPARE(h.canvas()->image().size(), QSize(32, 24)); QCOMPARE(state(), QString());
        }
        disconnect(watch);
        h.fileGrid.setFilter("nothing-has-this-name"); QTRY_VERIFY_WITH_TIMEOUT(h.fileGrid.count() == 0 && !state().isEmpty(), 10000);
        QVERIFY2(!notice->isVisible(), qPrintable(state())); // an empty panel
        h.fileGrid.clearFilter(); QTRY_VERIFY_WITH_TIMEOUT(h.fileGrid.rowOf(folder.bad) >= 0, 10000);
        pointAt("p2.png"); QTRY_VERIFY_WITH_TIMEOUT(notice->isVisible(), 10000);
        int blinks = 0; connect(notice, &QQuickItem::visibleChanged, here.get(), [&] { ++blinks; });
        const auto before = worker.of("p2.png").size();
        QVERIFY(write(folder.bad, "changed on disk once more")); QTRY_VERIFY_WITH_TIMEOUT(worker.of("p2.png").size() > before, kWait);
        QVERIFY(refused(h)); QVERIFY(notice->isVisible()); QCOMPARE(blinks, 0); // a re-read keeps it
        pointAt("p3.png"); QVERIFY(ready(h, folder.good(3))); QVERIFY(!notice->isVisible());
    }
    void aStepNeverWaitsForARetry() {
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        FIXTURE_WINDOW(h); QVERIFY(start(h, folder));
        QVERIFY(changeShown(h, folder, worker, R"({"p2.png":{"omitSourceToken":true}})")); QVERIFY(refused(h));
        const auto before = worker.of("p2.png").size();
        QVERIFY(worker.set(R"({"p2.png":{"decodeDelayMs":60000}})"));
        QTRY_VERIFY_WITH_TIMEOUT(worker.of("p2.png").size() > before, kWait); // the automatic read now hangs
        QElapsedTimer step; step.start(); h.viewer.next(); QVERIFY(ready(h, folder.good(3)));
        QVERIFY2(step.elapsed() < 8000, qPrintable(QString("%1 ms").arg(step.elapsed())));
        const QPointer<QProcess> old = worker.of("p2.png").last().process;
        QTRY_VERIFY_WITH_TIMEOUT(!old || old->state() == QProcess::NotRunning, 10000);
        QVERIFY(h.viewer.isCurrentImage(folder.good(3))); QVERIFY(!shown(h, "changedPhotoNotice")); QVERIFY(!shown(h, "previewState"));
    }
    void aRenamedPhotoKeepsItsPicture() { // renamed by another program, and not readable under its new name
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        FIXTURE_WINDOW(h); QVERIFY(start(h, folder)); h.viewer.next(); QVERIFY(ready(h, folder.bad));
        QVERIFY(worker.set(R"({"p2z.png":{"omitSourceToken":true}})"));
        QVERIFY(QFile::rename(folder.bad, folder.path("p2z.png")));
        QVERIFY(failed(h, folder.path("p2z.png")));
        QVERIFY(!h.canvas()->image().isNull()); QVERIFY(!shown(h, "previewState"));
    }
    void aChangeWhileLoadingIsStillAnOpen() { // the previous photo is on the canvas when the next one's file changes
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        FIXTURE_WINDOW(h); QVERIFY(start(h, folder));
        QTemporaryDir marks; // the first read has its orders once its mark is there, so they can change
        QVERIFY(worker.set(QString(R"({"p2.png":{"decodeDelayMs":60000,"markerDir":"%1"}})").arg(marks.path()).toUtf8()));
        h.viewer.open(folder.bad); QTRY_VERIFY_WITH_TIMEOUT(!QDir(marks.path()).isEmpty(), kWait);
        QVERIFY(worker.set(R"({"p2.png":{"omitSourceToken":true}})")); QVERIFY(write(folder.bad, "changed on disk"));
        QVERIFY(failed(h, folder.bad));
        QCOMPARE(errorProblem(h, folder.bad, "Something went wrong"), QString());
    }
    void aBackgroundCheckThatFailsKeepsThePhoto() { // the watcher's first look is late, and the decoder trips on the check
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG")); Worker worker;
        auto release = std::make_shared<std::atomic_bool>(false); const QString held = QDir::cleanPath(folder.dir.path());
        worker.hooks.baselineDeadlineMs = 0; // the shipped fallback: decode after 100 ms without that look
        worker.hooks.options.read = [release, held](const QString& path, std::stop_token stop) {
            while (QDir::cleanPath(path) == held && !release->load() && !stop.stop_requested()) QThread::msleep(2); // sleep-ok: test gate on the watcher's thread
            return fs_watch::snapshot(path, stop);
        };
        HookScope scope(worker.hooks);
        Harness h; const auto unblock = qScopeGuard([release] { release->store(true); });
        QVERIFY(h.window); h.viewer.setBoundaryMode("stop"); h.viewer.open(folder.good(1)); QVERIFY(ready(h, folder.good(1)));
        QCOMPARE(worker.of("p1.png").size(), 1);
        QVERIFY(worker.set(R"({"p1.png":{"omitSourceToken":true}})")); release->store(true);
        QTRY_VERIFY_WITH_TIMEOUT(worker.of("p1.png").size() >= 2, kWait);
        const QPointer<QProcess> check = worker.of("p1.png").at(1).process;
        QTRY_VERIFY_WITH_TIMEOUT(!check || check->state() == QProcess::NotRunning, 10000);
        QVERIFY(h.viewer.imageReady()); QVERIFY(!h.canvas()->image().isNull()); QVERIFY(h.viewer.copyImageBitmap());
    }
    void theErrorIsNotShownUnderTheNextName() {
        Folder folder("p2.png", encoded(plain({64, 48}, Qt::green), "PNG"));
        FIXTURE_WINDOW(h); QVERIFY(start(h, folder));
        QVERIFY(worker.set(R"({"p2.png":{"omitSourceToken":true},"p3.png":{"decodeDelayMs":60000}})"));
        h.viewer.next(); VERIFY_ERROR(h, folder.bad, "Something went wrong");
        h.viewer.next(); QTRY_VERIFY_WITH_TIMEOUT(!worker.of("p3.png").isEmpty(), kWait);
        QVERIFY(h.viewer.loading()); QVERIFY(!shown(h, "previewState"));
        for (const auto* id : {"fit", "zoom-in", "rotate", "zoom-50", "hold-actual"}) QVERIFY2(allowed(h, id), id); // loading is not failing
    }
    void theChangedMessageFits_data() {
        QTest::addColumn<qreal>("scale"); QTest::addColumn<QSize>("size"); QTest::addColumn<bool>("both");
        for (const qreal scale : {1.0, 2.0}) for (const QSize size : {QSize(1180, 780), QSize(540, 360)}) for (const bool both : {false, true})
            QTest::addRow("%d-%d%s", int(scale * 100), size.width(), both ? "-both" : "") << scale << size << both;
    }
    void theChangedMessageFits() {
        QFETCH(qreal, scale); QFETCH(QSize, size); QFETCH(bool, both);
        if (!standing) standing = std::make_unique<Standing>();
        QVERIFY2(standing->use.problem.isEmpty(), qPrintable("left by an earlier case: " + standing->use.problem));
        const auto& folder = standing->folder; auto& shared = *standing->use.shared; Harness& h = *shared.h; Worker& worker = shared.worker;
        if (h.viewer.filePath().isEmpty()) QVERIFY(start(h, folder));
        shared.plainView();
        if (!shown(h, "changedPhotoNotice")) { // the first row, and after one that let the message go
            QVERIFY(worker.set("{}")); QVERIFY(changeShown(h, folder, worker, R"({"p2.png":{"omitSourceToken":true}})"));
            QTRY_VERIFY_WITH_TIMEOUT(shown(h, "changedPhotoNotice"), kWait);
            h.window->setProperty("changedStatus", "This photo changed on disk, and the new version can't be shown. Glancelot can't reach this file. "
                "Check that it still exists, that its drive is connected and that you have permission to open it."); // the longest one
        }
        // The next row starts as the first one did, with the message up in a plain view.
        if (standing->rested.isEmpty()) {
            QTRY_VERIFY_WITH_TIMEOUT(!h.viewer.navigating(), 10000);
            for (int pass = 0; pass < 2; ++pass) h.window->grabWindow(); // a picture forces the layout
            standing->rested = stateOf(h);
        }
        const auto leftover = [&] { return difference(standing->rested, stateOf(h)); };
        QTRY_VERIFY2_WITH_TIMEOUT(leftover().isEmpty(), qPrintable("left by an earlier row: " + leftover()), 10000);
        h.viewer.setTextScale(scale); h.window->resize(size); if (both) h.viewer.trigger("view-combined");
        const auto rect = [](QQuickItem* item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); };
        const bool overflows = scale > 1 && size.width() < 1000; // 540x360 at 200% has too little room between the bars in either view
        auto* notice = named(h.window, "changedPhotoNotice"); auto* scroller = named(h.window, "changedPhotoScroller"); auto* words = named(h.window, "changedPhotoText");
        const auto problem = [&]() -> QString {
            QMetaObject::invokeMethod(h.window, "wakeHud"); // the room is what the bars leave, so they stay while it is measured
            if (!both && !shown(h, "filmstripList")) return "the filmstrip is not back";
            if ((scroller->property("contentHeight").toReal() > scroller->height() + 0.5) != overflows) return overflows ? "nothing to scroll" : "the text needs scrolling";
            if (words->height() + 0.5 < words->property("contentHeight").toReal() || words->width() + 0.5 < words->property("contentWidth").toReal()) return "the text is clipped";
            if (!QRectF(0, 0, size.width(), rect(button(h, "Info")).top()).contains(rect(notice))) return "the message is under the bottom bar or outside the window";
            if (shown(h, "filmstripList") && rect(notice).intersects(rect(named(h.window, "filmstripList")))) return "the message is under the filmstrip";
            scroller->setProperty("contentY", qMax(0.0, scroller->property("contentHeight").toReal() - scroller->height()));
            if (rect(words).bottom() > rect(scroller).bottom() + 0.5) return "the end cannot be reached";
            scroller->setProperty("contentY", 0.0);
            if (rect(words).top() < rect(scroller).top() - 0.5) return "the start is cut off";
            return {};
        };
        QTRY_VERIFY2_WITH_TIMEOUT(problem().isEmpty(), qPrintable(problem()), 10000);
        if (overflows) { // and there it is plain to see that more text follows
            auto* bar = named(h.window, "changedPhotoScrollBar"); QVERIFY(bar);
            auto* thumb = bar->property("contentItem").value<QQuickItem*>(); QVERIFY(thumb);
            QTRY_VERIFY2_WITH_TIMEOUT(bar->isVisible() && thumb->opacity() >= 0.49 && thumb->width() > 0 && thumb->height() > 0 && thumb->height() < scroller->height(),
                qPrintable(QString("opacity %1, %2 x %3").arg(thumb->opacity()).arg(thumb->width()).arg(thumb->height())), 10000);
        }
        QVERIFY(shot(h, QString("changed-") + QTest::currentDataTag()));
        QCOMPARE(scroller->property("interactive").toBool(), overflows);
        if (!overflows) return;
        // And without a pointer: real keys from the photo, as nothing else may set the focus.
        const auto press = [&](Qt::Key key) { QMetaObject::invokeMethod(h.window, "wakeHud"); QTest::keyClick(h.window, key); QCoreApplication::processEvents(); };
        const auto tabTo = [&](QQuickItem* target, Qt::Key key) { int presses = 0; while (h.window->activeFocusItem() != target && presses < 40) { press(key); ++presses; } return presses; };
        const QString shownFile = QFileInfo(folder.bad).absoluteFilePath();
        focusCanvas(h); const int presses = tabTo(scroller, Qt::Key_Tab);
        QVERIFY2(scroller->hasActiveFocus(), qPrintable(QString("not reached after %1 Tabs").arg(presses)));
        auto* spoken = QAccessible::queryAccessibleInterface(scroller); QVERIFY(spoken);
        QCOMPARE(spoken->text(QAccessible::Name), words->property("text").toString()); QCOMPARE(spoken->role(), QAccessible::StaticText); QVERIFY(spoken->state().focusable);
        press(Qt::Key_Down); QTRY_VERIFY_WITH_TIMEOUT(scroller->property("contentY").toReal() > 0, 10000);
        press(Qt::Key_Up); QTRY_COMPARE_WITH_TIMEOUT(scroller->property("contentY").toReal(), 0.0, 10000);
        press(Qt::Key_Escape); QVERIFY(h.canvas()->hasActiveFocus()); QVERIFY(h.window->isVisible()); QCOMPARE(h.viewer.filePath(), shownFile);
        tabTo(scroller, Qt::Key_Tab); QVERIFY(scroller->hasActiveFocus());
        press(Qt::Key_Tab); QVERIFY(!scroller->hasActiveFocus());
        if (both) { // the message sits between the photo and the split handle, in both directions
            QCOMPARE(presses, 1); QVERIFY(named(h.window, "contentSplitHandle")->hasActiveFocus());
            h.window->setProperty("focusedPane", "grid"); // as when the handle was reached from the grid
            press(Qt::Key_Backtab); QVERIFY(scroller->hasActiveFocus()); QCOMPARE(h.window->property("focusedPane").toString(), QString("preview"));
            press(Qt::Key_Backtab); QVERIFY(h.canvas()->hasActiveFocus());
        }
        tabTo(scroller, Qt::Key_Tab); press(Qt::Key_Down); QTRY_VERIFY_WITH_TIMEOUT(scroller->property("contentY").toReal() > 0, 10000);
        QVERIFY(worker.set("{}")); QVERIFY(write(folder.bad, "good again")); // the message goes, and the keyboard is back on the photo
        QTRY_VERIFY_WITH_TIMEOUT(h.viewer.imageReady() && !notice->isVisible(), kWait);
        QVERIFY(h.canvas()->hasActiveFocus()); QCOMPARE(scroller->property("contentY").toReal(), 0.0);
    }
    void bothViewKeepsItsError() {
        Folder folder("p2.png", {});
        PHOTO_WINDOW(h); QVERIFY(start(h, folder)); h.viewer.trigger("view-combined"); h.viewer.next();
        QVERIFY(failed(h, folder.bad)); QTRY_VERIFY_WITH_TIMEOUT(shown(h, "previewState"), 10000);
        QCOMPARE(text(h, "previewStateTitle"), QString("p2.png"));
        QTRY_VERIFY2_WITH_TIMEOUT(text(h, "previewStateDetail").contains("This file is empty"), qPrintable(text(h, "previewStateDetail")), 10000); // a late first observation refines the reason
        QVERIFY(h.canvas()->image().isNull()); QVERIFY(shot(h, "both-empty"));
        h.viewer.next(); QVERIFY(ready(h, folder.good(3))); QVERIFY(!shown(h, "previewState"));
    }
    void zoomLockSurvivesABadFile() {
        Folder folder("p2.png", {});
        PHOTO_WINDOW(h); QVERIFY(start(h, folder));
        h.canvas()->setZoomLock(true); h.canvas()->zoomTo(2.5); QCOMPARE(h.canvas()->zoom(), 2.5);
        h.viewer.next(); QVERIFY(failed(h, folder.bad)); h.viewer.next(); QVERIFY(ready(h, folder.good(3)));
        QTRY_COMPARE_WITH_TIMEOUT(h.canvas()->zoom(), 2.5, 10000);
    }
    void theOutputDropsThePreviousPhotoToo() {
        Folder folder("p2.png", {}); QVERIFY(write(folder.good(3), {}));
        PHOTO_WINDOW(h); QVERIFY(start(h, folder)); QStringList routed;
        connect(h.viewer.displayManager(), &glancelot::DisplayManager::imageRouted, here.get(), [&](const QString& path, quint64) { routed << QFileInfo(path).fileName(); });
        h.viewer.next(); QVERIFY(failed(h, folder.bad));
        QTRY_VERIFY_WITH_TIMEOUT(routed.contains("p2.png"), 10000);
        h.viewer.next(); QVERIFY(failed(h, folder.good(3))); // and it follows from one bad file to the next
        QTRY_VERIFY_WITH_TIMEOUT(routed.contains("p3.png"), 10000);
    }
    void refusalsNeverCarryTheCheckMark() {
        Harness h; QVERIFY(h.window); QVERIFY(activate(h));
        const auto icon = [&] { auto* item = named(h.window, "deleteNoticeIcon"); return item ? item->property("name").toString() : QString("(none)"); };
        for (const auto* id : {"reference-pin", "delete-current-file", "delete-current-folder"}) {
            emit h.viewer.viewCommand(id);
            QTRY_VERIFY2_WITH_TIMEOUT(shown(h, "deleteNotice"), id, 10000);
            QVERIFY2(icon() == "info", qPrintable(QString(id) + ": " + icon()));
            h.object("deleteFlow")->setProperty("noticeText", QString());
        }
        QObject* transfer = nullptr;
        for (auto* object : h.window->findChildren<QObject*>()) if (QByteArray(object->metaObject()->className()).startsWith("TransferFlow")) transfer = object;
        QVERIFY(transfer);
        QVERIFY(QMetaObject::invokeMethod(transfer, "noticeRequested", Q_ARG(QString, QString("It's already in this folder."))));
        QTRY_VERIFY_WITH_TIMEOUT(shown(h, "deleteNotice"), 10000); QCOMPARE(icon(), QString("info"));
        const auto finish = [&](const char* outcome) { h.object("deleteFlow")->setProperty("executionId", 7); emit h.fileOperations.finished(7, QVariantList{QVariantMap{{"outcome", outcome}}}); };
        finish("trashed"); QCOMPARE(icon(), QString("check")); QVERIFY(h.object("deleteFlow")->property("noticeText").toString().startsWith("Moved 1 item")); // a real success keeps it
        QVERIFY(QMetaObject::invokeMethod(h.object("deleteFlow"), "showNotice", Q_ARG(QVariant, QString("No kind given.")), Q_ARG(QVariant, QVariant())));
        QCOMPARE(icon(), QString("info")); // a forgotten kind never looks like a success
    }
    void fitsEveryThemeAndSize_data() {
        QTest::addColumn<QString>("mode"); QTest::addColumn<bool>("contrast"); QTest::addColumn<qreal>("scale"); QTest::addColumn<QSize>("size"); QTest::addColumn<bool>("both");
        for (const char* mode : {"light", "dark"}) for (const bool contrast : {false, true}) for (const qreal scale : {1.0, 2.0})
            for (const QSize size : {QSize(1180, 780), QSize(540, 360)}) for (const bool both : {false, true})
                QTest::addRow("%s%s-%d-%d%s", mode, contrast ? "-contrast" : "", int(scale * 100), size.width(), both ? "-both" : "") << mode << contrast << scale << size << both;
    }
    void fitsEveryThemeAndSize() {
        QFETCH(QString, mode); QFETCH(bool, contrast); QFETCH(qreal, scale); QFETCH(QSize, size); QFETCH(bool, both);
        // The longest reason, under a name too long for any of the widths.
        static const QByteArray tooWide = jpegSized(60000, 40000);
        Folder folder("p2 " + QString("a long photo name ").repeated(5) + ".png", tooWide);
        PHOTO_WINDOW(h); use.shared->deferred = true; h.theme.setMode(mode); h.viewer.setHighContrast(contrast); h.viewer.setTextScale(scale); h.window->resize(size);
        h.viewer.setFilmstripVisible(true); QVERIFY(start(h, folder));
        if (both) h.viewer.trigger("view-combined");
        h.viewer.open(folder.bad); QVERIFY(failed(h, folder.bad)); QTRY_VERIFY_WITH_TIMEOUT(shown(h, "previewState"), 10000);
        QMetaObject::invokeMethod(h.window, "wakeHud");
        QVERIFY(shot(h, QString("matrix-") + QTest::currentDataTag()));
        const auto rect = [](QQuickItem* item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); };
        auto* panel = named(h.window, "previewState"); auto* title = named(h.window, "previewStateTitle"); auto* detail = named(h.window, "previewStateDetail");
        const auto problem = [&]() -> QString { // empty once the layout has settled and everything fits
            if (detail->height() + 0.5 < detail->property("contentHeight").toReal() || detail->width() + 0.5 < detail->property("contentWidth").toReal()) return "the reason is clipped";
            const QRectF pane = rect(panel).adjusted(-1, -1, 1, 1);
            if (title->height() <= 0 || detail->height() <= 0 || !pane.contains(rect(title)) || !pane.contains(rect(detail))) return "the error leaves its pane";
            if (!both) for (const auto* bar : {"topBar", "filmstripList"}) if (shown(h, bar) && (rect(named(h.window, bar)).intersects(rect(title)) || rect(named(h.window, bar)).intersects(rect(detail)))) return QString("the error is under %1").arg(bar);
            return {};
        };
        QTRY_VERIFY2_WITH_TIMEOUT(problem().isEmpty(), qPrintable(problem()), 10000);
    }
};
QTEST_MAIN(FailedOpenUiTests)
#include "failed_open_ui_tests.moc"
