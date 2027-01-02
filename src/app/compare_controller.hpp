#pragma once
// C3: two to four photos side by side in the main window (docs/contracts/COMPARE-PANES.md). It decodes for the panes, one
// photo after the other, and is the one place that says which file the person means while they compare: activePath.
//
// CompareSession says what is in which pane. CompareSurface shows it. This class brings the pictures: from the photo that is
// open, from the decode cache, or from a worker of its own that is fenced by the session's counter and never by the viewer's
// generation.
#include "compare_follow.hpp"
#include "compare_surface.hpp"
#include "decode_cache.hpp"
#include "decode_client.hpp"
#include "glancelot/compare_panes.hpp"
#include "online_fetch.hpp"
#include <QDeadlineTimer>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <functional>
#include <memory>

namespace glancelot {

class CompareController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool open READ isOpen NOTIFY changed)
    Q_PROPERTY(int paneCount READ paneCount NOTIFY changed)          // 0, 2 or 4
    Q_PROPERTY(int photoCount READ photoCount NOTIFY changed)        // panes with a photo, shown or not
    Q_PROPERTY(int activePane READ activePane WRITE setActivePane NOTIFY changed)
    Q_PROPERTY(bool linked READ linked WRITE setLinked NOTIFY changed)
    // CompareSession::candidates with "scaled": the picture has fewer pixels than the photo; "incomplete": a part of its picture data is
    // missing; and "opens": false for a photo that Glancelot can't open on its own either. CLOUD-FILES: "fetching": its content is being
    // downloaded; "offered": it is only online, and retry() downloads it.
    Q_PROPERTY(QVariantList candidates READ candidates NOTIFY changed)
    // The file that a command acts on while comparing: the photo that the active pane shows. Empty while it shows none, so that
    // nothing is ever done to a file whose picture isn't there.
    Q_PROPERTY(QString activePath READ activePath NOTIFY changed)
    // The longest side of a pane in physical pixels. The view sets it, and the first picture is decoded for that size.
    Q_PROPERTY(int paneEdge MEMBER m_paneEdge)
