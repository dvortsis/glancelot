#pragma once
// E4 (F061, NAV-08): what the view needs to offer the right next step when a photo, a folder or a drive can't be opened, which move of
// the person is the newest, and the one way to ask a drive about a photo without the window waiting for the answer. The controller owns
// it and fills it (`viewer.recovery`).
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
    // What a step says that ends there. The view says it already, and for longer.
    Q_PROPERTY(QString lostFolderText READ lostFolderText CONSTANT)
    // The folder of an unavailable tab is there but can't be read.
    Q_PROPERTY(bool folderDenied READ folderDenied NOTIFY changed)
    // `waitingFolder`: the folder that the newest move asks for, once that takes long enough to say so. `asking`: nothing is shown meanwhile.
    Q_PROPERTY(bool asking READ asking NOTIFY changed)
    Q_PROPERTY(QString waitingFolder READ waitingFolder NOTIFY changed)
public:
    struct Facts {
        bool retryHelps{}, folderLost{}, folderDenied{}, blank{}; // `blank`: no photo is on screen
        QString skip, formatItem;
        bool operator==(const Facts&) const = default;
    };
    static constexpr int kPatienceMs = 600; // until the view says that it waits
    static constexpr int kMostLooks = 8;    // questions that may hang at the same time

    explicit RecoveryUx(QObject* parent = nullptr);
    bool retryHelps() const { return m_facts.retryHelps; }
    QString skip() const { return m_facts.skip; }
    QString formatItem() const { return m_facts.formatItem; }
    bool folderLost() const { return m_facts.folderLost; }
    static QString lostFolderText();
    bool folderDenied() const { return m_facts.folderDenied; }
    bool asking() const { return m_facts.blank && m_moving && !m_folder.isEmpty(); }
    QString waitingFolder() const { return m_waited ? m_folder : QString(); }
    void set(const Facts& facts);
    static QString formatItemOf(const QString& file);

    // The one rule for moves. Whatever the person does to go somewhere (a folder, Back, Forward, a tab, a link, a drop, a step) is a
    // request with a number, and only the newest may change the view. One that needs a drive stays open until the view has arrived, or
    // it has failed. The next one overtakes it. What the app does by itself is no move, and doesn't get in the way of one.
    quint64 move() const { return m_move; }
    bool moving() const { return m_moving; }
    void begin(bool open, const QString& folder = {});
    void waitFor(const QString& folder); // what the open move waits for, if that is known only now; its time counts from begin()
    void end(quint64 move);              // nothing, if that isn't the newest any more
    void visit(const QString& folder, const QString& photo) { emit visitWanted(folder, photo); } // Back and Forward

    // Asks whether `file` is there, and gives the answer on this thread, however long that takes: no answer yet isn't a no. Only the
    // newest question counts; another one, a new move or forget() drops the one before.
    void look(const QString& file, std::function<void(bool)> answer);
    void found(const QString& file); // it has been read, so it is there
    void forget();
    bool looking() const { return bool(m_answer); }
    qint64 lookingFor() const { return looking() ? m_asked.elapsed() : 0; } // ms
signals:
    void changed();
    void began(); // right at the start of a move, before the view changes
    void ended(); // the newest move has arrived, or it won't
    void visitWanted(const QString& folder, const QString& photo);
private:
    void ask();
    void reply(bool there);
    Facts m_facts;
    quint64 m_move{};
    bool m_moving{}, m_waited{};
    QString m_folder;
    QTimer m_patience;
    QElapsedTimer m_since; // the newest move began
    QString m_file;
    std::function<void(bool)> m_answer;
    QElapsedTimer m_asked;
    quint64 m_serial{};
    int m_running{};
    bool m_queued{};
};
}
