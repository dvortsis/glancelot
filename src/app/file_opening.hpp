#pragma once
// B8A: what the person decides about photos that are opened outside the app, for the settings (`fileOpening` in QML).
#include <QObject>

class ViewerController;

namespace glancelot {
class FileOpening final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool newWindow READ newWindow WRITE setNewWindow NOTIFY changed)
    Q_PROPERTY(bool notSaved READ notSaved NOTIFY changed) // the last change; the value is the stored one again
public:
    explicit FileOpening(ViewerController& viewer, QObject* parent = nullptr);
    // What the settings file says now. The next process reads it there, before it has any object like this one.
    static bool newWindowWanted();
    bool newWindow() const { return m_newWindow; }
    void setNewWindow(bool value);
    bool notSaved() const { return m_notSaved; }
    Q_INVOKABLE void refresh(); // another window may have changed it
signals:
    void changed();
private:
    void saved(bool ok);
    bool m_newWindow{}, m_notSaved{};
};
}
