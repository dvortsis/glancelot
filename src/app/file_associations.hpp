#pragma once
// B8A: the switch for the entry in the file manager, for the settings (`fileAssociations` in QML). Every look at it and every change
// runs on a thread of its own; nothing is looked at before the settings are opened.
#include "shell_associations.hpp"
#include <QObject>
#include <QPointer>
#include <QThread>
#include <QUrl>
#include <functional>

namespace glancelot {
class FileAssociations final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY changed) // "" (not known yet), "off", "on", "outdated", "other", "foreign"
    Q_PROPERTY(bool on READ on NOTIFY changed) // also an entry that needs an update; while a change runs, what it is to be
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool failed READ failed NOTIFY changed) // the last change; `state` says what there is now
public:
    explicit FileAssociations(shell_associations::Place place = shell_associations::ownPlace(), QString program = shell_associations::ownProgram(),
                              QObject* parent = nullptr);
    ~FileAssociations() override;
    QString state() const { return m_state; }
    bool on() const { return m_on; }
    bool busy() const { return !m_thread.isNull(); }
    bool failed() const { return m_failed; }
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setOn(bool on); // on again: brings the entry up to date
    // Windows' own page, where the person chooses the default apps. The app never does that itself.
    Q_INVOKABLE bool openDefaultApps();
    static std::function<bool(const QUrl&)>& opener(); // tests put their own one here
signals:
    void changed();
private:
    enum class Step { Look, Add, Remove };
    void run(Step step);
    shell_associations::Place m_place;
    QString m_program, m_state;
    QPointer<QThread> m_thread;
    bool m_on{}, m_failed{};
};
}
