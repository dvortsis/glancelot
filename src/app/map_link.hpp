#pragma once
// F3 (F072): a photo's position on a map (`MapLink` in QML). The address is fixed here and takes two numbers and nothing else of the
// photo. It goes to the default browser, and only when a person asks for it. ui/MapFlow.qml asks before the first time.
#include <QObject>
#include <QString>

class MapLink final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString host READ host CONSTANT)
    Q_PROPERTY(bool asks READ asks WRITE setAsks NOTIFY asksChanged) // whether the app asks before a map opens
    Q_PROPERTY(bool notSaved READ notSaved NOTIFY asksChanged)       // the last change; the value is the stored one again
public:
    explicit MapLink(QObject* parent = nullptr);
    QString host() const;
    bool asks() const { return m_asks; }
    void setAsks(bool value);
    bool notSaved() const { return m_notSaved; }
    static bool asksNow(); // what the settings file says
    Q_INVOKABLE void refresh(); // another window may have changed it
    Q_INVOKABLE void reload();  // after a reset or an import: the file counts, not an agreement that still waits for it

    // `details` is a MetadataModel. Empty if its photo has a position. Otherwise "none", "partial" (without the direction or one of the
    // numbers) or "zero" (0, 0, which cameras write when they don't know).
    Q_INVOKABLE QString problem(QObject* details) const;
    // Degrees with a point in every language, as "48.858370, 2.294481"; empty if there is a problem.
    Q_INVOKABLE QString coordinates(QObject* details) const;
    Q_INVOKABLE bool open(QObject* details) const; // false if there is a problem, or the system could not
    Q_INVOKABLE bool copy(QObject* details) const;

signals:
    void asksChanged();
private:
    void saved(bool ok);
    bool m_asks{true}, m_notSaved{};
};
