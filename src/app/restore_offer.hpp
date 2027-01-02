#pragma once
// B9 (F057): the tabs that were open when Glancelot ended without closing. The next start goes back to them by itself (restoreWindow()),
// except when it was asked to open something: that wins, and its first saved position takes the place of the tabs in the settings. So they
// are kept here for as long as the window is open, and the person is asked (ui/WorkspaceRestore.qml). Restoring adds them beside what is
// open and goes to the one that was active; each of the others opens when somebody switches to it (F015). Nothing here asks a drive. A
// folder that is gone or slow is a tab like any other then, with Retry and Esc (E4).
#include "glancelot/recovery_checkpoint.hpp"
#include <QObject>
#include <functional>

class ViewerController;

namespace glancelot {
class RestoreOffer final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)          // how many tabs
    Q_PROPERTY(QString name READ name NOTIFY changed)        // the folder of the one that was active
    Q_PROPERTY(bool noRoom READ noRoom NOTIFY changed)       // these are what didn't fit in beside the tabs that are open
    Q_PROPERTY(bool safeMode READ safeMode NOTIFY changed)
    Q_PROPERTY(QString resetFile READ resetFile NOTIFY changed) // where --reset-settings has put the settings; empty without it
public:
    struct Now {
        bool safeMode{}, explicitOpen{}, resumed{}; // `resumed`: the start went back to the tabs by itself
        bool atRest{};                              // nothing is being opened, so `here` is where the person went
        recovery::TabLocation here;
    };
    struct Host {
        std::function<Now()> now;
        // Adds tabs beside the open ones and goes to `active`. Returns those for which there is no room.
        std::function<QList<recovery::TabLocation>(const QList<recovery::TabLocation>&, int active)> add;
    };
    RestoreOffer(ViewerController* viewer, Host host);

    void recovered(const recovery::ResumeState& previous); // what this window's place in the settings held before this start
    void settingsReset(const QString& movedTo);
    void presetsAside(const QString& text); // PRESETS-UNREADABLE: what there is to say about them
    Q_INVOKABLE QString takePresetsText();  // it is said once
    Q_INVOKABLE void restore();

    bool available() const { return available_; }
    bool heard() const { return heard_; } // recovered() has been called: for a test that waits for no offer
    int count() const { return int(tabs_.size()); }
    QString name() const;
    bool noRoom() const { return noRoom_; }
    bool safeMode() const { return host_.now().safeMode; }
    QString resetFile() const { return resetFile_; }

signals:
    void changed();

private:
    void look();
    void forget();

    Host host_;
    QList<recovery::TabLocation> tabs_;
    int active_{};
    bool available_{}, noRoom_{}, heard_{};
    QString resetFile_, presetsText_;
};
}
