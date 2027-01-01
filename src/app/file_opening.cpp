#include "file_opening.hpp"
#include "glancelot/settings_file.hpp"
#include "glancelot/viewer_controller.hpp"
#include "settings_retry.hpp"
#include <QJsonObject>

namespace glancelot {
namespace { const QString kNewWindow = QStringLiteral("openInNewWindow"); }

FileOpening::FileOpening(ViewerController& viewer, QObject* parent) : QObject(parent), m_newWindow(newWindowWanted()) {
    connect(&viewer, &ViewerController::configurationReloaded, this, &FileOpening::refresh);
}

bool FileOpening::newWindowWanted() {
    QJsonObject settings;
    return readSettings(settings).ok() && settings.value(kNewWindow).toBool();
}

void FileOpening::setNewWindow(bool value) {
    if (value == m_newWindow) return;
    m_newWindow = value;
    m_notSaved = false;
    emit changed();
    if (!settings_detail::saveWithRetry(this, kNewWindow, [value](QJsonObject& settings) { settings[kNewWindow] = value; },
                                        [this](SettingsStatus status) { saved(status.ok()); })) saved(false);
}

void FileOpening::saved(bool ok) {
    if (ok || m_notSaved) return;
    m_notSaved = true;
    m_newWindow = newWindowWanted(); // what the next photo will really do
    emit changed();
}

void FileOpening::refresh() {
    if (settings_detail::hasPendingSettings(this)) return;
    const bool value = newWindowWanted();
    if (value == m_newWindow && !m_notSaved) return;
    m_newWindow = value;
    m_notSaved = false;
    emit changed();
}
}
