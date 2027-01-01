#pragma once
// BACKGROUND-PRESET-KEEP (UX-07): the backdrop behind the photo, kept in settings.json as "backdrop".
// One choice for the app, like the theme and the mouse wheel: every tab shows it, and the last choice is the one that a
// new window starts with. A window that is already open keeps its own until it closes, or until a reset or an import there
// reads the settings again, as it does for the other settings.
// QML reads and writes `canvasBackdrop.choice` (viewer_context.hpp). The canvas shows a choice at once; the file follows
// when the person has stopped stepping, because each write goes to the disk from the interface thread.
#include "canvas_backdrop_value.hpp"
#include "glancelot/settings_file.hpp"
#include "glancelot/viewer_controller.hpp"
#include "settings_retry.hpp"
#include <QJsonObject>
#include <QQmlPropertyMap>
#include <QTimer>

namespace glancelot {
// The viewer owns it, so it ends after the window and before the process gives up its settings.
class CanvasBackdrop final : public QQmlPropertyMap {
public:
    explicit CanvasBackdrop(ViewerController& viewer) : QQmlPropertyMap(&viewer) {
        timer_.setSingleShot(true);
        timer_.setInterval(250);
        QObject::connect(&timer_, &QTimer::timeout, this, [this] { save(false); });
        QObject::connect(this, &QQmlPropertyMap::valueChanged, this, [this](const QString& key, const QVariant&) {
            if (key == choiceKey()) { unsaved_ = true; timer_.start(); }
        });
        // An import or a reset has written the file: what is there now counts, not a choice that still waits.
        QObject::connect(&viewer, &ViewerController::configurationReloaded, this, [this] {
            timer_.stop();
            unsaved_ = false;
            settings_detail::cancelPendingSettings(this);
            load();
        });
        load();
    }
    ~CanvasBackdrop() override { if (unsaved_) save(true); }

private:
    static QString choiceKey() { return QStringLiteral("choice"); }
    void load() {
        QJsonObject settings;
        const QString saved = readSettings(settings).ok() ? settings.value(QStringLiteral("backdrop")).toString() : QString();
        insert(choiceKey(), validBackdrop(saved) ? saved : defaultBackdrop);
    }
    void save(bool closing) {
        timer_.stop();
        const QString choice = value(choiceKey()).toString();
        if (!validBackdrop(choice)) return;
        const auto edit = [choice](QJsonObject& settings) { settings[QStringLiteral("backdrop")] = choice; };
        const auto done = [this, choice](SettingsStatus status) {
            if (!status.ok()) qWarning("Glancelot: the canvas backdrop could not be saved"); // closing tries once more
            else if (value(choiceKey()).toString() == choice) unsaved_ = false; // not when another was picked meanwhile
        };
        if (closing) {
            settings_detail::cancelPendingSettings(this); // an earlier choice that still waits for the file would be written after this one
            done(updateSettings(edit, true));
        }
        else settings_detail::saveWithRetry(this, QStringLiteral("backdrop"), edit, done);
    }
    QTimer timer_;
    bool unsaved_ = false; // the choice isn't in the file yet: it waits, or its write failed
};
}
