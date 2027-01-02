#pragma once
// C2A: the shipped Main.qml in one window, with the real sidecar service, journal and decoder, for the tests about culling.
#include "operation_journal_internal.hpp"   // first: it brings the journal's header and, on Windows, windows.h without min and max
#include "ui_test_support.hpp"
#include "main_thread_warnings.hpp"
#include "copy_safety.hpp"
#include "culling_controller.hpp"
#include "directory_scan.hpp"
#include "fs_monitor.hpp"
#include "metadata_keys.hpp"
#include "mutation_journal.hpp"
#include "shared_file_read.hpp"
#include "sidecar_service.hpp"
#include <QAbstractEventDispatcher>
#include <QAccessible>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QQmlProperty>
#include <QSemaphore>
#include <QSignalSpy>
#include <private/qguiapplication_p.h>
#include <private/qsessionmanager_p.h>
#include <qpa/qplatformsessionmanager.h>
#include <qpa/qwindowsysteminterface.h>
#include <algorithm>
#include <atomic>
#include <map>
#include <memory>
#include <optional>
#include <utility>

using namespace glancelot;
using journal::OperationJournal;
namespace {
constexpr int kWait = 15000;
const QSize kLarge(1180, 780), kSmall(540, 360), kPhoto(480, 320);

inline QByteArray contentOf(const QString& path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>"); }
inline bool writeAll(const QString& path, const QByteArray& bytes) { QFile f(path); return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size(); }
inline QRectF place(QQuickItem* item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); }
inline QQuickItem* within(QQuickItem* parent, const QString& name) {
    for (auto* child : parent->childItems()) { if (child->objectName() == name) return child; if (auto* found = within(child, name)) return found; }
    return nullptr;
}
inline QString spoken(QObject* item) { auto* face = QAccessible::queryAccessibleInterface(item); return face ? face->text(QAccessible::Name) : QString(); }
// Photos whose bytes must be the same at the end.
struct Photos : Media {
    std::map<QString, QByteArray> bytes;
    explicit Photos(int photos) : Media(photos, kPhoto) { for (int i = 0; i < photos; ++i) bytes[path(i)] = contentOf(path(i)); }
    bool untouched() const { return std::all_of(bytes.begin(), bytes.end(), [](const auto& photo) { return contentOf(photo.first) == photo.second; }); }
};
// Holds the write's thread before its first file, as a drive that doesn't answer does. One release lets one portion go on.
inline void holdWrites(QSemaphore& gate) {
    journal::detail::setHookForTesting([&gate](journal::detail::Point point, const QString&) {
        if (point == journal::detail::Point::IntentsDurable) gate.tryAcquire(1, 4 * kWait);
        return false;
    });
}

struct CullingWindow {
    QTemporaryDir profile;
    std::shared_ptr<OperationJournal> journal;
    std::unique_ptr<TrashBackend> trash;       // for a test that deletes: set it before openWindow()
    std::unique_ptr<Harness> h;
    CullingController* culling{};
    std::map<QString, QString> lastWrite;          // by photo: what the service said about it

