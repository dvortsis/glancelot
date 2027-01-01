#include "recovery_ux.hpp"
#include "drive_look.hpp"
#include "shared_file_read.hpp"
#include "../core/photo_extensions.hpp"
#include <QCoreApplication>
#include <QFileInfo>

namespace glancelot {
RecoveryUx::RecoveryUx(QObject* parent) : QObject(parent) {
    m_patience.setSingleShot(true);
    connect(&m_patience, &QTimer::timeout, this, [this] { m_move.told = true; emit changed(); });
}

void RecoveryUx::set(const Facts& facts) {
    if (facts == m_facts) return;
    m_facts = facts;
    emit changed();
}

void RecoveryUx::begin(Move::Kind kind, const QString& folder, const QString& photo) {
    end(End::Overtaken);
    Move next;
    next.number = m_move.number + 1; next.kind = kind; next.folder = folder; next.photo = photo;
    if (kind != Move::Kind::Photo && kind != Move::Kind::Step) next.phase = Move::Phase::Press;
    m_move = next; m_since.start();
    if (moving()) {
        int patience = kPatienceMs;
#ifdef GLANCELOT_FS_WATCH_TESTING
        if (drive_look::testPatienceMs > 0) patience = drive_look::testPatienceMs;
#endif
        m_patience.start(patience);
    }
    emit began();
    if (moving()) emit changed();
}

void RecoveryUx::aim(const QString& folder, const QString& photo) {
    m_move.folder = folder; m_move.photo = photo;
    emit changed();
}

void RecoveryUx::lists(quint64 job) {
    if (!moving()) return;
    m_move.phase = Move::Phase::Lists; m_move.job = job;
    emit changed();
}

bool RecoveryUx::end(End how) {
    if (!moving()) return false;
    m_move.phase = Move::Phase::Over; m_move.told = false; m_patience.stop();
    emit ended(how);
    emit changed();
    if (how != End::Arrived) emit stayed();
    return true;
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

void RecoveryUx::ask() {
    if (!moving()) return;
    m_move.phase = Move::Phase::Asks; m_move.asked = false;
    if (m_running < kMostLooks) question(); // otherwise when one of them has been answered
}

void RecoveryUx::question() {
    m_move.asked = true; ++m_running;
    drive_look::ask(this, [file = m_move.photo] { drive_look::before(file); return int(detail::fileStamp(file).file); },
        [this, number = m_move.number, file = m_move.photo](int there) {
            --m_running;
            if (number == m_move.number && file == m_move.photo && m_move.phase == Move::Phase::Asks) emit answered(there != 0);
            else if (m_move.phase == Move::Phase::Asks && !m_move.asked) question();
        });
}
}
