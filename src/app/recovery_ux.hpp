#pragma once
// E4 (F061, NAV-08): what the view needs to offer the right next step when a photo, a folder or a drive can't be opened, and the one
// way to ask a drive about a photo without the window waiting for the answer. The controller owns it and fills it (`viewer.recovery`).
// The words are the view's. A photo that is only online will be one more fact here (CLOUD-FILES).
#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QTimer>
#include <functional>

namespace glancelot {
class RecoveryUx final : public QObject {
    Q_OBJECT
    // The photo that could not be opened: trying again may help although the file doesn't change.
    Q_PROPERTY(bool retryHelps READ retryHelps NOTIFY changed)
    // Where to go from it: "next", "previous", or "" if there is nowhere.
    Q_PROPERTY(QString skip READ skip NOTIFY changed)
    // The row of the capability model that says whether this copy of the app can read its format; "" if that isn't the question.
    Q_PROPERTY(QString formatItem READ formatItem NOTIFY changed)
    // The folder that is shown doesn't answer, or its drive is away. Not for a folder that was deleted or renamed.
    Q_PROPERTY(bool folderLost READ folderLost NOTIFY changed)
    // The folder of an unavailable tab is there but can't be read.
    Q_PROPERTY(bool folderDenied READ folderDenied NOTIFY changed)
    // Nothing is shown, and a folder is still being asked for: the last one at the start, or the next one. `waitingFolder` names it once that takes long enough to say so.
    Q_PROPERTY(bool asking READ asking NOTIFY changed)
    Q_PROPERTY(QString waitingFolder READ waitingFolder NOTIFY changed)
public:
    struct Facts {
        bool retryHelps{}, folderLost{}, folderDenied{};
        QString skip, formatItem, askedFolder;
        bool operator==(const Facts&) const = default;
    };
    static constexpr int kPatienceMs = 600; // until the view says that it waits
    static constexpr int kMostLooks = 8;    // questions that may hang at the same time

    explicit RecoveryUx(QObject* parent = nullptr);
    bool retryHelps() const { return m_facts.retryHelps; }
    QString skip() const { return m_facts.skip; }
    QString formatItem() const { return m_facts.formatItem; }
    bool folderLost() const { return m_facts.folderLost; }
    bool folderDenied() const { return m_facts.folderDenied; }
    bool asking() const { return !m_facts.askedFolder.isEmpty(); }
    QString waitingFolder() const { return m_waited ? m_facts.askedFolder : QString(); }
    void set(const Facts& facts);
    static QString formatItemOf(const QString& file);

    // Asks whether `file` is there, and gives the answer on this thread. Only the newest question counts: another one, or forget(),
    // drops the one before. With `patienceMs`, no answer by then counts as no.
    void look(const QString& file, std::function<void(bool)> answer, int patienceMs = 0);
    void settle(bool there); // something else has shown it
    void forget();
    bool looking() const { return bool(m_answer); }
    qint64 lookingFor() const { return looking() ? m_asked.elapsed() : 0; } // ms
signals:
    void changed();
private:
    void ask();
    Facts m_facts;
    bool m_waited{};
    QTimer m_patience, m_lookPatience;
    QString m_file;
    std::function<void(bool)> m_answer;
    QElapsedTimer m_asked;
    quint64 m_serial{};
    int m_running{};
    bool m_queued{};
};
}
