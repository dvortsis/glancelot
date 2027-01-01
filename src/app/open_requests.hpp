#pragma once
// B8A: photos and folders that come from outside the window: the command line, and other processes through the router. open() is the
// one call that goes somewhere, so the rule for moves (E4) has one place to take it over.
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QWindow>

class ViewerController;

namespace glancelot {
class InstanceRouter;

class OpenRequests final : public QObject {
    Q_OBJECT
public:
    explicit OpenRequests(ViewerController& viewer, QObject* parent = nullptr);
    ~OpenRequests() override; // ends the router's thread, which calls this object
    // Opens the first one, as a dropped file opens: a photo in the current tab, a folder at its first photo. The others are for the
    // arrow keys. Never waits: whether it is a folder is asked on another thread, because a drive can take a minute to say so.
    void open(const QStringList& files);
    // From now on other processes can have their files opened here. What has come until now is returned, and not opened yet.
    QStringList follow(InstanceRouter& router, QWindow* window);

    static constexpr int kPatienceMs = 1000; // for the answer of a drive, before the window says what it is waiting for
    static constexpr int kMostQuestions = 4; // that may hang at the same time
private:
    void take();
    void comeToFront();
    void answered(quint64 number, bool folder);
    void openPhoto();
    ViewerController& m_viewer;
    InstanceRouter* m_router{};
    QPointer<QWindow> m_window;
    QTimer m_patience, m_front;
    quint64 m_number{};
    QString m_path; // the one asked about
    bool m_asking{}, m_opened{};
    int m_questions{};
};
}
