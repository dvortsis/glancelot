#include "recovery_ux.hpp"
#include "drive_look.hpp"
#include "shared_file_read.hpp"
#include "../core/photo_extensions.hpp"
#include <QCoreApplication>
#include <QFileInfo>
#include <algorithm>
#include <utility>

namespace glancelot {
RecoveryUx::RecoveryUx(QObject* parent) : QObject(parent) {
    m_patience.setSingleShot(true);
    connect(&m_patience, &QTimer::timeout, this, [this] { m_waited = true; emit changed(); });
}

void RecoveryUx::set(const Facts& facts) {
    if (facts == m_facts) return;
    m_facts = facts;
    emit changed();
}

void RecoveryUx::begin(bool open, const QString& folder) {
    const bool told = m_moving || open;
    ++m_move; m_moving = open; m_waited = false; m_folder.clear(); m_patience.stop(); m_since.start();
    forget();
    if (open && !folder.isEmpty()) { m_folder = folder; m_patience.start(kPatienceMs); }
    emit began();
    if (told) emit changed();
}

void RecoveryUx::waitFor(const QString& folder) {
    if (!m_moving || m_folder == folder) return;
    m_folder = folder;
    if (!m_waited && !m_patience.isActive()) m_patience.start(int(std::max<qint64>(0, kPatienceMs - m_since.elapsed())));
    emit changed();
}

void RecoveryUx::end(quint64 move) {
    if (!m_moving || move != m_move) return;
    m_moving = m_waited = false; m_folder.clear(); m_patience.stop();
    emit changed();
    emit ended();
}

QString RecoveryUx::lostFolderText() {
    return QCoreApplication::translate("Status", "Glancelot can't reach this folder. Check that its drive or network share is connected, then try again.");
}

QString RecoveryUx::formatItemOf(const QString& file) {
    const QString extension = QLatin1Char('.') + QFileInfo(file).suffix().toLower();
    for (const auto& known : detail::photoExtensions()) {
        if (extension != QLatin1String(known.extension.data(), qsizetype(known.extension.size()))) continue;
        if (known.name.empty()) return QStringLiteral("decoder.raw");
        return QStringLiteral("decoder.%1.still").arg(QString::fromLatin1(known.name.data(), qsizetype(known.name.size())).toLower());
    }
    return {};
}

void RecoveryUx::look(const QString& file, std::function<void(bool)> answer) {
    ++m_serial;
    m_file = file; m_answer = std::move(answer); m_asked.start();
    if (m_running < kMostLooks) ask(); else m_queued = true;
}

void RecoveryUx::ask() {
    m_queued = false; ++m_running;
    drive_look::ask(this, [file = m_file] { drive_look::before(file); return int(detail::fileStamp(file).file); },
        [this, serial = m_serial](int there) {
            --m_running;
            if (serial == m_serial) reply(there != 0);
            if (m_queued && looking()) ask();
        });
}

void RecoveryUx::reply(bool there) { if (m_answer) std::exchange(m_answer, nullptr)(there); }
void RecoveryUx::found(const QString& file) { if (file == m_file) reply(true); }
void RecoveryUx::forget() { m_answer = nullptr; m_queued = false; }
}
