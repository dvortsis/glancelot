#include "open_requests.hpp"
#include "../core/system_path.hpp"
#include "glancelot/navigation.hpp"
#include "glancelot/viewer_controller.hpp"
#include "instance_router.hpp"
#include <QFile>
#include <QGuiApplication>
#include <QThread>
#include <filesystem>
#include <memory>

namespace glancelot {
namespace {
constexpr int kFrontMs = 400; // until the window system has shown whether it lets the window come to the front
std::filesystem::path nativePath(const QString& path) {
#ifdef Q_OS_WIN
    return std::filesystem::path(path.toStdWString());
#else
    return std::filesystem::path(QFile::encodeName(path).constData());
#endif
}
}

OpenRequests::OpenRequests(ViewerController& viewer, QObject* parent) : QObject(parent), m_viewer(viewer) {
    m_patience.setSingleShot(true);
    connect(&m_patience, &QTimer::timeout, this, &OpenRequests::openPhoto);
    m_front.setSingleShot(true);
    connect(&m_front, &QTimer::timeout, this, [this] { if (m_window && !m_window->isActive()) m_window->alert(0); }); // the taskbar button
}
OpenRequests::~OpenRequests() { if (m_router) m_router->stop(); }

void OpenRequests::open(const QStringList& files) {
    if (files.isEmpty()) return;
    const quint64 number = ++m_number;
    m_path = files.first();
    m_asking = true;
    m_opened = false;
    m_patience.stop();
    // Nearly always a photo, which then waits for nothing. A folder can have such a name too; the answer says so.
    const bool photo = isSupportedImage(nativePath(m_path));
    if (photo || m_questions >= kMostQuestions) openPhoto();
    if (m_questions >= kMostQuestions) { m_asking = false; return; }
    if (!photo) m_patience.start(kPatienceMs);
    ++m_questions;
    const auto folder = std::make_shared<bool>(false);
    auto* thread = QThread::create([folder, path = nativePath(m_path)] {
        std::error_code error;
        *folder = std::filesystem::is_directory(detail::systemPath(path), error);
    });
    connect(thread, &QThread::finished, this, [this, number, folder] { --m_questions; answered(number, *folder); });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

void OpenRequests::answered(quint64 number, bool folder) {
    if (number != m_number || !m_asking) return;
    m_patience.stop();
    m_asking = false;
    if (!m_opened) { // within m_patience: still what the person asked for last
        if (!folder) { openPhoto(); return; }
    } else if (!folder || m_viewer.filePath() != m_path) return; // it is a photo, or the person has gone on meanwhile
    m_viewer.navigateDirectory(QString(m_path)); // a copy: a receiver may ask for the next one
}

void OpenRequests::openPhoto() {
    m_opened = true;
    m_viewer.open(QString(m_path)); // says what is wrong if it can't
}

QStringList OpenRequests::follow(InstanceRouter& router, QWindow* window) {
    m_router = &router;
    m_window = window;
    connect(qGuiApp, &QGuiApplication::focusWindowChanged, this, [this](QWindow* focused) { if (focused) m_router->used(); });
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { m_router->stop(); }); // whoever asks now opens a window of its own
    const QStringList files = router.take(true);
    router.started([this] { QMetaObject::invokeMethod(this, &OpenRequests::take, Qt::QueuedConnection); });
    return files;
}

void OpenRequests::take() {
    // A question on screen is about the files that were open when it was asked. The other process opens its own window then.
    const QStringList files = m_router->take(!m_window || !m_window->property("modalOpen").toBool());
    if (files.isEmpty()) return;
    open(files);
    if (!m_window) return;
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
