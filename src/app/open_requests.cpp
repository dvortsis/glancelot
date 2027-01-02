#include "open_requests.hpp"
#include "display_text.hpp"
#include "../core/system_path.hpp"
#include "glancelot/navigation.hpp"
#include "glancelot/viewer_controller.hpp"
#include "instance_router.hpp"
#include "recovery_ux.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QThread>
#include <filesystem>
#include <memory>
#include <utility>

namespace glancelot {
namespace {
constexpr int kCountMs = 1000; // without another file, so longer than InstanceRouter::Options::togetherMs
constexpr int kFrontMs = 400; // until the window system has shown whether it lets the window come to the front
std::filesystem::path nativePath(const QString& path) {
#ifdef Q_OS_WIN
    return std::filesystem::path(path.toStdWString());
#else
    return std::filesystem::path(QFile::encodeName(path).constData());
#endif
}
QString folderKey(const QString& folder) {
#ifdef Q_OS_WIN
    return QDir::cleanPath(folder).toCaseFolded();
#else
    return QDir::cleanPath(folder);
#endif
}
}

OpenRequests::OpenRequests(ViewerController& viewer, QObject* parent) : QObject(parent), m_viewer(viewer), m_moves(*qobject_cast<RecoveryUx*>(viewer.recovery())) {
    m_patience.setSingleShot(true);
    connect(&m_patience, &QTimer::timeout, this, &OpenRequests::openPhoto);
    m_front.setSingleShot(true);
    connect(&m_front, &QTimer::timeout, this, [this] { if (m_window && !m_window->isActive()) m_window->alert(0); }); // the taskbar button
    m_counted.setSingleShot(true);
    connect(&m_counted, &QTimer::timeout, this, [this] {
        const int photos = std::exchange(m_photos, 0), all = photos + std::exchange(m_rest, 0);
        if (photos != all) say(all == 1 ? QCoreApplication::translate("OpenRequests", "1 more item wasn't opened.") : QCoreApplication::translate("OpenRequests", "%1 more items weren't opened.").arg(all));
        else say(all == 1 ? QCoreApplication::translate("OpenRequests", "1 photo from another folder wasn't opened.") : QCoreApplication::translate("OpenRequests", "%1 photos from other folders weren't opened.").arg(all));
    });
    // Its own call takes a number too, and so do the next photo of a slideshow and the last folder that the start goes back to. The
    // person hasn't gone anywhere with those.
    connect(&m_moves, &RecoveryUx::began, this, [this] {
        const auto& move = m_moves.newest();
        if ((m_own || slideshowSteps() || move.kind == RecoveryUx::Move::Kind::LastFolder) && move.number == m_move + 1) ++m_move;
    });
}
OpenRequests::~OpenRequests() { if (m_router) m_router->stop(); }

void OpenRequests::open(const QStringList& files) {
    if (files.isEmpty()) return;
    if (m_asking && !m_opened && m_path != files.first()) lost(); // its sender has ended, so this window says it
    const quint64 question = ++m_question;
    m_move = m_moves.newest().number;
    m_path = files.first();
    m_asking = true;
    m_opened = false;
    m_patience.stop();
    // Nearly always a photo, which then waits for nothing. A folder can have such a name too; the answer says so.
    const bool photo = isSupportedImage(nativePath(m_path));
    m_folder = folderKey(photo ? QFileInfo(m_path).path() : m_path);
    count(files.mid(1));
    if (photo || m_questions >= kMostQuestions) openPhoto();
    if (m_questions >= kMostQuestions) { m_asking = false; return; }
    if (!photo) m_patience.start(kPatienceMs);
    ++m_questions;
    const auto folder = std::make_shared<bool>(false);
    auto* thread = QThread::create([folder, path = nativePath(m_path)] {
#ifdef GLANCELOT_INSTANCE_TESTING
        if (testBeforeAnswer) testBeforeAnswer();
#endif
        std::error_code error;
        *folder = std::filesystem::is_directory(detail::systemPath(path), error);
    });
    connect(thread, &QThread::finished, this, [this, question, folder] { --m_questions; answered(question, *folder); });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

bool OpenRequests::overtaken() const { return m_moves.newest().number != m_move; }

void OpenRequests::answered(quint64 question, bool folder) {
    if (question != m_question || !m_asking) return;
    m_patience.stop();
    m_asking = false;
    if (!folder || overtaken()) { // a photo, or the person has gone on meanwhile
        if (!m_opened) openPhoto();
        return;
    }
    m_own = true;
    m_viewer.navigateDirectory(QString(m_path)); // a copy: a receiver may ask for the next one
    m_own = false;
}

void OpenRequests::openPhoto() {
    m_opened = true;
    if (overtaken()) { // the newest move wins, and no file is dropped without a word
        lost();
        return;
    }
    m_own = true;
    m_viewer.open(QString(m_path)); // says what is wrong if it can't
    m_own = false;
}

void OpenRequests::count(const QStringList& files) {
    for (const QString& file : files) {
        const bool photo = isSupportedImage(nativePath(file));
        if (photo ? folderKey(QFileInfo(file).path()) == m_folder : folderKey(file) == m_folder) continue; // within reach of the arrow keys
        ++(photo ? m_photos : m_rest);
    }
    if (m_photos + m_rest > 0) m_counted.start(kCountMs);
}

void OpenRequests::lost() {
    const QString name = QFileInfo(m_path).fileName(); // none for the root of a drive
    say(QCoreApplication::translate("OpenRequests", "“%1” wasn't opened, because you went somewhere else meanwhile.").arg(glancelot::detail::displayName(name.isEmpty() ? QDir::toNativeSeparators(m_path) : name)));
}

bool OpenRequests::slideshowSteps() const { // the step that begins now is the slideshow's, not the person's (ui/Main.qml)
    return m_window && m_window->property("slideshowSteps").toBool();
}

void OpenRequests::say(const QString& text) { // in the window, until the person closes it (ui/DeleteFlow.qml)
    QObject* notices = m_window ? m_window->findChild<QObject*>("deleteFlow") : nullptr;
    if (notices) QMetaObject::invokeMethod(notices, "keepNotice", Q_ARG(QVariant, text), Q_ARG(QVariant, QStringLiteral("warning")));
}

bool OpenRequests::follow(InstanceRouter& router, QWindow* window, const QStringList& own) {
    m_router = &router;
    m_window = window;
    connect(qGuiApp, &QGuiApplication::focusWindowChanged, this, [this](QWindow* focused) { if (focused) m_router->used(); });
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { m_router->stop(); }); // whoever asks now opens a window of its own
    const auto arrivals = router.take(true);
    open(arrivals.open.isEmpty() ? own : arrivals.open);
    count(arrivals.open.isEmpty() ? arrivals.more : own + arrivals.more);
    router.started([this] { QMetaObject::invokeMethod(this, &OpenRequests::take, Qt::QueuedConnection); });
    return !own.isEmpty() || !arrivals.open.isEmpty();
}

void OpenRequests::take() {
    // A question on screen is about the files that were open when it was asked. The other process opens its own window then.
    // So does one that comes while this window is closing, or is about to close by itself when its marks are saved.
    const auto arrivals = m_router->take(m_window && m_window->isVisible() && !m_window->property("modalOpen").toBool() && !m_window->property("closesAfterSaving").toBool());
    open(arrivals.open);
    count(arrivals.more);
    if (arrivals.open.isEmpty() || !m_window) return;
    QMetaObject::invokeMethod(m_window.data(), "showCanvas"); // as after a drop
    comeToFront();
}

void OpenRequests::comeToFront() {
    if (m_window->windowStates() & Qt::WindowMinimized) m_window->setWindowStates(m_window->windowStates() & ~Qt::WindowMinimized); // maximized stays so
    m_window->raise();
    m_window->requestActivate();
    m_front.start(kFrontMs);
}
}
