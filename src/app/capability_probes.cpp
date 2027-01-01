#include "capability_probes.hpp"
#include "io_job_lease.hpp"
#include "../worker/decode_protocol.hpp"
#include "../core/system_path.hpp"
#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <filesystem>
#include <string>
#include <vector>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <sys/stat.h>
#include <sys/statvfs.h>
#endif

namespace glancelot::detail {
namespace {
constexpr qsizetype kMaxFormats = 32;

std::optional<QStringList> formatNames(const QJsonValue& value) {
    static const QRegularExpression name(QStringLiteral("\\A[a-z0-9]{1,16}\\z"));
    if (!value.isArray() || value.toArray().size() > kMaxFormats) return std::nullopt;
    QStringList names;
    for (const QJsonValue& entry : value.toArray()) {
        if (!name.match(entry.toString()).hasMatch() || names.contains(entry.toString())) return std::nullopt;
        names.append(entry.toString());
    }
    return names;
}

// The kind of a drive doesn't change, and finding it out takes more than the rest of the look. `volume` names the drive and what is in
// it, so another stick at the same letter is another one.
StorageDeviceType storageOf(const QString& volume, const QString& directory) {
    static QMutex& mutex = *new QMutex; // never destroyed: a thread that hangs can come back while the program ends
    static auto& known = *new QHash<QString, StorageDeviceType>;
    {
        const QMutexLocker lock(&mutex);
        if (const auto found = known.constFind(volume); found != known.cend()) return *found;
    }
    const StorageDeviceType type = IoScheduler::instance().detectStorageType(directory);
    const QMutexLocker lock(&mutex);
    if (known.size() >= 64) known.clear();
    if (type != StorageDeviceType::Unknown) known.insert(volume, type);
    return type;
}
}

std::optional<DecoderFacts> decoderFacts(const QByteArray& output) {
    if (output.size() > kMaxControlBytes || !output.endsWith('\n') || output.count('\n') != 1) return std::nullopt;
    QJsonParseError error;
    const QJsonObject answer = QJsonDocument::fromJson(output, &error).object();
    if (error.error != QJsonParseError::NoError || answer.value("protocol").toInt() != kDecodeProtocolVersion
        || answer.value("phase").toString() != QLatin1String("capabilities")) return std::nullopt;
    const auto formats = formatNames(answer.value("formats")), missing = formatNames(answer.value("missing"));
    static const QRegularExpression version(QStringLiteral("\\A[0-9]{1,3}(\\.[0-9]{1,3}){1,3}\\z"));
    const QString qt = answer.value("qt").toString();
    if (!formats || !missing || (formats->isEmpty() && missing->isEmpty()) || !version.match(qt).hasMatch()) return std::nullopt;
    for (const QString& name : *missing) if (formats->contains(name)) return std::nullopt;
    return DecoderFacts{*formats, *missing, qt};
}

DecoderProbe::DecoderProbe(QObject* owner, Done done) : m_owner(owner), m_done(std::move(done)) {
    m_deadline.setSingleShot(true);
    QObject::connect(&m_deadline, &QTimer::timeout, owner, [this] { finish(std::nullopt, DecoderFailure::TimedOut); });
}
DecoderProbe::~DecoderProbe() {
    m_deadline.disconnect(m_owner);
    if (m_process) retireIoProcess(m_process, {}, m_owner);
}

void DecoderProbe::start(const QString& program, int deadlineMs) {
    if (m_process) return;
    auto* process = new QProcess(m_owner);
    m_process = process;
    process->setStandardInputFile(QProcess::nullDevice());
    process->setStandardErrorFile(QProcess::nullDevice()); // nobody reads it, so it must not fill the memory
    QObject::connect(process, &QProcess::readyReadStandardOutput, m_owner, [this, process] {
        if (process != m_process) return;
        m_output += process->readAllStandardOutput();
        if (m_output.size() > kMaxControlBytes) finish(std::nullopt, DecoderFailure::Unusable);
    });
    QObject::connect(process, &QProcess::errorOccurred, m_owner, [this, process](QProcess::ProcessError error) {
        if (process == m_process && error == QProcess::FailedToStart) finish(std::nullopt, DecoderFailure::NotStarted);
    });
    QObject::connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), m_owner, [this, process](int code, QProcess::ExitStatus exit) {
        if (process != m_process) return;
        m_output += process->readAllStandardOutput();
        finish(code == 0 && exit == QProcess::NormalExit ? decoderFacts(m_output) : std::nullopt, DecoderFailure::Unusable);
    });
    m_deadline.start(deadlineMs);
    process->start(program, {QStringLiteral("--capabilities")});
}

void DecoderProbe::finish(const std::optional<DecoderFacts>& facts, DecoderFailure failure) {
    m_deadline.stop();
    retireIoProcess(std::exchange(m_process, nullptr), {}, m_owner); // kills it if it still runs
    m_output.clear();
    if (m_done) m_done(facts, failure);
}

SourceFacts lookAtSource(const QString& directory) {
    SourceFacts facts;
    QString identity;
#ifdef Q_OS_WIN
    const std::filesystem::path path(QDir::toNativeSeparators(directory).toStdWString());
    const DWORD attributes = GetFileAttributesW(systemPath(path).c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND || error == ERROR_INVALID_DRIVE || error == ERROR_BAD_NETPATH
            || error == ERROR_BAD_NET_NAME || error == ERROR_NOT_READY) facts.reach = SourceFacts::Reach::Gone;
        return facts;
    }
    facts.reach = SourceFacts::Reach::Here;
    std::vector<wchar_t> volume(32768);
    if (!GetVolumePathNameW(path.c_str(), volume.data(), DWORD(volume.size()))) return facts;
    std::wstring name = volume.data();
    if (name.empty() || name.back() != L'\\') name += L'\\';
    DWORD flags = 0, serial = 0;
    if (!GetVolumeInformationW(name.c_str(), nullptr, 0, &serial, nullptr, &flags, nullptr, 0)) return facts;
    facts.readOnly = (flags & FILE_READ_ONLY_VOLUME) != 0;
    identity = QString::fromStdWString(name).toCaseFolded() + QLatin1Char(' ') + QString::number(serial);
#else
    const QByteArray path = QFile::encodeName(directory);
    struct stat folder {};
    if (::stat(path.constData(), &folder) != 0) {
        const int error = errno;
        if (error == ENOENT || error == ENOTDIR || error == ENODEV || error == ESTALE) facts.reach = SourceFacts::Reach::Gone;
        return facts;
    }
    facts.reach = SourceFacts::Reach::Here;
    struct statvfs volume {};
    if (::statvfs(path.constData(), &volume) != 0) return facts;
    facts.readOnly = (volume.f_flag & ST_RDONLY) != 0;
    identity = QString::number(quint64(folder.st_dev)) + QLatin1Char(' ') + QString::number(quint64(volume.f_fsid));
#endif
    auto& scheduler = IoScheduler::instance(); // only now: it holds a lock while it asks the drive, and this drive has just answered
    facts.storageIsSetting = scheduler.profile() != StorageProfile::Auto;
    facts.storage = facts.storageIsSetting ? scheduler.effectiveStorageType({}) : storageOf(identity, directory);
    return facts;
}
}