public:
    // What it needs of the window's ViewerController.
    struct Viewer {
        std::function<QString()> path;                                // the photo that is open; empty: none
        std::function<QString()> folder;
        // A comparison begins: a folder that is still asked for isn't wanted any more. False: a tab is on its way, and nothing of it is here yet.
        std::function<bool()> stays;
        std::function<bool()> loading;                                // that photo is on its way
        std::function<PhotoImage()> photo;                            // as it is shown
        std::function<quint64()> generation;
        std::function<quint64()> decodeBytes;                         // what the viewer's own decodes take
        std::function<bool()> decoding;                               // that photo is being decoded, or waits for room
        // True: a decode for a pane begins, so nothing is read ahead beside it. False: there is nothing left to decode.
        std::function<void(bool)> working;
        std::function<detail::DecodeFacts(const detail::DecodeClient::Result&)> facts;
        std::function<SeenFile()> seen;                               // which file the picture of `photo` was read from
        std::function<bool()> incomplete;                             // `photo` lacks a part of its picture data
        // What names the contents of a file across two decodes; the second for a picture from the cache.
        std::function<QString(const QString& file, const detail::DecodeClient::Result&)> contents;
        std::function<QString(const QString& file, const QString& sourceToken)> cachedContents;
        // The nearest photo of the folder after (1) or before (-1) `from` that the filter shows and that is wanted. Empty: none.
        std::function<QString(const QString& from, int direction, const std::function<bool(const QString&)>& wanted)> neighbour;
        std::function<void()> cacheChanged;
        std::function<int()> slot;                                    // of the window, for the ledger's diagnostics
        detail::DecodeCache* cache{};
        int deadlineMs{};                                             // tests: for one decode. 0: as in the app
        QString program;                                              // tests: another worker
        QStringList arguments;
        std::function<void(QProcess*, const QString& purpose, const QString& file)> started;
    };
    explicit CompareController(Viewer viewer, QObject* parent = nullptr);
    ~CompareController() override;

    bool isOpen() const { return paneCount() > 0; }
    int paneCount() const { return m_session ? m_session->paneCount() : 0; }
    int photoCount() const;
    int activePane() const { return m_session ? m_session->activePane() : 0; }
    void setActivePane(int pane) { if (m_session) m_session->setActivePane(pane); }
    bool linked() const { return !m_session || m_session->linked(); }
    void setLinked(bool linked) { if (m_session) m_session->setLinked(linked); }
    QVariantList candidates() const;
    QString activePath() const;
    QStringList paths() const;                  // of the photos that are shown or on their way, as they are called now
    QHash<QString, SeenFile> seen() const;      // which files the pictures in the panes were read from, by fs_watch::key of their names now

    // Two photos side by side, three or four in two rows. The open photo comes first if it is one of them. False, and nothing
    // changes, for fewer than two or more than four different files.
    Q_INVOKABLE bool start(const QStringList& paths);
    Q_INVOKABLE void end();
    Q_INVOKABLE void remove(int pane);          // from the comparison; the file stays. The last one ends it
    Q_INVOKABLE void retry(int pane);
    Q_INVOKABLE void swap(int a, int b);
    // Puts the next (1) or previous (-1) photo of the folder that isn't shown yet in the active pane. False if there is none.
    Q_INVOKABLE bool step(int direction);
    // The photo that the viewer has open, dropped here (a path or a file URL): it goes into the active pane, or its pane becomes the
    // active one if it has one. False: it is another file, or nothing is compared.
    Q_INVOKABLE bool place(const QString& file);
    Q_INVOKABLE void command(const QString& command) { if (isOpen()) m_surface.viewportCommand(command); }   // ICompareSurface's
    Q_INVOKABLE void attach(int pane, QObject* canvas) { m_surface.attach(pane, canvas); }

    // From the viewer. A move to another photo, folder or tab ends the comparison; a new name or a deleted file doesn't.
    void viewerChanged();
    void renamed(const QString& from, const QString& to);   // a file or a folder, by the app or proven by its watcher
    void openPhotoRenamed(const QString& to);               // the viewer follows its photo. The panes know it from folderChanged
    // `asked`: the person deleted them here, so they leave the comparison. Otherwise their panes say that they are gone.
    void removed(const std::function<bool(const QString&)>& gone, bool asked);
    // What the watcher saw in the folder, as soon as it says so (compare_follow.hpp). Hearing the same twice changes nothing.
    void folderChanged(const std::shared_ptr<const fs_watch::Snapshot>& before, const std::shared_ptr<const fs_watch::Snapshot>& after);
    // The open photo has no room among the reads that run. It goes first: the pane's photo is decoded again after it.
    void giveWay();
    bool decoding() const { return m_client.active() || m_stopping > 0; }
    quint64 decodeBytes() const { return m_client.active() ? m_client.need().total() : 0; }
    QPointer<QProcess> runningProcess() const { return m_client.runningProcess(); }
    CompareSession* session() const { return m_session.get(); }
    detail::CompareSurface& surface() { return m_surface; }

signals:
    void changed();
    void ended();                                // however it ended; the view goes back to what it showed before

