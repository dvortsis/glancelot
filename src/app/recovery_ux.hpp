#pragma once
// E4 (F061, NAV-08): what the view needs to offer the right next step when a photo, a folder or a drive can't be opened, and the record
// of the person's newest move. The controller owns it and fills it (`viewer.recovery`).
// The words are the view's.
#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QTimer>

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
    // The folder that is shown has photos, but only hidden ones, and those are left out.
    Q_PROPERTY(bool onlyHidden READ onlyHidden NOTIFY changed)
    // INCOMPLETE-PHOTO: the photo that is shown lacks a part of its picture data.
    Q_PROPERTY(bool incomplete READ incomplete NOTIFY changed)
    // CLOUD-FILES: the photo that is opening is only online. It is downloaded once the person has stayed on it, or is so already.
    Q_PROPERTY(bool downloads READ downloads NOTIFY changed)
    // `moving`: the newest move hasn't ended. `waitingFolder`: the folder that it asks for, once that takes long enough to say so.
    // `asking`: nothing is shown meanwhile.
    Q_PROPERTY(bool moving READ moving NOTIFY changed)
    Q_PROPERTY(bool asking READ asking NOTIFY changed)
    Q_PROPERTY(QString waitingFolder READ waitingFolder NOTIFY changed)
public:
    struct Facts {
        bool retryHelps{}, folderLost{}, folderDenied{}, onlyHidden{}, blank{}; // `blank`: nothing is on screen that the open move leaves there
        bool incomplete{}, downloads{};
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
    bool onlyHidden() const { return m_facts.onlyHidden; }
    bool incomplete() const { return m_facts.incomplete; }
    bool downloads() const { return m_facts.downloads; }
    bool asking() const { return m_facts.blank && moving(); }
    void set(const Facts& facts);
    static QString formatItemOf(const QString& file);

    // The one rule for moves. Whatever the person does to go somewhere (a folder, Back, Forward, a tab, a link, a drop, a step) is a
    // request with a number, given at the press, and only the newest may change the view. One that needs a drive is open until the view
    // has arrived, it has failed, it is cancelled, or the next one overtakes it. Nothing on screen and nothing that is remembered
    // changes before it arrives. What the app does by itself is no move: it waits while one is open.
    struct Move {
        enum class Kind { None, Photo, Step, Folder, Search, History, Tab, LastFolder }; // Search: the first photo in or below a folder
        // Press: where to isn't sure yet. Asks: whether `photo` is still there. Lists: the folder, by the job `job`.
        enum class Phase { Over, Press, Asks, Lists };
        quint64 number{};
        Kind kind{};
        Phase phase{};
        QString folder, photo;
        quint64 job{};                  // of a step too, although that is never open
        bool told{}, asked{};           // the view says that it waits; the drive is being asked about `photo`
        bool own() const { return kind == Kind::Tab || kind == Kind::LastFolder; } // it goes to the tab's own place
    };
    enum class End { Arrived, Failed, Cancelled, Overtaken };
    const Move& newest() const { return m_move; }
    bool moving() const { return m_move.phase != Move::Phase::Over; }
    bool isListedBy(quint64 job) const { return m_move.phase == Move::Phase::Lists && m_move.job == job; }
    qint64 age() const { return m_since.elapsed(); } // ms since the newest move began
    // A photo of a tab says itself that it is being opened.
    QString waitingFolder() const { return m_move.told && (m_move.kind != Move::Kind::Tab || m_move.phase == Move::Phase::Lists) ? m_move.folder : QString(); }
    void begin(Move::Kind kind, const QString& folder = {}, const QString& photo = {}); // a photo and a step are never open
    void aim(const QString& folder, const QString& photo);                              // where the open move goes is known now
    void lists(quint64 job);                                                            // its folder is being listed
    void steps(quint64 job) { if (m_move.kind == Move::Kind::Step) m_move.job = job; }
    bool end(End how);                                                                  // the only way an open move ends; false: none is open
    // Asks whether the photo of the open move is there. `answered` comes on this thread, however long that takes: no answer yet isn't a no.
    void ask();
    void found(const QString& file) { if (m_move.phase == Move::Phase::Asks && file == m_move.photo) emit answered(true); } // it has been read
    // Back and Forward: the press, and then where it goes.
    void press(const QString& folder) { emit pressed(folder); }
    void visit(const QString& folder, const QString& photo) { emit visitWanted(folder, photo); }
signals:
    void changed();
    void began(); // at the press, before the view changes
    void ended(glancelot::RecoveryUx::End how);
    void stayed(); // it has ended, and the view is where it was
    void answered(bool there);
    void pressed(const QString& folder);
    void visitWanted(const QString& folder, const QString& photo);
private:
    void question();
    Facts m_facts;
    Move m_move;
    QTimer m_patience;
    QElapsedTimer m_since;
    int m_running{}; // questions that haven't been answered
};
}
