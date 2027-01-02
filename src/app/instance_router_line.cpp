#include "instance_router_line.hpp"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <algorithm>
#include <limits>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <sddl.h>
#else
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace glancelot::instance {
namespace {
// Different settings mean a different app: a test, or a copy that keeps its settings elsewhere, never meets the person's own one.
QString scopeOf(const QString& who, const QString& settingsDirectory) {
    QString place = QDir::cleanPath(QFileInfo(settingsDirectory).absoluteFilePath());
#ifdef Q_OS_WIN
    place = place.toLower();
#endif
    return QString::fromLatin1(QCryptographicHash::hash((who + '|' + place).toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
}
QString newName() {
    return QStringLiteral("%1-%2").arg(QCoreApplication::applicationPid()).arg(QRandomGenerator::system()->generate(), 8, 16, QLatin1Char('0'));
}
bool isName(const QString& name) {
    static const QRegularExpression form(QStringLiteral("\\A[0-9]{1,10}-[0-9a-f]{8}\\z"));
    return form.match(name).hasMatch();
}
int milliseconds(const QDeadlineTimer& until) { // for the system's waits
    return until.isForever() ? -1 : int(std::min<qint64>(until.remainingTime(), std::numeric_limits<int>::max()));
}
constexpr int kLookMs = 50; // how often a wait looks at `stop`
// One part of a wait, and whether there is another one after it.
int part(const QDeadlineTimer& until, const std::atomic_bool* stop) {
    const int whole = milliseconds(until);
    return stop && (whole < 0 || whole > kLookMs) ? kLookMs : whole;
}
bool goesOn(const QDeadlineTimer& until, const std::atomic_bool* stop) { return stop && !*stop && !until.hasExpired(); }
}

QList<Entry> entries(const QString& folder) {
    QList<Entry> found;
    for (const QString& name : QDir(folder).entryList(QDir::Files | QDir::System | QDir::Hidden | QDir::NoDotAndDotDot))
        if (isName(name)) found.append({name, QFileInfo(folder + '/' + name).lastModified().toMSecsSinceEpoch()});
    std::sort(found.begin(), found.end(), [](const Entry& a, const Entry& b) { return a.used != b.used ? a.used > b.used : a.name > b.name; });
    return found;
}

#ifdef Q_OS_WIN
namespace {
class Owned { // a handle that closes itself
public:
    explicit Owned(HANDLE handle = nullptr) : m_handle(handle) {}
    ~Owned() { if (*this) CloseHandle(m_handle); }
    Owned(const Owned&) = delete;
    Owned& operator=(const Owned&) = delete;
    explicit operator bool() const { return m_handle && m_handle != INVALID_HANDLE_VALUE; }
    HANDLE get() const { return m_handle; }
    HANDLE* out() { return &m_handle; }
private:
    HANDLE m_handle;
};
QByteArray tokenFact(HANDLE token, TOKEN_INFORMATION_CLASS fact) {
    DWORD size = 0;
    GetTokenInformation(token, fact, nullptr, 0, &size);
    QByteArray bytes(qsizetype(size), Qt::Uninitialized);
    return size && GetTokenInformation(token, fact, bytes.data(), size, &size) ? bytes : QByteArray();
}
struct Identity {
    QString user, whole; // `whole`: with the session and the level of rights
};
Identity identityOf(HANDLE process) {
    Owned token;
    if (!OpenProcessToken(process, TOKEN_QUERY, token.out())) return {};
    const QByteArray user = tokenFact(token.get(), TokenUser), session = tokenFact(token.get(), TokenSessionId), level = tokenFact(token.get(), TokenIntegrityLevel);
    if (user.isEmpty() || session.size() < qsizetype(sizeof(DWORD)) || level.isEmpty()) return {};
    LPWSTR text = nullptr;
    if (!ConvertSidToStringSidW(reinterpret_cast<const TOKEN_USER*>(user.constData())->User.Sid, &text)) return {};
    Identity result;
    result.user = QString::fromWCharArray(text);
    LocalFree(text);
    const PSID label = reinterpret_cast<const TOKEN_MANDATORY_LABEL*>(level.constData())->Label.Sid;
    const DWORD rights = *GetSidSubAuthority(label, DWORD(*GetSidSubAuthorityCount(label) - 1));
    result.whole = QStringLiteral("%1|%2|%3").arg(result.user).arg(*reinterpret_cast<const DWORD*>(session.constData())).arg(rights);
    return result;
}
const Identity& ownIdentity() {
    static const Identity own = identityOf(GetCurrentProcess());
    return own;
}
DWORD otherEnd(HANDLE pipe) {
    ULONG pid = 0;
    DWORD flags = 0;
    if (!GetNamedPipeInfo(pipe, &flags, nullptr, nullptr, nullptr)) return 0;
    return (flags & PIPE_SERVER_END ? GetNamedPipeClientProcessId(pipe, &pid) : GetNamedPipeServerProcessId(pipe, &pid)) ? pid : 0;
}
std::wstring pipeName(const QString& folder, const QString& name) {
    return QStringLiteral("\\\\.\\pipe\\glancelot-%1-%2").arg(QFileInfo(folder).fileName(), name).toStdWString();
}
// QDir::mkpath() says no when another process makes one of these folders at the same moment, and a selection in Explorer starts many.
bool make(const QString& place) {
    if (QFileInfo(place).isDir() || QDir().mkdir(place)) return true;
    const QString above = QFileInfo(place).path();
    return (above != place && make(above) && QDir().mkdir(place)) || QFileInfo(place).isDir();
}
std::wstring native(const QString& path) { return QDir::toNativeSeparators(path).toStdWString(); }
// One read or write on an overlapped handle. What has begun is over when this returns, so its buffer may go.
DWORD transfer(HANDLE pipe, char* to, const char* from, DWORD size, const QDeadlineTimer& until, const std::atomic_bool* stop = nullptr) {
    const Owned done(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!done) return 0;
    OVERLAPPED state{};
    state.hEvent = done.get();
    DWORD count = 0;
    const BOOL now = to ? ReadFile(pipe, to, size, nullptr, &state) : WriteFile(pipe, from, size, nullptr, &state);
    if (!now) {
        if (GetLastError() != ERROR_IO_PENDING) return 0;
        DWORD result = WAIT_TIMEOUT;
        do result = WaitForSingleObject(done.get(), DWORD(part(until, stop)));
        while (result == WAIT_TIMEOUT && goesOn(until, stop));
        if (result != WAIT_OBJECT_0) CancelIoEx(pipe, &state);
    }
    return GetOverlappedResult(pipe, &state, &count, TRUE) ? count : 0;
}
}

QByteArray Line::read(qsizetype size, QDeadlineTimer until, const std::atomic_bool* stop) {
    QByteArray bytes(size, Qt::Uninitialized);
    for (qsizetype at = 0; at < size;) {
        const DWORD count = *this ? transfer(HANDLE(m_handle), bytes.data() + at, nullptr, DWORD(size - at), until, stop) : 0;
        if (!count) return {};
        at += count;
    }
    return bytes;
}
bool Line::write(const QByteArray& bytes, QDeadlineTimer until) {
    for (qsizetype at = 0; at < bytes.size();) {
        const DWORD count = *this ? transfer(HANDLE(m_handle), nullptr, bytes.constData() + at, DWORD(bytes.size() - at), until) : 0;
        if (!count) return false;
        at += count;
    }
    return bool(*this);
}
bool Line::gone() const { return !*this || !PeekNamedPipe(HANDLE(m_handle), nullptr, 0, nullptr, nullptr, nullptr); }
bool Line::trusted() const {
#ifdef GLANCELOT_INSTANCE_TESTING
    if (testStranger) return false;
#endif
    const DWORD pid = *this ? otherEnd(HANDLE(m_handle)) : 0;
    const Owned process(pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr);
    return process && !ownIdentity().whole.isEmpty() && identityOf(process.get()).whole == ownIdentity().whole;
}
void Line::letComeToFront() const {
    if (const DWORD pid = *this ? otherEnd(HANDLE(m_handle)) : 0) AllowSetForegroundWindow(pid);
}
void Line::close() {
    if (*this) CloseHandle(HANDLE(m_handle)); // what was written and not read yet still arrives
    m_handle = kNone;
}

QString folder(const QString& settingsDirectory) {
    if (settingsDirectory.isEmpty() || ownIdentity().whole.isEmpty()) return {};
    const QString place = QDir::cleanPath(QFileInfo(settingsDirectory).absoluteFilePath()) + "/open-windows/" + scopeOf(ownIdentity().whole, settingsDirectory);
    return make(place) ? place : QString();
}
void forget(const QString& folder, const QString& name) {
    if (isName(name)) DeleteFileW(native(folder + '/' + name).c_str());
}
Line connectTo(const QString& folder, const QString& name, QDeadlineTimer until, bool* dead) {
    const std::wstring pipe = pipeName(folder, name);
    *dead = false;
    for (;;) {
        // The other end may learn who this is, and no more.
        const HANDLE handle = CreateFileW(pipe.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                          FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (handle != INVALID_HANDLE_VALUE) return Line(Line::Handle(handle));
        const DWORD error = GetLastError();
        *dead = error == ERROR_FILE_NOT_FOUND;
        if (error != ERROR_PIPE_BUSY || until.hasExpired()) return {};
        WaitNamedPipeW(pipe.c_str(), DWORD(std::max(1, milliseconds(until)))); // the next turn says what came of it
    }
}

struct Listener::Private {
    QString folder, name;
    PSECURITY_DESCRIPTOR access = nullptr;
    HANDLE entry = INVALID_HANDLE_VALUE, pipe = INVALID_HANDLE_VALUE;
    HANDLE connected = CreateEventW(nullptr, TRUE, FALSE, nullptr), woken = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    OVERLAPPED state{};
    bool waiting = false;
    HANDLE another(bool first) const {
        SECURITY_ATTRIBUTES attributes{DWORD(sizeof(SECURITY_ATTRIBUTES)), access, FALSE};
        return CreateNamedPipeW(pipeName(folder, name).c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
                                PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, PIPE_UNLIMITED_INSTANCES, 4096, 65536, 0, &attributes);
    }
};
Listener::Listener() : d(std::make_unique<Private>()) {}
Listener::~Listener() {
    close();
    if (d->connected) CloseHandle(d->connected);
    if (d->woken) CloseHandle(d->woken);
}
bool Listener::open(const QString& folder) {
    if (folder.isEmpty() || !d->connected || !d->woken) return false;
    d->folder = folder;
    d->name = newName();
    // This user and nobody else, whatever the folder or the system says.
    const std::wstring rule = QStringLiteral("D:P(A;;GA;;;%1)").arg(ownIdentity().user).toStdWString();
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(rule.c_str(), SDDL_REVISION_1, &d->access, nullptr)) { d->access = nullptr; return false; }
    d->pipe = d->another(true);
    if (d->pipe == INVALID_HANDLE_VALUE) return false;
    // Windows removes the entry with this process, however it ends.
    d->entry = CreateFileW(native(folder + '/' + d->name).c_str(), GENERIC_WRITE | DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           CREATE_NEW, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (d->entry == INVALID_HANDLE_VALUE) { close(); return false; }
    used();
    return true;
}
QString Listener::name() const { return d->name; }
Listener::Event Listener::wait(Line& line) {
    if (d->pipe == INVALID_HANDLE_VALUE) d->pipe = d->another(false);
    if (d->pipe == INVALID_HANDLE_VALUE) return Event::Failed;
    bool ready = false;
    if (!d->waiting) {
        d->state = {};
        d->state.hEvent = d->connected;
        if (!ConnectNamedPipe(d->pipe, &d->state)) {
            const DWORD error = GetLastError();
            ready = error == ERROR_PIPE_CONNECTED;
            d->waiting = error == ERROR_IO_PENDING;
            if (!ready && !d->waiting) { // somebody came and went
                const Owned old(d->pipe);
                d->pipe = d->another(false); // before the old one goes: without any, this process would look dead
                return d->pipe == INVALID_HANDLE_VALUE ? Event::Failed : Event::Woken;
            }
        } else ready = true;
    }
    if (!ready) {
        const HANDLE both[]{d->woken, d->connected};
        const DWORD which = WaitForMultipleObjects(2, both, FALSE, INFINITE);
        if (which == WAIT_OBJECT_0) return Event::Woken;
        if (which != WAIT_OBJECT_0 + 1) return Event::Failed;
        d->waiting = false;
    }
    line = Line(Line::Handle(d->pipe)); // one that failed to connect reads as gone
    d->pipe = d->another(false);        // there is always a place for the next one, also while this one is served
    return Event::Connected;
}
void Listener::wake() { SetEvent(d->woken); }
void Listener::used() {
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    if (d->entry != INVALID_HANDLE_VALUE) SetFileTime(d->entry, nullptr, nullptr, &now);
}
void Listener::close() {
    if (d->entry != INVALID_HANDLE_VALUE) CloseHandle(std::exchange(d->entry, INVALID_HANDLE_VALUE));
    if (d->pipe != INVALID_HANDLE_VALUE) {
        if (std::exchange(d->waiting, false)) {
            DWORD count = 0;
            CancelIoEx(d->pipe, &d->state);
            GetOverlappedResult(d->pipe, &d->state, &count, TRUE); // `state` is in use until then
        }
        CloseHandle(std::exchange(d->pipe, INVALID_HANDLE_VALUE));
    }
    if (d->access) LocalFree(std::exchange(d->access, nullptr));
}

#else
namespace {
bool address(const QString& path, sockaddr_un& to) {
    const QByteArray bytes = QFile::encodeName(path);
    to = {};
    to.sun_family = AF_UNIX;
    if (bytes.isEmpty() || bytes.size() >= qsizetype(sizeof(to.sun_path))) return false; // the system's limit is about 100 characters
    std::copy(bytes.begin(), bytes.end(), to.sun_path);
    return true;
}
bool ready(int fd, short what, const QDeadlineTimer& until, const std::atomic_bool* stop = nullptr) {
    for (;;) {
        pollfd one{fd, what, 0};
        const int count = ::poll(&one, 1, part(until, stop));
        if (count > 0) return true; // also when it has failed: the next call says so
        if (count == 0 ? !goesOn(until, stop) : errno != EINTR) return false;
    }
}
// A folder that only this user can enter, and that nobody else made.
bool isPrivate(const QByteArray& folder, mode_t others) {
    struct stat about{};
    return ::lstat(folder.constData(), &about) == 0 && S_ISDIR(about.st_mode) && about.st_uid == ::geteuid() && (about.st_mode & others) == 0;
}
}

QByteArray Line::read(qsizetype size, QDeadlineTimer until, const std::atomic_bool* stop) {
    QByteArray bytes(size, Qt::Uninitialized);
    for (qsizetype at = 0; at < size;) {
        const ssize_t count = *this ? ::recv(int(m_handle), bytes.data() + at, size_t(size - at), 0) : 0;
        if (count > 0) { at += count; continue; }
        if (count == 0 || (errno != EAGAIN && errno != EINTR) || !ready(int(m_handle), POLLIN, until, stop)) return {};
    }
    return bytes;
}
bool Line::write(const QByteArray& bytes, QDeadlineTimer until) {
    for (qsizetype at = 0; at < bytes.size();) {
        if (!*this) return false;
        const ssize_t count = ::send(int(m_handle), bytes.constData() + at, size_t(bytes.size() - at), MSG_NOSIGNAL);
        if (count >= 0) { at += count; continue; }
        if ((errno != EAGAIN && errno != EINTR) || !ready(int(m_handle), POLLOUT, until)) return false;
    }
    return bool(*this);
}
bool Line::gone() const {
    char next = 0;
    if (!*this) return true;
    const ssize_t count = ::recv(int(m_handle), &next, 1, MSG_PEEK | MSG_DONTWAIT);
    return count == 0 || (count < 0 && errno != EAGAIN && errno != EINTR);
}
bool Line::trusted() const {
#ifdef GLANCELOT_INSTANCE_TESTING
    if (testStranger) return false;
#endif
    ucred other{};
    socklen_t size = sizeof(other);
    return *this && ::getsockopt(int(m_handle), SOL_SOCKET, SO_PEERCRED, &other, &size) == 0 && other.uid == ::geteuid();
}
void Line::letComeToFront() const {} // the window system decides
void Line::close() {
    if (*this) ::close(int(m_handle));
    m_handle = kNone;
}

QString folder(const QString& settingsDirectory) {
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (settingsDirectory.isEmpty() || !QDir::isAbsolutePath(runtime) || !isPrivate(QFile::encodeName(QDir::cleanPath(runtime)), S_IWGRP | S_IWOTH)) return {};
    // One user can have two sessions on two screens. A window on the other one would be of no use.
    const QString who = QStringLiteral("%1|%2|%3").arg(::geteuid()).arg(qEnvironmentVariable("WAYLAND_DISPLAY"), qEnvironmentVariable("DISPLAY"));
    const QString place = QDir::cleanPath(runtime) + "/glancelot-" + scopeOf(who, settingsDirectory);
    const QByteArray name = QFile::encodeName(place);
    if (::mkdir(name.constData(), S_IRWXU) != 0 && errno != EEXIST) return {};
    return isPrivate(name, S_IRWXG | S_IRWXO) ? place : QString();
}
void forget(const QString& folder, const QString& name) {
    if (isName(name)) ::unlink(QFile::encodeName(folder + '/' + name).constData());
}
Line connectTo(const QString& folder, const QString& name, QDeadlineTimer until, bool* dead) {
    *dead = false;
    sockaddr_un to;
    if (!address(folder + '/' + name, to)) return {};
    Line line(::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0));
    while (line) {
        if (::connect(int(line.m_handle), reinterpret_cast<const sockaddr*>(&to), sizeof(to)) == 0) return line;
        *dead = errno == ECONNREFUSED || errno == ENOENT;
        if ((errno != EAGAIN && errno != EINTR) || until.hasExpired()) break;
        ::poll(nullptr, 0, 2); // its queue is full
    }
    return {};
}

struct Listener::Private {
    QString path, name;
    int fd = -1, woken = ::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
};
Listener::Listener() : d(std::make_unique<Private>()) {}
Listener::~Listener() {
    close();
    if (d->woken >= 0) ::close(d->woken);
}
bool Listener::open(const QString& folder) {
    if (folder.isEmpty() || d->woken < 0) return false;
    d->name = newName();
    d->path = folder + '/' + d->name;
    const QString making = d->path + '~'; // gets its name once it can answer, or others would take it for a dead one
    sockaddr_un to;
    if (!address(making, to)) return false;
    d->fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (d->fd < 0) return false;
    if (::bind(d->fd, reinterpret_cast<const sockaddr*>(&to), sizeof(to)) == 0) {
        if (::listen(d->fd, 128) == 0 && ::rename(to.sun_path, QFile::encodeName(d->path).constData()) == 0) return true;
        ::unlink(to.sun_path);
    }
    ::close(std::exchange(d->fd, -1));
    return false;
}
QString Listener::name() const { return d->name; }
Listener::Event Listener::wait(Line& line) {
    for (;;) {
        pollfd both[]{{d->woken, POLLIN, 0}, {d->fd, POLLIN, 0}};
        if (::poll(both, 2, -1) < 0) { if (errno == EINTR) continue; return Event::Failed; }
        if (both[0].revents) {
            quint64 count = 0;
            return ::read(d->woken, &count, sizeof(count)) < 0 && errno != EAGAIN ? Event::Failed : Event::Woken;
        }
        if (both[1].revents & (POLLERR | POLLNVAL)) return Event::Failed;
        const int fd = ::accept4(d->fd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (fd >= 0) { line = Line(fd); return Event::Connected; }
        if (errno != EAGAIN && errno != EINTR && errno != ECONNABORTED) return Event::Failed;
    }
}
void Listener::wake() {
    const quint64 one = 1;
    [[maybe_unused]] const auto written = ::write(d->woken, &one, sizeof(one));
}
void Listener::used() { if (d->fd >= 0) ::utimensat(AT_FDCWD, QFile::encodeName(d->path).constData(), nullptr, 0); }
void Listener::close() {
    if (d->fd < 0) return;
    ::unlink(QFile::encodeName(d->path).constData());
    ::close(std::exchange(d->fd, -1));
}
#endif
}