private:
    // One request of the session, named by its generation, for as long as its photo is in a pane.
    struct Job : compare_follow::PaneFile {
        int pane{};                              // where it was asked for; once it is shown, the surface knows
        PhotoImage photo;                        // what was delivered last
        SeenFile seen;                           // and which file that was read from; unknown if nobody could say
        quint64 revision{1};
        bool shown{};                            // the first picture is there
        bool incomplete{};                       // it lacks a part of its picture data
        bool over{};                             // it can't be had; only a new request tries again
        bool whole{};                            // its scaled decode failed: try the whole photo
        bool probed{};                           // the cache has been asked
        bool wantsDetail{};
        bool noDetail{};                         // it can't be read, or is no better
        bool hopeless{};                         // too large for the decoder, here and on its own
        bool online{};                           // its content is only online, and it is or will be downloaded
        bool fetched{};                          // that was done
        bool offered{};                          // only online, and nobody has asked for it
        int detailWaitMs{};                      // after there was no memory for it
        QDeadlineTimer detailPause{0};
    };
    void createSession();
    void schedulePump();
    void pump();                                 // starts the next decode, if none runs
    bool takeFromViewer(quint64 generation);
    void decode(quint64 generation);
    void give(quint64 generation, const QImage& pixels, const QSize& source, DecodeTier tier, const QString& contents, const SeenFile& seen, bool incomplete);
    void failed(quint64 generation, detail::DecodeFailure failure, const QString& detail);
    void refuse(quint64 generation, PaneState state, const QString& message);
    void ask(int pane, const QString& path, const fs_watch::Revision& file = {}, bool readAgain = false);   // reads the pane's photo anew
    void lose(int pane, const fs_watch::Revision& file = {});   // its file is gone
    void rename(quint64 generation, const QString& to);
    void onlyOnline(quint64 generation);         // says the worker
    void fetchNext();
    void startFetch();
    void fetchEnded(quint64 generation, const QString& why);   // empty: it is here
    void laterDetail(Job& job);                  // there is no memory for it now
    void wakeIn(qint64 ms);
    void stop();                                 // the worker, and go on when it is gone
    bool pending(quint64 generation) const;      // it still wants a picture
    void wantDetail(quint64 generation);
    int maxEdge() const;                         // of a scaled picture that always fits a pane's share
    bool canRefine(const Job& job) const;
    int paneOf(quint64 generation) const;
    bool wholeFits(const QSize& source) const;
    PhotoImage photoOf(quint64 generation) const;

    Viewer m_viewer;
    detail::CompareSurface m_surface;
    resource::OwnerId m_owner;
    std::unique_ptr<CompareSession> m_session;   // from the first comparison on
    QHash<quint64, Job> m_jobs;
    quint64 m_running{};                         // the request that the worker works for; 0: none, or nobody waits for it now
    bool m_delivered{};                          // it has brought its picture and only has to go
    bool m_tooLarge{};                           // why `fits` refused it
    QSize m_source;                              // the size of its photo, once the worker has said so
    qint64 m_booked{};                           // what it asked of the memory that all reads share
    int m_stopping{};                            // workers on their way out; the next one waits for them, but not for ever
    int m_hanging{};                             // workers that didn't end in time
    bool m_yielded{};                            // giveWay, until the open photo is there
    bool m_worked{};                             // Viewer::working has been told that decodes began
    quint64 m_newest{};                          // request
    bool m_waiting{};                            // there was no room among the running reads; a place that is given back ends it
    quint64 m_blocked{};                         // the request that found none, and how long it goes on trying
    QTimer m_roomTimer, m_detailTimer;
    bool m_pumpQueued{};
    int m_paneEdge{};
    QString m_photo, m_folder;                   // what was open when the comparison began, as the viewer names it now
    bool m_photoGone{};                          // it was deleted, so the viewer goes to another one
    std::shared_ptr<const fs_watch::Snapshot> m_seen;   // the last listing that folderChanged heard of
    detail::DecodeClient m_client;
    // CLOUD-FILES. A photo that is only online is downloaded for a pane if the person has put it there, and one at a time. What a pane
    // reads again by itself, after a change on disk for example, is never downloaded: the pane offers it.
    QSet<QString> m_asked;                       // photos that the person has put into a pane, until they have come or their download has ended, by fs_watch::key
    detail::OnlineFetch m_fetch;
    quint64 m_fetching{};                        // the request whose photo is downloaded, or will be after a moment; 0: none
    QTimer m_fetchRest;                          // quick steps download nothing
};

}
