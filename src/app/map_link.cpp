#include "map_link.hpp"
#include "glancelot/metadata_model.hpp"
#include "glancelot/settings_file.hpp"
#include "open_address.hpp"
#include "settings_retry.hpp"
#include <QClipboard>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QJsonObject>
#include <QtQml/qqml.h>
#include <cmath>

namespace {
// Registered here, not in app/main.cpp, so the app and every test that compiles this unit see the same type (as AboutLinks).
void registerMapLink() {
    qmlRegisterSingletonType<MapLink>("Glancelot", 1, 0, "MapLink", [](QQmlEngine*, QJSEngine*) -> QObject* { return new MapLink; });
}
Q_COREAPP_STARTUP_FUNCTION(registerMapLink)

const QString kWithoutAsking = QStringLiteral("mapWithoutAsking");
QString degrees(double value) { return QString::number(value, 'f', 6); } // about 10 cm; never in the style of a language
}

MapLink::MapLink(QObject* parent) : QObject(parent), m_asks(asksNow()) {}

QString MapLink::host() const { return QStringLiteral("www.openstreetmap.org"); }

bool MapLink::asksNow() {
    QJsonObject settings;
    return !glancelot::readSettings(settings).ok() || !settings.value(kWithoutAsking).toBool();
}

void MapLink::setAsks(bool value) {
    if (value == m_asks) return;
    m_asks = value;
    m_notSaved = false;
    emit asksChanged();
    const auto edit = [value](QJsonObject& settings) { if (value) settings.remove(kWithoutAsking); else settings[kWithoutAsking] = true; };
    if (!glancelot::settings_detail::saveWithRetry(this, kWithoutAsking, edit, [this](glancelot::SettingsStatus status) { saved(status.ok()); })) saved(false);
}

void MapLink::saved(bool ok) {
    if (ok || m_notSaved) return;
    m_notSaved = true;
    m_asks = asksNow();
    emit asksChanged();
}

void MapLink::reload() {
    if (!m_asks) glancelot::settings_detail::cancelPendingSettings(this, kWithoutAsking); // written later, it would undo a reset
    refresh();
}

void MapLink::refresh() {
    if (glancelot::settings_detail::hasPendingSettings(this)) return;
    const bool value = asksNow();
    if (value == m_asks && !m_notSaved) return;
    m_asks = value;
    m_notSaved = false;
    emit asksChanged();
}

QString MapLink::problem(QObject* details) const {
    const auto* model = qobject_cast<const MetadataModel*>(details);
    if (!model) return QStringLiteral("none");
    const auto& record = model->record();
    if (!record.hasGps) return record.gpsLatitudeStr.isEmpty() && record.gpsLongitudeStr.isEmpty() ? QStringLiteral("none") : QStringLiteral("partial");
    if (!(std::abs(record.latitude) <= 90.0 && std::abs(record.longitude) <= 180.0)) return QStringLiteral("partial"); // also for what is no number
    const QString zero = degrees(0);
    return degrees(std::abs(record.latitude)) == zero && degrees(std::abs(record.longitude)) == zero ? QStringLiteral("zero") : QString();
}

QString MapLink::coordinates(QObject* details) const {
    if (!problem(details).isEmpty()) return {};
    const auto& record = qobject_cast<const MetadataModel*>(details)->record();
    return degrees(record.latitude) + QStringLiteral(", ") + degrees(record.longitude);
}

bool MapLink::open(QObject* details) const {
    if (!problem(details).isEmpty()) return false;
    const auto& record = qobject_cast<const MetadataModel*>(details)->record();
    return glancelot::openAddress(QUrl(QStringLiteral("https://%1/?mlat=%2&mlon=%3#map=15/%2/%3").arg(host(), degrees(record.latitude), degrees(record.longitude)), QUrl::StrictMode));
}

bool MapLink::copy(QObject* details) const {
    const QString text = coordinates(details);
    if (text.isEmpty()) return false;
    QGuiApplication::clipboard()->setText(text);
    return true;
}
