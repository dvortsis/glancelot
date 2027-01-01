#include "recovery_ux.hpp"
#include "drive_look.hpp"
#include "shared_file_read.hpp"
#include "../core/photo_extensions.hpp"
#include <QFileInfo>
#include <utility>

namespace glancelot {
RecoveryUx::RecoveryUx(QObject* parent) : QObject(parent) {
    m_patience.setSingleShot(true); m_patience.setInterval(kPatienceMs);
    connect(&m_patience, &QTimer::timeout, this, [this] { m_waited = true; emit changed(); });
    m_lookPatience.setSingleShot(true);
    connect(&m_lookPatience, &QTimer::timeout, this, [this] { settle(false); });
}

void RecoveryUx::set(const Facts& facts) {
    if (facts == m_facts) return;
    if (facts.askedFolder != m_facts.askedFolder) {
        m_waited = false;
        if (facts.askedFolder.isEmpty()) m_patience.stop(); else m_patience.start();
    }
    m_facts = facts;
    emit changed();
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

void RecoveryUx::look(const QString& file, std::function<void(bool)> answer, int patienceMs) {
    ++m_serial;
    m_file = file; m_answer = std::move(answer); m_asked.start();
    if (patienceMs > 0) m_lookPatience.start(patienceMs); else m_lookPatience.stop();
    if (m_running < kMostLooks) ask(); else m_queued = true;
}

void RecoveryUx::ask() {
    m_queued = false; ++m_running;
    drive_look::ask(this, [file = m_file] { drive_look::before(file); return int(detail::fileStamp(file).file); },
        [this, serial = m_serial](int there) {
            --m_running;
            if (serial == m_serial) settle(there != 0);
            if (m_queued && looking()) ask();
        });
}

void RecoveryUx::settle(bool there) {
    if (!m_answer) return;
    m_lookPatience.stop();
    std::exchange(m_answer, nullptr)(there);
}

void RecoveryUx::forget() { m_lookPatience.stop(); m_answer = nullptr; m_queued = false; }
}
