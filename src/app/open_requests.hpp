#pragma once
// B8A: photos and folders that come from outside the window: the command line, and other processes through the router. open() is the
// one call that goes somewhere, so the rule for moves (E4) has one place to take it over.
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QWindow>
#include <functional>

class ViewerController;

namespace glancelot {
class InstanceRouter;

class OpenRequests final : public QObject {
    Q_OBJECT
public:
    explicit OpenRequests(ViewerController& viewer, QObject* parent = nullptr);
    ~OpenRequests() override; // ends the router's thread, which calls this object
    // Opens the first one, as a dropped file opens: a photo in the current tab, a folder at its first photo. The arrow keys reach the
    // others in its folder, and a notice counts the rest. Never waits: whether it is a folder is asked on another thread, because a
    // drive can take a minute to say so. If the person goes somewhere else meanwhile, that counts, and a notice says so.
    void open(const QStringList& files);
    // From now on other processes can have their files opened here. Opens `own`, or what has come since; false if there is neither.
    bool follow(InstanceRouter& router, QWindow* window, const QStringList& own = {});

    static constexpr int kPatienceMs = 1000; // for the answer of a drive, before the window says what it is waiting for
    static constexpr int kMostQuestions = 4; // that may hang at the same time
#ifdef GLANCELOT_INSTANCE_TESTING
    static inline std::function<void()> testBeforeAnswer; // on the thread that asks
#endif
private:
    void take();
    void comeToFront();
    void answered(quint64 number, bool folder);
    void openPhoto();
    void count(const QStringList& files);
    void lost(); // says that the one asked about isn't opened
    bool slideshowSteps() const;
    void say(const QString& text);
    ViewerController& m_viewer;
    InstanceRouter* m_router{};
    QPointer<QWindow> m_window;
    QTimer m_patience, m_front, m_counted;
    // The newest move: a request from outside has the number that it got when it began, and every move of the person takes the next one.
    quint64 m_number{}, m_asked{};
    bool m_own{};     // what the controller says now is about this object's own call
    bool m_settles{}; // a move from before the request is still on its way, and what it says isn't news
    QString m_path; // the one asked about
    bool m_asking{}, m_opened{};
    int m_questions{};
    QString m_folder;        // where the arrow keys go
    int m_photos{}, m_rest{}; // that are somewhere else, for the notice
};
}
