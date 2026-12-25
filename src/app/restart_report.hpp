#pragma once
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>
#include <memory>

namespace glancelot {
struct TrashBackend;

// B2-SLIM-B3: what an interruption left behind, for the window that shows it. It owns the operation journal of this process.
//
// Two steps, because they have different needs. install() makes the file services record from now on; it reads and writes nothing, so it can
// run before anything else does. check() is the start-up check: it judges what the last run left and can wait on a slow drive, so it runs
// after the first picture. In safe mode it runs only when the person asks. Every call into the journal is made on one worker, one after
// the other. Nothing here touches a file on the calling thread, and an answer that is older than the newest request changes nothing.
//
// No text for the interface comes from here, only codes and names. `detail` in a result is for the log.
//
// announced(report) comes only from check(), and only for something new. Call announcementShown() once the person has it in front of them.
// Until then the next start announces again what is still open: a file that is kept, a damaged record, an operation whose result is
// unclear. What the check could settle, an operation with a clear result or a file that it put back, is announced once in any case.
// Later, what is still kept can always be looked at in `kept`. report:
//   operations            [{kind, folder, done, notStarted, unknown, unreachable, unknownPaths [..]}], at most kMaxOperations
//   operationsNotListed
//   restored              [{name, path}], at most kMaxRows
//   kept                  how many things are kept now
//   kind is "trash", "copy", "move", "rename", "folder" or "sidecar"; empty when the record no longer says
//
// kept: what is still kept now, one row each:
//   operation   opaque text for the calls below
//   index       item in it
//   type        "file"    a file on the person's disk under another name
//               "partial" a copy that didn't get its name; it may be all that is left of the file
//               "copy"    a copy of earlier content inside the journal
//               "record"  a record that may point to a file, but can't be read whole, or whose drive is away
//   state       "file": "free" (can be put back) | "occupied" (another file has its name) | "changed" (not the file that was recorded)
//                       | "damaged" (the record is) | "later" (the next check looks at it)
//               "record": "damaged" | "away" | "busy"
//   name        of the photo or sidecar it belongs to; empty when the record no longer says
//   path        where the file is now; empty for a copy
//   original    its full original path; may be empty
//   canPutBack, canTrash, canSaveCopy
//   copies      how many copies Discard would remove with the record
class RestartReport : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY keptChanged)     // "unchecked" | "ready" | "unavailable": the journal's folder can't be used
    Q_PROPERTY(QVariantList kept READ kept NOTIFY keptChanged)
    Q_PROPERTY(bool more READ more NOTIFY keptChanged)          // there is more than `kept` lists
    // Interrupted operations whose result stayed unclear and of which nothing is found now. Their records take up room, and only a person
    // can let go of them, with discard: a file they name may only have moved, with its folder. Rows of type "unclear": operation, kind,
    // name and original as above, and path, the name such a file had, empty when there was none.
    Q_PROPERTY(QVariantList unclear READ unclear NOTIFY keptChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
public:
    static constexpr int kMaxRows = 500;
    static constexpr int kMaxOperations = 50;
    explicit RestartReport(QObject* parent = nullptr);
    // Doesn't wait for a drive that no longer answers: the worker is left behind then, with all it uses.
    ~RestartReport() override;

    // `trash` serves Move to Trash; null uses the platform's.
    void install(const QString& directory, std::shared_ptr<TrashBackend> trash = nullptr);

    QString state() const;
    QVariantList kept() const;
    bool more() const;
    QVariantList unclear() const;
    bool busy() const;

    Q_INVOKABLE void check();
    Q_INVOKABLE void refresh();                                 // only looks again at what is kept
    Q_INVOKABLE void announcementShown();
    // Each answers with finished(id, result); 0, and no answer, while another one runs or for an operation that can't exist.
    // result: action, ok, code ("ok", "busy", "unwritable", "conflict", "damaged", "full", "cancelled", "unavailable"), detail.
    // `kept` is up to date when it comes.
    Q_INVOKABLE quint64 putBack(const QString& operation, int index);
    Q_INVOKABLE quint64 moveToTrash(const QString& operation, int index);
    // Also "path", and "verified": false when the copy was saved but isn't, or can't be shown to be, what was recorded.
    Q_INVOKABLE quint64 saveCopy(const QString& operation, int index, const QUrl& target);
    // Permanent, so only after a confirmation. `acceptUnreadable` only after the second one that the contract asks for, which is due when
    // "refused" is "unreadable" or "away". For "found" there is none: "found" lists files that only this record points to.
    Q_INVOKABLE quint64 discard(const QString& operation, bool acceptUnreadable);
    Q_INVOKABLE QUrl folderUrl(const QString& path) const;
    // A name beside the original: `pattern`, such as "%1 (kept copy)", with its extension; `fallback` in the home folder without an original.
    Q_INVOKABLE QUrl suggestedCopy(const QString& original, const QString& pattern, const QString& fallback) const;
    // Test-only: how many jobs of any service haven't ended, also of one that is gone.
    static inline std::atomic<int> jobsForTesting{0};
signals:
    void keptChanged();
    void busyChanged();
    void announced(const QVariantMap& report);
    void finished(quint64 id, const QVariantMap& result);
private:
    struct Private;
    std::unique_ptr<Private> d;
};
}