    QString journalDir() const { return profile.filePath("journal"); }
    void installJournal() { mutation_journal::install(mutation_journal::adapt(journal, journalDir())); }
    QString shownPath() const { return culling->shown().value("path").toString(); }
    int shownStars() const { return culling->shown().value("rating", -100).toInt(); }
    QVariant marks(const QString& path, const char* what) const { return culling->marksOf(path).value(what); }
    // The service has nothing more to write for it. Marks that the controller still holds back aren't seen here; allWritten() waits for those too.
    bool isWritten(const QString& path) const { return !h->viewer.sidecarService()->pendingEdit(path).has_value(); }
    // What the file says, past everything the window knows.
    using Answer = std::vector<sidecar::PhotoMarks>;
    Answer askFile(const QString& path) const { return h->viewer.sidecarService()->reader()({path}, {}); }
    static int starsIn(const Answer& said) { return said.size() == 1 && said.front().known ? int(said.front().rating().value_or(-100)) : -100; }
    static QString nameOf(const Answer& said) {
        if (said.size() != 1) return "no answer";
        return !said.front().known ? "unknown" : said.front().sidecars.isEmpty() ? "no sidecar" : said.front().hasStars ? "stars" : "no stars";
    }
    int inFile(const QString& path) const { return starsIn(askFile(path)); }
    // For the message of a check that failed: the last write of this photo, its sidecar at this moment, and what a reader said and says later.
    QString reportOn(const QString& path, const Answer& first) const {
        const QFileInfo photo(path);
        QStringList report{"read: " + nameOf(first), "files: " + QDir(photo.path()).entryList({photo.completeBaseName() + ".*", "*.tmp"}, QDir::Files | QDir::Hidden, QDir::Name).join(' ')};
        for (const QString& name : {photo.completeBaseName() + ".xmp", photo.fileName() + ".xmp"}) {
            QFile file; const QString sidecar = photo.dir().filePath(name);
            const bool open = glancelot::detail::openSharedRead(file, sidecar);
            const QByteArray content = open ? file.readAll() : QByteArray();
            const qsizetype at = content.indexOf("Rating");
            report << QString("%1: %2").arg(name, open ? QString("%1 bytes, %2").arg(content.size()).arg(at < 0 ? "no rating" : QString::fromUtf8(content.mid(at, 12))) : file.errorString());
        }
        const auto write = lastWrite.find(path);
        report << "write: " + (write == lastWrite.end() ? QString("none") : write->second);
        report << "read again: " + nameOf(askFile(path));
        QElapsedTimer waited; waited.start();
        const bool later = QTest::qWaitFor([&] { return inFile(path) != -100; }, kWait);
        return (report << (later ? QString("%1 after %2 ms").arg(inFile(path)).arg(waited.elapsed()) : QString("nothing later"))).join("; ");
    }
    bool openPhotos(const Media& media, int at = 0) {
        h->viewer.open(media.path(at));
        h->window->requestActivate();
        if (!QTest::qWaitFor([&] { return QGuiApplication::focusWindow() == h->window; }, kWait)) return false;
        if (!QTest::qWaitFor([&] { return h->viewer.imageReady() && h->viewer.fileCount() == media.count && shownPath() == media.path(at); }, kWait)) return false;
        focusCanvas(*h);
        return QTest::qWaitFor([&] { return h->canvas()->hasActiveFocus() && !flag(*h, "gridScope"); }, kWait);
    }
    bool openGrid(const Media& media, int rows) {
        if (!openPhotos(media)) return false;
        h->viewer.trigger("grid");
        auto* grid = h->window->findChild<QQuickItem*>("photoGridView");
        return grid && QTest::qWaitFor([&] {
            return flag(*h, "gridScope") && grid->hasActiveFocus() && grid->property("count").toInt() == rows && !h->fileGrid.loading() && !h->viewer.navigating()
                && h->fileGrid.pathAt(h->fileGrid.cursorRow()) == media.path(0);
        }, kWait);
    }
    QQuickItem* tile(const QString& path) const {
        for (auto* cell : namedAll(h->window, "photoGridCell")) if (cell->isVisible() && cell->property("path").toString() == path) return cell;
        return nullptr;
    }
    bool showsOnTile(const QString& path, const char* part) const { auto* cell = tile(path); auto* item = cell ? within(cell, part) : nullptr; return item && item->isVisible(); }
    int tileStars(const QString& path) const { auto* cell = tile(path); auto* badge = cell ? within(cell, "gridRatingBadge") : nullptr; return badge && badge->isVisible() ? badge->property("rating").toInt() : 0; }
    QQuickItem* part(const char* name) const { return named(h->window, QString::fromLatin1(name)); }
    QString canvasNotice() const { return h->object("deleteFlow")->property("shownNotice").toString(); } // a short one, or one that stays
    void clearNotices() const { // those that stay as well
        auto* flow = h->object("deleteFlow");
        flow->setProperty("noticeText", "");
        for (int i = 0; i < 20 && !flow->property("keptNotice").toString().isEmpty(); ++i) QMetaObject::invokeMethod(flow, "closeNotice");
    }
    QString gridState() const {
        return QString("grid in front %1, grid mode %2, loading %3, %4 photos, cursor at %5, notice \"%6\"")
            .arg(flag(*h, "gridScope")).arg(flag(*h, "gridMode")).arg(h->fileGrid.loading()).arg(h->fileGrid.count()).arg(h->fileGrid.cursorRow()).arg(gridNotice());
    }
    QString gridNotice() const { return h->object("photoGrid")->property("noticeText").toString(); }
    // Before a test's folder goes: a write that fails afterwards would be the next test's notice.
    bool allWritten(const Media& media) const { return QTest::qWaitFor([&] { for (int i = 0; i < media.count; ++i) if (!isWritten(media.path(i))) return false; return culling->unsaved() == 0; }, kWait); }
    void click(const char* name) const { QTest::mouseClick(h->window, Qt::LeftButton, Qt::NoModifier, sceneCenter(part(name))); }
    void press(int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) const { QTest::keyClick(h->window, Qt::Key(key), modifiers); }
    // A key as the keyboard sends it, with its scan code and without the repeat mark. True: it ran a shortcut.
    bool keyDown(int key, Qt::KeyboardModifiers modifiers, quint32 scanCode, const QString& text) const {
        static ulong time = 1000;
        return QWindowSystemInterface::handleShortcutEvent(h->window, ++time, key, modifiers, scanCode, 0, 0, text);
    }
    void keyUp(int key, quint32 scanCode) const { QKeyEvent up(QEvent::KeyRelease, key, Qt::NoModifier, scanCode, 0, 0); QCoreApplication::sendEvent(h->window, &up); }
    // Asks as the system does at log-off, without one. True: the app answered that the session may not end.
#ifdef Q_OS_WIN
    static bool systemIsToldNo(quint32 how = ENDSESSION_LOGOFF) {
        MSG question{};
        question.message = WM_QUERYENDSESSION;
        question.lParam = LPARAM(how);
        qintptr answer = TRUE;
        return QCoreApplication::eventDispatcher()->filterNativeEvent("windows_generic_MSG", &question, &answer) && answer == FALSE;
    }
#else
    static bool systemIsToldNo() {
        struct Manager final : QPlatformSessionManager {
            Manager() : QPlatformSessionManager(QStringLiteral("id"), QStringLiteral("key")) {}
            void cancel() override { cancelled = true; }
            bool cancelled{};
        } manager;
        auto* app = static_cast<QGuiApplicationPrivate*>(QObjectPrivate::get(qGuiApp));
        auto* session = static_cast<QSessionManagerPrivate*>(QObjectPrivate::get(app->session_manager));
        auto* before = std::exchange(session->platformSessionManager, &manager);
        app->commitData();
        session->platformSessionManager = before;
        return manager.cancelled;
    }
#endif
    void openWindow() {
        QVERIFY(profile.isValid());
        qputenv("GLANCELOT_CONFIG_DIR", profile.filePath("config").toUtf8()); QVERIFY(QDir().mkpath(profile.filePath("config")));
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        for (const char* face : {"Geist-Light", "Geist-Regular", "Geist-Medium", "Geist-SemiBold", "GeistMono-Regular"})
            QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/geist/%1.ttf").arg(QLatin1String(face)));
        qmlRegisterType<ImageCanvas>("Glancelot", 1, 0, "ImageCanvas");
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(GLANCELOT_TEST_SOURCE_DIR "/ui/Theme.qml")), "Glancelot", 1, 0, "Theme");
        QAccessible::setActive(true);
        failOnMainThreadWarning(QRegularExpression("CullingBar.qml|MarkGlyph.qml|MarkChips.qml|LabelMark.qml|SavingMarks.qml|PhotoGrid.qml"));
        journal = OperationJournal::open(journalDir(), nullptr); QVERIFY(journal);
        installJournal();
        h = std::make_unique<Harness>(std::move(trash)); QVERIFY(h->window);
        culling = qobject_cast<CullingController*>(h->viewer.culling()); QVERIFY(culling);
        QObject::connect(h->viewer.sidecarService(), &SidecarService::finished, [this](const sidecar::WriteResult& result) {
            for (const auto& one : result.photos) lastWrite[one.photo] = QString("%1, code %2 %3 %4").arg(sidecar::landed(one.code) ? "done" : "failed").arg(int(one.code)).arg(one.detail, result.why);
        });
        h->viewer.setFilmstripVisible(false);
        qGuiApp->setQuitOnLastWindowClosed(false);
        h->window->resize(kLarge); h->window->show();
        QVERIFY(QTest::qWaitForWindowExposed(h->window)); QVERIFY(activate(*h));
    }
    void closeWindow() { h.reset(); mutation_journal::install(nullptr); journal.reset(); setRatingOverlay({}); qunsetenv("GLANCELOT_CONFIG_DIR"); }
};
}
